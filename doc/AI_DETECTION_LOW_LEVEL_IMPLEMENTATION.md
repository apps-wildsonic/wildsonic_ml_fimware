# On-Device AI Detection — Low-Level Implementation Spec

Companion to [AI_DETECTION_INTEGRATION_DESIGN.md](AI_DETECTION_INTEGRATION_DESIGN.md)
(the "why" and high-level architecture). This document is the "how exactly":
concrete structs, memory addresses, build hooks, the model-swap contract, the
SD-gating implementation, and a point-by-point gap list in the current
firmware, graded by what each gap costs today.

All code references are to the actual checked-out source at the time of
writing (`WildSonic_Firmware/` and `max78000_board/`). Hardware facts below
are cross-checked against Analog Devices' public MAX78000 documentation;
each is marked **[confirmed]** (verified against the datasheet/online docs)
or **[repo-only]** (only verified against this project's source / the
synthesis tool's own log output, not independently against Maxim/ADI docs).

## 1. Hardware facts sheet

| Resource | Size / spec | Source |
|---|---|---|
| ARM Cortex-M4F (CORE_0) | up to 100 MHz, has FPU | **[confirmed]** ADI MAX78000 product page |
| RISC-V coprocessor (CORE_1) | up to 60 MHz, no FPU | **[confirmed]** ADI MAX78000 product page |
| System SRAM | 128 KB total (SRAM0 32K + SRAM1 32K + SRAM2 48K + SRAM3 16K) | **[confirmed]** datasheet; **[repo-only]** exact bank split from `build/common.ld` |
| System Flash | 512 KB total; this app's usable region ≈368 KB (`__FlashLength=0x60000` minus 16KB `CFG_RSVD`) | **[confirmed]** total; **[repo-only]** app partition from `build/max78000_arm.ld` |
| CNN weight memory | 442,368 B total, SRAM-based (rewritable), supports 1/2/4/8-bit weights — up to ~3.5M weights at 1-bit | **[confirmed]** ADI docs |
| CNN bias memory | 2,048 B total | **[repo-only]** from `ai8xize.py` synthesis log; order-of-magnitude consistent with ADI's "small dedicated bias storage" description |
| CNN data memory | 512 KB total, organized as **4 quadrants × 16 processors = 64 processors**; every 4 processors share one data-memory instance → **16 data-memory instances**, addressable either as 8K×8-bit×64-channel or 32K×8-bit×4-channel depending on layer config | **[confirmed]** ADI detailed description |
| CNN clock | APB domain, 50 MHz, no PLL in this project's config; a "boost" mode exists in the silicon (separate higher-speed clock path) — **not currently used** by the reference firmware | **[repo-only]** 50MHz figure from `main.c` comment; boost-mode existence **[confirmed]** generically (`cnn_boost_enable()`/`cnn_boost_disable()` exist in the generated `cnn.c`, consistent with ADI's documented boost feature), its applicability/benefit for this specific network **not verified on hardware** |
| CM4 active current | ≈22.2 µA/MHz executing from cache at 3.0V | **[confirmed]** ADI datasheet figure (order-of-magnitude reference only — not a substitute for bench measurement, see §6) |
| OCM (off-chip memory / external PSRAM) — WS_Rev1 (production) | IS66WVS part, **≥1 MB** ("smallest density" per driver comment) | **[repo-only]** `lib/hal/src/peripheral/w_hal_ocm_is66wvs.cpp:60` |
| OCM — FTHR_RevA (dev board) | N01S830 part, **128 KB** (`SRAM_SIZE = 0x20000`) | **[repo-only]** `lib/hal/src/peripheral/w_hal_ocm_n01s830.cpp:49` |
| Audio buffer pool | 10 × 4096 B = 40 KB, in SRAM2 `.shared` section | **[repo-only]** `app/include/Buffer.hpp`, `shared.hpp:175` |

**Why this table matters**: every sizing decision below (model growth ceiling,
PCM scratch placement, folder-routing feasibility) is bounded by one of
these rows. The two **[repo-only]** rows most worth independently verifying
before committing engineering time are the CNN clock (50 MHz, no boost) and
whether boost mode would help this specific network — both require fetching
the `externals/maxim/ai8x-synthesis` submodule (currently empty, §7.3) and
ideally an oscilloscope/power-analyzer session on real hardware (§6).

## 2. Current model footprint, recapped precisely

`wildsonicnet_s`, 127 classes, input 8×96×64 int8 (49,152 B):

- Weight memory: 288,192 / 442,368 B used → **65.1%**, headroom **154,176 B (34.9%)**.
- Bias memory: 911 / 2,048 B used → **44.5%**, headroom **1,137 B**.
- CNN data memory: input tensor occupies 2 of 16 instances natively; the
  other 14 are repurposed by `pcm_store.c` as PCM/scratch space between
  windows and are otherwise filled by whatever intermediate activations the
  10-layer network needs during the ~6.3 ms compute burst.
- **Compute — corrected using real on-hardware measurements**
  (`test_files_max78000/benchmark_detection.json`, 100 segments from an
  actual field recording run on real MAX78000 silicon over the serial
  link — see the design doc §2.3 for how this was found and the full
  table). The number used throughout the original version of this
  document — "≈4.3ms front-end, ≈10.6ms total, 0.35% duty" — was based on
  a host/synthesis estimate that turned out to be **134× optimistic** for
  the front-end specifically:

  | Stage | Measured on board (n=100) |
  |---|---|
  | CNN inference | **6.339 ms** (min=max to 3 decimal places — deterministic) |
  | Mel front-end | **704.3 ms** (704.114–704.363ms range — deterministic, not I/O jitter) |
  | **Total per 3 s window** | **≈710.6 ms** |
  | **Duty cycle** | **23.7%** (710.6 / 3000ms) |
  | **Real-time headroom** | **~4.2×** (3000 / 710.6) |

  The CNN estimate (6.27ms synthesis-tool prediction) was accurate to
  within 1% — that part of the original analysis holds. The front-end
  estimate was not, and the front-end — not the CNN — is the actual
  compute bottleneck. See §2.1 below for why, and §3 for how this changes
  the growth-ceiling conclusion.

### 2.1 The 134× front-end gap (unresolved — highest-value open question)

Host-simulated front-end time was ~4.3–5.3ms; measured board time is
704.3ms. Not yet root-caused. Leading suspects, cheapest-to-check first:

1. **Build optimization level** — if this benchmark binary was built
   `-O0`/debug, that alone could plausibly account for most of the gap.
2. **Float ABI** — `arm_rfft_fast_f32` and the `fast_log2f`/`fast_exp2f`
   approximations need `-mfloat-abi=hard -mfpu=fpv4-sp-d16` to actually use
   the M4's FPU; a soft-float build silently emulates every float op.
3. **Clock source** — confirm the board was actually clocked at the
   assumed 100MHz IPO and not a slower default (ISO/IBRO) — this alone is
   only ~1.7×, not enough to explain 134×, but compounds with #1/#2.

**This is the single highest-payoff thing to check before doing any other
optimization work in this document** — if it's a build-flag issue, fixing
it could hand back 10–100× of front-end time for free, which directly
funds either a bigger model (§3) or a lower duty cycle (power).

## 3. How big can the model get? (headroom analysis)

Two independent ceilings exist — **weight memory** and **compute time**.
**Corrected using the real board measurement** (§2): at a measured 23.7%
duty cycle (710.6ms of 3000ms), there is **~4.2× real-time headroom**
before compute becomes the binding constraint overall. That 4.2× figure
was itself a correction of an earlier wrong "280×" claim in this document
— but it blends two costs that don't actually scale together, and pulling
them apart changes the planning conclusion materially:

| | Measured cost | Scales with model size? |
|---|---|---|
| Mel front-end (FFT + mel extraction) | 701–704 ms | **No** — fixed, independent of the CNN entirely |
| CNN inference | 6.34 ms | **Yes** — more/wider layers cost more here |
| Budget remaining *after* the fixed front-end cost | 3000 − 702 ≈ **2298 ms** | — |

The CNN uses 6.34 ms of that 2298 ms — **0.3%**. So the *CNN-specific*
compute headroom is not 4.2× — it's closer to **~360×** (2298 / 6.34),
because the front-end's fixed cost is the thing actually eating most of
the 4.2×, not anything that grows with a bigger model. **Revised
conclusion: compute is definitively not a binding constraint on model size
at all** — it is weight/data memory (§3.1/§3.2) that sets the real ceiling,
by a wide margin. The one thing that *would* eat into the CNN's own 360×
margin is growing the model enough to need **multipass** for much wider
layers (§3.2) — still enormous headroom, but not infinite, and worth
tracking once a specific bigger architecture is on the table. The §2.1
front-end optimization remains valuable for *power* (it's 60%+ of total
active time) but is no longer the load-bearing argument for model growth
headroom — memory capacity was always that argument, and now has one less
competing claim on the "is compute actually free" question.

### 3.1 Weight memory ceiling

- At the current 8-bit weight quantization, 442,368 B ÷ 1 B/weight ≈
  **442K weights** total capacity. Current model uses ~288K weights
  (65.1%). Growing within 8-bit quantization and leaving a safety margin
  (recommend capping at ~90–95% to leave room for bias/future tuning)
  gives headroom to roughly **1.4×** today's weight count (~400K weights)
  with **zero firmware changes** — this is purely a training-side
  decision (deeper/wider backbone, more layers) handled by `ai8x-training`
  + `ai8xize.py`; the generated `cnn.c`/`weights.h` absorb it transparently.
- **Bigger lever**: `ai8x` supports **per-layer weight bit-width**
  (1/2/4/8-bit, set per layer in the training YAML's `quantization` key).
  Moving less-sensitive layers (typically the early, wide conv layers) to
  4-bit or 2-bit weights roughly **doubles or quadruples** the number of
  weights that fit in the same 442,368 B, at the cost of per-layer accuracy
  that must be validated via quantization-aware training (QAT — the repo's
  own `*_qat_best.pth.tar` checkpoint naming shows this flow is already in
  use for 8-bit; extending it to mixed-width is a training-pipeline change,
  not a firmware change — `cnn.c`'s generated register configuration
  already encodes per-layer bit-width transparently).
- **Practical ceiling recommendation**: target ≤90% weight memory
  (≈398K B) and ≤80% bias memory as a standing budget, enforced at build
  time (§5.3), leaving margin for background-class additions or secondary
  output heads without requalifying the whole memory budget each time.

### 3.2 Data memory ceiling

- 512 KB total across 16 instances. The input/activation footprint must
  fit within whatever instances a given layer's `out_offset` ping-pong
  uses — this is computed by `ai8xize.py` per-layer, not something firmware
  controls. The published summary only reports weight/bias percentages;
  **get the full per-layer data-memory occupancy from `ai8xize.py`'s
  verbose `log.txt`** (not just its tail) before assuming data memory has
  as much headroom as weight memory — this repo's synthesis log was only
  checked for its summary section during this analysis (§7.5 gap).
- Channel count is physically capped at 64 (4 quadrants × 16 processors)
  **per pass**. Exceeding 64 input or output channels in a layer requires
  **multipass** (time-multiplexing groups of ≤64 channels through the same
  physical processors), which proportionally increases that layer's
  latency — acceptable here given the 280× time headroom in §3, but it
  does consume more data-memory instances for intermediate multipass
  results, so it interacts with the data-memory ceiling, not just weight
  memory.
- Current model (max width 192 channels, layers 7–8) is almost certainly
  already using multipass for its widest layers (192 > 64) — this is
  already "free" compute headroom being spent; growing width further is
  viable but should be checked against the full synthesis log's per-layer
  timing, not assumed free.

### 3.3 Layer-count ceiling

The MAX78000 CNN sequencer has a hardware-architectural maximum network
depth (a commonly cited figure for this chip family is on the order of
**32 layers**, but this project's checkout does not have the
`ai8x-synthesis` submodule fetched, so the exact enforced limit could not
be verified against that tool's source in this pass). **Action**: confirm
the exact limit from `ai8x-synthesis`'s `yamlcfg.py`/device config before
designing a network close to it — today's 10-layer network has large
headroom regardless of which figure is correct.

### 3.4 Summary recommendation for "how big can we push this"

| Lever | Headroom available | Firmware work required |
|---|---|---|
| More 8-bit weights within current budget | ~1.4× (to ~90% weight mem) | None |
| Mixed-precision (4-bit/2-bit) layers | ~2–4× effective weight capacity | None (transparent via generated code) |
| Wider layers via multipass | CNN-specific compute-time headroom is **~360×** (2298ms remaining after the fixed front-end cost, ÷ 6.34ms used — see the table above); data-memory headroom still unverified per-layer | None for weight/data memory, but multipass eats this 360× budget, not the blended 4.2× — still enormous room, worth tracking once a concrete bigger architecture exists |
| More layers | Unverified hard limit (~32 commonly cited) | None until near the limit; compute is not the constraint here either |
| Longer clip window (>3s) | Bounded by OCM capacity (§4.2) **and** by the fact front-end cost scales with clip length (more frames = more fixed-cost work, this part is model-independent) | Firmware: ring buffer sizing only |
| Fix the §2.1 front-end gap | Potentially 10–100× of the 704.3ms front-end cost, if it's a build-flag issue — matters for *power* (front-end is 60%+ of active time), no longer the load-bearing argument for model-growth headroom | None — investigate build flags, no model/firmware architecture change |

**Bottom line for planning**: weight memory is still the real ceiling on
model size (roughly 1.4–4× headroom depending on quantization strategy,
training-pipeline work, zero firmware changes) — and now more confidently
so, since the CNN's own compute-time headroom (~360×, not the blended
4.2×) rules out compute as a competing constraint. The front-end's fixed
701ms cost is what actually spends most of the real-time budget, but it
doesn't grow with the model, so it's a power question, not a growth-ceiling
one. Before committing to a specific growth target: (1) chase the §2.1
build-flag question for power reasons, independent of growth planning;
(2) size the model against weight/data memory headroom directly, since
compute is not going to be the thing that stops a bigger model. Firmware's
job either way is the static_assert budget gate in §5.3
that catches an oversized model at build time, not in the field.

## 4. The model-swap / extensibility contract

### 4.1 Problem today

`max78000_board/firmware/generated/{cnn.c,cnn.h,weights.h,sampledata.h,sampleoutput.h}`
are synthesis-tool output ("do not edit"), and
`firmware/src/mel_tables.h` hand-maintains matching constants
(`SAMPLE_RATE`, `AUDIO_LENGTH`, `N_MELS`, `NUM_CLASSES`, the class-label
table, `OUTPUT_SCALE_LOG2`, …). Nothing enforces that these two sources of
truth stay consistent when a new model is dropped in — a class-count
mismatch between `cnn.h`'s `CNN_NUM_OUTPUTS` and `mel_tables.h`'s
`NUM_CLASSES` would silently misread logits.

### 4.2 Design: a model package + manifest contract

```
lib/detect/
├── w_hal_cnn.cpp / .hpp        # thin wrapper over generated cnn_* API (new)
├── mel_frontend.c / .h          # vendored from max78000_board (model-agnostic math)
└── models/
    ├── wildsonicnet_s_v1/
    │   ├── cnn.c / cnn.h / weights.h / sampledata.h / sampleoutput.h  (generated, untouched)
    │   ├── mel_tables.h          (generated constants + class labels, untouched)
    │   └── model_manifest.h      (NEW — hand-authored, see below)
    └── wildsonicnet_s_v2/        # future model, same shape
        └── ...
```

`model_manifest.h` is the **only** header `DetectTask`/`w_hal_cnn.cpp`
include directly. It re-exports everything the rest of the firmware needs,
named uniformly regardless of which model is active:

```c
// model_manifest.h — hand-authored once per model drop, ~20 lines.
#pragma once
#include "cnn.h"
#include "mel_tables.h"

#define MODEL_NAME            "wildsonicnet_s"
#define MODEL_VERSION         1
#define MODEL_WEIGHTS_CRC32   0x4F2A91C3u   // computed at packaging time, checked at boot

#define MODEL_SAMPLE_RATE_HZ  SAMPLE_RATE        // 48000
#define MODEL_CLIP_SAMPLES    AUDIO_LENGTH        // 144000 (3.0 s)
#define MODEL_FFT_N           FFT_N               // 1024
#define MODEL_HOP_LENGTH      HOP_LENGTH           // 280
#define MODEL_N_MELS          N_MELS               // 96
#define MODEL_TIME_FOLD       TIME_FOLD            // 8
#define MODEL_IN_CH           CNN_IN_CH            // 8
#define MODEL_IN_H            CNN_IN_H             // 96
#define MODEL_IN_W            CNN_IN_W             // 64
#define MODEL_NUM_CLASSES     CNN_NUM_OUTPUTS       // 127
#define MODEL_BACKGROUND_ID   BACKGROUND_CLASS      // 126
#define MODEL_OUTPUT_SCALE_LOG2 OUTPUT_SCALE_LOG2    // 14
#define MODEL_CLASS_LABELS    class_labels           // const char* const[]

// Compile-time self-consistency check: the two generated headers must agree.
_Static_assert(CNN_NUM_OUTPUTS == NUM_CLASSES,
               "cnn.h and mel_tables.h disagree on class count");
```

`DetectTask`, `w_hal_cnn.cpp`, and the SD-logging code (§5) reference only
`MODEL_*` names. **Swapping models becomes**: drop a new
`models/<name>_<version>/` directory in, write its ~20-line manifest,
point one Makefile variable at it, rebuild, and let the build-time budget
check (§5.3) and the boot-time KAT self-test (§4.3) gate whether it's
actually safe to ship — no `DetectTask` logic changes for a same-shaped
model, and only the ring-buffer sizing math (already manifest-driven) for
a differently-shaped one (different clip length, mel count, etc).

Build hook (`build/max78000.core.mk`):
```make
DETECT_MODEL ?= wildsonicnet_s_v1
DETECT_MODEL_DIR = lib/detect/models/$(DETECT_MODEL)
VPATH += $(DETECT_MODEL_DIR)
IPATH += $(DETECT_MODEL_DIR)
```

### 4.3 Boot-time trust gate (reuse the existing KAT, formalize it)

`max78000_board/firmware/main.c`'s `known_answer_test()` already exists —
it loads `sampledata.h` into the CNN, runs inference, and compares against
`sampleoutput.h` bit-exact. Formalize this as a **mandatory boot gate**:

```c
bool detect_self_test_passed = run_known_answer_test();   // existing KAT
if (!detect_self_test_passed) {
    log_fault_record(FAULT_DETECT_KAT_FAILED, MODEL_VERSION, MODEL_WEIGHTS_CRC32);
    detect_task_disable();   // AudioTask keeps recording; DetectTask never runs this boot
}
```

This is the mechanism that makes model swaps safe in the field: a bad
flash (corrupted weights, wrong manifest, mismatched class table) is
caught before a single inference runs, and recording is **never**
contingent on it passing.

### 4.4 Versioning in the data itself

Add `MODEL_VERSION` + `MODEL_WEIGHTS_CRC32` to every `DetectionRecord`
(§5.4) and consider a `mdlv` WAV subchunk (same pattern as the existing
`env`/`batt`/`loc` subchunks in `WAVFile.cpp`) so recordings and their
detections remain attributable to the exact model that scored them years
later, across however many model upgrades the device receives over its
field life.

## 5. SD-card gating by classification result

### 5.1 The critical discovery: binary gating is already wired, not hypothetical

`AudioTask::handle_detect_response()` (`app/AudioTask.cpp:672-761`) already
has a **live, exercised discard path**:

```cpp
case MsgStatus::DETECT_SOUND_EVENT_NOT_DETECTED:
{
    // Discard this data — move store pointer past it without
    // ever handing it to StorageTask.
    ...
    m_ocm_store_pointer = m_ocm_read_ocm_response_pointer =
        m_ocm_read_request_pointer = m_ocm_detect_done_pointer =
            m_ocm_detect_transfer_response_pointer;
    break;
}
```

And `lib/config/include/device_config.hpp` already has the configuration
surface for this exact feature, unused today:

```cpp
enum detector_select_t : uint8_t { NONE, AI, SILENCE_AMPLITUDE };
// ...
uint32_t save_only_detected_sounds     : 1;
uint32_t transmit_only_detected_sounds : 1;
// ...
detector_select_t detector;
uint8_t            ai_sensitivity;     // 0–100
```

Nobody has to design "should we gate storage by detection" from scratch —
**the schema already anticipated it.** The only reason it does nothing
today is that the stub `DetectTask::run()` always answers
`DETECT_SOUND_EVENT_DETECTED`. This materially lowers the difficulty of
the two simplest gating tiers below.

### 5.2 Difficulty-ranked implementation tiers

**Tier 1 — Log every window, gate nothing (recommended default / already the design doc's recommendation).**
Effort: trivial. No `StorageTask`/`AudioTask` changes beyond implementing
`DetectTask` itself (§5 of the design doc).

**Tier 2 — Binary allow-list: "only save if detector fired" (`save_only_detected_sounds`).**
Effort: easy. `DetectTask` computes one boolean per 3 s window
(`max(sigmoid(logits)) over non-background classes >= ai_sensitivity/100`)
and returns `DETECT_SOUND_EVENT_DETECTED`/`_NOT_DETECTED` exactly as the
stub does today, gated by `DeviceConfig::detector == AI`. **Zero changes**
to `AudioTask`'s discard path — it already does the right thing. This is
the feature the config schema was built for.

**Tier 3 — Binary deny-list: "never save class X" (the user's "don't write some class of sounds").**
Effort: easy, same mechanism as Tier 2, inverted and generalized from one
threshold to a small per-class list:
```cpp
// New DeviceConfig field (append to config_page_st; bump `version`):
static constexpr uint8_t MAX_SUPPRESSED_CLASSES = 8;
uint8_t suppressed_class_ids[MAX_SUPPRESSED_CLASSES]; // 0xFF = unused slot
```
`DetectTask` finds the top-1 class for the window; if it's in
`suppressed_class_ids`, report `DETECT_SOUND_EVENT_NOT_DETECTED` (reuses
the existing discard path verbatim); otherwise `DETECT_SOUND_EVENT_DETECTED`.
**No `StorageTask` or `AudioTask` changes at all.**

**Tier 4 — Folder-per-class routing ("grouping of folders based on detection").**
Effort: medium. This is a genuinely different shape of problem from Tiers
2–3, because it needs a *decision*, not just a *discard*, and the decision
has to be available **before** `StorageTask` opens the file:

1. **Timing mismatch to solve first**: `StorageTask::initialize()`
   (`app/StorageTask.cpp:1047`) opens a WAV file and
   `process_store_buffers()` streams buffers into it progressively as they
   arrive — today that can start well before one full 3 s classification
   window has even been accumulated. Folder-per-class requires deferring
   file-open until the *first* classification result for that recording
   exists, i.e. buffering the first ~3 s of every recording in OCM only
   (never touching SD) until `DetectTask` reports a class.
2. **OCM capacity is the gate on feasibility, and it's board-dependent**:
   a 3 s window at 48kHz/16-bit mono is 288,000 B. WS_Rev1's IS66WVS OCM
   (≥1 MB) holds this comfortably alongside its normal in-flight role.
   FTHR_RevA's N01S830 OCM (128 KB, `w_hal_ocm_n01s830.cpp:49`) **cannot**
   hold a full undecided 3 s window plus its existing in-flight buffering
   — folder-routing cannot be validated end-to-end on the dev kit as
   configured; it needs the production board's OCM part, or a reduced
   test-clip length on the dev kit.
3. **Message contract change**: a boolean `MsgStatus` can't carry "which
   of 127 classes." Add a small payload rather than more enum values:
   ```cpp
   // DetectRequestMsg gains:
   uint8_t  m_winning_class_id;   // valid only when status == DETECT_SOUND_EVENT_DETECTED
   uint16_t m_confidence_q8;      // sigmoid(logit) * 256
   ```
   `AudioTask::handle_detect_response()` reads these alongside `status` and
   passes the class id through to a new `StorageRequestMsg` field so
   `StorageTask` knows which folder to `w_hal_sd_card_goto_folder()` into
   (reuses the existing folder-creation code at `StorageTask.cpp:877-926`,
   just computing `m_folder_name` from a class→string table instead of
   from `last_tm`).
4. **Mid-recording class drift**: if `recording_length` spans many 3 s
   windows and the dominant class changes partway through, decide **once,
   at file-open, from the first window** and leave the rest of that file
   where it is — don't reopen/resplit files as classification drifts.
   Rely on the per-window `detections.bin` log (Tier 1, always running
   regardless of gating tier) as the authoritative multi-label record of
   what's actually in the file; folder placement is a triage convenience,
   not ground truth. Live re-segmentation (closing and reopening files
   mid-recording as the class changes) is a real feature but meaningfully
   harder — more file-handle churn, more SD wear, more power — and should
   be a v2 decision made from field data, not designed speculatively now.

**Tier 5 — Live re-segmentation mid-file.** Not recommended for v1; flagged
in Tier 4.4 above for the same reasons.

### 5.3 Build-time memory budget gate

`lib/detect/model_budget_check.h`, included once from the active model's
manifest, fails the **build** (not a field unit) if a model doesn't fit:

```c
_Static_assert(/* weight mem from cnn.h */ CNN_WEIGHT_MEM_BYTES <= 442368,
               "model exceeds CNN weight memory");
_Static_assert(CNN_BIAS_MEM_BYTES <= 2048,
               "model exceeds CNN bias memory");
_Static_assert((MODEL_IN_CH * MODEL_IN_H * MODEL_IN_W) +
               (MODEL_CLIP_SAMPLES * (MODEL_SAMPLE_WIDTH_BYTES)) +
               FFT_SCRATCH_BYTES <= (14 * 32768),
               "model's PCM ring + input tensor exceed idle CNN data memory");
```

(`CNN_WEIGHT_MEM_BYTES`/`CNN_BIAS_MEM_BYTES` would need to be emitted by
`ai8xize.py` into `cnn.h` as explicit constants rather than left in the
synthesis log's text summary only — a small ask upstream, or parsed once
per model drop and hand-copied into the manifest if not.)

### 5.4 Detection log record (ties §4.4 + §5 together)

```c
struct DetectionRecord {           // 16 bytes, fixed width
    uint32_t unix_timestamp;
    uint8_t  window_index;
    uint8_t  top1_class_id;
    uint16_t top1_confidence_q8;
    uint8_t  top2_class_id;
    uint16_t top2_confidence_q8;
    uint8_t  model_version;        // ties record to MODEL_VERSION (§4.4)
    uint8_t  flags;                // bit0: skipped, bit1: KAT failed, bit2: suppressed(Tier3), bit3: routed(Tier4)
    uint8_t  _pad[3];
};
```
Fixed width so a torn write at power-loss corrupts at most the last
record — same resilience pattern already used for WAV header recovery.

## 6. What must be measured before any of §3's growth numbers are trusted

**Update**: on-hardware *latency* is now measured (§2) — found in
`test_files_max78000/benchmark_detection.json`, a real 100-segment board
run, not a synthesis estimate. The §3 growth numbers in this document have
already been corrected against it (4.2× real-time headroom, not 280×).
What's still outstanding:

1. **Current/power draw is still completely unmeasured** — the benchmark
   harness (`bench.c`) times CPU cycles via `DWT->CYCCNT`, never current.
   No mA/µA figure exists anywhere in either repo for the front-end-active,
   CNN-active, or idle states. This is now the single largest remaining
   unknown for any power budget in this document or the design doc.
2. **Root-cause the §2.1 134× front-end gap** — this is cheap to check
   (build flags, float ABI, clock source) and the highest payoff-to-effort
   item outstanding: if it's fixable, it changes the §3.4 growth budget
   favorably without touching the model at all.
3. **Integration timing under the live pipeline is unmeasured** — §2's
   benchmark is the AI pipeline running standalone via serial-link batch
   replay, not integrated into `WildSonic_Firmware`'s `AudioTask`/
   `DetectTask`. The §5.2-chunked `DetectTask` (now costing ~1.38ms per
   frame-visit, corrected from an earlier microsecond estimate — see the
   design doc §3/§5.2) needs to be measured for real I2S buffer-queue
   behavior under worst-case SD/GSM contention before trusting that the
   chunking strategy holds in practice.
4. Only once #1–#3 are resolved should a final weight-memory growth target
   (§3.4) and a model-budget constant (§5.3) be locked.

## 7. Firmware gaps

### 7.1 Gaps affecting recording stability/quality (independent of AI)

1. **No MCU sleep modes used anywhere** (`WFI`/`MXC_LP_*`/`DeepSleep`: zero
   hits across `lib/`+`app/`). Firmware runs fully active continuously,
   including configured "recording off" windows — the single biggest lever
   for field run-time, and independent of this merge. The design doc's
   §6.3 (sleep during `DetectTask`'s CNN-wait) is a safe place to start
   fixing this, but the main-loop-wide fix is a separate, larger project.
2. **No `NVIC_SetPriority()` calls anywhere** — every ISR runs at vendor
   default priority. Audio integrity depends entirely on `AudioTask`
   revisiting I2S before the 5-buffer DMA pipeline (`MAX_I2S_BUFFERS=5`)
   runs dry; there's no priority scheme actively protecting that today.
   Adding `CNN_IRQn` (§8) into a firmware with zero existing priority
   policy is a good forcing function to finally define one: I2S/DMA
   highest, RTC/timer next, `CNN_IRQn` explicitly below I2S/DMA.
3. **Stack-overflow detection is a once-per-second soft canary**
   (`w_hal_system_check_stack_guard()`), not hardware MPU protection — a
   corruption can run up to a second before being caught. Adding a new
   CORE_0 task (`DetectTask`, with FFT/mel code — new stack consumers) is
   a reasonable trigger to tighten this check's cadence or move to an
   MPU-based guard before shipping.
4. **`externals/maxim/ai8x-synthesis` submodule not checked out** — the
   actual CMSIS/PeriphDrivers/FatFs source isn't present to verify several
   facts this document and the design doc rely on (default clock source,
   SDHC/SPI ISR behavior, `CNN_IRQn` vector slot). Needed before §4.3/§8
   can be implemented for real rather than designed on paper.
5. **No checksum over audio sample data**, only over the 512-byte
   `DeviceConfig` page. SD bit-rot or a torn write in sample data is
   currently undetectable after the fact. A lightweight rolling checksum
   subchunk (same pattern as `env`/`batt`/`loc`) would close this gap and
   is independently useful.
6. **`lib/filter/include/HPF.hpp` exists but isn't wired into the live
   audio path.** If a DC-offset/low-frequency high-pass filter was
   intended, confirm deliberate vs. accidental — this also directly
   affects the AI front-end, since an unfiltered DC/low-frequency bias
   skews the mel front-end's lowest mel bins.

### 7.2 Gaps affecting the AI pipeline's own fit (compute/memory/future growth)

1. **The mel front-end is 134× slower on real hardware than the host
   simulation implied, and this is unexplained** (§2.1/§6.2) — now that
   on-hardware latency data exists and contradicts the earlier estimate so
   substantially, this is the highest-leverage open item: it directly
   gates how much model growth (§3) is actually affordable, and may be a
   cheap build-flag fix rather than a real hardware limit.
2. **Zero on-hardware power/current numbers exist anywhere** (§6.1) —
   latency is now measured, but current draw (front-end-active,
   CNN-active, idle) has never been put on a meter. Every power
   conclusion in both documents is still a reasoned estimate, not a
   measurement.
3. **CMSIS-DSP (`arm_rfft_fast_f32`) is ARM M4-only** — this forecloses
   moving detection to the idle RISC-V core without a from-scratch
   fixed-point FFT port. Worth deciding explicitly now rather than
   discovering it mid-port later — and especially worth revisiting only
   *after* §2.1 is root-caused, since a build-flag fix on ARM might remove
   the motivation for a RISC-V port entirely.
4. **`ai8x-synthesis` not checked out** (shared with §7.1.4) — also blocks
   verifying the real CNN peripheral register definitions needed for
   `w_hal_cnn.cpp` (§4.2), and blocks confirming the build-flag/clock
   questions in §2.1 against the actual vendor source rather than inference.
5. **No sample-rate/format validation tied to AI enablement.** `DeviceConfig`
   allows any of 16/24/32/48/64/96/192kHz × 1–2 channels regardless of
   `detector == AI`; nothing stops a customer from configuring both
   incompatibly, silently producing garbage classifications. Needs an
   explicit `param_validate()` rule.
6. **Data-memory headroom is unmeasured at per-layer granularity** — only
   the aggregate weight (65.1%) and bias (44.5%) percentages are visible
   from the synthesis summary. For confidently sizing a bigger model (§3.2),
   pull the full per-layer data-memory occupancy from `ai8xize.py`'s
   verbose `log.txt`, not just its tail.
7. **The standalone AI benchmark (§2) has not been run against the live,
   integrated pipeline** — it's a serial-link batch replay, not
   `AudioTask`/`DetectTask` running continuously alongside real I2S
   capture and SD writes. This is the integration-timing gap called out
   in the design doc §7 and §6.3 above.

## 8. Build integration checklist (supersedes design doc §10 with specifics)

1. `git submodule update --init` for `externals/maxim/ai8x-synthesis`
   (resolves §7.1.4/§7.2.3) — blocks everything else in this section.
2. Create `lib/detect/` per §4.2; vendor `mel_frontend.{c,h}` as
   model-agnostic (it already is — it reads `mel_tables.h` constants, not
   hardcoded numbers); create the first `model_manifest.h` for
   `wildsonicnet_s_v1`.
3. `build/max78000.core.mk`: `DETECT_CORE = CORE_0`, `LIB_CMSIS_DSP=1`,
   `DETECT_MODEL ?= wildsonicnet_s_v1` + VPATH/IPATH hook (§4.2).
4. Register `CNN_IRQn`'s vector and priority (§7.1.2) — confirm no
   collision against the enumerated ISR list (I2S/DMA/RTC/I2C/UART) once
   the submodule in step 1 makes the vendor IRQ table inspectable.
5. Implement `DetectTask::run()` per the design doc's §5.2 chunking model,
   referencing only `MODEL_*` manifest names (§4.2) — never `cnn.h`/
   `mel_tables.h` constants directly, so a future model swap doesn't
   require touching this file.
6. Add `model_budget_check.h` (§5.3) to the model manifest include chain.
7. Add the boot-time KAT gate (§4.3) and fault-record logging.
8. Extend `config_page_st` for Tier 3/4 gating fields (§5.2) — bump
   `config_page_st::version` and `magic_number` handling per the existing
   convention so old/new config pages don't silently misparse.

## 9. References

- MAX78000 product overview and CNN architecture: [Analog Devices MAX78000 detailed description](https://assets2.analog.com/cdp/onlinedatasheet/max78000-en/detailed_description.html), [overview](https://assets2.analog.com/cdp/onlinedatasheet/max78000-en/overview.html)
- MAX78000 datasheet (full PDF): [analog.com MAX78000.pdf](https://www-cce.cldnet.analog.com/media/en/technical-documentation/data-sheets/MAX78000.pdf)
- "Hardware Conversion of Convolutional Neural Networks" (ADI technical article, CNN engine explanation): [Analog Dialogue](https://www.analog.com/en/analog-dialogue/articles/hardware-conversion-of-cnns-what-is-machine-learning-part-3.html)
- Power-optimized application notes: [Developing Power-optimized Applications on the MAX78000](https://www.analog.com/en/resources/app-notes/developing-power-optimized-apps-on-the-max78000.html)
- All other facts: this project's own `WildSonic_Firmware/` and `max78000_board/` source, cited inline by file/line above.

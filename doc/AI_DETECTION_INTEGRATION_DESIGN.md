# On-Device AI Detection Integration — Design

Status: proposed · Owner: firmware · Target HW: MAX78000 (WS_Rev1), WildSonicNet-S classifier

## 1. Goal

Feed live-recorded audio into the existing `wildsonicnet_s` CNN classifier
(from `max78000_board/`) on the production recorder (`WildSonic_Firmware/`)
and persist per-clip detection results to SD, while:

- never dropping or corrupting recorded audio (recording is the product;
  detection is a bonus),
- not exceeding the MAX78000's 128KB system SRAM (already ~fully committed),
- not materially increasing active-mode power draw or field run-time,
- surviving power loss / long unattended runs with no leaks, no corruption.

## 2. What the codebases already give us

### 2.1 WildSonic_Firmware (production)

- Bare-metal cooperative scheduler (`TaskManager::run_loop()`), not an RTOS.
  Tasks are polled round-robin; each `Task::run()` must return quickly
  (`NoError`/`Yield`/`Sleep`) or it starves siblings.
- Two physical cores. Today **only CORE_0 (ARM M4) does anything** in the
  production build — `AudioTask`, `StorageTask`, `CommTask`, `OffChipMemoryTask`,
  `AdminTask` are all pinned to CORE_0. CORE_1 (RISC-V) only runs an RTC
  polling loop. **`DETECT_CORE` is currently `INVALID_CORE_NUM`** — the task
  is compiled out entirely.
- **`DetectTask` already exists as a real pipeline stage**, not something we
  have to invent: [DetectTask.cpp](../app/DetectTask.cpp),
  [DetectTask.hpp](../app/include/DetectTask.hpp),
  [Messages.hpp:356](../app/include/Messages.hpp#L356). `AudioTask` already
  pushes every captured 4KB buffer through `m_detect_buffers_queue` /
  `process_detect_requests()` and waits for a `DetectResponseMsg` carrying
  `MsgStatus::DETECT_SOUND_EVENT_DETECTED` / `_NOT_DETECTED` /
  `DETECT_BUFFER_FULLY_LOADED`. Today's stub just rubber-stamps "detected"
  after every 4 buffers (`MAX_TRANSFERS_FOR_DETECTION = 4`) so nothing is
  gated. **This means the queue plumbing, message framing, and the
  audio→detect handoff are a solved problem** — our job is to replace the stub
  body, not redesign the pipeline.
- Audio buffers: 10 × 4096 B pool in the `.shared` section (SRAM2), fed via
  I2S DMA. One buffer = 4096 B. At the model's expected 48kHz/16-bit/mono
  that's 2048 samples ≈ 42.7 ms per buffer.
- System SRAM is effectively full: SRAM0 32KB (.data/.bss), SRAM1 32KB
  (4KB stack + the rest headroom), SRAM2 48KB (40KB audio pool + queues/
  device config/power+storage+GSM state). There is **no slack for a new
  ~50–300KB working set** in system SRAM.
- No MCU low-power sleep modes are used anywhere today (fully-powered busy
  loop, always). This is a pre-existing inefficiency, not something we're
  introducing — but see §6.3 for a narrow, safe place to improve it.
- No `NVIC_SetPriority()` calls exist; everything runs at default vendor
  priority. SD writes are async via FatFs + a shared-SPI "baton"; WAV files
  already carry custom subchunks (`env`, `batt`, `loc`) — i.e. there's
  precedent for attaching structured metadata to a recording.

### 2.2 max78000_board (AI reference)

- Model: `wildsonicnet_s`, 127 classes (126 species + background), input
  **8×96×64 int8** "folded mel spectrogram" (49,152 bytes), output is
  per-class **sigmoid** logits (no softmax) — multi-label detection, not
  single-label classification. This matters: multiple species can fire in
  the same clip.
- Front-end assumptions baked into the trained model (`mel_tables.h`):
  **48000 Hz, 3.0 s clips (144,000 samples), 1024-pt FFT, hop 280, 96 mel
  bands, folded ×8**. The recorder's sample rate **must** match this or the
  spectrogram is wrong and the model is garbage-in/garbage-out.
- Front-end (FFT → mel → log-compress → int8 quantize) runs on the ARM core
  via CMSIS-DSP (`arm_rfft_fast_f32`) — host-simulated at ~4.3 ms/clip.
- CNN accelerator inference: ~313K cycles (~6.3 ms at 50MHz CNN clock),
  interrupt-driven (`CNN_ISR` → `cnn_time` → `MXC_LP_EnterSleepMode()` while
  waiting, not busy-poll). **Confirmed on real hardware** — see §2.3.
- Weight memory: 288,192 / 442,368 bytes of **dedicated CNN weight SRAM**
  (65%) — this is accelerator-private memory, **not** system SRAM, and
  weights are loaded once and otherwise idle.
- **Key discovery**: the reference firmware already repurposes *unused CNN
  data-memory instances* as scratch RAM for the raw 3 s PCM clip
  (`pcm_store.h/.c`), because that memory is dead space right up until
  `cnn_start()` overwrites it with layer activations. This is the single
  most important fact for our memory budget (§4).
- The in-repo benchmark report (`audio_samples/benchmark_detection.md`)
  shows no board results, and was initially read as "no on-hardware data
  exists anywhere." That conclusion was wrong — see §2.3.

### 2.3 Real on-hardware benchmark (found in `test_files_max78000/`, not in `max78000_board/`)

A genuine board run exists: a 5-minute field recording (100 × 3 s segments)
processed on **actual MAX78000 silicon** over the serial link
(`max78000_board/infer_sdcard.py`), results in
`test_files_max78000/benchmark_detection.{md,json}` (sibling to, not inside,
`max78000_board/` — easy to miss). This is the AI pipeline running
standalone (SD-card batch inference over serial), **not** yet integrated
into `WildSonic_Firmware`'s live capture pipeline — an important distinction
for feasibility (§3 below gets the compute numbers right; integration
timing under real I2S/OCM/SD contention is still unmeasured).

| Stage | Host/synthesis estimate | **Real board measurement (n=100, near-zero variance)** |
|---|---|---|
| CNN inference | ~6.27 ms (synthesis tool estimate) | **6.339 ms** — matches to within 1%, validates the synthesis estimate |
| Mel front-end | ~4.3–5.3 ms (host simulation) | **704.3 ms** — **~134× slower** than the host simulation implied |
| Total per 3 s window | ~11 ms assumed | **~710.6 ms measured** |
| Duty cycle (710.6/3000ms) | 0.35% assumed | **23.7% actual** |
| Real-time headroom | "280×" assumed (wrong) | **~4.2×** (`3000/710.6`) |
| Board vs. host accuracy | — | 97% top-1 agreement, **100% detection agreement**, mean top-k probability diff 0.034 |

**This corrects the central claim in §3 below** ("compute is not the
constraint, model could get 280× slower"). The accurate statement is: the
**CNN accelerator** is indeed not the constraint (6.3ms, exactly as
estimated, trivial against the budget) — but the **ARM-core mel front-end**
consumes real, non-trivial time (704ms, not ~5ms) and is the actual
compute bottleneck. The system still fits comfortably in real time (4.2×
margin), so the core feasibility conclusion is unchanged, but the growth
ceiling and chunking math in §5.2/§3 need the corrected numbers, and the
134× host/board front-end gap is itself the single most promising
optimization target (§2.4).

### 2.4 Why is the front-end 134× slower on the board than the host simulation?

Not yet root-caused — worth investigating before finalizing any power/growth
budget, because closing even half this gap would hand back a large amount
of real-time margin for free (no model changes needed). Likely candidates,
roughly in order of suspicion:

1. **Build optimization level** — if the firmware is built `-O0`/debug
   (common during bring-up), the FFT/mel/log-approximation code could
   plausibly be 10–50× slower than an `-O2`/`-O3` build; combined with other
   factors below this could fully explain the gap.
2. **Float ABI** — CMSIS-DSP's `arm_rfft_fast_f32` needs the hard-float
   ABI (`-mfloat-abi=hard -mfpu=fpv4-sp-d16`) to use the M4's FPU; a
   soft-float build would silently fall back to software floating point
   for every FFT butterfly and every `fast_log2f`/`fast_exp2f` call —
   this alone could be a large multiplier.
3. **Clock configuration** — if the board was actually running on a slower
   clock source than the 100 MHz IPO assumed (e.g. the default 60 MHz ISO,
   or IBRO), that's only a ~1.7× factor, not enough alone to explain 134×,
   but compounds with the above.
4. **Measurement boundary** — confirm `bench_stage(BENCH_STAGE_FRONTEND)`
   in `bench.c` isn't inadvertently bracketing something other than pure
   compute (e.g. serial I/O for streaming PCM in over UART in the
   `infer_sdcard.py` harness) — the near-zero variance (704.114–704.363ms
   across 100 runs) suggests it's deterministic compute, not I/O jitter,
   which argues against this explanation but should still be checked.

**Action**: before finalizing §3's growth budget, get a build-flag/clock
audit of whatever firmware image produced this benchmark, and re-run with
`-O2`+hard-float if it wasn't already. This is cheap to check and has the
highest payoff-to-effort ratio of anything in this document.

## 3. Core architectural decision: real-time budget, not raw speed

A 3 s clip of audio takes 3000 ms to *arrive*. **Measured on real hardware**
(§2.3), front-end + CNN inference on it costs ≈704.3 + 6.3 ≈ **710.6 ms** —
a **duty cycle of ~23.7%**, not the ~0.4% a naive host-simulation estimate
would suggest. The detection workload still fits comfortably inside the 3 s
window (4.2× real-time margin) and is still small relative to the whole
budget, but it is no longer negligible — it needs to be *bounded and
yielding*, not merely "small," so it never competes with `AudioTask`'s
real-time obligation to keep I2S DMA buffers recycled.

This reframes the problem slightly from the original (pre-benchmark) framing:
we are not squeezing a tight real-time inference loop onto a busy MCU — 4.2×
margin is still generous — but we also can't treat the detection workload as
free background noise. The chunking strategy in §5.2 is not optional
nice-to-have, it's load-bearing: at 710.6ms of real work per window, a
single blocking `DetectTask::run()` call covering a whole window would
visibly stall the scheduler for most of a second, which is long enough to
matter for I2S buffer servicing. Chunk it.

**Recommendation: implement `DetectTask` on CORE_0 (ARM M4) first**, chunked
across many scheduler passes (§5.2), not on the idle RISC-V core. Reasons:

- CMSIS-DSP's `arm_rfft_fast_f32` (what the reference front-end uses and was
  validated against) is Cortex-M4 DSP/FPU code. RISC-V on MAX78000 has no
  FPU and would need a from-scratch fixed-point FFT — real work, real risk,
  for a workload that's already only 0.4% duty on the core we have.
- The CNN accelerator's completion interrupt (`CNN_ISR`, wired via
  `MXC_NVIC_SetVector`) is ARM-CMSIS-NVIC plumbing in the generated code.
  Routing it to RISC-V's interrupt mechanism instead is *possible* on this
  chip (Maxim ships RISC-V CNN examples) but is unverified for this project
  and adds schedule risk for no measured benefit at this duty cycle.
- `DetectTask` is already slotted for CORE_0-style build in the existing
  `#if __CORE__ == DETECT_CORE` scaffolding; setting `DETECT_CORE = CORE_0`
  in `max78000.core.mk` is a one-line change vs. standing up a second
  cross-core contract.

Moving detection to the RISC-V core is a legitimate **v2 stretch goal** once
hardware power numbers exist (§7) — if profiling shows the 11 ms/3 s on ARM
is visibly perturbing I2S timing or costs measurable battery, isolating it
on the otherwise-idle RISC-V core is the next lever to pull, and the
message-queue boundary between `AudioTask` and `DetectTask` already happens
to be cross-core-safe (it's queue+ISR based, same pattern used for
ARM↔RISC-V shared memory today). Don't build that now — it's unjustified
complexity against the current numbers.

## 4. Memory plan (the hard constraint)

System SRAM has no room for a 3 s PCM ring buffer (288,000 B at 48kHz/16-bit)
or a spectrogram staging buffer. We do **not** add either to system SRAM.

Instead, mirror the trick already prototyped in `max78000_board/firmware/src/pcm_store.c`:

| Buffer | Size | Lives in |
|---|---|---|
| CNN weights + bias | 288,192 + 911 B | CNN weight SRAM (accelerator-private, loaded once at boot) |
| CNN input tensor (8×96×64 int8) | 49,152 B | CNN data-memory instances 0–1 (native use) |
| 3 s raw PCM accumulation ring | 288,000 B | CNN data-memory instances 2–15 (idle until `cnn_start()`), **not** system SRAM |
| FFT/mel scratch (1024-pt complex + mel output) | ~6 KB | same idle CNN data-memory region |
| Detect control state (accumulated-sample count, window start timestamp, result struct) | <128 B | `.shared` (SRAM2), alongside existing `DetectRequestMsg` array — this is the only system-SRAM cost |

Ordering invariant: the raw-PCM scratch region **must be fully consumed**
(front-end has read every sample into the spectrogram) **before**
`cnn_start()` is called, because the accelerator will overwrite those same
CNN data-memory instances with layer activations. This is a hard
sequencing rule, not a performance nicety — get it wrong and you silently
feed the CNN garbage. Enforce it with a single state flag
(`front_end_complete`) checked before `cnn_start()`, and assert on it in
debug builds.

Net result: **zero net growth of system SRAM usage** beyond a small control
struct. The entire multi-hundred-KB working set for AI rides on memory that
is otherwise wasted 99.6% of the time.

## 5. Pipeline integration

### 5.1 Data flow (replaces the stub, keeps the message contract)

```
I2S DMA → AudioTask 4KB buffer ──┬──→ OCM ring → StorageTask → SD (.wav)   [unchanged, authoritative path]
                                  └──→ DetectTask (via existing queue)
                                         │
                                         ▼
                              accumulate into CNN-SRAM PCM ring
                                         │  (every ~71 buffers ≈ 3.02s @ 48kHz/16-bit)
                                         ▼
                         front-end: FFT → mel → log-compress → int8 quant
                                         │  (writes directly into CNN input memory)
                                         ▼
                              cnn_start() → CNN_ISR → cnn_unload()
                                         │
                                         ▼
                         sigmoid(logits) → threshold → top-K result
                                         │
                                         ▼
                 DetectResponseMsg → AudioTask (existing contract, see 5.3)
                                         │
                                         ▼
                      compact fixed-size record → detections log on SD
```

`AudioTask`'s side of this is **unchanged** — it already pushes every buffer
into `m_detect_buffers_queue` and already handles
`DETECT_SOUND_EVENT_DETECTED` / `_NOT_DETECTED` / `DETECT_BUFFER_FULLY_LOADED`.
We're filling in what `DetectTask::run()` actually does with that buffer.

### 5.2 Chunking `DetectTask::run()` so it never blocks the scheduler

Each `run()` call does **one bounded unit of work** and returns, exactly
like the existing stub's `transfer_count` pattern:

1. Pop one buffer id off `m_detect_request_queue`. If `is_detect_msg()` is
   false, it's a data buffer: `memcpy` its 4096 B into the next slot of the
   CNN-SRAM PCM ring, advance the accumulated-sample counter, push the
   response (mirrors today's per-buffer ack). **Cost: one memcpy, microseconds.**
2. Once the ring holds a full 3 s window (~71 buffers), the *next* `run()`
   call does **one FFT frame** (not the whole clip) — 1024-pt FFT + mel
   projection for one hop, advancing a frame index. At hop 280 over 144,000
   samples that's ~511 frames. **Measured on real hardware** (§2.3), the
   whole front-end costs 704.3 ms, so one frame costs ≈704.3ms / 511 ≈
   **1.38 ms** — not the few-microseconds figure the original (host-estimate-
   based) version of this plan assumed. 1.38ms per scheduler visit is still
   comfortably short — well under the time one 4KB I2S buffer takes to fill
   (≈42.7ms at 48kHz/16-bit) — so the chunking strategy still holds, but
   size any watchdog/timing budget around ~1.4ms per call, not
   microseconds.
3. When all frames are done, one `run()` call issues `cnn_start()` and
   returns `NoError` (non-blocking) — do **not** call
   `MXC_LP_EnterSleepMode()` and block here, since that would stall the
   scheduler. Instead poll `cnn_time` (or the equivalent completion flag) as
   a one-shot check per `run()` call, same cadence as everything else.
4. On completion, one `run()` call does `cnn_unload()` + sigmoid + top-K
   selection, builds the result record, and emits the response message /
   enqueues the SD log write.

This turns one 3 s clip's worth of AI work into ~515 small scheduler
visits instead of one ~11 ms blocking call. Each visit costs low
single-digit microseconds — negligible next to the ~tens-of-ms budget
`AudioTask` gets between DMA buffer refills. Register `DetectTask` with
`TaskManager` at weight 1 (like `AudioTask`), not weight 2 like
`StorageTask` — it's lower priority than both recording and storage by
design (§6.1).

### 5.3 Does detection gate storage, or just annotate it?

Today's stub lets everything through regardless of status. **Recommendation:
keep it that way by default.** Detection output should be an *annotation*,
not a *filter*:

- Default mode: every clip is recorded and stored exactly as today;
  `DetectTask` only adds a parallel log entry. Zero risk of losing real
  audio to a false negative — critical for a conservation/monitoring device
  where "we recorded the wrong thing" is recoverable but "we discarded the
  right thing" is not.
- Optional, explicitly opt-in mode (future, behind a `DeviceConfig` flag):
  use detection to decide *compression/retention tier* (e.g. keep full WAV
  for clips with a confident detection, but it should never be "discard
  audio entirely" without a long field-validated track record — the
  reference repo itself notes zero on-hardware validation exists yet, so
  gating storage on an unvalidated model is not acceptable at this stage).

## 6. Power

### 6.1 Priority ordering (hard invariant)

Recording > storage integrity > detection. If the detect queue backs up
(e.g. a pathologically slow frame), `DetectTask` must drop/skip rather than
block, and `AudioTask` must never wait on `DetectTask` beyond the existing
bounded-queue backpressure it already has for the stub. This is a one-line
policy but it's the single most important invariant in this design — codify
it as a comment at the top of `DetectTask::run()` and as a bounded-queue
drop path (log a "window skipped" marker rather than stalling).

### 6.2 CNN accelerator power

- Load weights (`cnn_load_weights`/`cnn_load_bias`) **once at boot**, not
  per inference. **Now measured, not just assumed**: a real on-device run
  (flashed to the FTHR_RevA board, `bench.c`'s own summary) reports
  `cnn_load: 22.83 ms` — **~3.6× the cost of the 6.339 ms CNN inference
  itself**. Reloading weights every 3 s window would turn an 0.9% per-window
  overhead into a far larger one for no benefit; this measurement
  confirms, not just motivates, keeping weights resident. Keep the CNN
  power domain in its lowest-power *retaining* state between windows
  (clock-gated, not power-gated) unless a real current measurement (still
  outstanding — see §7) shows power-gating + reload is net cheaper on
  energy despite the 22.83ms time cost — don't assume either way on power,
  only timing is measured so far.
- `cnn_disable()`/`cnn_enable()` around the small compute window is still
  worth doing for the *digital logic* clocks even if weight SRAM stays
  retained — check the generated `cnn.c` for a variant that clock-gates
  without touching weight retention.

### 6.3 One safe, narrow sleep-mode improvement

WildSonic_Firmware never sleeps the MCU today (confirmed: no `WFI`/`MXC_LP_*`
anywhere). That's out of scope to fix wholesale here, but `DetectTask`'s
wait for `cnn_start()`'s completion is a clean, low-risk place to *introduce*
`MXC_LP_EnterSleepMode()` — unlike the main loop, this wait has a hardware
interrupt (`CNN_ISR`) that will wake it, and MAX78000's light sleep mode
keeps DMA/peripherals running, so it doesn't jeopardize I2S capture. Only do
this once step 5.2's polling model is working and measured — don't mix
"introduce sleep" and "introduce AI" risk in the same change.

## 6.4 On-device validation log (2026-10-13)

Flashed `max78000_board/firmware` (the standalone AI reference image, not
yet the integrated `WildSonic_Firmware`) to a real FTHR_RevA board and ran
it end-to-end over multiple sessions. Findings:

1. **A real bug, caught before it mattered**: the boot-time KAT in
   `max78000_board/firmware/main.c` passes only when `bit_exact == true &&
   max_err < 0.05 && top1 == TEST_TOP1` — three conditions. The first draft
   of `lib/detect/src/w_hal_cnn.cpp`'s `w_hal_cnn_init()` only checked two
   (missed `max_err`), and would have silently reported `OK` on this exact
   board, where `max_err = 0.373` actually fails the real threshold. Fixed
   to match the real condition exactly — this validates why the boot-time
   trust gate has to be read from source, not re-derived from memory.
2. **The `max_err` failure itself looks benign, not alarming**: hardware
   output is bit-exact to `ai8xize`'s own simulation (the strongest
   available check) and top-1 classification is correct with 88.6%
   confidence; `max_err` is measured against a *separately*-run PyTorch
   reference in `test_vector.h`, not against `ai8xize`'s simulation. A gap
   between PyTorch's float/QAT forward pass and `ai8xize`'s hardware-exact
   quantization simulation is plausible and not evidence of a hardware
   fault — but this is a training-pipeline judgment call, not a firmware
   one, and should be confirmed by whoever owns `test_vector.h`'s
   generation before relying on `max_err < 0.05` as a shipped gate.
3. **Reset fragility, resolved by power-cycling**: after several SWD
   reset-only cycles (no power-cycle) via OpenOCD, the board started
   emitting garbage (repeated `0x2A` bytes) on the console instead of
   running. A full USB power-cycle resolved it immediately, after which
   the board ran cleanly through all 100 segments of a 5-minute test
   recording, twice, with stable output. This is consistent with the same
   class of SPI/reset-state fragility `WildSonic_Firmware`'s git history
   already shows for this chip (the OCM reset fix, §A1 of the test-case
   doc) — worth tracking as its own test case for whatever SD/SPI
   peripheral this reference firmware's `sd_wav.c` uses, independent of
   the AI merge itself.
4. **Numbers independently reconfirmed, plus one new measurement**: the
   device's own live summary matches the earlier-found benchmark JSON
   exactly - `frontend: 1376.7 µs/frame` (matches this doc's `~1.38ms/step`
   chunking assumption almost exactly), `cnn_run: 6.339ms`, `real-time
   factor: 4.2x`. New: `cnn_load (weight load): 22.83ms` - not previously
   measured, now folded into §6.2's power discussion.

## 7. What must be measured on real hardware before shipping

**Update**: wall-clock latency for the standalone AI pipeline (front-end +
CNN) *is* now measured on real hardware (§2.3) — the earlier claim that no
on-hardware numbers existed anywhere was wrong; they existed in
`test_files_max78000/`, outside the `max78000_board/` repo most of this
analysis focused on. What's still **not** measured:

1. ~~Flash the dev board and measure wall-clock~~ — **done** (§2.3), but:
   - **Current/power draw is still completely unmeasured.** `bench.c`
     times cycles, not milliamps. Nothing in either repo has ever put a
     meter or power profiler on the board. This remains the top power
     unknown.
   - **Root-cause the 134× front-end host/board gap** (§2.4) — likely a
     build-flag issue, cheap to check, high payoff if fixable.
2. **Integration timing is still unmeasured**: §2.3's benchmark is the AI
   pipeline running *standalone* (SD-card batch replay over serial) — not
   integrated into `WildSonic_Firmware`'s live `AudioTask`/`DetectTask`
   pipeline. Measure I2S buffer-queue depth / overrun counters with a real
   `DetectTask` active (chunked per §5.2, now costing ~1.38ms/frame-visit
   instead of microseconds) under worst-case SD/GSM contention, to confirm
   the revised chunking numbers actually hold up in the live pipeline.
3. Boot-time KAT self-test (reuse `sampledata.h`/`sampleoutput.h` — if it
   doesn't bit-match, disable `DetectTask` for that boot and continue
   recording; never let a bad CNN load take down recording) still needs to
   be wired into `WildSonic_Firmware`'s boot sequence specifically, not just
   exist in the reference repo.
4. Run a multi-day soak test (the device's actual use case is "long hours
   in remote location") watching for SRAM/CNN-SRAM corruption, stack guard
   trips, or detection log corruption across simulated power-loss events.

## 8. SD card detection log — format

Independent of the WAV file, append fixed-size binary records to a rolling
`detections.bin` (or a `.det` sidecar per WAV, matching the existing
per-file philosophy in `StorageTask`):

```
struct DetectionRecord {      // 16 bytes, fixed width — a torn write at
    uint32_t unix_timestamp;  // power-loss corrupts at most the last record,
    uint8_t  window_index;    // never the whole log (same resilience pattern
    uint8_t  top1_class_id;   // already used for WAV header recovery)
    uint16_t top1_confidence_q8; // sigmoid * 256, fixed point
    uint8_t  top2_class_id;
    uint16_t top2_confidence_q8;
    uint8_t  flags;           // bit0: window skipped, bit1: KAT self-test failed this boot
    uint8_t  _pad[4];
};
```

Route this through `StorageTask`'s existing request-queue + `flush` flag
mechanism (same as WAV writes) rather than a separate `f_sync()` path — reuse
the proven low-power flush cadence instead of adding new fsync traffic.

## 9. Sample-rate / format contract

The model's front-end hard-codes 48kHz/3.0s/mono. `DeviceConfig` today
allows 16/24/32/48/64/96/192 kHz and 1–2 channels. **When AI detection is
enabled, validate and clamp to 48kHz mono 16-bit** in
`w_hal_i2s_validate_config()` (same place rate/width/channel clamping
already happens for `WS_Rev1`) — reject other configurations at config-load
time rather than silently feeding the model mismatched data. Do not add a
resampler; it's unnecessary complexity when the device can simply be
configured correctly, and a resampler is itself a new source of audio-path
risk we don't need.

## 10. Build integration

- Vendor `max78000_board/firmware/generated/{cnn.c,cnn.h,weights.h}` and
  `firmware/src/{mel_frontend.c,mel_frontend.h,mel_tables.h}` into a new
  `WildSonic_Firmware/lib/detect/` module, matching the existing `lib/hal`,
  `lib/wavfile`, `lib/filter` layering convention.
- Add a thin `w_hal_cnn.cpp` wrapper around the generated `cnn_*` API,
  consistent with how every other peripheral (I2S, SD, PM) is wrapped —
  keeps `DetectTask` itself hardware-agnostic and testable on the `sim.mk`
  host-simulation target.
- `max78000.core.mk`: set `DETECT_CORE = CORE_0`, add `LIB_CMSIS_DSP=1`
  (required by `mel_frontend.c`'s `arm_rfft_fast_f32`), register
  `CNN_IRQn`'s vector — confirm it doesn't collide with any of the existing
  ISR assignments enumerated in the architecture report (I2S/DMA/RTC/I2C/UART
  all accounted for; CNN_IRQn is not currently used anywhere in this
  codebase, so no conflict expected, but verify against the vendor IRQ table
  once the MSDK submodule is checked out).

## 11. Summary of the key design moves

1. Don't fight the scheduler — even at the corrected 23.7% duty cycle,
   chunk AI work into many ~1.4ms `run()` calls instead of one 710ms
   blocking batch; the margin is real (4.2×) but not so large that
   blocking is harmless.
2. Don't touch system SRAM — park the 3 s PCM ring and FFT scratch in CNN
   data-memory instances that are otherwise idle 99.6% of the time, exactly
   as already prototyped in `pcm_store.c`.
3. Don't invent new plumbing — `DetectTask`/`DetectRequestMsg`/the detect
   queues already exist and already sit in `AudioTask`'s pipeline; implement
   the stub, don't replace the architecture.
4. Detection annotates, it never gates, until there's field-validated
   confidence — recording integrity is non-negotiable.
5. Latency is now measured on real hardware (6.339ms CNN, 704.3ms
   front-end, 97% board/host accuracy agreement) — but current/power draw
   is still completely unmeasured, and the 134× front-end host/board gap
   (§2.4) is an unresolved, high-payoff optimization lead. Don't move to
   the RISC-V core or add sleep modes beyond §6.3 until both are chased
   down.

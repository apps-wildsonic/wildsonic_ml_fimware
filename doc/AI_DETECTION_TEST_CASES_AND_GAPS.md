# Firmware Gaps — Proposed Test Cases (no code changes in this document)

Purpose: before touching `AudioTask`/`DetectTask`/`StorageTask` to add real AI
detection, enumerate the test cases that would catch regressions or expose
existing gaps — in the current recording/scheduling pipeline, and in what the
AI merge is about to add. Each entry: what to test, why it matters (impact if
left unaddressed), and a short proposed fix. **Nothing here has been
implemented** — this is the punch list to work from, ranked by what a gap
would cost if it shipped.

Found today, directly relevant: the git log's most recent commits show two
reverted OCM fixes before the current one landed (`#221` → reverted by `#226`
→ `be81f7d` "OCM error fix") — OCM has a recent real-bug track record, and
this design leans on OCM capacity for PCM/detection staging. OCM test cases
are ranked first for that reason.

## A. OCM (off-chip PSRAM) — highest priority given recent bug history

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| A1 | Trigger an MCU soft reset mid-recording with OCM mid-write (the exact scenario `be81f7d` just patched — QPI vs. SPI mode desync across reset). Repeat 50–100× to catch intermittent timing. | Silent audio-data corruption in the OCM ring, or a hang requiring a hard power cycle in the field — this is exactly the bug class the last three commits fought. | Already addressed by `be81f7d`; this test case *validates* that fix under repetition, since it was reverted once before (`#226`) for reasons not visible in the commit message — worth understanding why #221 was reverted before trusting #228 won't need the same treatment. |
| A2 | Fill OCM to capacity (simulate SD/GSM backpressure so the ring never drains) and confirm `AudioTask` degrades gracefully (drops oldest, or pauses capture) rather than corrupting the ring or asserting. | Undefined behavior under sustained backpressure (e.g. SD card failure in the field) could crash the whole device, not just lose some audio. | Add an explicit "OCM full" path with a defined policy (drop oldest unflushed data, log the event) if one doesn't already exist — confirm by code read, not assumed. |
| A3 | Boundary test: OCM capacity exactly equal to one 3 s detection window (288,000 B) plus whatever `AudioTask` already keeps in flight, on **both** board variants — WS_Rev1 (IS66WVS, ≥1 MB) and FTHR_RevA (N01S830, 128 KB). | The design's SD-gating Tier 4 (folder-per-class routing, see design doc §5.2) silently cannot work on the dev kit — worth confirming the exact margin on WS_Rev1 too, not just assuming "1MB is plenty." | Compute the real in-flight OCM footprint from `AudioTask`'s pointer bookkeeping (`m_ocm_store_pointer` et al.) and document the actual headroom per board, not the capacity alone. |
| A4 | Power-brownout simulation (slow voltage droop, not a clean reset) while OCM is mid-transaction. | Brownouts behave differently from clean resets on SPI peripherals (partial command sequences) — the current fix targets *soft reset*, not brownout; may not cover this case. | If a controlled brownout test isn't feasible on the bench, at minimum confirm with the fuel-gauge low-battery cutoff logic that OCM transactions are never started below a safety voltage margin. |

## B. AudioTask / DMA / detect-queue backpressure

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| B1 | Saturate the detect queue (future, once `DetectTask` is real) by making one `run()` call artificially slow (inject a delay) and confirm `AudioTask` never blocks waiting for a detect response, per the existing bounded-queue design. | If this isn't actually bounded/non-blocking today despite the design intent, a slow/stuck detect stage could stall recording — the single invariant this whole merge must not violate. | Add an explicit timeout/drop path in `AudioTask::process_detect_requests()` if the current code doesn't already have one (needs a direct code read before assuming — this is a test case, not a confirmed gap). |
| B2 | Run with `MAX_I2S_BUFFERS=5` DMA pipeline under worst-case SD+GSM+ (future) Detect contention simultaneously, counting `MXC_F_I2S_INTFL_RX_OV_CH0` overrun events over a multi-hour run. | This is the core "does recording still work" question the design doc flags as unmeasured (§7 of the design doc) — everything else is moot if this fails. | No fix proposed yet — this is explicitly the validation step that gates whether `DetectTask`'s chunking (now ~1.38ms/frame-visit, corrected per real board data) is actually safe; run it before, not after, wiring `DetectTask` into the live build. |
| B3 | Verify `DETECT_SOUND_EVENT_NOT_DETECTED`'s discard path (`AudioTask.cpp:700-724`) under a rapid-fire sequence of alternating detected/not-detected results, checking `m_ocm_store_pointer`/`m_ocm_detect_done_pointer` never desync. | This path is live, exercised code (confirmed by reading it) but has — as far as found in this pass — never been exercised with a *real* varying detector, only the always-"detected" stub. An edge case in the pointer arithmetic here would silently corrupt which audio gets kept. | Unit-test this pointer bookkeeping in isolation (it's testable without hardware — it's pure index arithmetic) before wiring a real `DetectTask` to it. |

## C. StorageTask / SD / power-loss resilience

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| C1 | Pull power mid-WAV-write repeatedly (50–100×) across the full range of `recording_length` values, confirm `get_file_duration()`'s header-size recovery always produces a playable file. | Already has defensive code (`StorageTask.cpp:424`) — this test case is to *quantify* how often recovery actually succeeds vs. silently truncates/corrupts, which isn't currently measured. | No fix proposed unless the test surfaces a real failure rate; if it does, add the audio-data checksum subchunk flagged in the design doc §7.1.5. |
| C2 | SD card removed/faulted mid-recording (simulate with a flaky card or forced I/O error) — confirm the device doesn't lose RTC/schedule state and resumes cleanly once a card is reinserted. | A field unit with a failed SD card should fail safe (stop trying, log, maybe alert via GSM) rather than get stuck in a retry loop that drains the battery. | Needs a direct code read of the SD-error path in `StorageTask`/`w_hal_sd_card.cpp` to confirm current behavior before proposing a fix — flagging as untested, not confirmed-broken. |
| C3 | Once Tier 4 folder-routing (design doc §5.2) exists: verify two back-to-back recordings whose first classification windows disagree don't race on `w_hal_sd_card_create_folder()` (check-then-create pattern, `StorageTask.cpp:905-919`) if a future design ever runs folder creation from more than one context. | A TOCTOU race in folder creation could produce a spurious error or duplicate-folder confusion — low likelihood with today's single-threaded-per-core design, worth a regression test specifically when Tier 4 is implemented, not before. | N/A yet — tracked for when Tier 4 lands. |

## D. DeviceConfig / AI-specific configuration validation

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| D1 | Set `detector == AI` with `sampling_rate` ≠ 48000 or `num_audio_channels` ≠ 1, confirm current `param_validate()` behavior. | **Confirmed gap** (not hypothetical): nothing in `device_config.hpp`/`param_validate()` ties `detector == AI` to the model's hard-coded 48kHz-mono assumption. Today this would silently produce garbage classifications, not an error. | Add a `param_validate()` rule: if `detector == AI`, clamp/reject configs where `sampling_rate != 48000 \|\| num_audio_channels != 1`. Small, contained change. |
| D2 | Set `ai_sensitivity` to boundary values (0, 100, and out-of-range like 150 if the field isn't range-checked at the config layer). | `ai_sensitivity` is a raw `uint8_t` (0–100 documented, but is it enforced?) — an out-of-range value feeding directly into a sigmoid threshold calculation could produce nonsensical gating. | Add explicit range validation in `param_validate()` if not already present (needs a direct check, not assumed). |
| D3 | Exercise the `suppressed_class_ids`/folder-routing config fields (once added per the design doc §5.2 Tier 3/4) through a config-page version bump — confirm an **old** device, flashed with new firmware but still holding an old-format config page in flash, doesn't misparse the new fields as garbage. | `config_page_st` has a `version`/`checksum`/`magic_number` scheme already (`device_config.hpp:94-99`) specifically for this — confirm it's actually exercised correctly for this specific addition, since it's new fields appended to a fixed-size (`static_assert(... == 512)`) struct that may need resizing. | When implementing Tier 3/4, bump `config_page_st::version` and add an explicit old→new migration/default-fill path, then test upgrading from a real old config page dump. |

## E. Build / submodule / reproducibility (found today, concrete)

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| E1 | Clean-checkout build reproducibility: `git submodule update --init` + `make TARGET=MAX78000` from a machine with real org access, confirm it builds without any local flag/path overrides. | **Confirmed gap, hit directly today**: `externals/maxim/ai8x-synthesis`, `externals/tiny-regex-c`, and `externals/printf` are all unfetchable from this environment (private `wildsonictech` org, no SSH access here). Building locally required substituting a standalone MaximSDK install (version mismatch risk — see E2) and was fully blocked on the two smaller submodules. If *every* dev machine needs ad-hoc workarounds to build, that's a real team productivity/reproducibility risk, not just a this-session inconvenience. | Confirm from a properly-provisioned machine that a clean submodule checkout builds without the local MSDK substitution or any flag relaxation this session needed — if it doesn't, the pin (`-2e0dd262b...` for ai8x-synthesis) may itself be stale/broken, worth checking independently of this AI merge work. |
| E2 | Diff the pinned `ai8x-synthesis` fork's vendored MSDK version against whatever version is in general use (e.g. `/home/kumshiv/MaximSDK` or whatever CI uses) — specifically re: `PeriphDrivers/Source/SPI/spi_reva1.c`'s cast-align pattern that failed today under `-Werror -Wcast-align`. | If CI and local dev machines are quietly using different MSDK versions, builds could pass in CI and fail (or vice versa) on a given engineer's machine, or worse, silently build against subtly different vendor driver code. | Confirm the exact MSDK version/commit the pinned fork vendors, and make sure it's what CI actually builds against — this is infrastructure hygiene independent of the AI merge, but the AI merge is what surfaced it. |

## F. Future `DetectTask`-specific tests (once implemented per the design doc)

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| F1 | Boot-time KAT self-test (design doc §4.3) deliberately fed a corrupted weights blob — confirm `DetectTask` disables itself for that boot and `AudioTask`/recording proceeds completely unaffected. | This is the single most important safety property of the whole merge — a bad model flash must never be able to take down recording. Must be tested adversarially, not just in the happy path. **Already partially validated**: flashing the real KAT to a real FTHR_RevA board (2026-10-13) surfaced a genuine implementation bug — `w_hal_cnn_init()`'s first draft only checked 2 of the 3 real pass conditions and would have silently reported OK where the real firmware correctly reports a mismatch (`max_err=0.373` vs. threshold `0.05`). Fixed; see design doc §6.4. | Already partially done via real hardware, not simulation — continue with the adversarial (corrupted-weights) case once `DetectTask` is wired into a full `WildSonic_Firmware` build. |
| F1b | **New** (found 2026-10-13, not previously listed): repeated SWD `reset`-only cycles (no USB power-cycle) on the FTHR_RevA left the board emitting garbage console output instead of running; a full power-cycle resolved it immediately and the board then ran cleanly for two full 100-segment passes. | If this reproduces on the production WS_Rev1 board too, any field scenario that soft-resets without a true power-cycle (watchdog recovery, brownout, the `shutdown_stage_t`/config-reboot path) could leave the device silently non-functional until someone physically power-cycles it — a serious field-reliability risk independent of the AI merge. | Reproduce deliberately (N soft-resets via OpenOCD or the firmware's own reset path, no power-cycle) and determine which peripheral is actually left in a bad state (SD/SPI is the prime suspect, same class as the OCM reset bug in `WildSonic_Firmware`'s git history) before assuming it's benign. |
| F2 | Deliberately mis-time one `DetectTask::run()` chunk to take ~5× longer than the expected ~1.38ms/frame-visit (simulate a cache miss / contention spike) — confirm no I2S overrun results from that single slow call. | Validates the chunking strategy's actual safety margin under real-world jitter, not just average-case timing from the benchmark. | No fix proposed — this is a validation test for the chunking design itself; if it fails, the chunk granularity (currently one FFT frame per call) needs to shrink further. |
| F3 | Run the existing `test_files_max78000`/`test_files_board` benchmark harness (`infer_sdcard.py`) continuously back-to-back for an hour (not just one 5-minute file) and watch for thermal throttling, clock drift, or a slow memory leak in the standalone AI pipeline before it's even integrated. | Catches any standalone-pipeline instability before adding the complexity of live integration on top — isolates "is the AI pipeline itself stable" from "is the integration stable." | No fix — pure validation step, cheap to run given the harness already exists. |

## G. Power management (independent of AI, but a standing gap)

| # | Test case | Impact if gap exists | Proposed fix |
|---|---|---|---|
| G1 | Measure actual current draw during a configured "recording off" (sleep/pause) window on real hardware with a power profiler. | **Confirmed gap**: no MCU sleep modes are used anywhere (`WFI`/`MXC_LP_*`: zero hits in `lib/`+`app/`) — the device is fully active-current even when not recording. This directly limits field deployment duration, independent of AI. | Out of scope for the AI merge itself, but worth a measurement now since it's the same bench setup needed for F3/§6 of the design doc — cheap to piggyback. |
| G2 | Measure current during `DetectTask`'s CNN-wait once implemented, with and without the proposed `MXC_LP_EnterSleepMode()` addition (design doc §6.3). | Quantifies whether that one safe, narrow sleep-mode addition is worth the complexity — currently just a reasoned estimate, not measured. | Implement §6.3 behind a flag so A/B current measurement is easy; keep it off until G1's baseline is established. |

## Summary — priority order to actually act on

1. **A1/A3** (OCM) — directly relevant to recent field bugs and to this merge's memory plan; cheap to test, high consequence if wrong.
2. **D1** (sample-rate/AI config validation) — small, contained, prevents a silent garbage-classification footgun the moment AI is turned on.
3. **E1/E2** (build reproducibility) — not glamorous, but every other item in this document assumes the build is trustworthy.
4. **B2** (integration timing) — the design doc's own top open question; gates whether `DetectTask` is safe to merge at all.
5. Everything else in **F** and **G** — sequenced with the actual implementation work, not before it.

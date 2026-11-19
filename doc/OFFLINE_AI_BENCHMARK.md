# Offline SD-card AI benchmark

`AIBENCH` runs the existing detector against PCM WAVs from the SD card while
normal application tasks are suspended. The command is queued from the UART
callback and executed in task context. I2S is stopped, the idle core pauses its
application task, and the device resets after the run to restore normal
operation.

## Prepare the SD card

Copy the audio WAVs into `/AI_TEST/` on the card. Generate the manifest on the
host using the same class-label table used by the model:

```sh
python3 tools/ai_bench/make_manifest.py \
  /path/to/126_species_sounds \
  /path/to/class_labels.txt \
  /path/to/MANIFEST.CSV \
  --one-per-species
```

`--one-per-species` makes the quick 126-file pass, choosing the first
filename-sorted clip for each class. Omit it to include all WAVs (currently
1,260 files). Copy the selected WAVs and `MANIFEST.CSV` into `/AI_TEST/` on the
card. The manifest contains a header followed by `class_id,/AI_TEST/file.wav`
rows. The filename prefix must match the species label, followed by an
underscore and numeric clip suffix.

## Run

From the device UART console, issue one command:

```text
AIBENCH /AI_TEST/MANIFEST.CSV
```

Each complete 3-second window is evaluated. A shorter final window is zero
padded. WAV input must be PCM, 48 kHz, mono, signed 16-bit. Unsupported files
are reported as `SKIP`. The device reboots when the manifest is exhausted.

Each result is printed as a single line with file/window, expected and top-1/
top-2 classes, confidence Q8 values, correctness, CPU exclusive-mode status,
SD read time, frontend time, CNN time, total time, and peripheral states. The
UART console remains active; I2S is off; application tasks for audio, storage,
OCM, communications, and BLE are paused. RTC clock hardware remains running.

This mode reports top-1/top-2 only, matching the current `DetectResult` API. It
does not report all 127 sigmoid scores or measure microphone/acoustic-path
performance. Ensure no recording is in progress before starting: the command
pauses normal tasks and resets the unit when finished.

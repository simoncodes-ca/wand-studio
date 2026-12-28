# Gesture lab

The default ESP32-C6 build keeps the segment matcher and its near-straight fallback. The lab build runs `path-v2`, which trims slow movement at the grip boundaries before comparing 24 equally spaced path samples. It caps trimming at 15% of raw travel per end and requires more directional agreement when a straight template is matched to a bowed stroke. Replay also runs `path-v1`, the earlier path matcher. Both path matchers keep stroke order and orientation, allow bounded grip tilt, and can reject close alternatives. Sample-derived paths use 192 bytes of coordinates per example in flash. The template generator caps the bank at three examples per spell.

## Replay without hardware

Run these commands from the project root with Python 3.10+ and a C++17 compiler. The replay program calls the same C++ matcher code as the firmware, starting with the projected points. It opens no serial device, server, or webhook.

```sh
python3 tools/gesture_lab.py benchmark --synthetic
python3 tools/gesture_lab.py benchmark --synthetic --seed 9537
python3 tools/gesture_lab.py coverage
```

Add `--json` to either benchmark for per-label predictions and confusion counts. The synthetic suite includes hand-defined perturbations of the inherited segment templates, bowed Protego strokes, tiny motions, reversals, and closed doodles. A separate spiral exercise generates one temporary curve prototype and tests four other spiral traces. Synthetic results measure behavior on these fixtures. The seeded development suite was used to tune the matcher.

| Synthetic group | Baseline correct | Path v1 correct | Path v2 correct |
| --- | ---: | ---: | ---: |
| Exact templates | 19/23 | 23/23 | 23/23 |
| Varied templates, seed 2718 | 212/276 | 220/276 | 216/276 |
| Varied templates, seed 6281 | 214/276 | 240/276 | 240/276 |
| Varied templates, seed 9537 | 201/276 | 221/276 | 219/276 |
| Bowed Protego | 7/9 | 9/9 | 9/9 |
| Spiral demo with a sample template | 0/4 | 4/4 | 4/4 |
| Rejected non-gestures | 72/84 | 84/84 | 84/84 |

## Replay of the first wand session

The first session saved three Accio training casts and 36 test casts. Path v1 replay agreed with the actual C6 result for all 36. Those casts also guided the path v2 changes, so its results below are a development replay. Fresh casts are needed to validate those gains.

| Captured group | Baseline correct | Path v1 correct | Path v2 correct |
| --- | ---: | ---: | ---: |
| Protego | 5/8 | 3/8 | 5/8 |
| Lumos | 1/8 | 2/8 | 3/8 |
| Accio | 0/8 | 0/8 | 0/8 |
| Rejected non-spells | 12/12 | 11/12 | 12/12 |

The Accio templates did not change the predictions in this session. Several Accio test traces were much smaller than the training examples, and some of the larger ones overlapped the Lumos shape. Keep the current production matcher while collecting independent confirmation.

## Hardware collection

Arrange an interruption window before touching the running Studio. Build the lab firmware ahead of time with `pio run -d c6 -e esp32c6_gesture_lab`. During the window, stop Studio so it releases the serial device and its webhook worker. Flash the same lab environment on the agreed device. Keep the webhook-enabled Studio stopped for the entire collection. The lab firmware identifies experimental matches separately, and the current Studio webhook only accepts completed baseline matches.

Capture each batch with the expected spell selected before casting. The collector records full-resolution projected points and saves each completed cast immediately. Release all the grip sensors between casts. It skips interrupted casts and indexed traces with missing points. The serial collector owns the device exclusively.

```sh
mkdir -p .local
.venv/bin/python tools/gesture_lab.py capture --port /dev/ttyACM0 \
  --label Accio --session train-1 --split train --count 3 --output .local/casts.jsonl

.venv/bin/python tools/gesture_lab.py capture --port /dev/ttyACM0 \
  --label Protego --session test-1 --split test --count 8 --output .local/casts.jsonl
```

For the first hardware round, capture three Accio training casts. Then start a separate session for eight Protego, eight Lumos, eight Accio, and twelve `no-gesture` test casts. Use the Studio illustration for Accio and keep its chosen start and direction consistent. Vary speed and size for the held-out casts. For the negatives, record four stationary grip-and-release attempts, four aborted motions, and four closed doodles unlike the catalog gestures. Preserve misses and wrong matches in the dataset.

Once collection is complete, restore the `esp32c6_wand` firmware and restart the original Studio service using its existing local configuration.

A saved serial log for a single pre-labeled batch can be imported using `--log` in place of `--port`. Keep labels based on the intended motion, including misses. The capture file marks legacy dashboard points as decimated, and the benchmark excludes them. Wand firmware reports appear in live history. A report is linked to a capture only when it arrives within that cast's start and end.

## Hardware benchmark and coverage

```sh
python3 tools/gesture_lab.py benchmark .local/casts.jsonl --json
python3 tools/gesture_lab.py templates .local/casts.jsonl
python3 tools/gesture_lab.py benchmark .local/casts.jsonl \
  --sample-header c6/src/generated/SamplePaths.h --json
python3 tools/gesture_lab.py coverage .local/casts.jsonl
```

The benchmark uses full-resolution test casts. The generator uses full-resolution training positives and embeds their session IDs and path version in the optional header. Replay rejects overlapping training and test sessions and applies a sample bank only to its matching path version. The generator defaults to v2. Use `templates --path-version 1` for historical replay. Build `esp32c6_gesture_samples` to put a v2 bank on the device. To validate it on hardware, capture fresh labeled casts on that build and compare the firmware reports with the offline predictions. Track misses, substitutions, and negative false activations before promoting any matcher to the live workflow.

Studio exposes the coverage report at `/coverage.json` and provides recognition filters in the spellbook. The CLI can include capture evidence. The catalog associates five spells with a built-in wand reference, and 23 have segment templates. Protego and Lumos have prior baseline hardware observations without saved traces. The remaining 21 templates need hardware evidence, 42 illustrated entries need labeled wand samples, and nine entries need a verified reference or an independently labeled wand sample. Keep template provenance and held-out evidence for each new spell as coverage grows.

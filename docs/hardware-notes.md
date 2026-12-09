# Hardware notes: what we planned, what we actually use

This page records where the real hardware differs from the project proposal, why, and what that means for the data. It is meant to be read by the evaluators and by whoever uses the dataset in the Machine Learning for IoT course.

## Summary

| Proposal | What is actually used | Why | Consequence |
|---|---|---|---|
| INMP441 digital I2S MEMS microphone | KY-037 analog electret microphone module, read with the ESP32 ADC (ADC1, GPIO34) | The INMP441 was not available. A professor lent the KY-037 modules (one with a big capsule, one with a small capsule) | Noisier, uncalibrated, analog path through the ESP32 ADC. Audio features are used as relative values only (see below) |
| DS18B20 + SHT31 | DHT11 (stand-in) | Only the DHT11 was available | Accuracy about ±2 °C, whole-degree resolution. Not suitable for validating the 37 °C overheating threshold precisely |
| Load cells + HX711 | HX711 board with bathroom-scale 3-wire load cells (lent), not yet wired | Available from a professor | Needs the cells combined into a full bridge. Not yet tested |

All hardware readings published by this setup come from bench tests, not from an instrumented hive. Firmware marks them `source=real_bench`; simulator readings use `source=sim` and distinct `hive-sim-<suffix>` IDs. Both use `hive/<hive_id>/<sensor>/state` and the same `{ts,value,unit,source}` payload shape (see [the MQTT contract](contract.md)).

## Microphone: KY-037 instead of INMP441

### Limits we know about

- **Analog, not digital.** The module's analog output goes to the ESP32 ADC, which is noisier and less linear than the digital I2S path of the INMP441. The module's `DO` pin (a comparator) is not used.
- **Uncalibrated.** There is no sound pressure calibration. `sound_level` is reported in dBFS relative to the ADC range, and only makes sense compared with other values from the same microphone.
- **Spikes in the ADC readings.** In a quiet room the raw readings showed single-sample spikes of about ±90 counts. A median of three reads per sample removes them: the quiet-room AC RMS dropped from about 9 counts to about 1.
- **Unstable DC level.** The DC level of the signal drifted during the tests (about 500 to 560 counts, then a drop to about 250 after a clap whose cause we did not identify). The FFT removes the DC offset, so this does not change the spectrum, but it was not understood.
- **Sample rate.** With three reads per sample the loop reached 7668 Hz instead of the requested 8000 Hz. The sketch uses the measured rate to compute frequencies.

### Why it is still usable

The pre-swarm rule compares the energy in the 400-500 Hz band with the hive's own 7-day baseline (above 2× that baseline), not with an absolute value. A stable but uncalibrated microphone is enough for a relative comparison. This is why all audio features are only used through baselines and ratios.

### What we measured

Test sketch: `firmware/mic_fft_test/mic_fft_test.ino`. It samples 1024 points at about 7.7 kHz (bins of about 7.5 Hz), removes the DC offset, applies a Hann window, runs an FFT and reports the strongest frequency between 100 Hz and 3 kHz.

Setup: the big-capsule module, a phone playing a steady 440 Hz tone with the speaker 1 to 2 cm from the capsule.

| Condition | Result |
|---|---|
| Quiet room | Strongest frequency jumps randomly between windows. Strongest bin is about 3 times the average bin. AC RMS about 1 count |
| 440 Hz tone, 1-2 cm | Strongest frequency is 442 Hz in the tone windows. Strongest bin is 12 to 30 times the average bin. 20 to 54 % of the spectral power is in the 400-500 Hz band in the cleanest windows |
| Claps and handling | Strongest frequency around 105-120 Hz, AC RMS 50 to 220 counts, almost no power in the 400-500 Hz band |

### What we have not tested

- **A recorded hive sound.** A phone tone at 1-2 cm is much cleaner and louder than real bee sound, which is broadband and quiet. The detection result above only validates the algorithm, not the sensitivity needed for a real hive.
- **Distance.** All tone tests were at 1-2 cm. The realistic mounting position is in or on the hive.
- **The second module** (small capsule), and the comparison between the two.
- **Wi-Fi running at the same time.** The tests ran without Wi-Fi. Sampling will have to share the chip with Wi-Fi and MQTT.

If these tests show the KY-037 is not sensitive enough, the upgrade is an INMP441. Only the sampling function changes: the FFT and band code stay the same.

## For the data dictionary

Carry these points into `dataset/DATA_DICTIONARY.md` when it is written:

- `sound_level`, `dominant_hz`, `band_400_500`: produced by a KY-037 analog microphone on the ESP32 ADC, not an INMP441. Uncalibrated. Compare only within one hive or one microphone.
- `sound_level` is in dBFS (relative to ADC full scale), not dB SPL.
- `brood_temp_c` and `humidity_pct` from the real node come from a DHT11 (±2 °C).
- Hardware rows are bench data. Labels on simulated rows come from the simulator's own event log, so a model trained on them learns the simulator's assumptions, not real swarming.

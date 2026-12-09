// KY-037 analog microphone test on ESP32 (no Wi-Fi, no MQTT).
// Wiring: module "+" -> 3V3, "G" -> GND, "AO" -> GPIO34. Leave "DO" unconnected.
// Prints min / max / mean / peak-to-peak / AC RMS of the raw 12-bit ADC readings
// every ~0.5 s, so you can see how much signal the module gives.

#define MIC_PIN   34        // ADC1 channel (ADC2 stops working when Wi-Fi is on)
#define FS_HZ     8000      // sample rate, enough to see 400-500 Hz
#define N         1024      // samples per window, about 128 ms

uint16_t buf[N];

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(MIC_PIN, ADC_11db);   // input range up to about 3.3 V
  Serial.println("min\tmax\tmean\tp2p\trms_ac");
}

void loop() {
  const uint32_t period_us = 1000000UL / FS_HZ;
  uint32_t next = micros();
  for (int i = 0; i < N; i++) {
    while ((int32_t)(micros() - next) < 0) {}   // wait for the next sample slot
    buf[i] = analogRead(MIC_PIN);
    next += period_us;
  }

  uint16_t mn = 4095, mx = 0;
  double sum = 0;
  for (int i = 0; i < N; i++) {
    if (buf[i] < mn) mn = buf[i];
    if (buf[i] > mx) mx = buf[i];
    sum += buf[i];
  }
  double mean = sum / N;

  double acc = 0;
  for (int i = 0; i < N; i++) {
    double d = buf[i] - mean;
    acc += d * d;
  }
  double rms = sqrt(acc / N);

  Serial.print(mn);   Serial.print('\t');
  Serial.print(mx);   Serial.print('\t');
  Serial.print(mean, 1); Serial.print('\t');
  Serial.print(mx - mn); Serial.print('\t');
  Serial.println(rms, 1);

  delay(370);   // about 0.5 s per printed line
}

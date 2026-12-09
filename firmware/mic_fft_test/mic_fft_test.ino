// KY-037 FFT test on ESP32 (no Wi-Fi, no MQTT).
// Wiring: module "+" -> 3V3, "G" -> GND, "AO" -> GPIO34. Leave "DO" unconnected.
//
// Every ~0.5 s: samples 1024 points at ~8 kHz, removes the DC offset, applies a
// Hann window, runs an FFT and prints:
//   rms        AC RMS of the raw ADC counts (loudness, relative)
//   dom_hz     strongest frequency between DOM_MIN_HZ and DOM_MAX_HZ
//   peak/avg   strongest bin divided by the average bin (about 3-6 for noise,
//              well above 10 for a clean tone)
//   band_pct   share of the spectral power that falls in 400-500 Hz
//   fs_eff     the sample rate really achieved (should be close to FS_HZ)

#include <math.h>

#define MIC_PIN     34
#define FS_HZ       8000
#define N           1024          // power of two
#define MEDIAN3     1             // 1 = median of 3 reads per sample (kills ADC spikes)
#define BAND_LO_HZ  400.0f
#define BAND_HI_HZ  500.0f
#define DOM_MIN_HZ  100.0f        // ignore DC leakage and 50/100 Hz mains hum
#define DOM_MAX_HZ  3000.0f

uint16_t raw[N];
float re[N], im[N];

static inline uint16_t med3(uint16_t a, uint16_t b, uint16_t c) {
  if (a > b) { uint16_t t = a; a = b; b = t; }
  if (b > c) { b = c; }
  return (a > b) ? a : b;
}

// In-place radix-2 FFT
void fft(float* xr, float* xi, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float t = xr[i]; xr[i] = xr[j]; xr[j] = t;
      t = xi[i]; xi[i] = xi[j]; xi[j] = t;
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float ang = -2.0f * PI / len;
    float wr = cosf(ang), wi = sinf(ang);
    for (int i = 0; i < n; i += len) {
      float cr = 1.0f, ci = 0.0f;
      for (int k = 0; k < len / 2; k++) {
        int a = i + k, b = i + k + len / 2;
        float tr = xr[b] * cr - xi[b] * ci;
        float ti = xr[b] * ci + xi[b] * cr;
        xr[b] = xr[a] - tr; xi[b] = xi[a] - ti;
        xr[a] += tr;        xi[a] += ti;
        float ncr = cr * wr - ci * wi;
        ci = cr * wi + ci * wr;
        cr = ncr;
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(MIC_PIN, ADC_11db);
  Serial.println("rms\tdom_hz\tpeak/avg\tband_pct\tfs_eff");
}

void loop() {
  // 1. Sample
  const uint32_t period_us = 1000000UL / FS_HZ;
  uint32_t start = micros();
  uint32_t next = start;
  for (int i = 0; i < N; i++) {
    while ((int32_t)(micros() - next) < 0) {}
    #if MEDIAN3
      raw[i] = med3(analogRead(MIC_PIN), analogRead(MIC_PIN), analogRead(MIC_PIN));
    #else
      raw[i] = analogRead(MIC_PIN);
    #endif
    next += period_us;
  }
  uint32_t elapsed = micros() - start;
  float fs_eff = (float)N * 1e6f / (float)elapsed;
  float bin_hz = fs_eff / N;

  // 2. Remove DC, compute RMS
  double sum = 0;
  for (int i = 0; i < N; i++) sum += raw[i];
  float mean = sum / N;
  double acc = 0;
  for (int i = 0; i < N; i++) {
    float d = raw[i] - mean;
    acc += (double)d * d;
    float w = 0.5f * (1.0f - cosf(2.0f * PI * i / (N - 1)));   // Hann window
    re[i] = d * w;
    im[i] = 0.0f;
  }
  float rms = sqrt(acc / N);

  // 3. FFT and spectrum statistics
  fft(re, im, N);
  double total = 0, band = 0, magSum = 0;
  float domMag = 0, domHz = 0;
  int nBins = 0;
  for (int k = 1; k < N / 2; k++) {
    float f = k * bin_hz;
    float p = re[k] * re[k] + im[k] * im[k];
    float mag = sqrtf(p);
    total += p;
    if (f >= BAND_LO_HZ && f <= BAND_HI_HZ) band += p;
    if (f >= DOM_MIN_HZ && f <= DOM_MAX_HZ) {
      magSum += mag;
      nBins++;
      if (mag > domMag) { domMag = mag; domHz = f; }
    }
  }
  float avgMag = nBins ? magSum / nBins : 1.0f;
  float peakRatio = domMag / avgMag;
  float bandPct = total > 0 ? 100.0f * band / total : 0.0f;

  Serial.print(rms, 1);       Serial.print('\t');
  Serial.print(domHz, 0);     Serial.print('\t');
  Serial.print(peakRatio, 1); Serial.print('\t');
  Serial.print(bandPct, 1);   Serial.print('\t');
  Serial.println(fs_eff, 0);

  delay(300);
}

// ESP32 (Arduino core 3.x) reading the INMP441 chip. Wire:
//   chip SCK -> GPIO 14, WS -> GPIO 15, SD -> GPIO 32, LR -> GND
// Prints the level in dB SPL of each block of samples.
#include <ESP_I2S.h>
#include <math.h>
I2SClass i2s;

void setup() {
  Serial.begin(115200);
  i2s.setPins(14, 15, -1, 32);                       // SCK, WS, DOUT, DIN
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT))
    Serial.println("I2S start failed");
}

void loop() {
  int32_t buf[256];
  size_t n = i2s.readBytes((char *)buf, sizeof buf) / 4;
  double sum = 0;
  for (size_t i = 0; i < n; i++) {
    int32_t s = buf[i] >> 8;                           // 24-bit sample sits in the top of 32 bits
    sum += (double)s * s;
  }
  double rms = sqrt(sum / (n ? n : 1));
  double dbfs = 20 * log10(rms / 8388607.0 + 1e-12) + 3.01;   // +3 dB: sine RMS -> peak
  Serial.printf("%.1f dB SPL\n", dbfs + 120.0);
}

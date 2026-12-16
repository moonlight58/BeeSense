// BeeSense body node: Nano 33 IoT IMU, using BLE to the ESP32 MQTT gateway.
// The ESP32 supplies UTC time and publishes contract-shaped MQTT telemetry.

#include <ArduinoBLE.h>
#include <Arduino_LSM6DS3.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TILT_MS 10000UL
#define VIB_MS  30000UL

const char* BODY_SERVICE_UUID = "8f6c1000-7e57-4f4a-9c52-6b0d7b4e0001";
const char* TELEMETRY_UUID    = "8f6c1001-7e57-4f4a-9c52-6b0d7b4e0001";
const char* CONTROL_UUID      = "8f6c1002-7e57-4f4a-9c52-6b0d7b4e0001";

BLEService bodyService(BODY_SERVICE_UUID);
// Frames are ASCII: T,<unix-seconds>,<degrees> or V,<unix-seconds>,<g>.
BLECharacteristic telemetryChar(TELEMETRY_UUID, BLERead | BLENotify, 20);
// The gateway writes E:<unix-seconds> to synchronize the Nano's clock.
BLECharacteristic controlChar(CONTROL_UUID, BLEWrite, 20);

double sumX = 0, sumY = 0, sumZ = 0;
unsigned long nTilt = 0;
double sumM = 0, sumM2 = 0;
unsigned long nVib = 0;
unsigned long lastTilt = 0, lastVib = 0;
unsigned long epochAtSync = 0;
unsigned long millisAtSync = 0;
bool clockSynced = false;
bool wasConnected = false;

void readControl() {
  if (!controlChar.written()) return;
  char command[21] = {0};
  int length = controlChar.valueLength();
  if (length <= 0 || length >= (int)sizeof(command)) return;
  controlChar.readValue((uint8_t*)command, length);
  if (command[0] == 'E' && command[1] == ':') {
    unsigned long epoch = strtoul(command + 2, nullptr, 10);
    if (epoch >= 1700000000UL) {
      epochAtSync = epoch;
      millisAtSync = millis();
      clockSynced = true;
      Serial.println("Gateway clock synchronized");
    }
  } else if (command[0] == 'C' && command[1] == ':') {
    Serial.print("test: ");
    Serial.println(command + 2);
  }
}

void sendFrame(char sensor, float value, int decimals) {
  char frame[21];
  unsigned long epoch = clockSynced
      ? epochAtSync + (millis() - millisAtSync) / 1000UL
      : 0;
  snprintf(frame, sizeof(frame), "%c,%lu,%.*f", sensor, epoch, decimals, value);
  telemetryChar.writeValue((const uint8_t*)frame, strlen(frame));
  Serial.println(frame);
}

void setup() {
  Serial.begin(115200);
  unsigned long waitStart = millis();
  while (!Serial && millis() - waitStart < 3000) {}

  if (!IMU.begin()) {
    Serial.println("IMU init failed");
    while (true) delay(1000);
  }
  if (!BLE.begin()) {
    Serial.println("BLE init failed");
    while (true) delay(1000);
  }

  BLE.setLocalName("BeeSense-body");
  BLE.setAdvertisedService(bodyService);
  bodyService.addCharacteristic(telemetryChar);
  bodyService.addCharacteristic(controlChar);
  BLE.addService(bodyService);
  BLE.advertise();
  Serial.println("BLE advertising as BeeSense-body");
  lastTilt = lastVib = millis();
}

void loop() {
  BLE.poll();
  BLEDevice central = BLE.central();
  bool connected = central && central.connected();
  if (connected != wasConnected) {
    Serial.println(connected ? "BLE gateway connected" : "BLE gateway disconnected");
    wasConnected = connected;
  }
  if (connected) readControl();

  float x, y, z;
  while (IMU.accelerationAvailable()) {
    if (IMU.readAcceleration(x, y, z)) {
      double magnitude = sqrt((double)x * x + (double)y * y + (double)z * z);
      sumX += x; sumY += y; sumZ += z; nTilt++;
      sumM += magnitude; sumM2 += magnitude * magnitude; nVib++;
    }
  }

  if (millis() - lastTilt >= TILT_MS) {
    lastTilt = millis();
    if (nTilt > 0) {
      double mx = sumX / nTilt, my = sumY / nTilt, mz = sumZ / nTilt;
      float tilt = atan2(sqrt(mx * mx + my * my), mz) * 180.0 / PI;
      if (connected) sendFrame('T', tilt, 1);
      else Serial.println("No BLE gateway; skipping tilt frame");
    }
    sumX = sumY = sumZ = 0; nTilt = 0;
  }

  if (millis() - lastVib >= VIB_MS) {
    lastVib = millis();
    if (nVib > 0) {
      double mean = sumM / nVib;
      double variance = sumM2 / nVib - mean * mean;
      if (variance < 0) variance = 0;
      if (connected) sendFrame('V', sqrt(variance), 3);
      else Serial.println("No BLE gateway; skipping vibration frame");
    }
    sumM = sumM2 = 0; nVib = 0;
  }
}

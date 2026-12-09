// BeeSense body node: Arduino Nano 33 IoT
// Reads the built-in IMU, publishes tilt (deg) every 10 s and vibration (g) every 30 s
// over MQTT. Topics follow docs/contract.md. Wi-Fi first; BLE gateway mode comes later.

#include <WiFiNINA.h>
#include <MQTT.h>
#include <Arduino_LSM6DS3.h>
#include <time.h>
#include <math.h>
#include "secrets.h"

#define HIVE_ID    "hive01"
#define TILT_MS    10000UL   // rule 5 needs "tilt above 20 deg for 30 s": 3 samples
#define VIB_MS     30000UL

WiFiClient net;
MQTTClient mqtt(512);

const char* TOPIC_STATUS = "hive/" HIVE_ID "/body/status";
const char* TOPIC_TILT   = "hive/" HIVE_ID "/tilt/state";
const char* TOPIC_VIB    = "hive/" HIVE_ID "/vibration/state";

// Tilt accumulators: mean gravity vector over one tilt interval
double sumX = 0, sumY = 0, sumZ = 0;
unsigned long nTilt = 0;

// Vibration accumulators: spread of |a| over one vibration interval
double sumM = 0, sumM2 = 0;
unsigned long nVib = 0;

unsigned long lastTilt = 0;
unsigned long lastVib = 0;

void onMessage(String &topic, String &payload) {
  Serial.print("cmd: ");
  Serial.print(topic);
  Serial.print(" = ");
  Serial.println(payload);
  // TODO: handle hive/hive01/cmd/<action>
}

void connectWifi() {
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("No Wi-Fi module found");
    while (true) delay(1000);
  }
  Serial.print("Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    delay(5000);
    Serial.print(".");
  }
  Serial.print("\nIP: ");
  Serial.println(WiFi.localIP());
}

void connectMqtt() {
  while (!mqtt.connected()) {
    Serial.print("MQTT...");
    mqtt.setWill(TOPIC_STATUS, "offline", true, 1);      // retained, QoS 1
    if (mqtt.connect(HIVE_ID "-body")) {
      Serial.println(" connected");
      mqtt.publish(TOPIC_STATUS, "online", true, 1);
      mqtt.subscribe("hive/" HIVE_ID "/cmd/#", 1);
    } else {
      Serial.println(" failed, retry in 3 s");
      if (WiFi.status() != WL_CONNECTED) connectWifi();
      delay(3000);
    }
  }
}

// UTC timestamp from the Wi-Fi module's clock. Returns false if time is unknown.
bool utcTimestamp(char* out, size_t len) {
  time_t now = WiFi.getTime();
  if (now < 1700000000UL) return false;
  struct tm* t = gmtime(&now);
  strftime(out, len, "%Y-%m-%dT%H:%M:%SZ", t);
  return true;
}

void publishValue(const char* topic, float value, const char* unit, int decimals) {
  char ts[25];
  char tsField[40];
  if (utcTimestamp(ts, sizeof(ts))) snprintf(tsField, sizeof(tsField), "\"%s\"", ts);
  else strcpy(tsField, "null");   // ingest flow substitutes its own receive time

  char buf[160];
  snprintf(buf, sizeof(buf), "{\"ts\":%s,\"value\":%.*f,\"unit\":\"%s\",\"source\":\"real_bench\"}",
           tsField, decimals, value, unit);
  mqtt.publish(topic, buf, false, 1);                    // not retained, QoS 1
  Serial.print(topic);
  Serial.print(" ");
  Serial.println(buf);
}

void resetTilt()      { sumX = sumY = sumZ = 0; nTilt = 0; }
void resetVibration() { sumM = sumM2 = 0; nVib = 0; }

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}

  if (!IMU.begin()) {
    Serial.println("IMU init failed");
    while (true) delay(1000);
  }
  Serial.print("IMU sample rate: ");
  Serial.print(IMU.accelerationSampleRate());
  Serial.println(" Hz");

  String fw = WiFi.firmwareVersion();
  Serial.print("NINA firmware: ");
  Serial.println(fw);
  if (fw < WIFI_FIRMWARE_LATEST_VERSION) Serial.println("Newer NINA firmware available");

  connectWifi();
  mqtt.begin(MQTT_HOST, 1883, net);
  mqtt.setOptions(30, true, 5000);   // keepalive 30 s, clean session, 5 s timeout
  mqtt.onMessage(onMessage);
  connectMqtt();
  lastTilt = lastVib = millis();
}

void loop() {
  mqtt.loop();
  if (WiFi.status() != WL_CONNECTED) connectWifi();
  if (!mqtt.connected()) connectMqtt();

  // Drain every accelerometer sample that is ready (sensor runs at ~104 Hz)
  float x, y, z;
  while (IMU.accelerationAvailable()) {
    if (IMU.readAcceleration(x, y, z)) {
      double m = sqrt((double)x * x + (double)y * y + (double)z * z);
      sumX += x; sumY += y; sumZ += z;
      nTilt++;
      sumM += m; sumM2 += m * m;
      nVib++;
    }
  }

  // Tilt: angle between the mean gravity vector and the board's z axis.
  // Averaging first removes most of the vibration from the angle.
  if (millis() - lastTilt >= TILT_MS) {
    lastTilt = millis();
    if (nTilt > 0) {
      double mx = sumX / nTilt, my = sumY / nTilt, mz = sumZ / nTilt;
      float tilt = atan2(sqrt(mx * mx + my * my), mz) * 180.0 / PI;
      publishValue(TOPIC_TILT, tilt, "deg", 1);
    } else {
      Serial.println("No IMU samples for tilt, skipping");
    }
    resetTilt();
  }

  // Vibration: standard deviation of |a| over the interval, in g.
  if (millis() - lastVib >= VIB_MS) {
    lastVib = millis();
    if (nVib > 0) {
      double mean = sumM / nVib;
      double var = sumM2 / nVib - mean * mean;
      if (var < 0) var = 0;
      publishValue(TOPIC_VIB, sqrt(var), "g", 3);
    } else {
      Serial.println("No IMU samples for vibration, skipping");
    }
    resetVibration();
  }
}

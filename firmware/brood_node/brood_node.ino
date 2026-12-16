#include <WiFi.h>
#include <MQTT.h>
#include <DHT.h>
#include <time.h>
#include <BLE.h>
#include <string.h>
#include <stdio.h>
#include "secrets.h"

#define HIVE_ID      "hive01"
#define DHT_PIN      4
#define PUBLISH_MS   30000

DHT dht(DHT_PIN, DHT11);
WiFiClient net;
MQTTClient mqtt(512);

const char* TOPIC_STATUS = "hive/" HIVE_ID "/node/status";
const char* TOPIC_TEMP   = "hive/" HIVE_ID "/brood_temp/state";
const char* TOPIC_HUM    = "hive/" HIVE_ID "/humidity/state";
const char* TOPIC_BODY_STATUS = "hive/" HIVE_ID "/body/status";

static const BLEUUID BODY_SERVICE_UUID("8f6c1000-7e57-4f4a-9c52-6b0d7b4e0001");
static const BLEUUID TELEMETRY_UUID("8f6c1001-7e57-4f4a-9c52-6b0d7b4e0001");
static const BLEUUID CONTROL_UUID("8f6c1002-7e57-4f4a-9c52-6b0d7b4e0001");

BLEClient bodyClient;
BLERemoteCharacteristic bodyTelemetry;
BLERemoteCharacteristic bodyControl;

portMUX_TYPE bodyFrameMux = portMUX_INITIALIZER_UNLOCKED;
char pendingBodyFrame[21] = {0};
volatile bool hasPendingBodyFrame = false;
bool bodyWasConnected = false;
unsigned long lastBodyScan = 0;
unsigned long lastClockSync = 0;

unsigned long lastPublish = 0;

void queueBodyFrame(const uint8_t* data, size_t length) {
  if (!data || length == 0 || length >= sizeof(pendingBodyFrame)) return;
  portENTER_CRITICAL(&bodyFrameMux);
  memcpy(pendingBodyFrame, data, length);
  pendingBodyFrame[length] = '\0';
  hasPendingBodyFrame = true;
  portEXIT_CRITICAL(&bodyFrameMux);
}

bool connectBodyBle() {
  BLEScan scan = BLE.getScan();
  scan.setActiveScan(true);
  BLEScan::Results found = scan.startBlocking(3000);

  for (const auto& device : found) {
    if (!device.isAdvertisingService(BODY_SERVICE_UUID)) continue;

    BLEClient client = BLE.createClient();
    if (!client) continue;
    if (!client.connect(device)) continue;

    BLERemoteService service = client.getService(BODY_SERVICE_UUID);
    if (!service) {
      client.disconnect();
      continue;
    }

    BLERemoteCharacteristic telemetry = service.getCharacteristic(TELEMETRY_UUID);
    BLERemoteCharacteristic control = service.getCharacteristic(CONTROL_UUID);
    if (!telemetry || !control || !telemetry.canNotify()) {
      client.disconnect();
      continue;
    }

    BTStatus subStatus = telemetry.subscribe(
        BLESubscription::Notify,
        [](BLERemoteCharacteristic, const uint8_t* data, size_t length, BLESubscription) {
          queueBodyFrame(data, length);
        });
    if (!subStatus) {
      client.disconnect();
      continue;
    }

    bodyClient = client;
    bodyTelemetry = telemetry;
    bodyControl = control;
    Serial.println("Nano body BLE connected");
    scan.clearResults();
    return true;
  }

  scan.clearResults();
  return false;
}

void setBodyPresence(bool online) {
  mqtt.publish(TOPIC_BODY_STATUS, online ? "online" : "offline", true, 1);
  Serial.printf("body/status %s\n", online ? "online" : "offline");
  bodyWasConnected = online;
}

void syncBodyClock() {
  if (!bodyControl || !bodyClient || !bodyClient.isConnected()) return;
  time_t now = time(nullptr);
  if (now < 1700000000) return;
  char command[20];
  snprintf(command, sizeof(command), "E:%lu", (unsigned long)now);
  bodyControl.writeValue((const uint8_t*)command, strlen(command), true);
  lastClockSync = millis();
}

void publishBodyFrame() {
  char frame[21];
  bool pending;
  portENTER_CRITICAL(&bodyFrameMux);
  pending = hasPendingBodyFrame;
  if (pending) {
    strncpy(frame, pendingBodyFrame, sizeof(frame));
    frame[sizeof(frame) - 1] = '\0';
    hasPendingBodyFrame = false;
  }
  portEXIT_CRITICAL(&bodyFrameMux);
  if (!pending) return;

  char sensor;
  unsigned long epoch;
  float value;
  if (sscanf(frame, "%c,%lu,%f", &sensor, &epoch, &value) != 3) return;
  const char* topic;
  const char* unit;
  int decimals;
  if (sensor == 'T') { topic = "hive/" HIVE_ID "/tilt/state"; unit = "deg"; decimals = 1; }
  else if (sensor == 'V') { topic = "hive/" HIVE_ID "/vibration/state"; unit = "g"; decimals = 3; }
  else return;

  char tsField[32] = "null";
  if (epoch >= 1700000000UL) {
    time_t timestamp = (time_t)epoch;
    struct tm utc;
    gmtime_r(&timestamp, &utc);
    char ts[25];
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &utc);
    snprintf(tsField, sizeof(tsField), "\"%s\"", ts);
  }
  char payload[160];
  snprintf(payload, sizeof(payload),
      "{\"ts\":%s,\"value\":%.*f,\"unit\":\"%s\",\"source\":\"real_bench\"}",
      tsField, decimals, value, unit);
  mqtt.publish(topic, payload, false, 1);
  Serial.printf("%s %s\n", topic, payload);
}

void onMessage(String &topic, String &payload) {
  if (topic == String("hive/" HIVE_ID "/cmd/test")) {
    Serial.print("test: ");
    Serial.println(payload);
    if (bodyControl && bodyClient && bodyClient.isConnected() && payload.length() <= 18) {
      String command = "C:" + payload;
      bodyControl.writeValue((const uint8_t*)command.c_str(), command.length(), true);
    }
  }
}

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    Serial.printf("\nWi-Fi disconnected, reason %d\n", info.wifi_sta_disconnected.reason);
  else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
    Serial.printf("\nGot IP: %s\n", WiFi.localIP().toString().c_str());
}

void connectWifi() {
  WiFi.onEvent(onWifiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Wi-Fi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > 20000) { Serial.println("\ntimeout, restarting"); ESP.restart(); }
    delay(500); Serial.print(".");
  }
}

bool timeValid = false;

void syncTime() {
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  Serial.print("NTP");
  unsigned long start = millis();
  while (time(nullptr) < 1700000000 && millis() - start < 15000) {
    delay(500); Serial.print(".");
  }
  timeValid = time(nullptr) >= 1700000000;
  Serial.println(timeValid ? " ok" : " FAILED, continuing without time");
}

void connectMqtt() {
  while (!mqtt.connected()) {
    Serial.print("MQTT...");
    mqtt.setWill(TOPIC_STATUS, "offline", true, 1);   // retained, QoS 1
    if (mqtt.connect(HIVE_ID "-node")) {
        Serial.println(" connected");
      mqtt.publish(TOPIC_STATUS, "online", true, 1);
      mqtt.subscribe("hive/" HIVE_ID "/cmd/#", 1);
      if (bodyClient && bodyClient.isConnected()) setBodyPresence(true);
    } else {
      Serial.println(" failed, retry in 3 s");
      if (WiFi.status() != WL_CONNECTED) connectWifi();
      delay(3000);
    }
  }
}

void publishValue(const char* topic, float value, const char* unit) {
  time_t now = time(nullptr);
  struct tm t;
  gmtime_r(&now, &t);
  char ts[25];
  strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &t);

  char buf[160];
  snprintf(buf, sizeof(buf),
      "{\"ts\":\"%s\",\"value\":%.1f,\"unit\":\"%s\",\"source\":\"real_bench\"}", ts, value, unit);
  mqtt.publish(topic, buf, false, 1);                 // not retained, QoS 1
  Serial.printf("%s %s\n", topic, buf);
}

void setup() {
  Serial.begin(115200);
  dht.begin();
  connectWifi();
  syncTime();
  mqtt.begin(MQTT_HOST, 1883, net);
  mqtt.setOptions(30, true, 5000);   // keepalive 30 s, clean session, 5 s timeout
  mqtt.onMessage(onMessage);
  connectMqtt();
  BLE.begin("BeeSense-gateway");
  lastBodyScan = millis() - 5000;
}

void loop() {
  mqtt.loop();
  if (!mqtt.connected()) connectMqtt();

  if (bodyClient && bodyClient.isConnected()) {
    if (!bodyWasConnected) setBodyPresence(true);
    if (millis() - lastClockSync >= 30000UL) syncBodyClock();
    publishBodyFrame();
  } else {
    bodyTelemetry = BLERemoteCharacteristic();
    bodyControl = BLERemoteCharacteristic();
    if (bodyWasConnected) setBodyPresence(false);
    if (millis() - lastBodyScan >= 5000UL) {
      lastBodyScan = millis();
      if (connectBodyBle()) {
        setBodyPresence(true);
        syncBodyClock();
      }
    }
  }

  if (millis() - lastPublish >= PUBLISH_MS) {
    lastPublish = millis();
    float temp = dht.readTemperature();
    float hum  = dht.readHumidity();
    if (isnan(temp) || isnan(hum)) {
      Serial.println("DHT read failed, skipping");   // later: publish a fault event
    } else {
      publishValue(TOPIC_TEMP, temp, "C");
      publishValue(TOPIC_HUM, hum, "%");
    }
  }
}
#include <WiFi.h>
#include <MQTT.h>
#include <DHT.h>
#include <time.h>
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

unsigned long lastPublish = 0;

void onMessage(String &topic, String &payload) {
  if (topic == String("hive/" HIVE_ID "/cmd/test")) {
    Serial.print("test: ");
    Serial.println(payload);
  }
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

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    Serial.printf("\nWi-Fi disconnected, reason %d\n", info.wifi_sta_disconnected.reason);
  else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
    Serial.printf("\nGot IP: %s\n", WiFi.localIP().toString().c_str());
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
}

void loop() {
  mqtt.loop();
  if (!mqtt.connected()) connectMqtt();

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

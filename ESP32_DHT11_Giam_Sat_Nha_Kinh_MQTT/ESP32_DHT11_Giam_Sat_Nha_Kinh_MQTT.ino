// DHT11 -> ESP32 -> MQTT -> Node-RED -> Supabase/Dashboard
// Ten truong thong nhat voi database:
// air_temperature, air_humidity, soil_moisture

#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <esp_system.h>
#include <math.h>

const int DHT_PIN = 4;

// Nông nghiệp thông minh trong nhà

// For a physical ESP32, put WIFI_SSID and WIFI_PASSWORD in wifi_secrets.h
// as const char* definitions. Wokwi uses its guest network by default.
#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";
#endif

// phai ket noi cung internet, va cung ket noi tren mqtt server, Cả hai bên cần truy cập được cùng MQTT broker

const char* MQTT_HOST = "broker.hivemq.com";
const int MQTT_PORT = 1883;

// ESP32 va Node-RED phai dung cung topic.
const char* MQTT_TOPIC = "vlcntt/project";

const unsigned long READ_INTERVAL = 10000; // 5 giay

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
DHT dht(DHT_PIN, DHT11);

char clientId[48];

unsigned long lastRead = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastMqttAttempt = 0;

bool wifiWasConnected = false;

void setup() {
  Serial.begin(115200);

  dht.begin();

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setKeepAlive(20);
  mqtt.setSocketTimeout(3);

  // Tao client ID rieng cho moi phien.
  snprintf(
    clientId,
    sizeof(clientId),
    "cb01-demo-%08lx",
    (unsigned long)esp_random()
  );

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  lastWiFiAttempt = millis();

  Serial.println("CB01: Dang ket noi Wi-Fi Wokwi-GUEST...");
}

void maintainConnections(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiWasConnected) {
      Serial.println("Wi-Fi da ngat. Dang thu ket noi lai...");
      mqtt.disconnect();
    }

    wifiWasConnected = false;

    if (now - lastWiFiAttempt >= 10000) {
      lastWiFiAttempt = now;
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }

    return;
  }

  if (!wifiWasConnected) {
    Serial.print("Wi-Fi OK. IP: ");
    Serial.println(WiFi.localIP());

    wifiWasConnected = true;
  }

  if (
    !mqtt.connected() &&
    now - lastMqttAttempt >= 3000
  ) {
    lastMqttAttempt = now;

    Serial.print("Dang ket noi MQTT... ");

    if (mqtt.connect(clientId)) {
      Serial.println("MQTT OK");

      Serial.print("Topic: ");
      Serial.println(MQTT_TOPIC);
    } else {
      Serial.print("That bai, ma loi: ");
      Serial.println(mqtt.state());
    }
  }

  if (mqtt.connected()) {
    mqtt.loop();
  }
}

void readAndPublish() {
  const float air_humidity = dht.readHumidity();
  const float air_temperature = dht.readTemperature();

  if (
    !isfinite(air_temperature) ||
    !isfinite(air_humidity) ||
    air_temperature < -40 ||
    air_temperature > 80 ||
    air_humidity < 0 ||
    air_humidity > 100
  ) {
    Serial.println(
      "LOI DHT11: Kiem tra nguon, GND va DATA -> GPIO4."
    );

    return;
  }

  // Chua co cam bien do am dat trong code nay.
  // Gui soil_moisture = null, khong gia lap gia tri.
  char payload[192];

  snprintf(
    payload, sizeof(payload),
    "{\"device_id\":\"esp32_greenhouse_01\","
    "\"air_temperature\":%.1f,"
    "\"air_humidity\":%.1f}",
    air_temperature, air_humidity
  );

  Serial.print("DHT11: ");
  Serial.println(payload);

  if (!mqtt.connected()) {
    Serial.println("Chua gui: MQTT chua ket noi.");
    return;
  }

  // Khong retain de tranh nhan lai so do cu nhu du lieu moi.
  const bool sent = mqtt.publish(
    MQTT_TOPIC,
    payload,
    false
  );

  Serial.println(
    sent
      ? "Publish OK (da gui tu ESP32)"
      : "Publish FAILED"
  );
}

void loop() {
  unsigned long now = millis();

  maintainConnections(now);

  now = millis();

  if (now - lastRead >= READ_INTERVAL) {
    lastRead = now;
    readAndPublish();
  }

  delay(10);
}
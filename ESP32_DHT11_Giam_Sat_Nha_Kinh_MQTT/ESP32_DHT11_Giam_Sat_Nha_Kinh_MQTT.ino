#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <esp_system.h>
#include <math.h>
#include <ESP32Servo.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const int DHT_PIN = 4;
const int SERVO = 13;
const int LED = 5;
const int LDR = 34;
const int SOIL_PIN = 35;

// Thay bang so do Soil ADC thuc te trong dat kho va dat uot.
const int SOIL_DRY_RAW = 3629; // tương đương 0%
const int SOIL_WET_RAW = 1000; // tương đương 100%

// #if __has_include("wifi_secrets.h")
// #include "wifi_secrets.h"
// #else
const char* WIFI_SSID = "VIETTEL_x3ste2GF";
const char* WIFI_PASSWORD = "tGY3RFsx";
// #endif

const char* MQTT_HOST = "broker.hivemq.com";
const int MQTT_PORT = 1883;

const char* MQTT_TOPIC = "greenhouse/nhom11/display";

const char* topic_valve_turn = "greenhouse/nhom05/turn/valve";

const char* topic_valve_status = "greenhouse/nhom05/status/valve";

const char* topic_led_turn = "greenhouse/nhom05/turn/led";

const char* topic_led_status = "greenhouse/nhom05/status/led";

const unsigned long READ_INTERVAL = 10000; // for dht and soil moisture 10s
const unsigned long WIFI_RETRY_INTERVAL = 10000; // 10s
const unsigned long MQTT_RETRY_INTERVAL = 3000; // 3s Code cho phép bắt đầu lần thử tiếp theo khi đã qua ít nhất 3 giây kể từ lúc bắt đầu lần thử trước.
const unsigned long LCD_INTERVAL = 1000;

WiFiClient wifiClient; // là đối tượng dùng để mở kết nối tcp qua wifi
PubSubClient mqtt(wifiClient); // truyền đối tượng vào để mqtt dùng wifiClient mở kết nối tcp tới broker

DHT dht(DHT_PIN, DHT11); // esp32 keeps reading dht 11 while offline  
Servo myServo;
LiquidCrystal_I2C lcd(0x27, 16, 2);

char clientId[48]; // Tên định danh của ESP32 khi kết nối MQTT

unsigned long lastRead = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastMqttAttempt = 0;
unsigned long lastLCDUpdate = 0;

bool wifiWasConnected = false;

bool valveOpen = false;
bool ledOn = false;

void publishValveStatus() {
    if (!mqtt.connected()) return;
    const char* status = valveOpen ? "OPEN" : "CLOSE";
    mqtt.publish(topic_valve_status, status);
    Serial.print("Trang thai van: ");
    Serial.println(status);
}
void publishLedStatus() {
    if (!mqtt.connected()) return;
    const char* status = ledOn ? "ON" : "OFF";
    mqtt.publish(topic_led_status, status);
    Serial.print("Trang thai LED: ");
    Serial.println(status);
}
void updateValve(String message) {
    if (message == "OPEN") {
        myServo.write(90);
        valveOpen = true;
        Serial.println("Da mo van tuoi!");
    }
    else if (message == "CLOSE") {
        myServo.write(0);
        valveOpen = false;
        Serial.println("Da dong van tuoi!");
    }
    else {
        Serial.println("Lenh van khong hop le!");
        return;
    }
    publishValveStatus();
}
void updateLed(String message) {
    if (message == "ON") {
        digitalWrite(LED, HIGH);
        ledOn = true;
        Serial.println("Da bat den!");
    }
    else if (message == "OFF") {
        digitalWrite(LED, LOW);
        ledOn = false;
        Serial.println("Da tat den!");
    }
    else {
        Serial.println("Lenh LED khong hop le!");
        return;
    }
    publishLedStatus();
}
void callback(char* topic, byte* payload, unsigned int length) {
    String message = "";
    for (unsigned int i = 0; i < length; i++) {
        message += (char)payload[i];
    }
    message.trim();
    Serial.print("Nhan lenh MQTT: ");
    Serial.println(message);
    if (String(topic) == topic_valve_turn) {
        updateValve(message);
    }
    else if (String(topic) == topic_led_turn) {
        updateLed(message);
    }
}
void updateLCDAndLDR() {
    int rawLDR = analogRead(LDR);
    int lightPercent = map(rawLDR, 0, 4095, 0, 100);
    String statusText = "";
    if (lightPercent > 70) {
        statusText = "SANG";
    }
    else if (lightPercent > 30) {
        statusText = "AM U";
    }
    else {
        statusText = "TOI";
    }
    lcd.setCursor(0, 0);
    lcd.print("Do sang: ");
    lcd.print(lightPercent);
    lcd.print("%   ");
    lcd.setCursor(0, 1);
    lcd.print("Trang thai: ");
    lcd.print(statusText);
    lcd.print("  ");
}
// doc du lieu cua dht11 va soil moisture va gop lai gui len broker (neu mqtt dang ket noi)
void readAndPublish() {
  const float air_humidity = dht.readHumidity();
  const float air_temperature = dht.readTemperature();

  const int soilRaw = analogRead(SOIL_PIN);
  const float soilPercent =
    100.0f * (SOIL_DRY_RAW - soilRaw) / (SOIL_DRY_RAW - SOIL_WET_RAW);
  const float soil_moisture = constrain(soilPercent, 0.0f, 100.0f);

  Serial.printf("Soil ADC: %d, do am dat: %.1f%%\n", soilRaw, soil_moisture);

  if (
    !isfinite(air_temperature) ||
    !isfinite(air_humidity) ||
    air_temperature < -20 ||   
    air_temperature > 60 ||
    air_humidity < 0 ||
    air_humidity > 100
  ) {
    Serial.println("LOI DHT11: Kiem tra nguon, GND va DATA -> GPIO4.");
    return;
  }

  char payload[192]; // Chuỗi JSON gồm nhiệt độ, độ ẩm không khí, độ ẩm đất và device_id

  // snprintf() tạo chuỗi JSON() rồi mqtt.publish() gửi chuỗi đó
  // hàm có thể ghi tối đa 191 ký tự, nội dung và dành 1 byte cho \0 
  snprintf(
    payload,
    sizeof(payload), 
    "{\"device_id\":\"esp32_greenhouse_01\","
    "\"air_temperature\":%.1f,"
    "\"air_humidity\":%.1f,"
    "\"soil_moisture\":%.1f}",
    air_temperature,
    air_humidity,
    soil_moisture
  );

  Serial.print("Du lieu cam bien: ");
  Serial.println(payload);

  if (!mqtt.connected()) { // bên trong mqtt sẽ dùng wifiClient để mở kết nối tcp tới broker, rồi thiết lập phiên mqtt trên kết nối đó
    Serial.println("Chua gui: MQTT chua ket noi.");
    return;
  }
    // topic đích, payload nội dung JSON,  false ở đây là tuỳ trọng retain, nghĩa là broker broker không lưu nó để phát lại cho thiết bị subscribe sau.
    /*
    ESP32 dùng publish() để gửi dữ liệu cảm biến lên topic greenhouse/nhom11/display.
    Node-RED dùng node MQTT In để subscribe topic đó.
    Broker nhận tin từ ESP32 rồi chuyển tiếp cho Node-RED vì Node-RED đã đăng ký topic đó.
    */ 
  const bool sent = mqtt.publish(MQTT_TOPIC, payload, false);
  Serial.println(sent ? "Publish OK (da gui tu ESP32)" : "Publish FAILED");
}
// kiem tra ket noi wifi va mqtt neu bi ngat thi se ket noi lai sau time nhat dinh 
void maintainConnections(unsigned long now) {
    // Kiem tra WiFi
    /*WiFi.status() → hàm của thư viện, trả về trạng thái hiện tại.
    WL_CONNECTED → hằng của thư viện, nghĩa là “đã kết nối”.*/
    if (WiFi.status() != WL_CONNECTED) {
        if (wifiWasConnected) {
            Serial.println("WiFi da ngat!");
            mqtt.disconnect();
        }
        wifiWasConnected = false;
        if (now - lastWiFiAttempt >= WIFI_RETRY_INTERVAL) {
            lastWiFiAttempt = now;
            Serial.println("Dang thu ket noi lai WiFi...");
            WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        }
        return;
    }
    // WiFi vua ket noi thanh cong
    if (!wifiWasConnected) {
        Serial.print("WiFi OK. IP: ");
        Serial.println(WiFi.localIP());
        wifiWasConnected = true;
    }
    // Thu ket noi MQTT
    if (
        !mqtt.connected() &&
        now - lastMqttAttempt >= MQTT_RETRY_INTERVAL
    ) {
        lastMqttAttempt = now;
        Serial.print("Dang ket noi MQTT... ");
        if (mqtt.connect(clientId)) {
            Serial.println("MQTT OK");
            mqtt.subscribe(topic_valve_turn);
            mqtt.subscribe(topic_led_turn);
            Serial.println("Da dang ky MQTT topics!");
            publishValveStatus();
            publishLedStatus();
        }
        else {
            Serial.print("That bai, ma loi: ");
            Serial.println(mqtt.state());
        }
    }
    if (mqtt.connected()) {
        // xu ly tin nhan den va duy tri ket noi.
        mqtt.loop();
    }
}

/*
Gửi yêu cầu kết nối MQTT” là ESP32 gửi gói CONNECT tới broker để xin thiết lập một phiên MQTT. Việc này xảy ra khi code gọi mqtt.connect(clientId).
1. ESP32 đã vào mạng Wi‑Fi và mở kết nối TCP tới broker.
2. Qua kết nối TCP đó, ESP32 gửi gói MQTT CONNECT kèm clientId.
3. Broker trả lời bằng gói CONNACK để cho biết có chấp nhận kết nối hay không. 
Nếu được chấp nhận, mqtt.connect(clientId) trả về true, rồi ESP32 có thể subscribe và publish.*/
void setup() {
    Serial.begin(115200);
    // DHT11
    dht.begin();
    // Servo
    myServo.attach(SERVO);
    myServo.write(0);
    // LED
    pinMode(LED, OUTPUT);
    digitalWrite(LED, LOW);
    // LDR
    pinMode(LDR, INPUT);
    // Cam bien do am dat
    pinMode(SOIL_PIN, INPUT);
    analogReadResolution(12);
    // LCD
    lcd.init();
    lcd.backlight();
    lcd.setCursor(0, 0);
    lcd.print("SMART GREENHOUSE");
    lcd.setCursor(0, 1);
    lcd.print("Dang khoi dong");
    // MQTT
    mqtt.setServer(MQTT_HOST, MQTT_PORT);
    mqtt.setCallback(callback);
    mqtt.setKeepAlive(20); // Khi MQTT đã kết nối (giữa esp32 và broker), nếu khoảng 20s chưa gửi hoặc chưa nhận dữ liệu MQTT, mqtt.loop() gửi một gói ping để kiểm tra broker còn phản hồi hay không.
    mqtt.setSocketTimeout(3); // sau khi gửi yêu cầu kết nối MQTT, thư viện chờ tối đa 3 giây để broker bắt đầu phản hồi. Hết thời gian chờ thì lần thử báo lỗi timeout.
    // Tao client ID rieng
    snprintf(
        clientId,
        sizeof(clientId),
        "nhom11-esp32-%08lx", // %08lx in số từ esp_random() ở dạng hệ 16, phần ngẫu nhiên này giúp tránh nhiều client id khi nhiều esp32 kết nối đến broker.
        (unsigned long)esp_random()
    );
    // WiFi
    WiFi.mode(WIFI_STA); // ở chế độ Station, , ESP32 tham gia một mạng Wi‑Fi có sẵn, ví dụ mạng từ router nhà bạn.
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastWiFiAttempt = millis();
    Serial.println("SMART GREENHOUSE");
    Serial.println("Dang khoi dong ESP32...");

}
void loop() {
    unsigned long now = millis();
    /* kiem tra va duy tri ket noi wifi and mqtt, neu wifi bi ngat, esp32 thu lai sau 10s, neu wifi da ket noi
    ma mqtt chua ket noi, esp32 se ket noi lai mqtt theo moc 3s, ket noi roi thi se goi mqtt.loop de xu 
    ly tin nhan va duy tri ket noi */
    maintainConnections(now);
    now = millis();
    // Doc DHT11 va gui du lieu moi 10 giay
    if (now - lastRead >= READ_INTERVAL) {
        lastRead = now;
        readAndPublish();
    }
    if (now - lastLCDUpdate >= LCD_INTERVAL) {
        lastLCDUpdate = now;
        updateLCDAndLDR();
    }
    delay(10);
}

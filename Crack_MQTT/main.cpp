#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <DHT_U.h>
#include <AccelStepper.h>

// WiFi credentials
const char *ssid = "PhuCuong";
const char *password = "0769805407";

// MQTT broker settings
const char *mqtt_server = "192.168.1.249"; // Địa chỉ IP của MQTT broker
const int mqtt_port = 1883;                 // Cổng mặc định của MQTT
const char *mqtt_client_id = "ESP32_ClothesRack";
const char *mqtt_user = "";                 // Nếu broker yêu cầu user/pass, điền vào đây
const char *mqtt_pass = "";

// MQTT topics
const char *topic_data = "clothesrack/data";       // Topic để publish dữ liệu cảm biến
const char *topic_mode = "clothesrack/mode";       // Topic để subscribe chế độ
const char *topic_command = "clothesrack/command"; // Topic để subscribe lệnh

// DHT11
#define DHTPIN 2
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

// Stepper motor 28BYJ-48 + ULN2003
#define MOTOR_PIN1 17
#define MOTOR_PIN2 16
#define MOTOR_PIN3 4
#define MOTOR_PIN4 0
AccelStepper stepper(AccelStepper::FULL4WIRE, MOTOR_PIN1, MOTOR_PIN3, MOTOR_PIN2, MOTOR_PIN4);
const int stepsPerRevolution = 2048;
bool motorRunning = false; // Trạng thái động cơ
String systemState = "closed"; // Trạng thái hệ thống
String mode = "auto"; // Chế độ mặc định

// Rain sensor
#define RAIN_SENSOR_PIN 5
bool rainDetected = false;

// WiFi and MQTT clients
WiFiClient espClient;
PubSubClient client(espClient);

void mqttCallback(char *topic, byte *payload, unsigned int length);

void setup() {
  Serial.begin(9600);
  dht.begin();
  pinMode(RAIN_SENSOR_PIN, INPUT);

  // Kết nối WiFi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print("...");
    delay(100);
  }
  Serial.println("WiFi connected!");

  // Cấu hình MQTT
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(mqttCallback);

  // Cấu hình động cơ
  stepper.setMaxSpeed(1000);
  stepper.setAcceleration(500);
}

void mqttCallback(char *topic, byte *payload, unsigned int length) {
  String message;
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  Serial.print("Message received on topic [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(message);

  // Xử lý chế độ
  if (String(topic) == topic_mode) {
    if (message.indexOf("manual") >= 0) mode = "manual";
    else if (message.indexOf("auto") >= 0) mode = "auto";
  }

  // Xử lý lệnh thủ công
  if (String(topic) == topic_command && mode == "manual" && !motorRunning) {
    if (message.indexOf("open") >= 0) {
      Serial.println("Thủ công -> Kéo ra");
      motorRunning = true;
      stepper.moveTo(stepper.currentPosition() + stepsPerRevolution);
      while (stepper.distanceToGo() != 0) stepper.run();
      motorRunning = false;
      systemState = "open";
    } else if (message.indexOf("close") >= 0) {
      Serial.println("Thủ công -> Thu vào");
      motorRunning = true;
      stepper.moveTo(stepper.currentPosition() - stepsPerRevolution);
      while (stepper.distanceToGo() != 0) stepper.run();
      motorRunning = false;
      systemState = "closed";
    }
  }
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Attempting MQTT connection...");
    if (client.connect(mqtt_client_id, mqtt_user, mqtt_pass)) {
      Serial.println("connected");
      // Subscribe vào các topic
      client.subscribe(topic_mode);
      client.subscribe(topic_command);

    } else {
      Serial.print("failed, rc=");
      Serial.print(client.state());
      Serial.println(" try again in 5 seconds");
      delay(5000);
    }
  }
}

void loop() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop();

  // Đọc cảm biến DHT11
  float temp = dht.readTemperature();
  float hum = dht.readHumidity();
  if (isnan(temp)) temp = 0;
  if (isnan(hum)) hum = 0;

  // Đọc cảm biến mưa
  int rainState = digitalRead(RAIN_SENSOR_PIN);
  rainDetected = (rainState == LOW) ? 1 : 0;

  // Xử lý cảm biến mưa (chế độ auto)
  if (mode == "auto") {
    if (rainDetected && !motorRunning && systemState != "closed") {
      Serial.println("🌧️ Mưa -> Thu vào");
      motorRunning = true;
      stepper.moveTo(stepper.currentPosition() - stepsPerRevolution);
      while (stepper.distanceToGo() != 0) stepper.run();
      motorRunning = false;
      systemState = "closed";
    } else if (!rainDetected && !motorRunning && systemState != "open") {
      Serial.println("☀️ Tạnh mưa -> Kéo ra");
      motorRunning = true;
      stepper.moveTo(stepper.currentPosition() + stepsPerRevolution);
      while (stepper.distanceToGo() != 0) stepper.run();
      motorRunning = false;
      systemState = "open";
    }
  }

  // Publish dữ liệu cảm biến
  String jsonData = "{\"temp\":" + String(temp) +
                    ", \"hum\":" + String(hum) +
                    ", \"rain\":" + String(rainDetected) +
                    ", \"state\":\"" + systemState + "\"" +
                    ", \"mode\":\"" + mode + "\"}";
  client.publish(topic_data, jsonData.c_str());

  delay(3000); // Gửi dữ liệu mỗi 3 giây
}
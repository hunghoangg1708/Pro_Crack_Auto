#include <Arduino.h>
#include <WiFi.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <DHT_U.h>
#include <HTTPClient.h>
#include <AccelStepper.h>

const char *ssid = "MANHU";
const char *password = "123456780";
const char *URL = "http://172.31.13.108:3000/";

//--------DHT11--------------
#define DHTPIN 2
#define DHTTYPE    DHT11 
DHT dht(DHTPIN, DHTTYPE);

// Động cơ bước 28BYJ-48 + ULN2003
#define MOTOR_PIN1 17
#define MOTOR_PIN2 16
#define MOTOR_PIN3 4
#define MOTOR_PIN4 0
AccelStepper stepper(AccelStepper::FULL4WIRE, MOTOR_PIN1, MOTOR_PIN3, MOTOR_PIN2, MOTOR_PIN4);
const int stepsPerRevolution = 2048;
bool motorRunning = false; //theo dõi status của động cơ (true → động cơ đang chạy or false → động cơ đang rảnh)

// Cảm biến mưa
#define RAIN_SENSOR_PIN 5
bool rainDetected = false;      // lưu trạng thái mưa/không mưa 
String systemState = "closed";  // mặc định ban đầu là đóng
String mode = "auto";   // mặc định: chế độ tự động

void setup() {
  Serial.begin(9600);
  WiFi.begin(ssid, password);
  dht.begin();

  pinMode(RAIN_SENSOR_PIN, INPUT);

  while(WiFi.status() != WL_CONNECTED){
    Serial.print("...");
    delay(100);
  }
  Serial.println("WiFi connected!");

  // Cấu hình động cơ
  stepper.setMaxSpeed(1000);      //1000 bước/giây
  stepper.setAcceleration(500);
}

void loop() {
  // --- Đọc cảm biến DHT11 ---
  float temp = dht.readTemperature();
  float hum  = dht.readHumidity();

  // Nếu đọc lỗi -> dùng giá trị mặc định
  if (isnan(temp)) temp = 0;
  if (isnan(hum)) hum = 0;

  // --- Đọc cảm biến mưa ---
  int rainState = digitalRead(RAIN_SENSOR_PIN);
  rainDetected = (rainState == LOW) ? 1 : 0;  // LOW = mưa

  // --- Lấy mode từ server ---
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(String(URL) + "mode");    //mở thiết lập kết nối tới URL: http://192.168.1.248:3000/mode
    int res = http.GET();  //gửi GET (request) và nhận về mã HTTP (200, 404...) hoặc giá trị ≤ 0 nếu lỗi mạng.
    if (res > 0) {   
      String payload = http.getString();   // lấy toàn bộ nội dung body của gói tin response. (server --> esp)
      if (payload.indexOf("manual") >= 0) mode = "manual";
      else if (payload.indexOf("auto") >= 0) mode = "auto";
    }
    http.end();
  }

// Server start → mode = "auto" (default).
// Web POST /mode → cập nhật mode thành "manual" hoặc "auto".
// ESP32 GET /mode → đọc lại giá trị mode để biết đang ở chế độ nào.
  
  // --- Gửi dữ liệu lên server ---
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(URL);     //Mở kết nối HTTP tới server.
    http.addHeader("Content-Type", "application/json");   //Thêm header cho request.

    String jsonData = "{\"temp\":" + String(temp) +
                      ", \"hum\":" + String(hum) +
                      ", \"rain\":" + String(rainDetected) +
                      ", \"state\":\"" + systemState + "\"" +
                      ", \"mode\":\"" + mode + "\"}";

    int res = http.POST(jsonData);  // Gửi HTTP POST (request) chứa jsonData lên server.
    Serial.println(res > 0 ? "Gui thanh cong" : "Gui that bai");
    http.end();
  }

//-------------------------------------------------------------------
/*   ví dụ 1 gói tin request mà esp --> server bằng phương thức POST
POST / HTTP/1.1
Host: 192.168.1.248:3000
Content-Type: application/json
Content-Length: 65
{"temp":30, "hum":70, "rain":1, "state":"closed", "mode":"auto"} 
*/
//-------------------------------------------------------------------
  
// --- Xử lý cảm biến mưa (chỉ chạy khi auto) ---
if (mode == "auto") {
  if (rainDetected && !motorRunning && systemState != "closed") {  //trời mưa + động cơ rảnh + dàn phơi đang mở
    Serial.println("🌧️ Mưa -> Thu vào");
    motorRunning = true;   // đánh dấu motor đang hoạt động.
    stepper.moveTo(stepper.currentPosition() - stepsPerRevolution);  //thiết lập vị trí đích = vị trí hiện tại - 1 vòng  --> motor quay vào 1 vòng
    while (stepper.distanceToGo() != 0) stepper.run();   //Liên tục gọi run() để motor di chuyển đến vị trí đích cho đến khi chạy xong
    motorRunning = false;  // báo là motor đã xong việc.
    systemState = "closed"; // cập nhật lại trạng thái hệ thống là đang đóng 
  } 
  else if (!rainDetected && !motorRunning && systemState != "open") {  //ko mưa + động cơ rảnh + dàn phơi đang đóng 
    Serial.println("☀️ Tạnh mưa -> Kéo ra");
    motorRunning = true;
    stepper.moveTo(stepper.currentPosition() + stepsPerRevolution);
    while (stepper.distanceToGo() != 0) stepper.run();
    motorRunning = false;
    systemState = "open";
  }
}

// --- Nhận lệnh từ server (web POST lên server --> esp GET từ server về) ---
if (mode == "manual" && WiFi.status() == WL_CONNECTED) {
  // Tạo HTTP request
  HTTPClient http;
  http.begin(String(URL) + "get-command");  //ESP32 gửi HTTP GET đến server ở http://192.168.1.248:3000/get-command.
  int res = http.GET();                     //xxx là một địa chỉ API mà server (Node.js) của bạn định nghĩa.

  if (res > 0) {
    String payload = http.getString();  //"open" hoặc "close" <==> "keo_ra" hoặc "thu_vao" lệnh từ web
    Serial.print("Lenh nhan duoc: ");
    Serial.println(payload);

    if (payload.indexOf("open") >= 0 && !motorRunning) {
      Serial.println("Thủ công -> Kéo ra");
      motorRunning = true;
      stepper.moveTo(stepper.currentPosition() + stepsPerRevolution);
      while (stepper.distanceToGo() != 0) stepper.run();
      motorRunning = false;
      systemState = "open";   
    } 
    else if (payload.indexOf("close") >= 0 && !motorRunning) {
      Serial.println("Thủ công -> Thu vào");
      motorRunning = true;
      stepper.moveTo(stepper.currentPosition() - stepsPerRevolution);
      while (stepper.distanceToGo() != 0) stepper.run();
      motorRunning = false;
      systemState = "closed"; 
    }
  }
  http.end();
}
  delay(3000);  // mỗi 3s gửi data + kiểm tra lệnh
} 

/*
ESP32: gửi dữ liệu (/), lấy lệnh (/get-command), lấy mode (/mode).
Web: lấy dữ liệu (/data), gửi lệnh (/command), đổi mode (/mode).
Server: trung gian, lưu trạng thái, phân phối dữ liệu.
*/
const express = require('express');
const cors = require('cors');
const app = express();
const port = 3000;  // server sẽ chạy ở cổng 3000 trên localhost
 
app.use(express.json());
app.use(cors());

//-----biến toàn cục lưu trữ trạng thái hệ thống-----
let temp = 0;
let hum = 0;
let rain = 0;  // 0 = không mưa, 1 = có mưa
let state = "closed";  // trạng thái hệ thống
let mode = "auto";     // mặc định auto
let command = "";   //lệnh điều khiển từ web (open/close).

//-----------------------API_ESP32_SERVER-----------------------------

// 1. ESP32 gửi dữ liệu lên server => ESP32 → Server.
app.post("/", (req, res)=>{
    temp = req.body.temp;
    hum = req.body.hum;
    rain = req.body.rain;  
    state = req.body.state;   
    console.log("Dữ liệu nhận:", { temp, hum, rain, state, mode});
    res.json(1);
});

// 2. API lấy mode hiện tại (esp32)
app.get("/mode", (req, res) => {
  res.json({ mode });   //auto or manual
});

// 3. ESP32 lấy lệnh manual hay auto  => Server → ESP32.
app.get("/get-command", (req, res) => {
  res.send(command);   //Server gửi lại cho ESP32 nội dung của biến command.
  command = ""; // reset sau khi đọc
});

//-----------------------API_WEB_SERVER-----------------------------

// 1. Web client lấy dữ liệu hiển thị  => Server → Web
app.get("/data", (req, res) => {
    let mData = {mTem: temp, mHum: hum, mRain: rain, mState: state, mMode: mode};
    res.json(mData);
});

// 2. Web gửi lệnh điều khiển giàn phơi => Web → Server.
app.post("/command", (req, res) => {
  command = req.body.cmd; // "open" hoặc "close"
  
  // cập nhật state ngay khi nhận lệnh từ web
  if (command === "open") state = "open";     
  if (command === "close") state = "closed"; 

  console.log("Nhận lệnh từ web:", command, " -> state:", state);
  res.json({ status: "ok" });
});


// 3. API đổi mode (auto/manual)  => web → Server
app.post("/mode", (req, res) => {
  mode = req.body.mode; // "auto" hoặc "manual"
  console.log("Đổi chế độ:", mode);
  res.json({ success: true, mode });
});

app.listen(port, () => {
  console.log(`Example app listening on port ${port}`)
})

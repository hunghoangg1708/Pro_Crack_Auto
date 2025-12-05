const express = require('express');
const cors = require('cors');
const mqtt = require('mqtt');
const app = express();
const port = 3000;

// === NEW: cấu hình Firestore ===
const admin = require('firebase-admin');
const serviceAccount = require('./serviceAccountKey.json'); 
admin.initializeApp({
  credential: admin.credential.cert(serviceAccount),
});
const db = admin.firestore();
const COL = { latest: 'latest', telemetry: 'telemetry' };

// Kết nối MQTT broker
const mqttClient = mqtt.connect('mqtt://172.31.13.108:1883', {
  clientId: 'NodeServer_ClothesRack',
  username: '', // Nếu cần
  password: ''
});

// Các topic MQTT
const topic_data = 'clothesrack/data';
const topic_mode = 'clothesrack/mode';
const topic_command = 'clothesrack/command';
const topic_config = 'clothesrack/config'; // NEW: cấu hình từ web -> ESP32

// Biến toàn cục lưu trữ trạng thái
let temp = 0;
let hum = 0;
let rain = 0;
let state = 'closed';
let mode = 'auto';
let command = '';

// Xử lý kết nối MQTT
mqttClient.on('connect', () => {
  console.log('Connected to MQTT broker');
  mqttClient.subscribe(topic_data, (err) => {
    if (!err) {
      console.log('Subscribed to topic:', topic_data);
    }
  });
});

// Xử lý tin nhắn MQTT từ ESP32
mqttClient.on('message', (topic, message) => {
  if (topic !== topic_data) return;

  let data;
  try {
    data = JSON.parse(message.toString());
  } catch (e) {
    console.warn('bad JSON from device:', e.message);
    return;
  }

  temp  = Number(data.temp);
  hum   = Number(data.hum);
  rain  = Number(data.rain);
  state = String(data.state || '');
  mode  = String(data.mode  || '');

  console.log('Dữ liệu nhận từ ESP32:', { temp, hum, rain, state, mode });

  // ghi Firestore không chặn luồng
  (async () => {
    const t = Number(data.ts || Date.now());
    const doc = { t, temp, hum, rain, state, mode };
    try {
      await db.collection(COL.latest).doc('clothesrack').set(doc, { merge: true });
      await db.collection(COL.telemetry).add(doc);
    } catch (e) {
      console.error('Firestore write error:', e.message);
    }
  })();
});

app.use(express.json());
app.use(cors());

app.get('/fb-test', async (req, res) => {
  const doc = { t: Date.now(), temp: 30, hum: 70, rain: 0, state: 'open', mode: 'auto' };
  try {
    await db.collection(COL.latest).doc('clothesrack').set(doc, { merge: true });
    await db.collection(COL.telemetry).add(doc);
    console.log('FB-TEST wrote telemetry');
    res.json({ ok: true });
  } catch (e) {
    console.error('FB-TEST error:', e);
    res.status(500).json({ error: e.message });
  }
});

// API cho web (giữ nguyên HTTP)
// 1. Web lấy dữ liệu
app.get('/data', async (req, res) => {
  // Giữ đúng format mà index.html đang đọc (mTem/mHum/...)
  let mData = { mTem: temp, mHum: hum, mRain: rain, mState: state, mMode: mode };
  res.json(mData);
});

// === NEW: API lịch sử dùng cho tab "Lịch sử" trên index ===
app.get('/history', async (req, res) => {
  const range = String(req.query.range || '7d');
  const now = Date.now();
  const spanMs =
    range === '24h' ? 24 * 3600e3 :
    range === '72h' ? 72 * 3600e3 :
    7 * 24 * 3600e3;

  try {
    const q = await db.collection(COL.telemetry)
      .where('t', '>=', now - spanMs)
      .orderBy('t', 'asc')
      .get();

    const out = q.docs.map(d => {
      const { t, temp, hum, rain } = d.data();
      return { t, temp, hum, rain };
    });
    res.json(out);
  } catch (e) {
    console.error('GET /history error:', e.message);
    res.status(500).json({ error: 'server_error' });
  }
});

// 2. Web gửi lệnh điều khiển
app.post('/command', (req, res) => {
  command = req.body.cmd; // "open" hoặc "close"
  if (command === 'open') state = 'open';
  if (command === 'close') state = 'closed';
  console.log('Nhận lệnh từ web:', command, ' -> state:', state);
  // Publish lệnh tới ESP32 qua MQTT
  mqttClient.publish(topic_command, command);
  res.json({ status: 'ok' });
});

// 3. Web đổi chế độ
app.post('/mode', (req, res) => {
  mode = req.body.mode; // "auto" hoặc "manual"
  console.log('Đổi chế độ:', mode);
  // Publish chế độ tới ESP32 qua MQTT
  mqttClient.publish(topic_mode, mode);
  res.json({ success: true, mode });
});

app.get('/', (req, res) => {
  res.status(200).send('Node.js Server is running OK');
});

app.listen(port, '0.0.0.0', () => {
  console.log(`Server listening on port ${port}`);
});

// 4. Web gửi cấu hình chiều dài dây (mm) / đường kính tang (mm) / steps
app.post('/config', (req, res) => {
  const { line_mm, drum_mm, steps } = req.body || {};
  const payload = {};
  if (Number(line_mm) > 0) payload.line_mm = Number(line_mm);
  if (Number(drum_mm) > 0) payload.drum_mm = Number(drum_mm);
  if (Number(steps)   > 0) payload.steps   = Number(steps);

  if (!Object.keys(payload).length) {
    return res.status(400).json({ error: 'No valid config provided' });
  }

  console.log('Publish config to ESP32:', payload);
  mqttClient.publish(topic_config, JSON.stringify(payload));
  res.json({ ok: true, sent: payload });
});

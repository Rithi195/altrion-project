#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DHT.h>
#include "FS.h"
#include <LittleFS.h>

// ---------------- WIFI CONFIGURATION ----------------
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";

// ---------------- THINGSPEAK CONFIGURATION ----------------
// Enter a NEW ThingSpeak Write API Key here after regenerating the
// key that was previously included in the shared source file.
const char* API_KEY = "2KKGONMBMBD4L1R9";
const char* SERVER = "http://api.thingspeak.com/update";

// ---------------- SENSOR CONFIGURATION ----------------
#define DHTPIN 15
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

// ---------------- WEB SERVER ----------------
WebServer webServer(80);

// ---------------- RING BUFFER ----------------
#define BUFFER_SIZE 5
struct SensorData {
  unsigned long timestamp;
  float temperature;
  float humidity;
};
SensorData readings[BUFFER_SIZE];
int head = 0;   // Next position to write
int count = 0;  // Number of valid readings

// ---------------- TIMING ----------------
const unsigned long SAMPLE_INTERVAL = 2000;
const unsigned long UPLOAD_INTERVAL = 20000;
unsigned long previousMillis = 0;
unsigned long previousUploadMillis = 0;

// ---------------- FILE CONFIGURATION ----------------
const char* CSV_FILE = "/readings.csv";
bool filesystemReady = false;

// ---------------- SENSOR VARIABLES ----------------
float latestTemperature = 0.0;
float latestHumidity = 0.0;
bool validReadingAvailable = false;

// ---------------- DASHBOARD HTML ----------------
const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>ESP32 Sensor Dashboard</title>
  <style>
    body { font-family: Arial, sans-serif; background: #f2f5f9; margin: 0; padding: 20px; color: #202938; }
    .container { max-width: 850px; margin: auto; }
    h1 { text-align: center; }
    .cards { display: flex; gap: 16px; flex-wrap: wrap; }
    .card { background: white; padding: 22px; border-radius: 12px; flex: 1; min-width: 210px; box-shadow: 0 2px 8px #0001; text-align: center; }
    .value { font-size: 2.2rem; font-weight: bold; margin: 12px 0; }
    .chart-card { background: white; padding: 18px; border-radius: 12px; margin-top: 18px; box-shadow: 0 2px 8px #0001; }
    canvas { width: 100%; height: 260px; }
    #status { text-align: center; color: #526071; margin: 14px; }
  </style>
</head>
<body>
<div class="container">
  <h1>ESP32 Live Sensor Dashboard</h1>
  <div class="cards">
    <div class="card"><h2>Temperature</h2><div class="value" id="temperature">-- °C</div></div>
    <div class="card"><h2>Humidity</h2><div class="value" id="humidity">-- %</div></div>
  </div>
  <div class="chart-card">
    <h2>Recent Sensor Readings</h2>
    <canvas id="chart" width="800" height="260"></canvas>
  </div>
  <div id="status">Waiting for sensor data...</div>
</div>
<script>
async function updateDashboard() {
  try {
    const response = await fetch('/api/data');
    if (!response.ok) throw new Error('HTTP ' + response.status);
    const data = await response.json();
    if (data.valid) {
      document.getElementById('temperature').textContent = data.temperature.toFixed(1) + ' °C';
      document.getElementById('humidity').textContent = data.humidity.toFixed(1) + ' %';
      document.getElementById('status').textContent = 'Last updated: ' + new Date().toLocaleTimeString();
    } else {
      document.getElementById('status').textContent = 'Waiting for a valid DHT22 reading...';
    }
    drawChart(data.readings || []);
  } catch (error) {
    document.getElementById('status').textContent = 'Could not get sensor data: ' + error.message;
  }
}
function drawChart(points) {
  const canvas = document.getElementById('chart');
  const ctx = canvas.getContext('2d');
  const w = canvas.width, h = canvas.height;
  ctx.clearRect(0, 0, w, h);
  ctx.strokeStyle = '#d5dce5'; ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(45, 15); ctx.lineTo(45, h - 35); ctx.lineTo(w - 10, h - 35); ctx.stroke();
  if (points.length === 0) {
    ctx.fillStyle = '#526071'; ctx.fillText('No readings yet', 55, 40); return;
  }
  const temps = points.map(p => p.temperature);
  const min = Math.min(...temps) - 2, max = Math.max(...temps) + 2;
  const range = Math.max(max - min, 1);
  ctx.fillStyle = '#526071'; ctx.font = '13px Arial';
  ctx.fillText('Temperature (°C)', 48, 13);
  ctx.strokeStyle = '#2563eb'; ctx.lineWidth = 3; ctx.beginPath();
  points.forEach((p, i) => {
    const x = 50 + (points.length === 1 ? 0 : i * (w - 75) / (points.length - 1));
    const y = 20 + (max - p.temperature) * (h - 65) / range;
    if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
  });
  ctx.stroke();
  ctx.fillStyle = '#2563eb';
  points.forEach((p, i) => {
    const x = 50 + (points.length === 1 ? 0 : i * (w - 75) / (points.length - 1));
    const y = 20 + (max - p.temperature) * (h - 65) / range;
    ctx.beginPath(); ctx.arc(x, y, 4, 0, Math.PI * 2); ctx.fill();
  });
}
updateDashboard();
setInterval(updateDashboard, 2000);
</script>
</body>
</html>
)rawliteral";

// ---------------- ADD DATA TO RING BUFFER ----------------
void addReading(unsigned long timestamp, float temp, float hum) {
  readings[head].timestamp = timestamp;
  readings[head].temperature = temp;
  readings[head].humidity = hum;
  head = (head + 1) % BUFFER_SIZE;
  if (count < BUFFER_SIZE) count++;
}

// ---------------- SAVE CSV DATA ----------------
void saveCSV(unsigned long timestamp, float temp, float hum) {
  if (!filesystemReady) return;
  File file = LittleFS.open(CSV_FILE, "a");
  if (!file) {
    Serial.println("CSV file opening failed!");
    return;
  }
  file.printf("%lu,%.2f,%.2f\n", timestamp, temp, hum);
  file.close();
  Serial.println("Reading saved to CSV!");
}

// ---------------- CONNECT TO WIFI ----------------
void connectWiFi() {
  Serial.println();
  Serial.println("Connecting to Wi-Fi...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 6);
  unsigned long startTime = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startTime < 20000) {
    delay(500);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.println("Wi-Fi connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println();
    Serial.println("Wi-Fi connection failed!");
  }
}

// ---------------- JSON API HANDLER ----------------
void handleJson() {
  String json;
  json.reserve(500);
  json = "{\"valid\":";
  json += validReadingAvailable ? "true" : "false";
  json += ",\"temperature\":";
  json += validReadingAvailable ? String(latestTemperature, 2) : "null";
  json += ",\"humidity\":";
  json += validReadingAvailable ? String(latestHumidity, 2) : "null";
  json += ",\"readings\":[";

  // Return buffered readings from oldest to newest.
  int oldest = (head - count + BUFFER_SIZE) % BUFFER_SIZE;
  for (int i = 0; i < count; i++) {
    int index = (oldest + i) % BUFFER_SIZE;
    if (i > 0) json += ",";
    json += "{\"timestamp\":" + String(readings[index].timestamp);
    json += ",\"temperature\":" + String(readings[index].temperature, 2);
    json += ",\"humidity\":" + String(readings[index].humidity, 2) + "}";
  }
  json += "]}";
  webServer.send(200, "application/json", json);
}

// ---------------- DASHBOARD PAGE HANDLER ----------------
void handleRoot() {
  webServer.send_P(200, "text/html", DASHBOARD_HTML);
}

// ---------------- START WEB SERVER ----------------
void startWebServer() {
  webServer.on("/", HTTP_GET, handleRoot);
  webServer.on("/api/data", HTTP_GET, handleJson);
  webServer.onNotFound([]() {
    webServer.send(404, "text/plain", "Not found. Open / or /api/data");
  });
  webServer.begin();
  Serial.println("Local web server started on port 80.");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Open the dashboard at: http://");
    Serial.println(WiFi.localIP());
    Serial.print("JSON endpoint: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/api/data");
  }
}

// ---------------- SEND DATA TO THINGSPEAK ----------------
void sendToThingSpeak() {
  if (!validReadingAvailable) return;
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi disconnected. Reconnecting...");
    connectWiFi();
    if (WiFi.status() != WL_CONNECTED) return;
  }
  HTTPClient http;
  String url = String(SERVER) + "?api_key=" + API_KEY +
               "&field1=" + String(latestTemperature, 2) +
               "&field2=" + String(latestHumidity, 2);
  Serial.println();
  Serial.println("Sending data to ThingSpeak...");
  if (!http.begin(url)) {
    Serial.println("HTTP connection initialization failed!");
    return;
  }
  int httpCode = http.GET();
  if (httpCode > 0) {
    String response = http.getString();
    Serial.print("HTTP Response Code: "); Serial.println(httpCode);
    Serial.print("ThingSpeak Entry ID: "); Serial.println(response);
    if (response.toInt() > 0) Serial.println("Data uploaded successfully!");
    else Serial.println("Upload rejected. Check API key and channel.");
  } else {
    Serial.print("HTTP Error: "); Serial.println(http.errorToString(httpCode));
  }
  http.end();
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);
  dht.begin();
  Serial.println();
  Serial.println("ESP32 IOT MONITORING SYSTEM");
  Serial.println("----------------------------");

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS initialization failed!");
  } else {
    filesystemReady = true;
    Serial.println("LittleFS initialized!");
    File file = LittleFS.open(CSV_FILE, "w");
    if (file) {
      file.println("Timestamp(s),Temperature(C),Humidity(%)");
      file.close();
      Serial.println("CSV file created!");
    }
  }

  connectWiFi();
  startWebServer();
  Serial.println();
  Serial.println("Starting sensor monitoring...");
}

// ---------------- LOOP ----------------
void loop() {
  webServer.handleClient();

  unsigned long currentMillis = millis();

  // Read the DHT22 sensor every 2 seconds.
  if (currentMillis - previousMillis >= SAMPLE_INTERVAL) {
    previousMillis = currentMillis;
    float temperature = dht.readTemperature();
    float humidity = dht.readHumidity();

    if (isnan(temperature) || isnan(humidity)) {
      Serial.println("Sensor reading failed!");
    } else {
      unsigned long timestamp = millis() / 1000;
      latestTemperature = temperature;
      latestHumidity = humidity;
      validReadingAvailable = true;
      addReading(timestamp, temperature, humidity);
      saveCSV(timestamp, temperature, humidity);

      Serial.println();
      Serial.println("------ SENSOR READINGS ------");
      Serial.print("Temperature: "); Serial.print(temperature); Serial.println(" C");
      Serial.print("Humidity: "); Serial.print(humidity); Serial.println(" %");
      Serial.print("Timestamp: "); Serial.print(timestamp); Serial.println(" seconds");
      Serial.println("-----------------------------");
    }
  }

  // Upload data to ThingSpeak every 20 seconds.
  if (currentMillis - previousUploadMillis >= UPLOAD_INTERVAL) {
    previousUploadMillis = currentMillis;
    sendToThingSpeak();
  }
}

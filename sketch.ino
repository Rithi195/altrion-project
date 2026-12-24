
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>
#include "FS.h"
#include <LittleFS.h>

// ---------------- WIFI CONFIGURATION ----------------

const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";

// ---------------- THINGSPEAK CONFIGURATION ----------------

// Replace this with your ThingSpeak WRITE API KEY
const char* API_KEY = "A2CT32V0DVS82GWP";

const char* SERVER = "http://api.thingspeak.com/update";

// ---------------- SENSOR CONFIGURATION ----------------

#define DHTPIN 15
#define DHTTYPE DHT22

DHT dht(DHTPIN, DHTTYPE);

// ---------------- RING BUFFER ----------------

#define BUFFER_SIZE 5

struct SensorData {
  unsigned long timestamp;
  float temperature;
  float humidity;
};

SensorData readings[BUFFER_SIZE];

int head = 0;
int count = 0;

// ---------------- TIMING ----------------

const unsigned long SAMPLE_INTERVAL = 2000;
const unsigned long UPLOAD_INTERVAL = 20000;

unsigned long previousMillis = 0;
unsigned long previousUploadMillis = 0;

// ---------------- FILE CONFIGURATION ----------------

const char* CSV_FILE = "/readings.csv";

bool filesystemReady = false;

// ---------------- SENSOR VARIABLES ----------------

float latestTemperature = 0;
float latestHumidity = 0;

bool validReadingAvailable = false;

// ---------------- ADD DATA TO RING BUFFER ----------------

void addReading(unsigned long timestamp,
                float temp,
                float hum) {

  readings[head].timestamp = timestamp;
  readings[head].temperature = temp;
  readings[head].humidity = hum;

  head = (head + 1) % BUFFER_SIZE;

  if (count < BUFFER_SIZE) {
    count++;
  }
}

// ---------------- SAVE CSV DATA ----------------

void saveCSV(unsigned long timestamp,
             float temp,
             float hum) {

  if (!filesystemReady) return;

  File file = LittleFS.open(CSV_FILE, "a");

  if (!file) {
    Serial.println("CSV file opening failed!");
    return;
  }

  file.printf("%lu,%.2f,%.2f\n",
              timestamp, temp, hum);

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

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startTime < 20000) {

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

// ---------------- SEND DATA TO THINGSPEAK ----------------

void sendToThingSpeak() {

  if (!validReadingAvailable) return;

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("Wi-Fi disconnected. Reconnecting...");

    connectWiFi();

    if (WiFi.status() != WL_CONNECTED) {
      return;
    }
  }

  HTTPClient http;

  String url = String(SERVER) +
               "?api_key=" + API_KEY +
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

    Serial.print("HTTP Response Code: ");
    Serial.println(httpCode);

    Serial.print("ThingSpeak Entry ID: ");
    Serial.println(response);

    if (response.toInt() > 0) {
      Serial.println("Data uploaded successfully!");
    } else {
      Serial.println("Upload rejected. Check API key and channel.");
    }

  } else {

    Serial.print("HTTP Error: ");
    Serial.println(http.errorToString(httpCode));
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

  // Initialize LittleFS

  if (!LittleFS.begin(true)) {

    Serial.println("LittleFS initialization failed!");

  } else {

    filesystemReady = true;

    Serial.println("LittleFS initialized!");

    // Create a fresh CSV file with headings

    File file = LittleFS.open(CSV_FILE, "w");

    if (file) {
      file.println("Timestamp(s),Temperature(C),Humidity(%)");
      file.close();
      Serial.println("CSV file created!");
    }
  }

  // Connect to Wi-Fi

  connectWiFi();

  Serial.println();
  Serial.println("Starting sensor monitoring...");
}

// ---------------- LOOP ----------------

void loop() {

  unsigned long currentMillis = millis();

  // Read sensor every 2 seconds

  if (currentMillis - previousMillis >= SAMPLE_INTERVAL) {

    previousMillis = currentMillis;

    float temperature = dht.readTemperature();
    float humidity = dht.readHumidity();

    // Check sensor errors

    if (isnan(temperature) || isnan(humidity)) {

      Serial.println("Sensor reading failed!");

    } else {

      unsigned long timestamp = millis() / 1000;

      latestTemperature = temperature;
      latestHumidity = humidity;

      validReadingAvailable = true;

      // Store in ring buffer

      addReading(timestamp, temperature, humidity);

      // Save to LittleFS

      saveCSV(timestamp, temperature, humidity);

      // Display readings

      Serial.println();
      Serial.println("------ SENSOR READINGS ------");

      Serial.print("Temperature: ");
      Serial.print(temperature);
      Serial.println(" C");

      Serial.print("Humidity: ");
      Serial.print(humidity);
      Serial.println(" %");

      Serial.print("Timestamp: ");
      Serial.print(timestamp);
      Serial.println(" seconds");

      Serial.println("-----------------------------");
    }
  }

  // Upload data every 20 seconds

  if (currentMillis - previousUploadMillis >= UPLOAD_INTERVAL) {

    previousUploadMillis = currentMillis;

    sendToThingSpeak();
  }
}


  

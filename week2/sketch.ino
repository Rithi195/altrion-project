
#include <Arduino.h>
#include <DHT.h>
#include "FS.h"
#include <LittleFS.h>

// ---------------- PIN CONFIGURATION ----------------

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
unsigned long previousMillis = 0;

// ---------------- FILE CONFIGURATION ----------------

const char *CSV_FILE = "/readings.csv";

bool dataSaved = false;

// ---------------- ADD DATA TO RING BUFFER ----------------

void addReading(unsigned long timeStamp,
                float temp,
                float hum) {

  readings[head].timestamp = timeStamp;
  readings[head].temperature = temp;
  readings[head].humidity = hum;

  head = (head + 1) % BUFFER_SIZE;

  if (count < BUFFER_SIZE) {
    count++;
  }
}

// ---------------- SAVE DATA TO LITTLEFS ----------------

void saveCSV() {

  File file = LittleFS.open(CSV_FILE, "w");

  if (!file) {
    Serial.println("Error opening CSV file!");
    return;
  }

  // CSV column headings
  file.println("Reading,Timestamp(s),Temperature(C),Humidity(%)");

  // Write readings in chronological order
  int start = (count == BUFFER_SIZE) ? head : 0;

  for (int i = 0; i < count; i++) {

    int index = (start + i) % BUFFER_SIZE;

    file.printf("%d,%lu,%.2f,%.2f\n",
                i + 1,
                readings[index].timestamp,
                readings[index].temperature,
                readings[index].humidity);
  }

  file.close();

  Serial.println();
  Serial.println("CSV file saved successfully!");
}

// ---------------- READ CSV FILE ----------------

void readCSV() {

  File file = LittleFS.open(CSV_FILE, "r");

  if (!file) {
    Serial.println("Cannot read CSV file!");
    return;
  }

  Serial.println();
  Serial.println("========== SAVED CSV DATA ==========");

  while (file.available()) {
    Serial.write(file.read());
  }

  file.close();

  Serial.println("====================================");
}

// ---------------- SETUP ----------------

void setup() {

  Serial.begin(115200);

  dht.begin();

  Serial.println("ESP32 TEMPERATURE LOGGER");
  Serial.println("------------------------");

  // Initialize LittleFS
  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS initialization failed!");
    return;
  }

  Serial.println("LittleFS initialized successfully!");

  // Remove previous demonstration file
  LittleFS.remove(CSV_FILE);

  Serial.println("Starting sensor readings...");
}

// ---------------- LOOP ----------------

void loop() {

  if (dataSaved) {
    return;
  }

  unsigned long currentMillis = millis();

  if (currentMillis - previousMillis >= SAMPLE_INTERVAL) {

    previousMillis = currentMillis;

    float temperature = dht.readTemperature();
    float humidity = dht.readHumidity();

    // Check for sensor reading errors
    if (isnan(temperature) || isnan(humidity)) {
      Serial.println("Sensor reading failed! Retrying...");
      return;
    }

    unsigned long timestamp = millis() / 1000;

    // Store reading in ring buffer
    addReading(timestamp, temperature, humidity);

    Serial.print("Reading ");
    Serial.print(count);

    Serial.print(" | Time: ");
    Serial.print(timestamp);
    Serial.print(" s");

    Serial.print(" | Temperature: ");
    Serial.print(temperature);

    Serial.print(" C | Humidity: ");
    Serial.print(humidity);

    Serial.println(" %");

    // Save after collecting five readings
    if (count == BUFFER_SIZE) {

      saveCSV();

      readCSV();

      dataSaved = true;

      Serial.println();
      Serial.println("All 5 readings completed!");
      Serial.println("Data logging finished.");
    }
  }
}

  
/*
  ESP32 Smart Home Automation Project

  Features:
  - ESP32 JSON API server for an external web dashboard
  - Bedroom, living room, and kitchen light controls
  - Bedroom 1 AC LED control from web dashboard and temperature/occupancy automation
  - Bedroom 1 automatic occupancy light control using two IR sensors
  - MQ-series analog gas sensor
  - DHT11 temperature and humidity sensor
  - Servo door lock controlled by external web dashboard or MFRC522 RFID/NFC reader
  - 16x2 I2C LCD showing Wi-Fi IP first, then temperature and gas status

  IMPORTANT:
  1. Edit ssid and password before uploading.
  2. Calibrate GAS_THRESHOLD for your actual gas sensor and environment.
  3. For direct LEDs, use a resistor for every LED. Share GND with the ESP32.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <DHT.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>
#include <SPI.h>
#include <MFRC522.h>
#include <ctype.h>

// ==========================
// Wi-Fi Configuration
// ==========================
const char* ssid = "WIFI_NAME";
const char* password = "WIFI_PASSWORD";

// ==========================
// GPIO Pin Configuration
// ==========================
// Change these pins here if your board layout is different.
// Avoid GPIO 6-11; they are connected to ESP32 flash memory.
const int BEDROOM1_LIGHT_PIN = 16;
const int BEDROOM1_AC_PIN    = 2;   // Boot-strapping pin / onboard LED on many dev boards; see wiring notes.
const int BEDROOM2_LIGHT_PIN = 17;
const int LIVING1_LIGHT_PIN  = 14;
const int LIVING2_LIGHT_PIN  = 4;   // Boot-strapping pin: see wiring notes.
const int KITCHEN_LIGHT_PIN  = 15;  // Boot-strapping pin: see wiring notes.

const int IR_OUTSIDE_PIN = 32;
const int IR_INSIDE_PIN  = 33;

const int DHT_PIN = 13;
const int GAS_SENSOR_PIN = 34;      // ADC input only pin.
const int SERVO_PIN = 25;
const int GARAGE_SERVO_PIN = 5;     // Boot-strapping pin: keep servo signal from pulling it during boot.
const int GARAGE_BUTTON_PIN = 35;   // Input only; requires external pull-up resistor.

// I2C LCD default ESP32 pins:
// SDA = GPIO21, SCL = GPIO22
const uint8_t LCD_I2C_ADDRESS = 0x27;

// MFRC522 RFID/NFC reader SPI pins:
// SCK = GPIO18, MISO = GPIO19, MOSI = GPIO23
const int RFID_SS_PIN = 27;
const int RFID_RST_PIN = 26;

// ==========================
// Gas Sensor Configuration
// ==========================
// MQ sensor values vary greatly. Calibrate this value for your exact sensor.
const int GAS_THRESHOLD = 1800;

// ==========================
// Servo Configuration
// ==========================
const int LOCK_POSITION = 10;
const int UNLOCK_POSITION = 100;  // 10 to 100 gives a full 90 degree turn.
const int DOOR_SERVO_STEP_DEGREES = 1;
const unsigned long DOOR_SERVO_STEP_DELAY_MS = 18;
const bool AUTO_RELOCK_ENABLED = true;
const unsigned long AUTO_RELOCK_DELAY_MS = 10000;

const int GARAGE_CLOSED_POSITION = 10;
const int GARAGE_OPEN_POSITION = 100;
const int GARAGE_SERVO_STEP_DEGREES = 1;
const unsigned long GARAGE_SERVO_STEP_DELAY_MS = 18;

// ==========================
// RFID/NFC Configuration
// ==========================
// Replace these with your card UIDs. Use Serial Monitor to read unknown UIDs.
const char* authorizedUIDs[] = {
  "B5 9F B5 08",
  "63 53 88 17 "
};
const int AUTHORIZED_UID_COUNT = sizeof(authorizedUIDs) / sizeof(authorizedUIDs[0]);

// ==========================
// Timing Configuration
// ==========================
const unsigned long DHT_READ_INTERVAL_MS = 3000;
const unsigned long GAS_READ_INTERVAL_MS = 1000;
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;
const unsigned long RFID_SCAN_INTERVAL_MS = 250;
const unsigned long IR_DEBOUNCE_MS = 80;
const unsigned long IR_SEQUENCE_TIMEOUT_MS = 1500;
const unsigned long IR_MIN_COUNT_INTERVAL_MS = 700;
const bool STARTUP_LIGHT_TEST_ENABLED = true;
const unsigned long STARTUP_LIGHT_TEST_STEP_MS = 300;
const unsigned long GARAGE_BUTTON_DEBOUNCE_MS = 60;
const unsigned long LCD_IP_DISPLAY_TIME_MS = 60000;
const unsigned long LCD_SENSOR_UPDATE_INTERVAL_MS = 2000;

// ==========================
// Logic Configuration
// ==========================
// false = direct LED wiring: GPIO -> resistor -> LED -> GND. ON writes HIGH.
// true  = many relay modules: relay input turns ON when the pin is LOW.
const bool RELAY_ACTIVE_LOW = false;
const bool IR_ACTIVE_LOW = true;     // Many IR obstacle sensors output LOW when blocked.

// When Bedroom 1 is manually turned OFF, AUTO mode resumes after the room becomes empty.
const bool BEDROOM1_AUTO_RETURN_AFTER_MANUAL_OFF = true;
const float BEDROOM1_AC_TEMP_THRESHOLD_C = 30.0;

#define DHT_TYPE DHT11

WebServer server(80);
DHT dht(DHT_PIN, DHT_TYPE);
LiquidCrystal_I2C lcd(LCD_I2C_ADDRESS, 16, 2);
Servo doorServo;
Servo garageServo;
MFRC522 rfid(RFID_SS_PIN, RFID_RST_PIN);

bool bedroom1Light = false;
bool bedroom1Ac = false;
bool bedroom1AcAutoMode = true;
bool bedroom2Light = false;
bool living1Light = false;
bool living2Light = false;
bool kitchenLight = false;
bool bedroom1AutoMode = true;
bool bedroom1AutoReturnPending = false;

int peopleCount = 0;
int gasValue = 0;
bool gasWarning = false;
float temperatureC = NAN;
float humidityPercent = NAN;
bool dhtOk = false;
bool doorLocked = true;
int doorServoPosition = LOCK_POSITION;
bool garageOpen = false;
int garageServoPosition = GARAGE_CLOSED_POSITION;
String lastNfcStatus = "No Scan Yet";

unsigned long lastDhtRead = 0;
unsigned long lastGasRead = 0;
unsigned long lastWifiReconnectAttempt = 0;
unsigned long lastRfidScan = 0;
unsigned long doorUnlockedAt = 0;
unsigned long lastGarageButtonChange = 0;
unsigned long lcdIpShownAt = 0;
unsigned long lastLcdSensorUpdate = 0;
bool lastGarageButtonReading = HIGH;
bool stableGarageButtonState = HIGH;
bool lcdShowingSensorPage = false;

enum IRSequenceState {
  IR_IDLE,
  IR_OUTSIDE_FIRST,
  IR_INSIDE_FIRST
};

IRSequenceState irState = IR_IDLE;
unsigned long irFirstTriggerTime = 0;
unsigned long lastPeopleCountChange = 0;
bool previousOutsideActive = false;
bool previousInsideActive = false;

void setup() {
  Serial.begin(115200);
  delay(150);

  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Connecting...");

  pinMode(BEDROOM1_LIGHT_PIN, OUTPUT);
  pinMode(BEDROOM1_AC_PIN, OUTPUT);
  pinMode(BEDROOM2_LIGHT_PIN, OUTPUT);
  pinMode(LIVING1_LIGHT_PIN, OUTPUT);
  pinMode(LIVING2_LIGHT_PIN, OUTPUT);
  pinMode(KITCHEN_LIGHT_PIN, OUTPUT);
  pinMode(IR_OUTSIDE_PIN, INPUT_PULLUP);
  pinMode(IR_INSIDE_PIN, INPUT_PULLUP);
  pinMode(GARAGE_BUTTON_PIN, INPUT);

  setAllLightsOff();
  startupLightSelfTest();

  dht.begin();
  analogReadResolution(12);
  analogSetPinAttenuation(GAS_SENSOR_PIN, ADC_11db);

  doorServo.setPeriodHertz(50);
  doorServo.attach(SERVO_PIN, 500, 2400);
  lockDoor(false);

  garageServo.setPeriodHertz(50);
  garageServo.attach(GARAGE_SERVO_PIN, 500, 2400);
  closeGarageDoor(false);

  SPI.begin();
  rfid.PCD_Init();

  connectWiFi();
  setupWebServer();
}

void loop() {
  server.handleClient();
  handleWiFiReconnect();
  readDHT();
  readGasSensor();
  updateLCD();
  updateIRCounter();
  handleBedroom1AutoReturn();
  updateBedroomLight();
  updateBedroom1Ac();
  handleRFID();
  handleAutoRelock();
  handleGarageButton();
}

// ==========================
// Wi-Fi and LCD
// ==========================
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to Wi-Fi");

  while (WiFi.status() != WL_CONNECTED) {
    server.handleClient();
    Serial.print(".");
    delay(250);
  }

  Serial.println();
  Serial.print("WiFi Connected. IP address: ");
  Serial.println(WiFi.localIP());

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("WiFi Connected");
  lcd.setCursor(0, 1);
  lcd.print(WiFi.localIP());
  lcdIpShownAt = millis();
  lcdShowingSensorPage = false;
}

void handleWiFiReconnect() {
  if (WiFi.status() == WL_CONNECTED) return;

  unsigned long now = millis();
  if (now - lastWifiReconnectAttempt >= WIFI_RECONNECT_INTERVAL_MS) {
    lastWifiReconnectAttempt = now;
    Serial.println("Wi-Fi disconnected. Reconnecting...");
    WiFi.disconnect();
    WiFi.begin(ssid, password);
  }
}

void printLcdPadded(uint8_t col, uint8_t row, const String& text) {
  lcd.setCursor(col, row);
  String clipped = text;
  if (clipped.length() > 16 - col) {
    clipped = clipped.substring(0, 16 - col);
  }
  lcd.print(clipped);

  for (int i = clipped.length(); i < 16 - col; i++) {
    lcd.print(" ");
  }
}

void updateLCD() {
  if (lcdIpShownAt == 0) return;
  unsigned long now = millis();

  if (!lcdShowingSensorPage && now - lcdIpShownAt < LCD_IP_DISPLAY_TIME_MS) {
    return;
  }

  if (lcdShowingSensorPage && now - lastLcdSensorUpdate < LCD_SENSOR_UPDATE_INTERVAL_MS) {
    return;
  }

  lcdShowingSensorPage = true;
  lastLcdSensorUpdate = now;

  String tempText = dhtOk ? ("Temp: " + String(temperatureC, 1) + " C") : "Temp: Error";
  String gasText = gasWarning ? "Gas: WARNING" : "Gas: SAFE";

  printLcdPadded(0, 0, tempText);
  printLcdPadded(0, 1, gasText);
}

// ==========================
// Sensors
// ==========================
void readDHT() {
  unsigned long now = millis();
  if (now - lastDhtRead < DHT_READ_INTERVAL_MS) return;
  lastDhtRead = now;

  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (isnan(h) || isnan(t)) {
    dhtOk = false;
    Serial.println("DHT11 read failed");
    return;
  }

  humidityPercent = h;
  temperatureC = t;
  dhtOk = true;
}

void readGasSensor() {
  unsigned long now = millis();
  if (now - lastGasRead < GAS_READ_INTERVAL_MS) return;
  lastGasRead = now;

  gasValue = analogRead(GAS_SENSOR_PIN);
  gasWarning = gasValue >= GAS_THRESHOLD;
}

bool readIRActive(int pin) {
  int reading = digitalRead(pin);
  return IR_ACTIVE_LOW ? (reading == LOW) : (reading == HIGH);
}

void updateIRCounter() {
  unsigned long now = millis();
  bool outsideActive = readIRActive(IR_OUTSIDE_PIN);
  bool insideActive = readIRActive(IR_INSIDE_PIN);

  bool outsideEdge = outsideActive && !previousOutsideActive;
  bool insideEdge = insideActive && !previousInsideActive;

  previousOutsideActive = outsideActive;
  previousInsideActive = insideActive;

  if (irState != IR_IDLE && now - irFirstTriggerTime > IR_SEQUENCE_TIMEOUT_MS) {
    irState = IR_IDLE;
  }

  if (now - lastPeopleCountChange < IR_MIN_COUNT_INTERVAL_MS) {
    return;
  }

  switch (irState) {
    case IR_IDLE:
      if (outsideEdge) {
        irState = IR_OUTSIDE_FIRST;
        irFirstTriggerTime = now;
      } else if (insideEdge) {
        irState = IR_INSIDE_FIRST;
        irFirstTriggerTime = now;
      }
      break;

    case IR_OUTSIDE_FIRST:
      if (insideEdge && now - irFirstTriggerTime > IR_DEBOUNCE_MS) {
        peopleCount++;
        lastPeopleCountChange = now;
        irState = IR_IDLE;
        Serial.print("Bedroom 1 entry detected. Count: ");
        Serial.println(peopleCount);
      }
      break;

    case IR_INSIDE_FIRST:
      if (outsideEdge && now - irFirstTriggerTime > IR_DEBOUNCE_MS) {
        peopleCount--;
        if (peopleCount < 0) peopleCount = 0;
        lastPeopleCountChange = now;
        irState = IR_IDLE;
        Serial.print("Bedroom 1 exit detected. Count: ");
        Serial.println(peopleCount);
      }
      break;
  }
}

// ==========================
// Lights
// ==========================
void writeRelay(int pin, bool turnOn) {
  if (RELAY_ACTIVE_LOW) {
    digitalWrite(pin, turnOn ? LOW : HIGH);
  } else {
    digitalWrite(pin, turnOn ? HIGH : LOW);
  }
}

void setAllLightsOff() {
  bedroom1Light = false;
  bedroom1Ac = false;
  bedroom2Light = false;
  living1Light = false;
  living2Light = false;
  kitchenLight = false;

  writeRelay(BEDROOM1_LIGHT_PIN, bedroom1Light);
  writeRelay(BEDROOM1_AC_PIN, bedroom1Ac);
  writeRelay(BEDROOM2_LIGHT_PIN, bedroom2Light);
  writeRelay(LIVING1_LIGHT_PIN, living1Light);
  writeRelay(LIVING2_LIGHT_PIN, living2Light);
  writeRelay(KITCHEN_LIGHT_PIN, kitchenLight);
}

void startupLightSelfTest() {
  if (!STARTUP_LIGHT_TEST_ENABLED) return;

  Serial.println("Starting LED self-test. Each light output should turn ON briefly.");
  const int pins[] = {
    BEDROOM1_LIGHT_PIN,
    BEDROOM1_AC_PIN,
    BEDROOM2_LIGHT_PIN,
    LIVING1_LIGHT_PIN,
    LIVING2_LIGHT_PIN,
    KITCHEN_LIGHT_PIN
  };

  for (int i = 0; i < (int)(sizeof(pins) / sizeof(pins[0])); i++) {
    writeRelay(pins[i], true);
    delay(STARTUP_LIGHT_TEST_STEP_MS);
    writeRelay(pins[i], false);
    delay(120);
  }

  setAllLightsOff();
  Serial.println("LED self-test complete.");
}

void updateBedroomLight() {
  if (!bedroom1AutoMode) return;

  bool shouldBeOn = peopleCount > 0;
  if (bedroom1Light != shouldBeOn) {
    bedroom1Light = shouldBeOn;
    writeRelay(BEDROOM1_LIGHT_PIN, bedroom1Light);
  }
}

void updateBedroom1Ac() {
  if (!bedroom1AcAutoMode) return;

  bool shouldBeOn = dhtOk && temperatureC > BEDROOM1_AC_TEMP_THRESHOLD_C && peopleCount > 0;
  if (bedroom1Ac != shouldBeOn) {
    bedroom1Ac = shouldBeOn;
    writeRelay(BEDROOM1_AC_PIN, bedroom1Ac);
    Serial.print("Bedroom 1 AC automation -> ");
    Serial.println(bedroom1Ac ? "ON" : "OFF");
  }
}

void handleBedroom1AutoReturn() {
  if (!BEDROOM1_AUTO_RETURN_AFTER_MANUAL_OFF) return;
  if (!bedroom1AutoReturnPending) return;
  if (bedroom1AutoMode) {
    bedroom1AutoReturnPending = false;
    return;
  }

  if (peopleCount == 0) {
    bedroom1AutoMode = true;
    bedroom1AutoReturnPending = false;
    updateBedroomLight();
    Serial.println("Bedroom 1 returned to AUTO mode after manual OFF and empty room.");
  }
}

bool setLightByName(String name, bool on) {
  name.toLowerCase();

  if (name == "bedroom1") {
    if (bedroom1AutoMode) return false;
    bedroom1Light = on;
    writeRelay(BEDROOM1_LIGHT_PIN, bedroom1Light);
    bedroom1AutoReturnPending = BEDROOM1_AUTO_RETURN_AFTER_MANUAL_OFF && !on;
    return true;
  }
  if (name == "bedroom2") {
    bedroom2Light = on;
    writeRelay(BEDROOM2_LIGHT_PIN, bedroom2Light);
    return true;
  }
  if (name == "living1") {
    living1Light = on;
    writeRelay(LIVING1_LIGHT_PIN, living1Light);
    return true;
  }
  if (name == "living2") {
    living2Light = on;
    writeRelay(LIVING2_LIGHT_PIN, living2Light);
    return true;
  }
  if (name == "kitchen") {
    kitchenLight = on;
    writeRelay(KITCHEN_LIGHT_PIN, kitchenLight);
    return true;
  }

  return false;
}

// ==========================
// Door Lock
// ==========================
void lockDoor(bool updateMessage) {
  moveDoorServoSlowly(LOCK_POSITION);
  doorLocked = true;
  if (updateMessage) Serial.println("Door locked");
}

void unlockDoor(const String& source) {
  moveDoorServoSlowly(UNLOCK_POSITION);
  doorLocked = false;
  doorUnlockedAt = millis();
  Serial.print("Door unlocked by ");
  Serial.println(source);
}

void moveDoorServoSlowly(int targetPosition) {
  targetPosition = constrain(targetPosition, 0, 180);

  if (doorServoPosition == targetPosition) {
    doorServo.write(targetPosition);
    return;
  }

  int direction = targetPosition > doorServoPosition ? DOOR_SERVO_STEP_DEGREES : -DOOR_SERVO_STEP_DEGREES;

  while (doorServoPosition != targetPosition) {
    doorServoPosition += direction;

    if ((direction > 0 && doorServoPosition > targetPosition) ||
        (direction < 0 && doorServoPosition < targetPosition)) {
      doorServoPosition = targetPosition;
    }

    doorServo.write(doorServoPosition);
    delay(DOOR_SERVO_STEP_DELAY_MS);
  }
}

void handleAutoRelock() {
  if (!AUTO_RELOCK_ENABLED || doorLocked) return;
  if (millis() - doorUnlockedAt >= AUTO_RELOCK_DELAY_MS) {
    lockDoor(true);
    lastNfcStatus = "Auto Re-Locked";
  }
}

// ==========================
// Garage Door
// ==========================
void openGarageDoor(const String& source) {
  moveGarageServoSlowly(GARAGE_OPEN_POSITION);
  garageOpen = true;
  Serial.print("Garage door opened by ");
  Serial.println(source);
}

void closeGarageDoor(bool updateMessage) {
  moveGarageServoSlowly(GARAGE_CLOSED_POSITION);
  garageOpen = false;
  if (updateMessage) Serial.println("Garage door closed");
}

void moveGarageServoSlowly(int targetPosition) {
  targetPosition = constrain(targetPosition, 0, 180);

  if (garageServoPosition == targetPosition) {
    garageServo.write(targetPosition);
    return;
  }

  int direction = targetPosition > garageServoPosition ? GARAGE_SERVO_STEP_DEGREES : -GARAGE_SERVO_STEP_DEGREES;

  while (garageServoPosition != targetPosition) {
    garageServoPosition += direction;

    if ((direction > 0 && garageServoPosition > targetPosition) ||
        (direction < 0 && garageServoPosition < targetPosition)) {
      garageServoPosition = targetPosition;
    }

    garageServo.write(garageServoPosition);
    delay(GARAGE_SERVO_STEP_DELAY_MS);
  }
}

void toggleGarageDoor(const String& source) {
  if (garageOpen) {
    closeGarageDoor(true);
  } else {
    openGarageDoor(source);
  }
}

void handleGarageButton() {
  unsigned long now = millis();
  bool reading = digitalRead(GARAGE_BUTTON_PIN);

  if (reading != lastGarageButtonReading) {
    lastGarageButtonChange = now;
    lastGarageButtonReading = reading;
  }

  if (now - lastGarageButtonChange < GARAGE_BUTTON_DEBOUNCE_MS) {
    return;
  }

  if (reading != stableGarageButtonState) {
    stableGarageButtonState = reading;
    if (stableGarageButtonState == LOW) {
      toggleGarageDoor("physical button");
    }
  }
}

// ==========================
// RFID/NFC
// ==========================
String uidToString(MFRC522::Uid *uid) {
  String uidString = "";
  for (byte i = 0; i < uid->size; i++) {
    if (uid->uidByte[i] < 0x10) uidString += "0";
    uidString += String(uid->uidByte[i], HEX);
    if (i < uid->size - 1) uidString += " ";
  }
  uidString.toUpperCase();
  return uidString;
}

bool isAuthorizedUID(const String& uid) {
  for (int i = 0; i < AUTHORIZED_UID_COUNT; i++) {
    if (uid == String(authorizedUIDs[i])) {
      return true;
    }
  }
  return false;
}

void handleRFID() {
  unsigned long now = millis();
  if (now - lastRfidScan < RFID_SCAN_INTERVAL_MS) return;
  lastRfidScan = now;

  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  String scannedUID = uidToString(&rfid.uid);
  Serial.print("Scanned UID: ");
  Serial.println(scannedUID);

  if (isAuthorizedUID(scannedUID)) {
    lastNfcStatus = "NFC ACCESS GRANTED";
    Serial.println("NFC ACCESS GRANTED");
    unlockDoor("authorized NFC/RFID card");
  } else {
    lastNfcStatus = "NFC ACCESS DENIED: " + scannedUID;
    Serial.println("NFC ACCESS DENIED");
    lockDoor(false);
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

// ==========================
// Web Server
// ==========================
String jsonEscape(const String& text) {
  String out = "";
  for (unsigned int i = 0; i < text.length(); i++) {
    char c = text.charAt(i);
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

String boolJson(bool value) {
  return value ? "true" : "false";
}

String floatJson(float value, bool ok) {
  if (!ok || isnan(value)) return "null";
  return String(value, 1);
}

String buildStatusJson() {
  String json = "{";
  json += "\"temperature\":" + floatJson(temperatureC, dhtOk) + ",";
  json += "\"humidity\":" + floatJson(humidityPercent, dhtOk) + ",";
  json += "\"gas\":" + String(gasValue) + ",";
  json += "\"gasWarning\":" + boolJson(gasWarning) + ",";
  json += "\"peopleCount\":" + String(peopleCount) + ",";
  json += "\"bedroom1\":" + boolJson(bedroom1Light) + ",";
  json += "\"bedroom1Mode\":\"" + String(bedroom1AutoMode ? "AUTO" : "MANUAL") + "\",";
  json += "\"bedroom1Ac\":" + boolJson(bedroom1Ac) + ",";
  json += "\"bedroom1AcMode\":\"" + String(bedroom1AcAutoMode ? "AUTO" : "MANUAL") + "\",";
  json += "\"bedroom1AcTempThreshold\":" + String(BEDROOM1_AC_TEMP_THRESHOLD_C, 1) + ",";
  json += "\"bedroom1AutoReturnPending\":" + boolJson(bedroom1AutoReturnPending) + ",";
  json += "\"bedroom2\":" + boolJson(bedroom2Light) + ",";
  json += "\"living1\":" + boolJson(living1Light) + ",";
  json += "\"living2\":" + boolJson(living2Light) + ",";
  json += "\"kitchen\":" + boolJson(kitchenLight) + ",";
  json += "\"doorLocked\":" + boolJson(doorLocked) + ",";
  json += "\"garageOpen\":" + boolJson(garageOpen) + ",";
  json += "\"lastNfcStatus\":\"" + jsonEscape(lastNfcStatus) + "\"";
  json += "}";
  return json;
}

void sendJson(int code, const String& payload) {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(code, "application/json", payload);
}

void handleCorsOptions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(204, "text/plain", "");
}

void handleRoot() {
  String json = "{";
  json += "\"ok\":true,";
  json += "\"message\":\"ESP32 JSON API server is running. Open the external dashboard and enter this IP address.\",";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"statusEndpoint\":\"/api/status\"";
  json += "}";
  sendJson(200, json);
}

void handleStatusApi() {
  sendJson(200, buildStatusJson());
}

String jsonBody() {
  return server.hasArg("plain") ? server.arg("plain") : "";
}

String jsonValue(const String& body, const String& key) {
  String quotedKey = "\"" + key + "\"";
  int keyIndex = body.indexOf(quotedKey);
  if (keyIndex < 0) return "";

  int colonIndex = body.indexOf(':', keyIndex + quotedKey.length());
  if (colonIndex < 0) return "";

  int valueStart = colonIndex + 1;
  while (valueStart < (int)body.length() && isspace(body.charAt(valueStart))) {
    valueStart++;
  }

  if (valueStart >= (int)body.length()) return "";

  if (body.charAt(valueStart) == '"') {
    int valueEnd = body.indexOf('"', valueStart + 1);
    if (valueEnd < 0) return "";
    return body.substring(valueStart + 1, valueEnd);
  }

  int valueEnd = valueStart;
  while (valueEnd < (int)body.length() && body.charAt(valueEnd) != ',' && body.charAt(valueEnd) != '}') {
    valueEnd++;
  }

  String value = body.substring(valueStart, valueEnd);
  value.trim();
  return value;
}

String requestValue(const String& key) {
  if (server.hasArg(key)) return server.arg(key);
  return jsonValue(jsonBody(), key);
}

bool requestHasValue(const String& key) {
  if (server.hasArg(key)) return true;
  return jsonValue(jsonBody(), key).length() > 0;
}

bool parseSwitchState(const String& value) {
  String state = value;
  state.toLowerCase();
  return state == "1" || state == "on" || state == "true" || state == "open" || state == "unlock";
}

void handleLightApi() {
  String name = requestValue("name");
  String stateValue = requestValue("state");

  if (name.length() == 0 || stateValue.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing name or state\"}");
    return;
  }

  bool on = parseSwitchState(stateValue);
  if (name == "bedroom1" && requestHasValue("manual")) {
    bedroom1AutoMode = false;
  }

  bool ok = setLightByName(name, on);

  if (!ok && name == "bedroom1" && bedroom1AutoMode) {
    sendJson(409, "{\"ok\":false,\"error\":\"Bedroom 1 is in AUTO mode\"}");
    return;
  }

  if (ok) {
    Serial.print("Web light command: ");
    Serial.print(name);
    Serial.print(" -> ");
    Serial.println(on ? "ON" : "OFF");
  }

  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Unknown light\"}");
}

void handleLivingAllApi() {
  String stateValue = requestValue("state");

  if (stateValue.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing state\"}");
    return;
  }

  bool on = parseSwitchState(stateValue);
  living1Light = on;
  living2Light = on;
  writeRelay(LIVING1_LIGHT_PIN, living1Light);
  writeRelay(LIVING2_LIGHT_PIN, living2Light);
  sendJson(200, "{\"ok\":true}");
}

void handleLightTestApi() {
  Serial.println("Web LED self-test started.");
  startupLightSelfTest();
  sendJson(200, "{\"ok\":true,\"message\":\"LED self-test complete\"}");
}

void handleDoorApi() {
  String state = requestValue("state");

  if (state.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing state\"}");
    return;
  }

  state.toLowerCase();

  if (state == "lock") {
    lockDoor(true);
    sendJson(200, "{\"ok\":true}");
  } else if (state == "unlock") {
    lastNfcStatus = "Unlocked From Web";
    unlockDoor("web dashboard");
    sendJson(200, "{\"ok\":true}");
  } else {
    sendJson(400, "{\"ok\":false,\"error\":\"Use state=lock or state=unlock\"}");
  }
}

void handleGarageApi() {
  String state = requestValue("state");

  if (state.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing state\"}");
    return;
  }

  state.toLowerCase();

  if (state == "open") {
    openGarageDoor("web dashboard");
    sendJson(200, "{\"ok\":true}");
  } else if (state == "close") {
    closeGarageDoor(true);
    sendJson(200, "{\"ok\":true}");
  } else if (state == "toggle") {
    toggleGarageDoor("web dashboard");
    sendJson(200, "{\"ok\":true}");
  } else {
    sendJson(400, "{\"ok\":false,\"error\":\"Use state=open, state=close, or state=toggle\"}");
  }
}

void handleBedroom1ModeApi() {
  String mode = requestValue("mode");

  if (mode.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing mode\"}");
    return;
  }

  mode.toUpperCase();

  if (mode == "AUTO") {
    bedroom1AutoMode = true;
    bedroom1AutoReturnPending = false;
    updateBedroomLight();
    sendJson(200, "{\"ok\":true}");
  } else if (mode == "MANUAL") {
    bedroom1AutoMode = false;
    bedroom1AutoReturnPending = false;
    sendJson(200, "{\"ok\":true}");
  } else {
    sendJson(400, "{\"ok\":false,\"error\":\"Use mode=AUTO or mode=MANUAL\"}");
  }
}

void handleBedroom1AcApi() {
  String mode = requestValue("mode");
  String state = requestValue("state");

  if (mode.length() == 0 && state.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing state or mode\"}");
    return;
  }

  mode.toUpperCase();
  state.toLowerCase();

  if (mode == "AUTO" || state == "auto") {
    bedroom1AcAutoMode = true;
    updateBedroom1Ac();
    sendJson(200, "{\"ok\":true}");
    return;
  }

  if (mode == "MANUAL") {
    bedroom1AcAutoMode = false;
    if (state.length() == 0) {
      sendJson(200, "{\"ok\":true}");
      return;
    }
  }

  if (state.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Use state=on, state=off, or state=auto\"}");
    return;
  }

  bedroom1AcAutoMode = false;
  bedroom1Ac = parseSwitchState(state);
  writeRelay(BEDROOM1_AC_PIN, bedroom1Ac);
  Serial.print("Web Bedroom 1 AC command -> ");
  Serial.println(bedroom1Ac ? "ON" : "OFF");
  sendJson(200, "{\"ok\":true}");
}

void handleNotFound() {
  sendJson(404, "{\"ok\":false,\"error\":\"Endpoint not found\"}");
}

void setupWebServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatusApi);
  server.on("/api/light", HTTP_GET, handleLightApi);
  server.on("/api/light-test", HTTP_GET, handleLightTestApi);
  server.on("/api/living-all", HTTP_GET, handleLivingAllApi);
  server.on("/api/door", HTTP_GET, handleDoorApi);
  server.on("/api/garage", HTTP_GET, handleGarageApi);
  server.on("/api/bedroom1-mode", HTTP_GET, handleBedroom1ModeApi);
  server.on("/api/bedroom1-ac", HTTP_GET, handleBedroom1AcApi);
  server.on("/api/light", HTTP_POST, handleLightApi);
  server.on("/api/living-all", HTTP_POST, handleLivingAllApi);
  server.on("/api/door", HTTP_POST, handleDoorApi);
  server.on("/api/garage", HTTP_POST, handleGarageApi);
  server.on("/api/bedroom1-mode", HTTP_POST, handleBedroom1ModeApi);
  server.on("/api/bedroom1-ac", HTTP_POST, handleBedroom1AcApi);
  server.on("/api/status", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/light", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/light-test", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/living-all", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/door", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/garage", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/bedroom1-mode", HTTP_OPTIONS, handleCorsOptions);
  server.on("/api/bedroom1-ac", HTTP_OPTIONS, handleCorsOptions);
  server.onNotFound(handleNotFound);
  server.begin();
  Serial.println("ESP32 web server started");
}



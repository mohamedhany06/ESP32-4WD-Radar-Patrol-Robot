#define BLYNK_TEMPLATE_ID "YOUR_TEMPLATE_ID"
#define BLYNK_TEMPLATE_NAME "YOUR_TEMPLATE_NAME"
#define BLYNK_AUTH_TOKEN "YOUR_BLYNK_AUTH_TOKEN"

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <SPI.h>
#include <LiquidCrystal_I2C.h>
#include <MFRC522.h>
#include <BlynkSimpleEsp32.h>

// =====================================
// WIFI SETTINGS
// =====================================

// Local Wi-Fi Access Point (Car Network)
const char* AP_NAME = "ESP32_CAR";
const char* AP_PASSWORD = "YOUR_AP_PASSWORD";

// Mobile Hotspot / Router (for Blynk Cloud)
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

WebServer server(80);
BlynkTimer blynkTimer;

unsigned long lastBlynkReconnect = 0;

// =====================================
// LCD
// =====================================
LiquidCrystal_I2C lcd(0x27, 16, 2);

// =====================================
// PINS
// =====================================
#define RED_LED    16
#define YELLOW_LED 12
#define GREEN_LED  19

#define TRIG_PIN 14
#define ECHO_PIN 34
#define PIR_PIN  35
#define LDR_PIN  36

#define BUZZER_PIN 23
#define SERVO_PIN  13

#define RFID_SS  4
#define RFID_RST 15

#define ENA 25
#define IN1 27
#define IN2 26
#define IN3 21
#define IN4 22

// =====================================
// PWM
// =====================================
const int MOTOR_CHANNEL  = 2;
const int SERVO_CHANNEL  = 4;
const int BUZZER_CHANNEL = 6;

void pwmSetup(int pin, int channel, int freq, int bits) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttachChannel(pin, freq, bits, channel);
#else
  ledcSetup(channel, freq, bits);
  ledcAttachPin(pin, channel);
#endif
}

void pwmWrite(int pin, int channel, uint32_t duty) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(pin, duty);
#else
  ledcWrite(channel, duty);
#endif
}

// =====================================
// SERVO
// =====================================
const unsigned long SERVO_INTERVAL = 40;

int servoAngle = 0;
int servoDirection = 1;
unsigned long servoMoveTimer = 0;

void setServoAngle(int angle) {
  uint32_t pulseUs = map(angle, 0, 180, 600, 2300);
  pwmWrite(SERVO_PIN, SERVO_CHANNEL,
           pulseUs * 65535UL / 20000UL);
}

void updateServo() {
  if (millis() - servoMoveTimer < SERVO_INTERVAL) return;

  servoMoveTimer = millis();
  servoAngle += servoDirection;

  if (servoAngle >= 180) {
    servoAngle = 180;
    servoDirection = -1;
  }

  if (servoAngle <= 0) {
    servoAngle = 0;
    servoDirection = 1;
  }

  setServoAngle(servoAngle);
}

// =====================================
// BUZZER
// =====================================
const bool PASSIVE_BUZZER = false;

void setBuzzer(bool on) {
  if (PASSIVE_BUZZER) {
    pwmWrite(BUZZER_PIN, BUZZER_CHANNEL, on ? 128 : 0);
  } else {
    digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  }
}

// =====================================
// RFID
// =====================================
MFRC522 rfid(RFID_SS, RFID_RST);

// =====================================
// VARIABLES
// =====================================
const int MOTOR_SPEED = 180;
const int NEAR_DISTANCE = 15;
const int MID_DISTANCE = 40;

int distanceCM = 400;
int lightValue = 0;
int motionValue = 0;

unsigned long lightSensorTimer = 0;
unsigned long lcdTimer = 0;
unsigned long lastCommand = 0;
unsigned long cardTimer = 0;
unsigned long rfidCheckTimer = 0;

bool remoteMoving = false;
bool showCard = false;

String lastCard = "";

// =====================================
// ULTRASONIC
// =====================================
volatile unsigned long echoRiseTime = 0;
volatile unsigned long echoDuration = 0;
volatile bool echoReady = false;

void IRAM_ATTR echoISR() {
  if (digitalRead(ECHO_PIN) == HIGH) {
    echoRiseTime = micros();
  } else if (echoRiseTime != 0) {
    echoDuration = micros() - echoRiseTime;
    echoRiseTime = 0;
    echoReady = true;
  }
}

void updateUltrasonic() {
  static unsigned long lastTrigger = 0;

  if (millis() - lastTrigger < 150) return;
  lastTrigger = millis();

  int d = 400;

  if (echoReady) {
    d = (int)(echoDuration * 0.0343 / 2.0);
    if (d <= 0 || d > 400) d = 400;
  }

  distanceCM = d;
  echoReady = false;

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
}

// =====================================
// RFID SOUND
// =====================================
bool rfidSoundActive = false;
unsigned long rfidSoundStart = 0;

void playRFIDSuccess() {
  rfidSoundActive = true;
  rfidSoundStart = millis();
  setBuzzer(true);
}

void updateRFIDSound() {
  if (!rfidSoundActive) return;

  unsigned long t = millis() - rfidSoundStart;

  if (t >= 300) {
    setBuzzer(false);
    rfidSoundActive = false;
    return;
  }

  setBuzzer(t < 100 || t >= 200);
}

// =====================================
// MOTOR CONTROL
// =====================================
void stopMotors() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);

  pwmWrite(ENA, MOTOR_CHANNEL, 0);

  remoteMoving = false;
}

void drive(int leftSpeed, int rightSpeed) {
  leftSpeed = constrain(leftSpeed, -255, 255);
  rightSpeed = constrain(rightSpeed, -255, 255);

  digitalWrite(IN1, leftSpeed > 0);
  digitalWrite(IN2, leftSpeed < 0);

  digitalWrite(IN3, rightSpeed > 0);
  digitalWrite(IN4, rightSpeed < 0);

  // ENB is enabled by its jumper
  pwmWrite(ENA, MOTOR_CHANNEL, abs(leftSpeed));
}

void moveForward() {
  drive(MOTOR_SPEED, MOTOR_SPEED);
}

void moveBackward() {
  drive(-MOTOR_SPEED, -MOTOR_SPEED);
}

void turnLeft() {
  drive(-MOTOR_SPEED, MOTOR_SPEED);
}

void turnRight() {
  drive(MOTOR_SPEED, -MOTOR_SPEED);
}

// =====================================
// BLYNK BUTTONS
// V3 = Forward
// V4 = Backward
// V5 = Left
// V6 = Right
// V7 = Stop
// =====================================

BLYNK_WRITE(V3) {
  int value = param.asInt();

  if (value == 1) {
    remoteMoving = false;
    moveForward();
  } else {
    stopMotors();
  }
}

BLYNK_WRITE(V4) {
  int value = param.asInt();

  if (value == 1) {
    remoteMoving = false;
    moveBackward();
  } else {
    stopMotors();
  }
}

BLYNK_WRITE(V5) {
  int value = param.asInt();

  if (value == 1) {
    remoteMoving = false;
    turnLeft();
  } else {
    stopMotors();
  }
}

BLYNK_WRITE(V6) {
  int value = param.asInt();

  if (value == 1) {
    remoteMoving = false;
    turnRight();
  } else {
    stopMotors();
  }
}

BLYNK_WRITE(V7) {
  int value = param.asInt();

  if (value == 1) {
    stopMotors();
  }
}

// =====================================
// SEND SENSOR DATA TO BLYNK
// =====================================
void sendBlynkData() {
  if (!Blynk.connected()) return;

  Blynk.virtualWrite(V0, distanceCM);
  Blynk.virtualWrite(V1, lightValue);
  Blynk.virtualWrite(V2, motionValue);
}

// =====================================
// WIFI CONTROL PAGE
// =====================================
const char MAIN_page[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 CAR</title>
<style>
body { background:#101827; color:white; font-family:Arial; text-align:center; padding:12px; }
.data { display:grid; grid-template-columns:1fr 1fr; gap:8px; max-width:350px; margin:12px auto; }
.box { background:#1b2739; border-radius:14px; padding:10px; font-size:14px; }
.box b { display:block; font-size:24px; margin-top:4px; }
.wide { grid-column:span 2; }
.controller { display:grid; grid-template-columns:repeat(3,1fr); gap:12px; max-width:350px; margin:18px auto; }
button { height:80px; border:none; border-radius:18px; background:#26364d; color:white; font-size:28px; font-weight:bold; touch-action:none; user-select:none; }
button:active { background:#1685df; }
.stop { background:#c62828; font-size:20px; }
#status { color:#64e6a0; }
</style>
</head>
<body>
<h2>ESP32 CAR</h2>

<div class="data" dir="rtl">
  <div class="box">المسافة<b id="d">-</b></div>
  <div class="box">اللمبة<b id="led">-</b></div>
  <div class="box">الإضاءة<b id="l">-</b></div>
  <div class="box">الحركة (PIR)<b id="m">-</b></div>
  <div class="box wide">زاوية السيرفو<b id="a">-</b></div>
  <div class="box wide">آخر كارت RFID<b id="card" dir="ltr">-</b></div>
</div>

<div class="controller">
  <div></div><button data-dir="F">⬆️</button><div></div>
  <button data-dir="L">⬅️</button>
  <button class="stop" id="stop">STOP</button>
  <button data-dir="R">➡️</button>
  <div></div><button data-dir="B">⬇️</button><div></div>
</div>

<div id="status">Ready</div>

<script>
let direction = null;
let timer = null;

function show(id, text) {
  document.getElementById(id).innerText = text;
}

function send(d) {
  fetch('/move?dir=' + d).catch(() => show('status', 'Connection Lost'));
}

function stopCar() {
  direction = null;

  if (timer) {
    clearInterval(timer);
    timer = null;
  }

  send('S');
  show('status', 'STOPPED');
}

function startMove(d) {
  if (direction === d) return;

  direction = d;

  if (timer) clearInterval(timer);

  send(d);
  timer = setInterval(() => {
    if (direction === d) send(d);
  }, 200);

  show('status', 'MOVING: ' + d);
}

document.querySelectorAll('[data-dir]').forEach(btn => {
  btn.addEventListener('pointerdown', e => {
    e.preventDefault();
    btn.setPointerCapture(e.pointerId);
    startMove(btn.dataset.dir);
  });

  btn.addEventListener('pointerup', stopCar);
  btn.addEventListener('pointercancel', stopCar);
  btn.addEventListener('lostpointercapture', stopCar);
});

document.getElementById('stop').addEventListener('pointerdown', stopCar);
window.addEventListener('blur', stopCar);

document.addEventListener('visibilitychange', () => {
  if (document.hidden) stopCar();
});

function readData() {
  fetch('/data')
    .then(r => r.json())
    .then(x => {
      show('d', x.d >= 400 ? '---' : x.d + ' cm');
      show('led', x.d <= 15 ? '🔴' : x.d <= 40 ? '🟡' : '🟢');
      show('l', x.l);
      show('m', x.m ? 'فيه حركة' : 'مفيش');
      show('a', x.a + '°');
      show('card', x.card || '-');
    })
    .catch(() => show('status', 'Connection Lost'))
    .finally(() => setTimeout(readData, 400));
}

readData();
</script>
</body>
</html>
)rawliteral";

// =====================================
// WIFI SERVER
// =====================================
void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", MAIN_page);
}

void handleData() {
  String json = "{\"d\":" + String(distanceCM) +
                ",\"l\":" + String(lightValue) +
                ",\"m\":" + String(motionValue) +
                ",\"a\":" + String(servoAngle) +
                ",\"card\":\"" + lastCard + "\"}";

  server.send(200, "application/json", json);
}

void handleMove() {
  if (!server.hasArg("dir")) {
    server.send(400, "text/plain", "Missing direction");
    return;
  }

  String dir = server.arg("dir");

  if (dir == "F") moveForward();
  else if (dir == "B") moveBackward();
  else if (dir == "L") turnLeft();
  else if (dir == "R") turnRight();
  else if (dir == "S") {
    stopMotors();
    server.send(200, "text/plain", "STOP");
    return;
  }
  else {
    server.send(400, "text/plain", "Invalid direction");
    return;
  }

  remoteMoving = true;
  lastCommand = millis();

  server.send(200, "text/plain", "OK");
}

// =====================================
// WIFI START
// =====================================
void startWiFi() {

  // AP + STA: local network and internet together
  WiFi.mode(WIFI_AP_STA);

  // Start the car's local network
  WiFi.softAP(AP_NAME, AP_PASSWORD);

  Serial.println("Local WiFi started");
  Serial.print("Car AP IP: ");
  Serial.println(WiFi.softAPIP());

  // Connect to mobile hotspot
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to mobile hotspot");

  unsigned long startAttempt = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startAttempt < 12000) {
    delay(300);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Hotspot connected!");
    Serial.print("Internet IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Hotspot not connected yet.");
    Serial.println("ESP32 will keep trying.");
  }

  // Local web control
  server.on("/", handleRoot);
  server.on("/move", handleMove);
  server.on("/data", handleData);
  server.begin();

  Serial.println("Local web server started");
}

// =====================================
// BLYNK CONNECTION
// =====================================
void startBlynk() {
  Blynk.config(BLYNK_AUTH_TOKEN);

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Connecting to Blynk...");
    Blynk.connect(1000);
  }

  blynkTimer.setInterval(1000L, sendBlynkData);
}

void checkBlynkConnection() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (Blynk.connected()) return;

  if (millis() - lastBlynkReconnect >= 5000) {
    lastBlynkReconnect = millis();

    Serial.println("Reconnecting to Blynk...");
    Blynk.connect(100);
  }
}

// =====================================
// MOTOR SAFETY
// =====================================
void checkMotorTimeout() {
  if (remoteMoving && millis() - lastCommand > 600) {
    stopMotors();
    Serial.println("Safety Stop");
  }
}

// =====================================
// LEDs
// =====================================
void updateLEDs() {
  digitalWrite(RED_LED, distanceCM <= NEAR_DISTANCE);

  digitalWrite(YELLOW_LED,
    distanceCM > NEAR_DISTANCE &&
    distanceCM <= MID_DISTANCE);

  digitalWrite(GREEN_LED, distanceCM > MID_DISTANCE);
}

// =====================================
// BUZZER BY DISTANCE
// =====================================
void updateBuzzer() {
  if (rfidSoundActive || showCard) return;

  static bool buzzerState = false;
  static unsigned long buzzerTimer = 0;

  if (distanceCM > MID_DISTANCE) {
    buzzerState = false;
    setBuzzer(false);
    return;
  }

  unsigned long interval =
    (distanceCM <= NEAR_DISTANCE) ? 120 : 500;

  if (millis() - buzzerTimer >= interval) {
    buzzerTimer = millis();
    buzzerState = !buzzerState;
    setBuzzer(buzzerState);
  }
}

// =====================================
// LCD
// =====================================
void updateLCD() {
  if (showCard) return;
  if (millis() - lcdTimer < 200) return;

  lcdTimer = millis();

  char text[24];
  char line[17];

  if (distanceCM >= 400) {
    snprintf(text, sizeof(text), "D:---cm L:%d", lightValue);
  } else {
    snprintf(text, sizeof(text), "D:%dcm L:%d", distanceCM, lightValue);
  }

  snprintf(line, sizeof(line), "%-16.16s", text);
  lcd.setCursor(0, 0);
  lcd.print(line);

  snprintf(text, sizeof(text), "PIR:%s A:%03d",
           motionValue ? "YES" : "NO ", servoAngle);

  snprintf(line, sizeof(line), "%-16.16s", text);
  lcd.setCursor(0, 1);
  lcd.print(line);
}

// =====================================
// RFID
// =====================================
void checkRFID() {
  if (millis() - rfidCheckTimer < 100) return;
  rfidCheckTimer = millis();

  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  lastCard = "";

  for (byte i = 0; i < rfid.uid.size; i++) {
    char hex[3];

    snprintf(hex, sizeof(hex), "%02X", rfid.uid.uidByte[i]);

    if (i > 0) lastCard += ":";
    lastCard += hex;
  }

  Serial.print("Card UID: ");
  Serial.println(lastCard);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("RFID DETECTED");

  lcd.setCursor(0, 1);
  lcd.print(lastCard.substring(0, 16));

  playRFIDSuccess();

  showCard = true;
  cardTimer = millis();

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

void checkRFIDVersion() {
  byte version = rfid.PCD_ReadRegister(MFRC522::VersionReg);

  Serial.print("RFID Version: 0x");
  Serial.println(version, HEX);

  if (version == 0x00 || version == 0xFF) {
    Serial.println("RFID ERROR: Check wiring and 3.3V power");
  } else {
    Serial.println("RFID reader communication OK");
  }
}

// =====================================
// STARTUP TEST
// =====================================
void testOutputs() {
  const int leds[] = {
    RED_LED, YELLOW_LED, GREEN_LED
  };

  for (int i = 0; i < 3; i++) {
    digitalWrite(leds[i], HIGH);
    delay(700);
    digitalWrite(leds[i], LOW);
  }

  setBuzzer(true);
  delay(200);
  setBuzzer(false);
}

// =====================================
// SETUP
// =====================================
void setup() {
  Serial.begin(115200);

  // Sensors
  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);

  pinMode(ECHO_PIN, INPUT);
  pinMode(PIR_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);

  attachInterrupt(
    digitalPinToInterrupt(ECHO_PIN),
    echoISR,
    CHANGE
  );

  // LEDs
  pinMode(RED_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);

  // Buzzer
  if (PASSIVE_BUZZER) {
    pwmSetup(BUZZER_PIN, BUZZER_CHANNEL, 2500, 8);
  } else {
    pinMode(BUZZER_PIN, OUTPUT);
  }

  setBuzzer(false);

  // Motors
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);

  pwmSetup(ENA, MOTOR_CHANNEL, 1000, 8);
  stopMotors();

  // LCD
  Wire.begin(32, 33);

  lcd.init();
  lcd.backlight();

  lcd.setCursor(0, 0);
  lcd.print("TESTING LEDS");

  testOutputs();

  // Servo
  pwmSetup(SERVO_PIN, SERVO_CHANNEL, 50, 16);
  setServoAngle(servoAngle);

  // RFID
  SPI.begin(18, 39, 2, RFID_SS);
  rfid.PCD_Init();

  delay(50);
  checkRFIDVersion();

  // WiFi: local AP + mobile hotspot
  startWiFi();

  // Blynk
  startBlynk();

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("ROBOT READY");

  lcd.setCursor(0, 1);
  lcd.print(WiFi.softAPIP());

  delay(2000);
}

// =====================================
// MAIN LOOP
// =====================================
void loop() {

  // Local web control
  server.handleClient();

  // Blynk connection and commands
  checkBlynkConnection();

  if (Blynk.connected()) {
    Blynk.run();
  }

  blynkTimer.run();

  // Existing robot functions
  checkMotorTimeout();
  updateServo();
  updateUltrasonic();

  if (millis() - lightSensorTimer >= 150) {
    lightSensorTimer = millis();

    lightValue = analogRead(LDR_PIN);
    motionValue = digitalRead(PIR_PIN);

    updateLEDs();

    Serial.print("Distance: ");
    Serial.print(distanceCM);
    Serial.print(" cm | Light: ");
    Serial.print(lightValue);
    Serial.print(" | Motion: ");
    Serial.println(motionValue);
  }

  checkRFID();
  updateRFIDSound();
  updateBuzzer();
  updateLCD();

  if (showCard && millis() - cardTimer >= 1500) {
    showCard = false;
    lcd.clear();
  }
}
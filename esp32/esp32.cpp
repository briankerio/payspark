/*
 * PaySpark: keypad, LCD and servo gate with M-Pesa STK push
 * ------------------------------------------------------------
 * Board:     ESP32 Dev Module
 * Libraries: Keypad (Mark Stanley, Alexander Brevig)
 *            LiquidCrystal I2C (Frank de Brabander)
 *            ArduinoJson (Benoit Blanchon)
 *            ESP32Servo (Kevin Harrington, John K. Bennett)
 *            Preferences, WiFi, HTTPClient (included with ESP32)
 * Baud rate: 115200
 *
 * Controls
 * ------------------------------------------------------------
 *   0-9       Add a digit to the current field
 *   #         Confirm phone number, then send the payment request
 *   *         Clear everything and start over
 *
 * Wiring: LCD 16x2 (I2C backpack, address 0x27)
 * ------------------------------------------------------------
 * | LCD Pin | ESP32 Pin                |
 * |---------|--------------------------|
 * | VCC     | 5V (or 3.3V if readable) |
 * | GND     | GND                      |
 * | SDA     | GPIO 21                  |
 * | SCL     | GPIO 22                  |
 *
 * With VCC at 5V, use a level shifter on SDA and SCL if the
 * backpack pulls them up to 5V. ESP32 pins are rated for 3.3V.
 *
 * Wiring: 3x4 Keypad (3 columns, 4 rows, 7 pins)
 * Count from the left, keys facing you, pins at the bottom.
 * ------------------------------------------------------------
 * | Position | Keypad Pin | Keys    | ESP32 GPIO |
 * |----------|------------|---------|------------|
 * | 1        | R1         | 1 2 3   | 14         |
 * | 2        | R2         | 4 5 6   | 27         |
 * | 3        | R3         | 7 8 9   | 26         |
 * | 4        | R4         | * 0 #   | 25         |
 * | 5        | C1         | 1 4 7 * | 33         |
 * | 6        | C2         | 2 5 8 0 | 32         |
 * | 7        | C3         | 3 6 9 # | 13         |
 *
 * This is the usual membrane keypad order. Other keypads may
 * differ, so test the keys. The keypad has no VCC or GND pin.
 *
 * Wiring: Servo (gate)
 * ------------------------------------------------------------
 * | Servo Wire               | Connect To                     |
 * |--------------------------|--------------------------------|
 * | Signal (orange / yellow) | GPIO 4                         |
 * | VCC (red)                | + of a separate 5V supply      |
 * | GND (brown / black)      | - of that supply AND ESP32 GND |
 *
 * Do not power the servo from the ESP32. The grounds must be
 * joined or the servo will jitter or not move.
 */

#include <Keypad.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <Preferences.h>
#include "secrets.h"

// =====================================
// WIFI CONFIGURATION
// =====================================

// WIFI_SSID and WIFI_PASSWORD come from secrets.h, which git ignores.
// Copy secrets.example.h to secrets.h and fill it in.
const char* ssid = WIFI_SSID;
const char* password = WIFI_PASSWORD;

// =====================================
// BACKEND CONFIGURATION
// =====================================

const char* api_stkpush = "http://192.168.1.148:5000/api/stkpush";
const char* api_status_base = "http://192.168.1.148:5000/api/stkpush/status/";

// =====================================
// LCD CONFIGURATION
// =====================================

LiquidCrystal_I2C lcd(0x27, 16, 2);

// =====================================
// 4x3 KEYPAD CONFIGURATION
// =====================================

const byte ROWS = 4;
const byte COLS = 3;

char keys[ROWS][COLS] = {
  {'1','2','3'},
  {'4','5','6'},
  {'7','8','9'},
  {'*','0','#'}
};

byte rowPins[ROWS] = {14, 27, 26, 25};
byte colPins[COLS] = {33, 32, 13};

Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// =====================================
// SERVO / GATE CONFIGURATION
// =====================================
// Drives a gate, turnstile, or pool-entry lock that unlocks automatically
// once a payment is confirmed SUCCESS. Powering the servo from the ESP32's
// own 5V pin can brown out the board under load, so feed it from a separate
// 5V supply and tie the grounds together (see README wiring notes).

Servo gateServo;
const int SERVO_PIN = 4;
const int SERVO_CLOSED_ANGLE = 0;
const int SERVO_OPEN_ANGLE = 90;
const unsigned long GATE_OPEN_DURATION_MS = 5000; // how long the gate stays unlocked

void openGate() {
  Serial.println("Payment confirmed - opening gate");
  gateServo.write(SERVO_OPEN_ANGLE);
  delay(GATE_OPEN_DURATION_MS);
  gateServo.write(SERVO_CLOSED_ANGLE);
  Serial.println("Gate closed");
}

// =====================================
// GLOBAL VARIABLES
// =====================================

String phone = "";
String amount = "";

bool enteringPhone = true;
bool waitingForPayment = false;

unsigned long lastPollTime = 0;
const unsigned long POLL_INTERVAL_MS = 3000;   // poll every 3 seconds
const unsigned long PAYMENT_TIMEOUT_MS = 90000; // free the keypad after 90 seconds
unsigned long paymentStartTime = 0;

// Every accepted request is remembered here until it has a final result, even
// after the 90 second wait ends. IDs are also saved to flash, so a restart
// does not lose a payment.
const int MAX_PENDING = 8;
const unsigned long LATE_POLL_INTERVAL_MS = 5000;  // check one late payment every 5 seconds
const unsigned long LATE_CHECK_LIMIT_MS = 600000;  // stop checking after 10 minutes
const unsigned long KEYPAD_IDLE_MS = 3000;         // do not interrupt someone typing

Preferences prefs;
String pendingIds[MAX_PENDING];
unsigned long pendingSince[MAX_PENDING];
int currentSlot = -1;   // the payment the customer is waiting for now
int nextLateSlot = 0;
unsigned long lastLatePollTime = 0;
unsigned long lastKeyTime = 0;

// Network timeouts
const int STK_TIMEOUT_MS = 30000;   // STK push can take longer than the 5 second default
const int POLL_TIMEOUT_MS = 5000;
const int LATE_TIMEOUT_MS = 2000;

// WiFi
const unsigned long WIFI_START_WAIT_MS = 15000;  // wait this long at startup
const unsigned long WIFI_RETRY_MS = 20000;       // then retry in the background
unsigned long lastWiFiAttempt = 0;
bool wifiWasConnected = false;

// =====================================
// DISPLAY FUNCTIONS
// =====================================

void showMessage(String line1, String line2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

void showPhone() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Phone:");
  lcd.setCursor(0, 1);
  lcd.print(phone);
}

void showAmount() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Amount:");
  lcd.setCursor(0, 1);
  lcd.print(amount);
}

void showStart() {
  showMessage("Enter Phone", WiFi.status() == WL_CONNECTED ? "" : "(No WiFi)");
}

// Redraws whatever the customer was typing.
void showCurrentEntry() {
  if (!enteringPhone) showAmount();
  else if (phone.length() > 0) showPhone();
  else showStart();
}

void resetAll() {
  phone = "";
  amount = "";
  enteringPhone = true;
  waitingForPayment = false;
  currentSlot = -1;
  lastPollTime = 0;
  paymentStartTime = 0;
  showStart();
}

// =====================================
// PENDING PAYMENTS
// =====================================

String pendingKey(int slot) {
  return "p" + String(slot);
}

void loadPending() {
  prefs.begin("payspark", false);
  for (int i = 0; i < MAX_PENDING; i++) {
    pendingIds[i] = prefs.getString(pendingKey(i).c_str(), "");
    pendingSince[i] = millis();
    if (pendingIds[i].length() > 0) {
      Serial.println("Unfinished payment from before restart: " + pendingIds[i]);
    }
  }
}

int freeSlot() {
  for (int i = 0; i < MAX_PENDING; i++) {
    if (pendingIds[i].length() == 0) return i;
  }
  return -1;
}

void savePending(int slot, const String& id) {
  pendingIds[slot] = id;
  pendingSince[slot] = millis();
  prefs.putString(pendingKey(slot).c_str(), id);
}

void clearPending(int slot) {
  pendingIds[slot] = "";
  prefs.remove(pendingKey(slot).c_str());
}

// =====================================
// WIFI CONNECTION
// =====================================

void startWiFi() {
  WiFi.disconnect();
  WiFi.begin(ssid, password);
  lastWiFiAttempt = millis();
}

// Waits up to WIFI_START_WAIT_MS, then carries on without WiFi.
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  startWiFi();
  showMessage("Connecting", "WiFi...");
  Serial.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED && millis() - lastWiFiAttempt < WIFI_START_WAIT_MS) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  wifiWasConnected = (WiFi.status() == WL_CONNECTED);
  if (wifiWasConnected) {
    Serial.print("WiFi Connected. IP Address: ");
    Serial.println(WiFi.localIP());
    showMessage("WiFi", "Connected");
  } else {
    Serial.println("No WiFi yet, retrying in the background");
    showMessage("No WiFi", "Still trying...");
  }
  delay(2000);
}

// Called from loop(): retries WiFi without blocking the keypad.
void maintainWiFi() {
  bool connected = (WiFi.status() == WL_CONNECTED);

  if (connected != wifiWasConnected) {
    wifiWasConnected = connected;
    lastWiFiAttempt = millis();
    Serial.println(connected ? "WiFi Connected" : "WiFi lost");
    if (!waitingForPayment && enteringPhone && phone.length() == 0) showStart();
  }

  if (!connected && millis() - lastWiFiAttempt > WIFI_RETRY_MS) {
    Serial.println("Retrying WiFi");
    startWiFi();
  }
}

// =====================================
// SEND STK PUSH
// =====================================

// The request may have reached M-Pesa but we have no ID to check it with,
// so the gate cannot open for it. Tell the customer not to approve it.
void showUnknownResult() {
  showMessage("No server reply", "Cancel on phone");
  delay(6000);
  resetAll();
}

void sendSTKPush() {
  if (WiFi.status() != WL_CONNECTED) {
    showMessage("No WiFi", "Try again soon");
    delay(2000);
    showAmount();  // keep what the customer typed
    return;
  }

  int slot = freeSlot();
  if (slot < 0) {
    showMessage("System busy", "Try again soon");
    delay(2000);
    showAmount();
    return;
  }

  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(STK_TIMEOUT_MS);
  http.begin(api_stkpush);
  http.addHeader("Content-Type", "application/json");

  DynamicJsonDocument doc(256);
  doc["phone"] = phone;
  doc["amount"] = amount.toInt();

  String requestBody;
  serializeJson(doc, requestBody);

  Serial.println("Sending STK Push");
  Serial.println(requestBody);

  showMessage("Sending STK", "Please wait...");

  int httpResponseCode = http.POST(requestBody);
  String response = httpResponseCode > 0 ? http.getString() : String("");
  http.end();

  Serial.print("STK response code: ");
  Serial.println(httpResponseCode);
  Serial.println(response);

  if (httpResponseCode == 200) {
    DynamicJsonDocument resDoc(1024);
    DeserializationError error = deserializeJson(resDoc, response);

    if (error) {
      showUnknownResult();
      return;
    }

    String id = resDoc["CheckoutRequestID"].as<String>();
    if (id == "null" || id.length() == 0) {
      showMessage("API Error");
      delay(2000);
      resetAll();
      return;
    }

    savePending(slot, id);
    currentSlot = slot;
    waitingForPayment = true;
    paymentStartTime = millis();
    lastPollTime = 0; // poll immediately on first loop
    showMessage("Check Phone", "& Pay");
  }
  else if (httpResponseCode <= -3 || httpResponseCode >= 500) {
    // Sent, but the reply was lost or the server failed part way
    showUnknownResult();
  }
  else {
    showMessage("Network Error");
    delay(2000);
    resetAll();
  }
}

// =====================================
// CHECK PAYMENT STATUS
// =====================================

// Returns the status from the backend, or "pending" if it is not known yet.
String fetchStatus(const String& id, int timeoutMs) {
  if (WiFi.status() != WL_CONNECTED) return "pending";

  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  http.begin(String(api_status_base) + id);

  int httpResponseCode = http.GET();
  String response = httpResponseCode > 0 ? http.getString() : String("");
  http.end();

  Serial.print("Poll status code: ");
  Serial.println(httpResponseCode);

  // 404 means it is not in the DB yet, so keep polling
  if (httpResponseCode != 200) return "pending";

  Serial.println("Poll response: " + response);

  DynamicJsonDocument doc(2048);
  DeserializationError error = deserializeJson(doc, response);
  if (error) {
    Serial.print("Status JSON error: ");
    Serial.println(error.c_str());
    return "pending";
  }
  return doc["status"].as<String>();
}

bool isFailedStatus(const String& status) {
  return status == "cancelled" || status == "wrong_pin" ||
         status == "insufficient_funds" || status == "timeout" ||
         status == "failure";
}

// Checks the payment the customer is waiting for.
void pollPaymentStatus() {
  String status = fetchStatus(pendingIds[currentSlot], POLL_TIMEOUT_MS);

  if (status == "success") {
    clearPending(currentSlot);  // clear first so it can never open twice
    showMessage("PAYMENT", "SUCCESS");
    openGate(); // unlock the gate/turnstile for GATE_OPEN_DURATION_MS
    resetAll();
    return;
  }

  if (!isFailedStatus(status)) return;  // still pending, keep polling

  clearPending(currentSlot);
  if (status == "cancelled")               showMessage("USER", "CANCELLED");
  else if (status == "wrong_pin")          showMessage("WRONG PIN");
  else if (status == "insufficient_funds") showMessage("INSUFFICIENT", "FUNDS");
  else if (status == "timeout")            showMessage("MPESA", "TIMEOUT");
  else                                     showMessage("PAYMENT", "FAILED");
  delay(3000);
  resetAll();
}

// Keeps checking payments that were not confirmed within 90 seconds.
// Checks one per call and waits until nobody is typing.
void pollLatePayments() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastKeyTime < KEYPAD_IDLE_MS) return;
  if (millis() - lastLatePollTime < LATE_POLL_INTERVAL_MS) return;

  for (int n = 0; n < MAX_PENDING; n++) {
    int slot = nextLateSlot;
    nextLateSlot = (nextLateSlot + 1) % MAX_PENDING;
    if (pendingIds[slot].length() == 0) continue;

    String id = pendingIds[slot];
    String status = fetchStatus(id, LATE_TIMEOUT_MS);
    lastLatePollTime = millis();

    if (status == "success") {
      clearPending(slot);
      Serial.println("Late payment confirmed: " + id);
      showMessage("LATE PAYMENT", "RECEIVED");
      openGate();
      showCurrentEntry();
    } else if (isFailedStatus(status)) {
      clearPending(slot);
    } else if (millis() - pendingSince[slot] > LATE_CHECK_LIMIT_MS) {
      Serial.println("UNRESOLVED payment, check M-Pesa records: " + id);
      clearPending(slot);
    }
    return;
  }
}

// =====================================
// SETUP
// =====================================

void setup() {
  Serial.begin(115200);

  lcd.init();
  lcd.backlight();

  gateServo.setPeriodHertz(50);
  gateServo.attach(SERVO_PIN, 500, 2400);
  gateServo.write(SERVO_CLOSED_ANGLE);

  showMessage("PaySpark", "Starting...");
  delay(2000);

  loadPending();
  connectWiFi();
  resetAll();
}

// =====================================
// MAIN LOOP
// =====================================

void loop() {

  maintainWiFi();

  // =====================================
  // PAYMENT POLLING
  // =====================================

  if (waitingForPayment) {

    // Stop making the customer wait, but keep checking in the background
    if (millis() - paymentStartTime > PAYMENT_TIMEOUT_MS) {
      Serial.println("Not confirmed yet, checking in the background");
      showMessage("Still checking", "Don't pay twice");
      delay(3000);
      showMessage("If you paid,", "please wait here");
      delay(3000);
      resetAll();
      return;
    }

    // Poll every POLL_INTERVAL_MS
    if (millis() - lastPollTime > POLL_INTERVAL_MS) {
      lastPollTime = millis();
      pollPaymentStatus();
    }

    return; // block keypad while waiting
  }

  pollLatePayments();

  // =====================================
  // READ KEYPAD
  // =====================================

  char key = keypad.getKey();

  if (key) {
    lastKeyTime = millis();
    Serial.print("Pressed: ");
    Serial.println(key);

    // RESET
    if (key == '*') {
      resetAll();
    }

    // NEXT STEP
    else if (key == '#') {

      // PHONE COMPLETE
      if (enteringPhone) {
        if (phone.length() < 10) {
          showMessage("Invalid Phone");
          delay(1500);
          showPhone();
          return;
        }
        enteringPhone = false;
        showAmount();
      }

      // SEND PAYMENT
      else {
        if (amount == "") {
          showMessage("Enter Amount");
          delay(1500);
          showAmount();
          return;
        }
        if (amount.toInt() <= 0) {
          showMessage("Invalid Amount", "Must be over 0");
          delay(1500);
          amount = "";
          showAmount();
          return;
        }
        sendSTKPush();
      }
    }

    // NUMBER ENTRY
    else {

      // PHONE ENTRY
      if (enteringPhone) {
        if (phone.length() < 13) {
          phone += key;
          showPhone();
        }
      }

      // AMOUNT ENTRY
      else {
        if (amount.length() < 6) {
          amount += key;
          showAmount();
        }
      }
    }
  }
}
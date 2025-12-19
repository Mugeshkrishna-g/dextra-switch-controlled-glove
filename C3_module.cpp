#include <Arduino.h>
#include <ESP32Servo.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#define SERVICE_UUID "12345678-1234-1234-1234-123456789abc"
#define CHARACTERISTIC_UUID "87654321-4321-4321-4321-cba987654321"

#define SERVO1_PIN 2
#define SERVO2_PIN 4
#define FSR_PIN 0 // Your original pin

Servo servo1;
Servo servo2;

// ==============================
// SERVO SPEED SETTINGS
// ==============================
const int STOP_PWM = 90;  
const int GRAB_PWM = 135; 
const int RELEASE_PWM = 45;  

// ==============================
// TIMINGS - YOUR CALIBRATED VALUES
// ==============================
const unsigned long EXTEND_TO_GRAB_MS = 7640; // full 6 cm pull
const unsigned long GRAB_TO_IDLE_MS = 5730; // 3/4
const unsigned long IDLE_TO_EXTEND_MS = 1910; // 1/4
const unsigned long IDLE_TO_GRAB_MS = 5730; // IDLE to GRAB (3 rotations worth)

// ==============================
// POSITION TRACKING (time-based)
// ==============================
unsigned long currentPositionTime = 0; // ms from EXTEND (0 = EXTEND, 7640 = GRAB)
const unsigned long EXTEND_TIME = 0;
const unsigned long IDLE_TIME = 1910;
const unsigned long GRAB_TIME = 7640;

// ==============================
// STATE ENUM
// ==============================
enum GloveState { EXTEND, IDLE, GRAB };
GloveState currentState = EXTEND;

// ==============================
// FORCE SENSOR CHECK
// ==============================
bool forceExceeded() {
  int raw = analogRead(FSR_PIN);
  float voltage = raw * (3.3 / 4095.0);
  
  // ALWAYS print force readings during movement
  Serial.print("FSR: ");
  Serial.print(voltage, 3);
  Serial.print("V (raw: ");
  Serial.print(raw);
  Serial.print(") | Threshold: 1.5V | ");
  Serial.println(voltage > 1.5 ? "EXCEEDED!" : "OK");
  
  return voltage > 1.5;
}

// ==============================
// ROTATE WITH TIME AND TRACK POSITION
// ==============================
unsigned long rotateForTime(int pwm, unsigned long targetTimeMs, bool isGrabbing) {
  if (forceExceeded()) {
    Serial.println("⚠ Force high → rotation cancelled");
    return 0; // no movement happened
  }

  servo1.write(pwm);
  servo2.write(180 - pwm);

  unsigned long startTime = millis();
  unsigned long elapsed = 0;
  bool forceStopped = false;
  
  while (elapsed < targetTimeMs) {
    if (forceExceeded()) {
      elapsed = millis() - startTime;
      forceStopped = true;
      Serial.println(""); // newline after FSR readings
      Serial.print("🚨 FORCE STOP after ");
      Serial.print(elapsed);
      Serial.print("ms of ");
      Serial.print(targetTimeMs);
      Serial.println("ms");
      break;
    }
    delay(5); // REDUCED from 10ms to 5ms for faster response
    elapsed = millis() - startTime;
  }

  servo1.write(STOP_PWM);
  servo2.write(STOP_PWM);

  // Update position based on actual movement
  if (isGrabbing) {
    currentPositionTime += elapsed;
  } else {
    if (currentPositionTime >= elapsed) {
      currentPositionTime -= elapsed;
    } else {
      currentPositionTime = 0; // prevent negative
    }
  }

  // Clamp to valid range
  if (currentPositionTime > GRAB_TIME) currentPositionTime = GRAB_TIME;
  if (currentPositionTime < EXTEND_TIME) currentPositionTime = EXTEND_TIME;

  Serial.print("Position now: ");
  Serial.print(currentPositionTime);
  Serial.print("ms ");
  Serial.println(forceStopped ? "(interrupted)" : "(complete)");

  return elapsed; // return actual time moved
}

// ==============================
// TRANSITION WITH REMAINING DISTANCE
// ==============================
void performTransition(GloveState target) {
  if (currentState == target) {
    Serial.println("Already at target");
    return;
  }

  unsigned long targetTime;
  switch(target) {
    case EXTEND: targetTime = EXTEND_TIME; break;
    case IDLE: targetTime = IDLE_TIME; break;
    case GRAB: targetTime = GRAB_TIME; break;
  }

  Serial.print("Transition: ");
  Serial.print(currentState == EXTEND ? "EXTEND" : currentState == IDLE ? "IDLE" : "GRAB");
  Serial.print(" -> ");
  Serial.println(target == EXTEND ? "EXTEND" : target == IDLE ? "IDLE" : "GRAB");
  Serial.print("Current pos: ");
  Serial.print(currentPositionTime);
  Serial.print("ms, Target: ");
  Serial.print(targetTime);
  Serial.println("ms");

  // Calculate remaining distance
  long distanceNeeded = targetTime - currentPositionTime;
  
  // SPECIAL CASE: IDLE to GRAB needs extra rotation
  if (currentState == IDLE && target == GRAB) {
    distanceNeeded = IDLE_TO_GRAB_MS; // Force 3 rotations
    Serial.println("** IDLE->GRAB: Using special timing **");
  }
  
  if (abs(distanceNeeded) < 50) { // within 50ms tolerance
    Serial.println("Already at position (within tolerance)");
    currentPositionTime = targetTime; // snap to exact position
    currentState = target;
    return;
  }

  bool isGrabbing = (distanceNeeded > 0);
  unsigned long timeToMove = abs(distanceNeeded);
  int pwm = isGrabbing ? GRAB_PWM : RELEASE_PWM;

  Serial.print("Direction: ");
  Serial.print(isGrabbing ? "GRAB (forward)" : "RELEASE (backward)");
  Serial.print(", Duration: ");
  Serial.print(timeToMove);
  Serial.println("ms");

  unsigned long actualMoved = rotateForTime(pwm, timeToMove, isGrabbing);
  
  // If movement completed fully, snap to target position to prevent drift
  if (actualMoved >= timeToMove - 50) {
    currentPositionTime = targetTime;
    Serial.println("✓ Reached target, position locked");
  }
  
  currentState = target;
}

// ==============================
// BLE CALLBACKS
// ==============================
class CommandCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) override {
    String value = pCharacteristic->getValue();
    if (value.length() == 0) return;

    Serial.print("BLE Command: ");
    Serial.println(value);

    if (forceExceeded()) {
      Serial.println("⚠ Force high → command ignored");
      return;
    }

    if (value == "GRAB") performTransition(GRAB);
    if (value == "IDLE") performTransition(IDLE);
    if (value == "EXTEND") performTransition(EXTEND);
  }
};

// ==============================
// SETUP
// ==============================
void setup() {
  Serial.begin(115200);
  delay(1000);

  servo1.attach(SERVO1_PIN, 500, 2400);
  servo2.attach(SERVO2_PIN, 500, 2400);

  servo1.write(STOP_PWM);
  servo2.write(STOP_PWM);

  currentPositionTime = EXTEND_TIME;
  currentState = EXTEND;

  BLEDevice::init("Dextra_C3");
  BLEServer *pServer = BLEDevice::createServer();
  BLEService *pService = pServer->createService(SERVICE_UUID);

  BLECharacteristic *pCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_UUID,
    BLECharacteristic::PROPERTY_READ |
    BLECharacteristic::PROPERTY_WRITE
  );

  pCharacteristic->setCallbacks(new CommandCallbacks());
  pCharacteristic->setValue("IDLE");

  pService->start();
  pServer->getAdvertising()->addServiceUUID(SERVICE_UUID);
  pServer->getAdvertising()->start();

  Serial.println("✓ BLE Ready - Position tracking active");
}

// ==============================
// LOOP
// ==============================
void loop() {
  if (forceExceeded()) {
    Serial.println("⚠ Force high while idle");
  }
  delay(20);
} // c3 mini code
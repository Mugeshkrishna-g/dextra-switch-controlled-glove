// ----------------------------
// BLE CLIENT – SWITCH READER
// ----------------------------

#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLERemoteCharacteristic.h>

// BLE UUIDs (unchanged)
#define SERVICE_UUID "12345678-1234-1234-1234-123456789abc"
#define CHARACTERISTIC_UUID "87654321-4321-4321-4321-cba987654321"

// YOUR SWITCH INPUT PINS
const int pinExtend = 4; // D4 - EXTEND
const int pinGrab = 5; // D5 - GRAB

BLEAdvertisedDevice* myDevice = nullptr;
BLERemoteCharacteristic* pRemoteCharacteristic = nullptr;
bool doConnect = false;
bool connected = false;
String lastState = "";

// ============================
// BLE Scan Callback
// ============================
class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice advertisedDevice) {
    if (advertisedDevice.haveServiceUUID() &&
        advertisedDevice.isAdvertisingService(BLEUUID(SERVICE_UUID))) {
      Serial.println("Found target server!");
      BLEDevice::getScan()->stop();
      myDevice = new BLEAdvertisedDevice(advertisedDevice);
      doConnect = true;
    }
  }
};

// ============================
// Connect to Server
// ============================
bool connectToServer() {
  Serial.print("Connecting to: ");
  Serial.println(myDevice->getAddress().toString().c_str());

  BLEClient* pClient = BLEDevice::createClient();
  if (!pClient->connect(myDevice)) {
    Serial.println("Failed to connect");
    return false;
  }

  Serial.println("Connected to server");

  BLERemoteService* pService = pClient->getService(SERVICE_UUID);
  if (!pService) {
    Serial.println("Service not found!");
    pClient->disconnect();
    return false;
  }

  pRemoteCharacteristic = pService->getCharacteristic(CHARACTERISTIC_UUID);
  if (!pRemoteCharacteristic) {
    Serial.println("Characteristic not found!");
    pClient->disconnect();
    return false;
  }

  Serial.println("✓ BLE Ready");
  connected = true;
  return true;
}

// ============================
// SETUP
// ============================
void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("\n=== DEXTRA FOOT SWITCH (WIRED MODE) ===");

  // enable internal pullups
  pinMode(pinExtend, INPUT_PULLUP);
  pinMode(pinGrab, INPUT_PULLUP);

  // initialize BLE
  BLEDevice::init("Dextra_Dev");
  BLEScan* scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
  scan->setInterval(1349);
  scan->setWindow(449);
  scan->setActiveScan(true);
  scan->start(0, nullptr);

  Serial.println("Scanning for server...");
}

// ============================
// LOOP
// ============================
void loop() {

  // connect to server if discovered
  if (doConnect && !connected) {
    if (connectToServer()) {
      Serial.println("✓ Connected to C3 hand module");
    } else {
      Serial.println("Retrying scan…");
      BLEDevice::getScan()->start(0, nullptr);
    }
    doConnect = false;
  }

  if (!connected) {
    delay(200);
    return;
  }

  // read inputs
  int g = digitalRead(pinGrab);
  int e = digitalRead(pinExtend);

  String state;

  if (g == LOW) { // GRAB position pressed
    state = "GRAB";
  }
  else if (e == LOW) { // EXTEND position pressed
    state = "EXTEND";
  }
  else { // centre position
    state = "IDLE";
  }

  // send BLE only if changed
  if (state != lastState) {
    Serial.print("Switch → ");
    Serial.println(state);

    pRemoteCharacteristic->writeValue(state);
    lastState = state;

    delay(120);
  }

  delay(40);
}
// dev code
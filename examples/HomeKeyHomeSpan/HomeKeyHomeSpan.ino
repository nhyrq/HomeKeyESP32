#include <HomeSpan.h>
#include <HomeKeyESP32.h>

// One HomeKeyESP32 object per ESP32 application.
PreferencesCredentialStore credentialStore;
HomeKeyESP32 homeKey(credentialStore);

SpanCharacteristic* currentState;
SpanCharacteristic* targetState;

struct LOCK : Service::LockMechanism {

  LOCK()
    : Service::LockMechanism() {
    currentState = new Characteristic::LockCurrentState(1);  // Initially locked
    targetState = new Characteristic::LockTargetState(1);    // Initial target: locked
  }

  boolean update() override {
    if (targetState->getNewVal() == 1) {
      Serial.println("[LOCK] LOCKED");
      currentState->setVal(1);
    } else if (targetState->getNewVal() == 0) {
      Serial.println("[LOCK] UNLOCKED");
      currentState->setVal(0);
    }
    return true;
  }
};

void setup() {
  Serial.begin(115200);
  delay(300);

  if (!credentialStore.begin()) {
    Serial.println("[HomeKey] Preferences store initialization failed.");
    return;
  }

  homeSpan.begin(Category::Locks, "HomeKey Reader");
  homeSpan.setControllerCallback(homeKey.setController());

  new SpanAccessory();
  new Service::AccessoryInformation();
  new Characteristic::Identify();
  new Characteristic::Manufacturer("HomeKeyESP32");
  new Characteristic::Model("ESP32 + PN532");
  new Characteristic::Name("HomeKey Reader");
  homeKey.setCardFinish(Tan);  // Other choices: Gold, Silver, Black
  new LOCK();
  homeKey.addNFCAccessService();
  homeKey.config(HomeKeyPins{ 18, 19, 23, 5 }, 500, true);

  homeKey.onReaderReady([]() {
    Serial.println("[NFC] PN532 ready.");
  });

  homeKey.onTagDetected([](const uint8_t*, size_t uidLength) {
    Serial.printf("[NFC] Type-A target detected (UID length %u).\n",
                  static_cast<unsigned>(uidLength));
  });

  homeKey.onAuthenticated([](const ddk::AuthOutcome&) {
    Serial.println("Apple HomeKey credential authenticated.");
    targetState->setVal(0);
    Serial.println("[LOCK] UNLOCKED");
    currentState->setVal(0);
  });

  homeKey.onAuthenticationFailed([](const ddk::AuthOutcome& result) {
    Serial.printf("HomeKey authentication failed (reason %u).\n",
                  static_cast<unsigned>(result.reason));
  });

  homeKey.onError([](HomeKeyError error, const char* message) {
    Serial.printf("HomeKey error %u: %s\n",
                  static_cast<unsigned>(error), message ? message : "unknown");
  });
  if (!homeKey.begin()) {
    Serial.println("[NFC] HomeKey reader initialization failed; see errors above.");
  }
}

void loop() {
  homeSpan.poll();  // Service HomeKit and restore/process paired controllers.
  homeKey.loop();   // NFC polling + internal issuer/controller reconciliation.
  delay(1);
}

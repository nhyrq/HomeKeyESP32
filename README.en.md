# HomeKeyESP32

**Apple HomeKey NFC authentication for ESP32 Arduino projects**

Author: **Leo Yuan (袁睿强)**

Version: **1.0.0**

**中文版 / Chinese version:** [README.md](https://my.feishu.cn/file/XSw6bC4VOo5RrNxKAe9cjUc5ngb)

HomeKeyESP32 is an Apple HomeKey port and wrapper for Arduino-ESP32. It brings NFC reading, HomeKey authentication, credential storage and the HomeKit NFCAccess service together into one Arduino API, so you can add real Apple HomeKey authentication to your own ESP32 project without entering the ESP-IDF / CMake workflow.

The protocol engine comes from [HomeKey-ESP32](https://github.com/rednblkx/HomeKey-ESP32) and [DigitalDoorKey](https://github.com/rednblkx/DigitalDoorKey). The PN532 SPI transport is the SPI subset of Seeed-Studio/PN532 1.1.0, bundled inside the library. The HomeKit layer is HomeSpan.

> **Project status**: 1.0.0 is the release version number. Real HomeKey taps from both iPhone and Apple Watch were verified on hardware during development. On top of that, 1.0.0 cleans up the public interface (single-instance protection, one-shot configuration, controller sync folded into the library), so a clean build and a hardware re-test with the final sources are still recommended before publishing. This is a development-board project and does not include real motors, lock drivers or mechanical safety logic.

---

## Contents

1. [Getting Started](#1-getting-started)
2. [About This Project](#2-about-this-project)
3. [How It Works](#3-how-it-works)
4. [Troubleshooting](#4-troubleshooting)
5. [License and Attribution](#5-license-and-attribution)
6. [Credits](#6-credits)
7. [Feedback and Release Info](#7-feedback-and-release-info)

---

# 1. Getting Started

This section only covers installing the library and running the example. You do not need to understand the HomeKey protocol first.

## 1.1 Hardware

The combination used for development and testing:

| Item | Configuration |
| --- | --- |
| Board | ESP32 Dev Module |
| NFC reader | PN532 in SPI mode |
| NFC protocol | ISO/IEC 14443 Type A, plus the ECP and APDU exchange Apple HomeKey requires |
| HomeKit framework | HomeSpan |
| Credential storage | ESP32 Preferences (NVS) |

### PN532 to ESP32 wiring

The example uses these default SPI pins. All of them can be changed through the API:

| PN532 | ESP32 GPIO |
| --- | ---: |
| SCK | 18 |
| MISO | 19 |
| MOSI | 23 |
| SS / CS | 5 |
| GND | GND |
| VCC | Per module spec (3V3 on most modules) |
| RSTPD_N (optional) | Leave unconnected; `reset = -1` in code |

[Insert PN532 to ESP32 wiring diagram here]

Before wiring, confirm two things: **the DIP / selector switches on the module are set to SPI mode**, and **the CS pin matches `ss` in `HomeKeyPins`**. Supply voltage, logic levels and DIP definitions differ between PN532 modules, so follow the module's own documentation.

## 1.2 Software Environment

Verified software combination:

- Arduino-ESP32 Core: **3.3.10** (bundles ESP-IDF 5.5.4, mbedTLS 3.6.5, libsodium 1.0.21)
- HomeSpan: **2.1.8**
- Board: **ESP32 Dev Module**
- PN532 driver: **bundled** (`src/third_party/SeeedPN532/`, no separate PN532 library needed)

There are only two dependencies:

1. Install the ESP32 platform (Arduino-ESP32 Core 3.x) from Boards Manager.
2. Install HomeSpan from Library Manager.

This project does **not** require ESP-IDF, CMake or idf.py, and does **not** require installing the Seeed PN532 or Adafruit PN532 library — the SPI transport ships with the library. TinyCBOR, libsodium and mbedTLS are provided by the ESP32 Arduino core and are not copied into this library.

### Installing the library

Option 1 (recommended): Arduino IDE → Sketch → Include Library → Add .ZIP Library, select `HomeKeyESP32-x.x.x.zip`.

Option 2: drop the extracted `HomeKeyESP32` folder into Arduino's `libraries` directory and restart the Arduino IDE.

The name, version and dependencies declared in `library.properties` are authoritative for the release package.

## 1.3 Library Layout

```
HomeKeyESP32/
├── examples/
│   ├── HomeKeyHomeSpan/        # Full HomeKit + HomeKey example (main example)
│   └── PN532Diagnostic/        # PN532 hardware diagnostic, no HomeKey auth
├── src/
│   ├── HomeKeyESP32.h / .cpp   # Public class, configuration, callbacks
│   ├── PreferencesCredentialStore.h / .cpp
│   ├── homespan/               # NFCAccess service, Wallet HardwareFinish
│   ├── nfc/                    # HomeKeyPN532 adapter, TagRemovalGuard
│   ├── third_party/SeeedPN532/ # Bundled SPI transport subset (BSD-3-Clause)
│   ├── homekey/ auth/ session/ transport/ crypto/ utils/
│   └── ddk/                    # CredentialStore / Session / Profile interfaces
├── library.properties
├── LICENSE
├── LICENSE-DigitalDoorKey
├── LICENSE-HomeSpan-reference
├── LICENSE-Seeed-PN532
└── THIRD_PARTY_NOTICES.md
```

## 1.4 Minimal Sketch

Create a new Arduino sketch and paste the code below (identical to `examples/HomeKeyHomeSpan`). It uses a virtual HomeKit `LockMechanism`: Home App lock/unlock requests update the state, and a successful HomeKey tap sets the virtual lock to unlocked.

```cpp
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
```

[Insert Arduino IDE build and serial output screenshot here]

The call order has a few hard requirements:

- `credentialStore.begin()` must run before `homeKey.addNFCAccessService()` and `homeKey.begin()`.
- `homeKey.setCardFinish(...)` must directly follow the creation of `Service::AccessoryInformation()`, because it attaches the HardwareFinish characteristic to that service.
- `homeKey.setController()` can only be called after `homeSpan.begin()`.
- Only one `HomeKeyESP32` instance is allowed per application; extra instances report `MultipleInstances` during `begin()`.

## 1.5 Adding the Accessory to Apple Home

1. Build and upload the sketch.
2. Open the Serial Monitor at `115200`.
3. Confirm you see `PN532 ready` and `Reader Key present; GID bytes=8`.
4. Pair the accessory with Apple Home using HomeSpan's normal flow (first boot shows `DEVICE NOT YET PAIRED`).
5. Add a home key (HomeKey) to the accessory in Apple Home, and wait for `Paired controller issuer records: 1`.
6. Bring an iPhone or Apple Watch close to the PN532 antenna and watch the callbacks and serial output.

[Insert Apple Home pairing screenshot here]
[Insert Apple Home "add home key" / Wallet screenshot here]
[Insert photo of an iPhone or Apple Watch near the PN532 here]

To confirm credentials were actually provisioned, look for this line:

```
[HomeKey] Reader Key: present; GID bytes: 8; sub-ID bytes: 8; issuers: 1; endpoints: 1
```

`GID bytes: 0` means the Reader Key has not been written yet; the library deliberately pauses ECP polling in that state, so a phone held to the reader produces no reaction. That is intended behavior, not a hardware failure.

Apple Home's UI and steps vary by iOS / watchOS version; follow what your device shows.

## 1.6 Common API

Main entry points from `HomeKeyESP32.h`:

| API | Purpose |
| --- | --- |
| `PreferencesCredentialStore credentialStore` | Create the Preferences credential store |
| `credentialStore.begin("homekey")` | Initialize storage (namespace configurable); returns `false` on failure |
| `credentialStore.hasReaderKey()` | Query whether a Reader Identity has been written |
| `credentialStore.eraseReaderKey()` / `deleteAllReaderData()` | Erase the Reader Key / erase all credential data |
| `HomeKeyESP32 homeKey(credentialStore)` | Create the HomeKey instance; one per application |
| `HomeKeyESP32::instanceCount()` | Number of live instances, for self-checks |
| `homeKey.config(HomeKeyPins{18,19,23,5}, 500, true)` | Configure SPI pins, poll timeout and whether to send ECP polling |
| `homeKey.config(const HomeKeyConfig&)` | Full configuration: pins, timeout, `targetFlow`, `authenticationPolicy`, `sendEcpPolling` |
| `homeKey.pinConfig(pins)` | Change pins only |
| `homeKey.setCardFinish(Tan)` | Set the Wallet card finish: `Tan` / `Gold` / `Silver` / `Black` |
| `homeKey.addNFCAccessService()` | Add the NFCAccess service to the current SpanAccessory; returns the service pointer |
| `homeKey.setController()` | Get the HomeSpan controller callback for `homeSpan.setControllerCallback()` |
| `homeKey.onReaderReady(cb)` | Callback when PN532 initialization completes |
| `homeKey.onTagDetected(cb)` | Callback for a discovered Type-A target `(const uint8_t* uid, size_t len)` |
| `homeKey.onAuthenticated(cb)` | Authentication success `(const ddk::AuthOutcome&)` |
| `homeKey.onAuthenticationFailed(cb)` | Authentication failure `(const ddk::AuthOutcome&)` |
| `homeKey.onError(cb)` | Error callback `(HomeKeyError, const char*)` |
| `homeKey.begin()` / `begin(config)` | Start the reader and the internal flow |
| `homeKey.loop()` | Drive NFC polling and controller sync from the main loop |
| `homeKey.readerReady()` | Query whether the reader is ready |

The service created by `addNFCAccessService()` is independent from the `Service::LockMechanism` you write yourself; the library never takes over your lock control code.

### Flow and authentication policy

`targetFlow` in `HomeKeyConfig` selects the DigitalDoorKey authentication flow:

| Value | Meaning |
| --- | --- |
| `ddk::Flow::Fast` | Default. Try fast authentication (Auth0) first, step up on failure |
| `ddk::Flow::Standard` | Standard flow (Auth1) |
| `ddk::Flow::StepUp` | Strictest, includes attestation |

`authenticationPolicy` defaults to `0x01`. Unless you are debugging the protocol, neither parameter needs changing.

### Error codes

`HomeKey error N` on the serial port maps to `HomeKeyESP32NS::Error`:

| Value | Enum | Meaning |
| ---: | --- | --- |
| 0 | `None` | No error |
| 1 | `PreferencesInitFailed` | Preferences initialization failed |
| 2 | `Pn532NotFound` | PN532 not reachable (wiring / SPI mode / power) |
| 3 | `Pn532SamConfigFailed` | SAMConfiguration failed |
| 4 | `Pn532RfConfigFailed` | RFConfiguration failed |
| 5 | `ReaderNotProvisioned` | Reader Key / GID missing, ECP paused |
| 6 | `ApduTransportFailed` | APDU transport failed (PN532 or RF status) |
| 7 | `HomeKeySelectRejected` | SELECT of the HomeKey applet rejected |
| 8 | `SelectResponseInvalid` | Malformed SELECT response |
| 9 | `AuthenticationFailed` | Authentication did not pass |
| 10 | `InternalError` | Internal error (including profile creation failure) |
| 11 | `MultipleInstances` | More than one instance created |

### Authentication failure reasons

`ddk::AuthOutcome::reason` is a `ddk::FailureReason`; `reason N` in the log:

| Value | Enum |
| ---: | --- |
| 0 | `None` |
| 1 | `Auth0Reject` |
| 2 | `Auth0FastMiss` |
| 3 | `Auth1Reject` |
| 4 | `Auth1TagMismatch` |
| 5 | `Auth1MissingIdentity` |
| 6 | `AccessCredentialNotFound` |
| 7 | `AttestationInvalid` |
| 8 | `EnvelopeError` |
| 9 | `ControlFlowError` |
| 10 | `VersionMismatch` |
| 11 | `ChannelError` |

`AuthOutcome` also carries `state` (flow state), `issuer` and `endpoint` pointers; on success you can simply test `if (outcome)`.

## 1.7 From a Virtual Lock to Real Actuators

`currentState->setVal(0)` in the example is only a virtual state update; it does not drive a servo, relay or lock. When wiring real hardware:

- `LockTargetState` is the target HomeKit requested; `LockCurrentState` is the real state reported by your sensor. Never let one impersonate the other.
- Do not use long `delay()` calls or wait-for-motor loops inside `update()` or `onAuthenticated()`.
- Hand the unlock action to a non-blocking state machine (timestamp + state flag, queue, or a separate task).
- Only `setVal(UNLOCKED / LOCKED)` after the mechanism confirms it reached position; if you cannot detect it, keep the previous state instead of faking success.

> Why `setVal(UNLOCKED / LOCKED)`? Because in HomeKit a lock accessory must confirm the result of a user request; the current state is how the accessory reports whether the operation actually succeeded.

- A real lock needs independent limit switches, fault detection, power-loss handling and a mechanical override; this project does not provide those safety features.

Callback context: `onAuthenticated()` and the other callbacks run inside the `homeKey.loop()` call stack, i.e. in the same Arduino loop task as `homeSpan.poll()`. That means you **can access HomeSpan characteristics directly** (the example does exactly that). The trade-off is that slow work in a callback delays the next NFC poll, so only issue commands here — never wait for the action to finish.

---

# 2. About This Project

Hi, I'm **Leo Yuan (袁睿强)**. I'm a high school student who likes tinkering with Arduino, ESP32, NFC, smart home and embedded development. HomeKeyESP32 is a hobby project of mine, and also a learning journey that started from "can this even be done?" and gradually went deeper into protocols, hardware and software architecture.

What drew me in was the Apple HomeKey experience: hold an iPhone or Apple Watch near a reader and a secure access authentication completes. Compared with just reading an NFC card UID, HomeKey involves NFC interaction, credential provisioning, keys and authentication flows, plus Apple HomeKit service definitions.

I wanted to bring that capability to ESP32 and Arduino development, so developers can build their own experiment platform on fairly common hardware and decide what should happen after a successful authentication.

This project does not invent the HomeKey protocol from scratch, and it is not an Apple official implementation. It is a port, adaptation, wrapper and debugging effort around Arduino-ESP32, HomeSpan and PN532, built on open-source projects and protocol research. Along the way I turned code originally written for ESP-IDF into Arduino library interfaces, and worked through NFC reader initialization, APDU communication, session state, credential storage and HomeKit service synchronization over and over again.

What I especially want is a clear division of responsibility: **the library owns HomeKey authentication and the related HomeKit NFC services; you own your lock state, actuators and business logic.** That keeps the starter example simple without limiting advanced users who want their own servo, stepper, relay, GPIO or other systems.

For me, HomeKeyESP32 is not just a feature port. It is a full embedded project exercise: reading someone else's code, understanding a protocol, tracking down hardware issues, organizing an API, designing examples, writing documentation, and trying to turn a personal experiment into an open-source project others can use.

---

# 3. How It Works

This section describes the rough path from a device approaching the reader to your code receiving the result. It only covers the concepts this project uses and does not replace Apple's internal specification or a complete HomeKey protocol document.

## 3.1 System Layers

[Insert HomeKeyESP32 architecture diagram here]

Roughly these layers:

1. **End device**: an iPhone or Apple Watch holding a HomeKey credential.
2. **NFC reader**: the PN532 handles near-field communication; the SPI transport is bundled in the library.
3. **HomeKey protocol layer**: the DigitalDoorKey implementation runs the authentication session, the APDU flow and produces the result.
4. **Credential storage layer**: `PreferencesCredentialStore` keeps Reader Identity, Issuer, Endpoint and related data in ESP32 Preferences.
5. **HomeKit service layer**: HomeSpan handles accessories, pairing and service interaction; the library adds the NFCAccess service and the HardwareFinish characteristic.
6. **Application layer**: your code receives reader, success, failure and error events through callbacks and implements lock control itself.

## 3.2 NFC Discovery and Communication

When an iPhone or Apple Watch approaches the antenna, the reader first sends **ECP (Enhanced Contactless Polling)** with an 8-byte Reader Group ID, telling the device "there is a HomeKey-capable reader here", which is what makes the device bring up the Wallet UI. ECP is followed by Type-A discovery, then APDU exchanges that select the HomeKey applet.

Key points:

- ECP needs a Reader Key and GID; while `GID bytes: 0` the library pauses polling on purpose.
- Discovering a target, reading a UID, or even completing an APDU exchange does not mean authentication succeeded. In this project the UID is diagnostic information only and is never used for authorization.
- For longer APDU responses, the PN532 `InDataExchange` reply uses an extended frame with a 16-bit length; the adapter handles both standard and extended frames, including length and checksum validation.

[Insert NFC discovery, ECP / Type-A and APDU flow diagram here]

## 3.3 HomeKey Authentication Session

Once credentials are provisioned, a tap roughly goes:

1. A compatible NFC target is detected.
2. The HomeKey applet is selected and a `ddk::NfcChannel` data channel is established.
3. A `ddk::Session` is created, and the profile factory produces the matching `ddk::Profile`.
4. `validate_select()` → repeated `step()` → `finalize()`, following fast authentication or the standard / StepUp flow per `targetFlow`.
5. A `ddk::AuthOutcome` is produced and delivered through `onAuthenticated()` or `onAuthenticationFailed()`.

A successful authentication only means the HomeKey protocol layer accepted the credential; it does not mean the physical lock opened.

[Insert authentication session state machine diagram here]

## 3.4 Provisioning and Preferences Storage

HomeKey needs usable credential data before it can recognize a device. That path is driven by the HomeKit NFCAccess service:

- `NFCAccessControlPoint`: the TLV control-point requests Apple Home writes, carrying the Reader public key, GID and other configuration.
- `NFCAccessSupportedConfiguration`: reports the configuration versions the accessory supports.
- `ConfigurationState`: reports the current configuration state.

The library hands these requests to `HK_HomeKit`, which derives the P-256 public key, computes the Reader Group ID, persists the credentials, and writes the response back to the ControlPoint.

`PreferencesCredentialStore` handles persistence: the on-flash format is versioned, length-checked and CRC protected, C++ objects are never `memcpy`'d into flash, and a failed write rolls back uncommitted changes. Credential storage and an "NFC UID whitelist" are two completely different things.

[Insert NFCAccess provisioning and Preferences storage flow diagram here]

## 3.5 HomeKit Controller Sync

An accessory can be paired with more than one HomeKit controller. When the controller list changes, the HomeKey side must sync issuer information, otherwise it keeps using stale associations.

In the sketch this is a single line:

```cpp
homeSpan.setControllerCallback(homeKey.setController());
```

The actual sync happens in `homeKey.loop()`: the HomeSpan callback only sets a flag, and `loop()` performs issuer reconciliation after `homeSpan.poll()` has restored the persisted controller list. A failed write is retried after 5 seconds.

The order matters. HomeSpan restores paired controllers from NVS only on the first `poll()`. Syncing in `setup()` therefore sees an empty list, which can be misread as "the user removed every pairing" and wipe the Reader Key.

## 3.6 Why Are NFCAccess and LockMechanism Separate?

This separation is a deliberate API decision.

The `NFCAccess` service handles HomeKey credential provisioning, while `LockMechanism` expresses the lock's current and target state. Different responsibilities. The library only provides `addNFCAccessService()`; the lock service stays yours:

```cpp
struct LOCK : Service::LockMechanism {
    // Create LockCurrentState / LockTargetState yourself,
    // and decide in update() how to handle HomeKit lock requests.
};
```

So the library never takes over your lock controller, and a successful authentication can map to anything: a GPIO, a servo, a relay, a notification, or your own state machine.

## 3.7 HomeKit Lock State Sync

`LockMechanism` uses two characteristics:

- `LockTargetState`: the target the controller requests, usually `0 = UNLOCK`, `1 = LOCK`.
- `LockCurrentState`: the state the accessory reports, `0 = UNLOCKED`, `1 = LOCKED`, plus JAMMED and UNKNOWN.

Read the requested value with `getNewVal()` inside `update()`, and update the real state with `setVal()`, which lets HomeSpan notify the controller. Changing only `targetState` never makes Home App believe the lock moved — you must commit `currentState`.

The virtual example copies the target straight into the current state to demonstrate the loop; a real lock should update `LockCurrentState` only after hardware feedback.

## 3.8 From Many Experiments to an Arduino Library

The time-consuming part of the port was not rewriting headers, it was confirming boundaries layer by layer:

- Can the PN532 initialize reliably and discover Type-A targets?
- Are SPI bit order, frame format and APDU round-trips correct?
- After an authentication, is the reader released properly so the same card is not authenticated twice?
- Do both iPhone and Apple Watch paths work (Watch responses exercise extended frames)?
- Can HomeKit's NFCAccess accept provisioning requests and serialize TLV correctly?
- Does Preferences data survive a reboot, and does the startup order avoid deleting it?
- Can a user-defined LockMechanism stay fully independent from the HomeKey service?

These were mostly resolved through serial logs, NFC exchange results and actual HomeKit behavior. Section 4 collects them into a lookup table.

---

# 4. Troubleshooting

## 4.1 PN532 Initialization Failure (`Pn532NotFound` / error 2)

Check in this order:

1. **DIP / selector switches**: common red PN532 modules ship in I2C or HSU mode and must be switched to SPI.
2. **CS pin**: `ss` in `HomeKeyPins` must match the actual wiring.
3. **Power**: insufficient 3V3 can read the firmware version but fail later commands; try a separate supply.
4. **Floating MISO**: a status byte stuck at `0xFF` usually means MISO is not connected or CS is not actually selecting the chip.
5. **Wire length**: long SPI jumpers are unstable; keep them short.

Run `examples/PN532Diagnostic` first. It only checks the SPI transport, firmware version, RFConfiguration and Type-A discovery — no HomeKey — which separates hardware problems from protocol problems.

## 4.2 Compile Errors About Missing PN532 APIs

Typical errors:

```
'class PN532' has no member named 'inCommunicateThru'
no matching function for call to 'PN532::readPassiveTargetID(...)'
```

The cause is a leftover Seeed PN532 or Adafruit PN532 library in `libraries`, so Arduino resolves a different `PN532.h`. This library's transport is bundled, so it needs **no external PN532 library at all**. Delete the extra PN532 folders, make sure there is only one `HomeKeyESP32`, and restart the Arduino IDE.

## 4.3 Phone Does Nothing and Log Shows `GID bytes: 0`

Not a hardware fault. The Reader Key is not provisioned yet and the library pauses ECP polling on purpose. To fix:

1. Confirm `homeKey.addNFCAccessService()` was called and the service is in the same `SpanAccessory`.
2. Add a home key to the accessory in Apple Home.
3. Watch the log until `Paired controller issuer records: 1` and `GID bytes: 8` appear.

## 4.4 Credentials Vanish After Reboot, `issuers: 0`

First confirm **Tools → Erase All Flash Before Sketch Upload = Disabled** when uploading. If flash was erased, pairing and the Reader Key are gone and you must pair again.

If flash was not erased and it still happens: early versions synced controllers in `setup()`, treated the not-yet-loaded empty list as "unpaired" and deleted the Reader Key. 1.0.0 syncs after the first `poll()` inside `loop()`. The following two lines mean it recovered:

```
[HomeKey] Reconciling issuers after HomeSpan restored its paired-controller list.
[HomeKey] Reader Key: present; GID bytes: 8; sub-ID bytes: 8; issuers: 1; endpoints: 1
```

## 4.5 iPhone Works, Apple Watch Fails

The historical symptom was `ENVELOPE 2 failed: SW=6F00` plus `ATTESTATION failed`. The root cause is that longer APDU responses from the PN532 use an extended frame with a 16-bit length, while the old parser only handled 8-bit standard frames. The 1.0.0 adapter supports both frame types and validates length and checksums.

If it still reproduces, please provide:

```
[NFC] APDU transport failed (INS=0x.., command=.. bytes): ...
```

That line means the PN532 never delivered the response. If it is absent and you get `SW=6F00` directly, the APDU status comes from the device and the investigation goes in a different direction.

## 4.6 Phone Stays on the Reader and Gets Detected Again

`INRelease` only releases the target currently registered with the PN532; it does not mean the device left the field. The library uses TagRemovalGuard: after a transaction it does not immediately restart ECP, but waits until the target is absent for several consecutive probes before re-arming, logging:

```
[NFC] Target removed; reader re-armed.
```

An occasional `Auth0 response invalid` / `reason 1` is usually exactly this: a separate authentication attempt triggered again while the same card was still in the field, not an invalid credential.

## 4.7 Lock State Not Syncing in Home App

- Only `setVal()` on `LockCurrentState` notifies the controller; changing `LockTargetState` does not.
- Do not create an extra `Characteristic::LockCurrentState` object; a service should have exactly one.
- Access characteristics from callbacks by keeping pointers (the example uses global `currentState` / `targetState`).
- If `update()` logs but the app does not refresh, the problem is event notification or the HomeKit connection, not NFC.

## 4.8 Card Finish Not Applied

`HardwareFinish` (UUID `0x026C`) requires `setCardFinish()` immediately after `AccessoryInformation` is created. Also, within one Apple Home, the style of the first lock added may affect the Home Key artwork for the whole home, so keys already in Wallet do not necessarily recolor after a firmware update.

## 4.9 Serial Log Flooding While Idle

Early versions printed `InCommunicateThru status byte` diagnostics on every idle poll. 1.0.0 only logs on actual errors and drops the duplicated credential summary lines. If it still appears frequently, ECP polling really is failing continuously — go back to 4.1.

---

# 5. License and Attribution

## 5.1 Library License: MIT

This library is released under the **MIT License**, which permits use, modification and redistribution, including commercial use, provided the copyright notice and license text are retained. The full text is in the root `LICENSE`, which also retains the upstream HomeKey-ESP32 copyright notice.

MIT does not permit removing existing upstream copyright notices. The licenses for files that ship with the library are all kept in the root:

| File | Content |
| --- | --- |
| `LICENSE` | This library's MIT license + upstream HomeKey-ESP32 notice |
| `LICENSE-DigitalDoorKey` | DigitalDoorKey (MIT) |
| `LICENSE-HomeSpan-reference` | HomeSpan reference license (HomeSpan itself is installed as an external dependency) |
| `LICENSE-Seeed-PN532` | Seeed-Studio/PN532 (BSD 3-Clause) |
| `THIRD_PARTY_NOTICES.md` | Summary of third-party components and sources |

## 5.2 Upstream Projects and Third-Party Components

- [HomeKey-ESP32](https://github.com/rednblkx/HomeKey-ESP32): the open-source ESP32 HomeKey implementation and architectural reference (MIT).
- [DigitalDoorKey](https://github.com/rednblkx/DigitalDoorKey): HomeKey protocol and authentication session implementation (MIT).
- [HomeSpan](https://github.com/HomeSpan/HomeSpan): HomeKit framework for Arduino-ESP32 (MIT), installed as an external dependency.
- [Seeed-Studio PN532](https://github.com/Seeed-Studio/PN532) 1.1.0: the SPI transport subset is bundled in `src/third_party/SeeedPN532/` (BSD 3-Clause).
- TinyCBOR, libsodium, mbedTLS: platform components from the ESP32 Arduino core, not copied into this library.

## 5.3 Apple Trademarks and Unofficial Status

Apple, Apple Home, HomeKey, iPhone and Apple Watch, and related names and trademarks, belong to their respective owners. HomeKeyESP32 is an independent open-source development project with no affiliation, sponsorship, endorsement or official partnership with Apple Inc.

This project is built from public material, open-source implementations and protocol research. It is not an Apple official implementation and is not Apple certified. Apple may change related behavior between system versions, and compatibility with future versions is not guaranteed.

## 5.4 Safety and Disclaimer

This project is a personal learning and development project. Authentication passing, HomeKit state updates and a physical mechanism actually moving are three different levels of result. Before connecting it to a real access system, you must evaluate the device, power supply, actuators, mechanism, sensors, fault handling, emergency entry and network security yourself.

The project is provided "as is", without warranty of merchantability, fitness for a particular purpose, continued compatibility or physical lock security. Do not rely on an unevaluated development board and experimental code to protect people or property.

---

# 6. Credits

Thanks to all the developers and researchers who made this project possible:

- **rednblkx**: HomeKey-ESP32 and DigitalDoorKey, the most important open-source foundation for HomeKey on ESP32.
- **HomeSpan / Gregg Elliott**: an easy-to-use Arduino HomeKit framework.
- **Seeed Studio, Adafruit and the PN532 community**: PN532 hardware documentation and the Arduino driver ecosystem.
- **The HomeKey protocol research community**: including kormax, kupa22 and others credited upstream, whose work helped many developers understand HomeKey and HomeKit internals.
- **The Arduino, ESP32 and open hardware communities**: tools, examples, discussions and troubleshooting experience.

And finally, thanks to everyone who tries HomeKeyESP32, reports issues and helps improve it. This project started as a high school student's hobby, and I hope it can also be a starting point for others learning NFC, ESP32, HomeKit and embedded development.

---

# 7. Feedback and Release Info

Author: **Leo Yuan (袁睿强)**

Email: **yuanruiqiang2022@icloud.com**

GitHub: [`https://github.com/nhyrq`](https://github.com/nhyrq)

When reporting an issue, please include:

- ESP32 board model and Arduino-ESP32 Core version;
- HomeSpan version;
- PN532 module type, power arrangement, DIP switch state and pin configuration;
- the full compile error or relevant serial log (especially `HomeKey error N` and the actual authentication result);
- whether you used an iPhone or an Apple Watch, and whether the problem occurs during discovery, authentication, provisioning or HomeKit state sync.

Please do not paste private keys, full credential material, pairing secrets or other sensitive data into public issues, screenshots or logs.

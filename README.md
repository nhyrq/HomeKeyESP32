# HomeKeyESP32

**Apple HomeKey NFC authentication for ESP32 Arduino projects**

**English version：** [README.en.md](https://my.feishu.cn/file/DWj0bXUhFo1FMhxcq2WccAUAnMc)


作者：**Leo Yuan（袁睿强）**


版本：**1.0.0**


HomeKeyESP32 是一个面向 Arduino-ESP32 的 Apple HomeKey 移植与封装项目。它把 NFC 读卡、HomeKey 认证、凭证存储和 HomeKit 的 NFCAccess 服务整合成一套 Arduino API，让开发者可以在自己的 ESP32 工程里直接接入真实的 Apple HomeKey 认证，而不必进入 ESP-IDF / CMake 的开发流程。

底层协议实现来自 [HomeKey-ESP32](https://github.com/rednblkx/HomeKey-ESP32) 与 [DigitalDoorKey](https://github.com/rednblkx/DigitalDoorKey)，PN532 SPI 传输层取自 Seeed-Studio/PN532 1.1.0 的 SPI 子集并内置在库中，HomeKit 层由 HomeSpan 承担。

> **项目状态**：1.0.0 是正式发布版本号。iPhone 与 Apple Watch 的真实 HomeKey 刷卡认证已在开发过程中实机验证通过；1.0.0 在此基础上整理了对外接口（单实例保护、一次性配置、HomeSpan 同步内收），发布前建议再用最终源码做一次干净编译和实机复测。本项目为开发板实验项目，不包含真实电机、门锁驱动或机械安全逻辑。

***

## 目录

1. [轻松使用](#1-%E8%BD%BB%E6%9D%BE%E4%BD%BF%E7%94%A8)
2. [关于这个项目](#2-%E5%85%B3%E4%BA%8E%E8%BF%99%E4%B8%AA%E9%A1%B9%E7%9B%AE)
3. [原理机制解析](#3-%E5%8E%9F%E7%90%86%E6%9C%BA%E5%88%B6%E8%A7%A3%E6%9E%90)
4. [常见问题排查](#4-%E5%B8%B8%E8%A7%81%E9%97%AE%E9%A2%98%E6%8E%92%E6%9F%A5)
5. [版权与许可](#5-%E7%89%88%E6%9D%83%E4%B8%8E%E8%AE%B8%E5%8F%AF)
6. [感谢](#6-%E6%84%9F%E8%B0%A2)
7. [问题反馈与发布信息](#7-%E9%97%AE%E9%A2%98%E5%8F%8D%E9%A6%88%E4%B8%8E%E5%8F%91%E5%B8%83%E4%BF%A1%E6%81%AF)

***

# 1. 轻松使用

本节只介绍如何把库装进 Arduino 工程并跑通示例，不要求先理解 HomeKey 协议细节。

## 1.1 硬件准备

当前开发和测试使用的组合：

| 设备 | 配置 |
| --- | --- |
| 主控 | ESP32 Dev Module |
| NFC 读卡器 | PN532 SPI 模式 |
| NFC 协议 | ISO/IEC 14443 Type A，以及 Apple HomeKey 所需的 ECP 与 APDU 交互 |
| HomeKit 框架 | HomeSpan |
| 凭证存储 | ESP32 Preferences（NVS） |

### PN532 与 ESP32 接线

示例默认使用以下 SPI 引脚，全部可通过 API 修改：

| PN532 | ESP32 GPIO |
| --- | ---: |
| SCK | 18 |
| MISO | 19 |
| MOSI | 23 |
| SS / CS | 5 |
| GND | GND |
| VCC | 按模块规格连接（常见模块为 3V3） |
| RSTPD_N（可选） | 未接线时保持悬空，代码中 `reset = -1` |

<!--editor-kit-table-meta=%7B%22version%22%3A1%2C%22cells%22%3A%5B%7B%22row%22%3A7%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%2C%22align%22%3A%22right%22%7D%7D%2C%7B%22insert%22%3A%22%E6%9C%AA%E6%8E%A5%E7%BA%BF%E6%97%B6%E4%BF%9D%E6%8C%81%E6%82%AC%E7%A9%BA%EF%BC%8C%E4%BB%A3%E7%A0%81%E4%B8%AD%20%22%7D%2C%7B%22insert%22%3A%22reset%20%3D%20-1%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%5D%7D-->

[此处插入 PN532 与 ESP32 接线示意图]

接线前请确认两件事：**模块上的 DIP / 拨码开关已切到 SPI 模式**；**CS 引脚与代码中 `HomeKeyPins` 的 `ss` 一致**。不同 PN532 模块的供电、电平和拨码定义可能不同，以模块说明为准。

## 1.2 软件环境

已验证的软件组合：

- Arduino-ESP32 Core：**3.3.10**（内置 ESP-IDF 5.5.4、mbedTLS 3.6.5、libsodium 1.0.21）
- HomeSpan：**2.1.8**
- 开发板：**ESP32 Dev Module**
- PN532 驱动：**库内置**（`src/third_party/SeeedPN532/`，不需要另外安装 PN532 库）

依赖只有两个：

1. 在开发板管理器中安装 ESP32 平台（Arduino-ESP32 Core 3.x）。
2. 在库管理器中安装 HomeSpan。

本项目**不需要** ESP-IDF、CMake、idf.py，也**不需要**安装 Seeed PN532 或 Adafruit PN532 库——SPI 传输层已随库分发。TinyCBOR、libsodium、mbedTLS 由 ESP32 Arduino Core 提供，不单独复制进本库。

### 安装库

方式一（推荐）：Arduino IDE → 项目 → 加载库 → 添加 .ZIP 库，选择 `HomeKeyESP32-x.x.x.zip`。

方式二：把压缩包解压出的 `HomeKeyESP32` 文件夹整体放入 Arduino 的 `libraries` 目录，重启 Arduino IDE。

`library.properties` 中的名称、版本、依赖以发布包为准。

## 1.3 库目录结构

```
HomeKeyESP32/
├── examples/
│   ├── HomeKeyHomeSpan/        # HomeKit + HomeKey 完整示例（主示例）
│   └── PN532Diagnostic/        # 纯 PN532 硬件诊断，不含 HomeKey 认证
├── src/
│   ├── HomeKeyESP32.h / .cpp   # 对外主类与配置、回调
│   ├── PreferencesCredentialStore.h / .cpp
│   ├── homespan/               # NFCAccess 服务、Wallet 卡面 HardwareFinish
│   ├── nfc/                    # HomeKeyPN532 适配层、TagRemovalGuard
│   ├── third_party/SeeedPN532/ # 内置 SPI 传输层子集（BSD-3-Clause）
│   ├── homekey/ auth/ session/ transport/ crypto/ utils/
│   └── ddk/                    # CredentialStore / Session / Profile 等接口
├── library.properties
├── LICENSE
├── LICENSE-DigitalDoorKey
├── LICENSE-HomeSpan-reference
├── LICENSE-Seeed-PN532
└── THIRD_PARTY_NOTICES.md
```

## 1.4 创建最小工程

新建 Arduino Sketch，把下面代码复制进去（与 `examples/HomeKeyHomeSpan` 一致）。它使用一个虚拟的 HomeKit `LockMechanism`：Home App 发出锁定/解锁请求时更新状态，HomeKey 认证成功时把虚拟锁置为解锁。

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

[此处插入 Arduino IDE 编译与串口输出截图]

调用顺序有几个硬性要求：

- `credentialStore.begin()` 必须在 `homeKey.addNFCAccessService()` 和 `homeKey.begin()` 之前。
- `homeKey.setCardFinish(...)` 必须紧跟 `Service::AccessoryInformation()` 创建之后，因为它要把 HardwareFinish 特征挂到当前这个服务上。
- `homeSpan.begin()` 之后才能调用 `homeKey.setController()`。
- 一个 ESP32 应用只允许一个 `HomeKeyESP32` 实例，多了会在 `begin()` 阶段报 `MultipleInstances`。

## 1.5 将配件添加到 Apple Home

1. 编译并上传程序。
2. 打开串口监视器，波特率 `115200`。
3. 确认看到 `PN532 ready` 与 `Reader Key present; GID bytes=8`。
4. 按 HomeSpan 的配对流程把配件加入 Apple Home（首次会显示 `DEVICE NOT YET PAIRED`）。
5. 在 Apple Home 中为该配件添加门钥匙（HomeKey），等待 `Paired controller issuer records: 1`。
6. 用 iPhone 或 Apple Watch 靠近 PN532 天线，观察认证回调与串口输出。

[此处插入 Apple Home 配对界面截图]
[此处插入 Apple Home 添加门钥匙 / Wallet 界面截图]
[此处插入 iPhone 或 Apple Watch 靠近 PN532 的实物照片]

判断凭证是否真的配置成功，看这一行：

```
[HomeKey] Reader Key: present; GID bytes: 8; sub-ID bytes: 8; issuers: 1; endpoints: 1
```

`GID bytes: 0` 表示 Reader Key 还没有写入，此时 ECP 轮询会被主动暂停，手机靠近不会有任何反应——这是设计行为，不是硬件故障。

Apple Home 的界面和设置步骤会随 iOS / watchOS 版本变化，请以设备当前显示为准。

## 1.6 常用 API

`HomeKeyESP32.h` 中的主要入口：

| API | 作用 |
| --- | --- |
| `PreferencesCredentialStore credentialStore` | 创建 Preferences 凭证存储对象 |
| `credentialStore.begin("homekey")` | 初始化存储（命名空间可改），失败返回 `false` |
| `credentialStore.hasReaderKey()` | 查询是否已写入 Reader Identity |
| `credentialStore.eraseReaderKey()` / `deleteAllReaderData()` | 清除 Reader Key / 清除全部凭证数据 |
| `HomeKeyESP32 homeKey(credentialStore)` | 创建 HomeKey 实例，每个应用只能有一个 |
| `HomeKeyESP32::instanceCount()` | 当前存活的实例数量，用于自查 |
| `homeKey.config(HomeKeyPins{18,19,23,5}, 500, true)` | 配置 SPI 引脚、轮询超时、是否发送 ECP 轮询 |
| `homeKey.config(const HomeKeyConfig&)` | 完整配置：引脚、超时、`targetFlow`、`authenticationPolicy`、`sendEcpPolling` |
| `homeKey.pinConfig(pins)` | 只改引脚 |
| `homeKey.setCardFinish(Tan)` | 设置 Wallet 卡面颜色：`Tan` / `Gold` / `Silver` / `Black` |
| `homeKey.addNFCAccessService()` | 在当前 SpanAccessory 添加 NFCAccess 服务，返回服务指针 |
| `homeKey.setController()` | 取 HomeSpan 控制器回调，交给 `homeSpan.setControllerCallback()` |
| `homeKey.onReaderReady(cb)` | PN532 初始化完成的回调 |
| `homeKey.onTagDetected(cb)` | 发现 Type-A 目标的回调 `(const uint8_t* uid, size_t len)` |
| `homeKey.onAuthenticated(cb)` | 认证成功回调 `(const ddk::AuthOutcome&)` |
| `homeKey.onAuthenticationFailed(cb)` | 认证失败回调 `(const ddk::AuthOutcome&)` |
| `homeKey.onError(cb)` | 错误回调 `(HomeKeyError, const char*)` |
| `homeKey.begin()` / `begin(config)` | 启动读卡器与内部流程 |
| `homeKey.loop()` | 在主循环中驱动 NFC 轮询和控制器同步 |
| `homeKey.readerReady()` | 查询读卡器是否就绪 |

<!--editor-kit-table-meta=%7B%22version%22%3A1%2C%22cells%22%3A%5B%7B%22row%22%3A2%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E5%88%9D%E5%A7%8B%E5%8C%96%E5%AD%98%E5%82%A8%EF%BC%88%E5%91%BD%E5%90%8D%E7%A9%BA%E9%97%B4%E5%8F%AF%E6%94%B9%EF%BC%89%EF%BC%8C%E5%A4%B1%E8%B4%A5%E8%BF%94%E5%9B%9E%20%22%7D%2C%7B%22insert%22%3A%22false%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A4%2C%22col%22%3A0%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22credentialStore.eraseReaderKey()%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%20%2F%20%22%7D%2C%7B%22insert%22%3A%22deleteAllReaderData()%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A10%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E8%AE%BE%E7%BD%AE%20Wallet%20%E5%8D%A1%E9%9D%A2%E9%A2%9C%E8%89%B2%EF%BC%9A%22%7D%2C%7B%22insert%22%3A%22Tan%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%20%2F%20%22%7D%2C%7B%22insert%22%3A%22Gold%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%20%2F%20%22%7D%2C%7B%22insert%22%3A%22Silver%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%20%2F%20%22%7D%2C%7B%22insert%22%3A%22Black%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A12%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E5%8F%96%20HomeSpan%20%E6%8E%A7%E5%88%B6%E5%99%A8%E5%9B%9E%E8%B0%83%EF%BC%8C%E4%BA%A4%E7%BB%99%20%22%7D%2C%7B%22insert%22%3A%22homeSpan.setControllerCallback()%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A14%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E5%8F%91%E7%8E%B0%20Type-A%20%E7%9B%AE%E6%A0%87%E7%9A%84%E5%9B%9E%E8%B0%83%20%22%7D%2C%7B%22insert%22%3A%22(const%20uint8_t*%20uid%2C%20size_t%20len)%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A15%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E8%AE%A4%E8%AF%81%E6%88%90%E5%8A%9F%E5%9B%9E%E8%B0%83%20%22%7D%2C%7B%22insert%22%3A%22(const%20ddk%3A%3AAuthOutcome%26)%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A16%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E8%AE%A4%E8%AF%81%E5%A4%B1%E8%B4%A5%E5%9B%9E%E8%B0%83%20%22%7D%2C%7B%22insert%22%3A%22(const%20ddk%3A%3AAuthOutcome%26)%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A17%2C%22col%22%3A1%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22%E9%94%99%E8%AF%AF%E5%9B%9E%E8%B0%83%20%22%7D%2C%7B%22insert%22%3A%22(HomeKeyError%2C%20const%20char*)%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%2C%7B%22row%22%3A18%2C%22col%22%3A0%2C%22ops%22%3A%5B%7B%22insert%22%3A%22*%22%2C%22attributes%22%3A%7B%22lmkr%22%3A%221%22%7D%7D%2C%7B%22insert%22%3A%22homeKey.begin()%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%20%2F%20%22%7D%2C%7B%22insert%22%3A%22begin(config)%22%2C%22attributes%22%3A%7B%22inlineCode%22%3A%22true%22%7D%7D%2C%7B%22insert%22%3A%22%5Cn%22%7D%5D%7D%5D%7D-->

`addNFCAccessService()` 创建的服务与你自己写的 `Service::LockMechanism` 是两个独立服务，库不接管你的锁控制代码。

### Flow 与认证策略

`HomeKeyConfig` 中的 `targetFlow` 对应 DigitalDoorKey 的认证流程选择：

| 值 | 含义 |
| --- | --- |
| `ddk::Flow::Fast` | 默认。先走快速认证（Auth0），失败再升级 |
| `ddk::Flow::Standard` | 标准流程（Auth1） |
| `ddk::Flow::StepUp` | 最严格，包含证明（Attestation）环节 |

`authenticationPolicy` 默认 `0x01`。除非你在调试协议，一般不需要改动这两个参数。

### 错误码

串口打印的 `HomeKey error N` 对应 `HomeKeyESP32NS::Error`：

| 值 | 枚举 | 含义 |
| ---: | --- | --- |
| 0 | `None` | 无错误 |
| 1 | `PreferencesInitFailed` | Preferences 初始化失败 |
| 2 | `Pn532NotFound` | 读不到 PN532（接线 / SPI 模式 / 供电） |
| 3 | `Pn532SamConfigFailed` | SAMConfiguration 失败 |
| 4 | `Pn532RfConfigFailed` | RFConfiguration 失败 |
| 5 | `ReaderNotProvisioned` | Reader Key / GID 未配置，ECP 暂停 |
| 6 | `ApduTransportFailed` | APDU 传输失败（PN532 或 RF 状态） |
| 7 | `HomeKeySelectRejected` | SELECT HomeKey Applet 被拒 |
| 8 | `SelectResponseInvalid` | SELECT 响应格式不符 |
| 9 | `AuthenticationFailed` | 认证未通过 |
| 10 | `InternalError` | 内部错误（含 Profile 创建失败） |
| 11 | `MultipleInstances` | 创建了多个实例 |

### 认证失败原因

`ddk::AuthOutcome::reason` 是 `ddk::FailureReason`，日志里的 `reason N`：

| 值 | 枚举 |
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

`AuthOutcome` 还带 `state`（流程状态）、`issuer`、`endpoint` 指针；认证成功时可直接判断 `if (outcome)`。

## 1.7 从虚拟锁接入真实执行器

示例中的 `currentState->setVal(0)` 只是虚拟状态更新，不会驱动舵机、继电器或门锁。接入真实硬件时建议：

- `LockTargetState` 表示 HomeKit 请求的目标；`LockCurrentState` 表示传感器反馈的真实状态，两者不要互相冒充。
- `update()` 与 `onAuthenticated()` 里不要出现长 `delay()` 或等待电机到位的循环。
- 把开锁动作交给非阻塞状态机（时间戳 + 状态标志、队列或独立任务）。
- 确认机构到位后再 `setVal(UNLOCKED / LOCKED)`；检测不到就保持原状态，不要伪造成功。

> 为什么要 `setVal(UNLOCKED / LOCKED)`？是因为在HomeKit中，对于门锁类型的配件需要在用户发出操作请求后验证是否操作成功。

- 真实门锁需要独立的限位、故障检测、断电处理和机械应急方式，本项目不提供这些安全功能。

回调执行上下文：`onAuthenticated()` 等回调在 `homeKey.loop()` 的调用栈内触发，也就是说与 `homeSpan.poll()` 位于同一个 Arduino loop 任务，因此**可以直接访问 HomeSpan characteristic**（示例正是这样做的）。代价是回调里的耗时操作会推迟下一轮 NFC 轮询，所以只在这里发命令、不要在这里等动作完成。

***

# 2. 关于这个项目

你好，我是 **Leo Yuan（袁睿强）**。我是一名高中生，平时喜欢折腾 Arduino、ESP32、NFC、智能家居和嵌入式开发。HomeKeyESP32 是我的一个业余兴趣项目，也是一次从“能不能实现”出发、逐渐深入协议、硬件和软件架构的学习经历。

最初吸引我的是 Apple HomeKey 的使用体验：把 iPhone 或 Apple Watch 靠近读卡器，就能完成一次安全的门禁认证。相比只读取 NFC 卡片 UID，HomeKey 背后还有 NFC 交互、凭证配置、密钥和认证流程，以及 Apple HomeKit 的服务定义。

我希望把这套能力带到 ESP32 和 Arduino 的开发环境中，让开发者可以使用相对常见的硬件，自己搭建实验平台，并决定认证成功后应该触发什么动作。

这个项目并不是从零发明 HomeKey 协议，也不是 Apple 官方实现。它是在开源项目和协议研究成果的基础上，围绕 Arduino-ESP32、HomeSpan 和 PN532 完成移植、适配、封装与调试。开发过程中，我把原本面向 ESP-IDF 的代码逐步整理成 Arduino 库接口，并反复处理 NFC 读卡器初始化、APDU 通信、会话状态、凭证存储和 HomeKit 服务同步等问题。

我尤其希望库的职责保持清楚：**库负责 HomeKey 认证和相关的 HomeKit NFC 服务，用户负责自己的锁状态、执行器和业务逻辑。** 这样既能让入门示例简单，也不会限制进阶开发者使用自己的舵机、步进电机、继电器、GPIO 或其他系统。

对我来说，HomeKeyESP32 不只是一个功能移植，也是一次完整的嵌入式项目实践：阅读别人代码、理解协议、定位硬件问题、整理 API、设计示例、写文档，并尝试把一个个人实验整理成别人也能使用的开源项目。

***

# 3. 原理机制解析

本节介绍从设备靠近读卡器到认证结果被用户程序接收的大致过程。这里只描述项目用到的主要概念，不替代 Apple 的内部规范或完整的 HomeKey 协议文档。

## 3.1 系统组成

[此处插入 HomeKeyESP32 系统架构图]

整体分为以下几层：

1. **终端设备**：带有 HomeKey 凭证的 iPhone 或 Apple Watch。
2. **NFC 读卡器**：PN532 负责近场通信，SPI 传输层内置在库中。
3. **HomeKey 协议层**：DigitalDoorKey 实现负责组织认证会话、执行 APDU 流程并给出认证结果。
4. **凭证存储层**：`PreferencesCredentialStore` 把 Reader Identity、Issuer、Endpoint 等数据存进 ESP32 Preferences。
5. **HomeKit 服务层**：HomeSpan 负责配件、配对与服务交互；库添加 NFCAccess 服务和 HardwareFinish 特征。
6. **用户应用层**：通过回调接收读卡、认证成功、认证失败和错误事件，自行实现锁控制。

## 3.2 NFC 发现与通信

iPhone 或 Apple Watch 靠近天线后，读卡器先发 **ECP（Enhanced Contactless Polling）**，用 8 字节 Reader Group ID 告诉终端“这里有一个支持 HomeKey 的读卡器”，终端才会唤起 Wallet UI。ECP 之后进入 Type-A 发现，再用 APDU 选择 HomeKey Applet。

要点：

- ECP 需要 Reader Key 和 GID，`GID bytes: 0` 时库会主动暂停轮询。
- 发现目标、读到 UID、甚至 APDU 交换成功，都不等于认证成功。UID 在本项目中只作为诊断信息，从不用于授权判断。
- PN532 的 `InDataExchange` 对较长的 APDU 响应会使用 16 位长度的扩展帧，适配层对标准帧和扩展帧都做了长度与校验和处理。

[此处插入 NFC 发现、ECP / Type-A 与 APDU 交互流程图]

## 3.3 HomeKey 认证会话

凭证配置完成后，一次刷卡大致经过：

1. 检测到兼容的 NFC 目标。
2. 选择 HomeKey Applet，建立 `ddk::NfcChannel` 数据通道。
3. 创建 `ddk::Session`，再由 Profile 工厂生成对应的 `ddk::Profile`。
4. `validate_select()` → 循环 `step()` → `finalize()`，按 `targetFlow` 走快速认证或标准 / StepUp 流程。
5. 生成 `ddk::AuthOutcome`，通过 `onAuthenticated()` 或 `onAuthenticationFailed()` 交给应用。

认证成功只代表 HomeKey 协议层确认了凭证，不代表物理门锁已经打开。

[此处插入认证会话状态机图]

## 3.4 凭证配置与 Preferences 存储

HomeKey 必须有可用的凭证数据才能识别终端。这条链路靠 HomeKit 的 NFCAccess 服务完成：

- `NFCAccessControlPoint`：Apple Home 写入的 TLV 控制点请求，携带 Reader 公钥、GID 等配置。
- `NFCAccessSupportedConfiguration`：上报配件支持的配置版本。
- `ConfigurationState`：上报当前配置状态。

库把这些请求交给 `HK_HomeKit` 处理，由它推导 P-256 公钥、派生 Reader Group ID 并落盘凭证，然后把响应写回 ControlPoint。

`PreferencesCredentialStore` 负责持久化：数据带版本号、长度校验和 CRC 保护，不会把 C++ 对象直接 `memcpy` 进 Flash；写入失败会回滚未提交的改动。凭证存储与“NFC UID 白名单”完全是两件事。

[此处插入 NFCAccess 凭证配置与 Preferences 存储流程图]

## 3.5 HomeKit Controller 同步

配件可以与多个 HomeKit Controller 配对。控制器列表变化时，HomeKey 侧要同步 issuer 信息，否则会用已经失效的关联数据。

示例里只需要：

```cpp
homeSpan.setControllerCallback(homeKey.setController());
```

真正的同步由 `homeKey.loop()` 完成：HomeSpan 触发回调时只置一个标记，等 `homeSpan.poll()` 恢复完持久化的控制器列表之后，`loop()` 再做 issuer 同步；落盘失败会在 5 秒后重试。

这个顺序很重要。HomeSpan 直到第一次 `poll()` 才从 NVS 恢复配对控制器，如果在 `setup()` 里就同步，看到的是一张空列表，会被误判为“用户取消了所有配对”而清空 Reader Key。

## 3.6 为什么 NFCAccess 和 LockMechanism 分开？

这是本项目有意保留的 API 设计。

`NFCAccess` 服务处理 HomeKey 凭证配置，`LockMechanism` 表达锁的当前状态和目标状态，两者职责不同。库只提供 `addNFCAccessService()`，锁服务仍由用户自己写：

```cpp
struct LOCK : Service::LockMechanism {
    // 用户自行创建 LockCurrentState / LockTargetState，
    // 并在 update() 中决定如何处理 HomeKit 的锁状态请求。
};
```

这样库不需要接管用户的锁控制器，认证成功可以映射到任何业务：GPIO、舵机、继电器、消息通知，或接入自己的状态机。

## 3.7 HomeKit 锁状态同步

`LockMechanism` 用到两个 characteristic：

- `LockTargetState`：Controller 请求的目标，`0 = UNLOCK`、`1 = LOCK`。
- `LockCurrentState`：配件报告的实际状态，`0 = UNLOCKED`、`1 = LOCKED`，还可以是 JAMMED、UNKNOWN。

在 `update()` 中用 `getNewVal()` 读本次写入的目标值，用 `setVal()` 更新真实状态并由 HomeSpan 向 Controller 通知变化。只改 `targetState` 不会让 Home App 认为锁已经动过——必须提交 `currentState`。

虚拟示例直接把当前状态设成目标状态，只是演示状态闭环；真实门锁应等硬件反馈后再更新 `LockCurrentState`。

## 3.8 从多次实验到 Arduino 库

移植过程里真正耗时的不是改头文件，而是逐层确认边界：

- PN532 能否稳定初始化并发现 Type-A 目标。
- SPI 位序、帧格式、APDU 往返是否正确。
- 一次认证结束后读卡器能否正确释放，避免同一张卡被二次认证。
- iPhone 与 Apple Watch 的认证路径是否都能走通（Watch 的较长响应会用到扩展帧）。
- HomeKit 的 NFCAccess 能否承接凭证配置并正确序列化 TLV。
- Preferences 中的数据能否跨重启保留，且启动顺序不会误删。
- 用户自定义的 LockMechanism 能否与 HomeKey 服务完全分开。

这些问题基本都靠串口日志、NFC 交互结果和 HomeKit 实际行为逐项排查。第 4 节把这些坑整理成了可直接查阅的排查表。

***

# 4. 常见问题排查

## 4.1 PN532 初始化失败（`Pn532NotFound` / error 2）

按顺序检查：

1. **DIP / 拨码开关**：常见红色 PN532 模块出厂是 I2C 或 HSU 模式，必须切到 SPI。
2. **CS 引脚**：代码里 `HomeKeyPins` 的 `ss` 必须和实际接线一致。
3. **供电**：3V3 供电不足会导致能读版本但后续命令失败，可尝试独立供电。
4. **MISO 悬空**：状态字节持续为 `0xFF` 通常是 MISO 没接好或 CS 没真正选中。
5. **线长**：SPI 跳线过长会不稳定，尽量缩短。

可以先跑 `examples/PN532Diagnostic`：它只验证 SPI 传输、固件版本、RFConfiguration 和 Type-A 发现，不涉及 HomeKey，能把硬件问题和协议问题分开。

## 4.2 编译报 PN532 相关 API 不存在

典型报错：

```
'class PN532' has no member named 'inCommunicateThru'
no matching function for call to 'PN532::readPassiveTargetID(...)'
```

原因是 `libraries` 目录里残留了旧版 Seeed PN532 或 Adafruit PN532 库，Arduino 解析到了另一个 `PN532.h`。本库的传输层是内置的，**不需要任何外部 PN532 库**。删掉多余的 PN532 目录、确认只有一份 `HomeKeyESP32`，然后重启 Arduino IDE。

## 4.3 手机靠近毫无反应，日志显示 `GID bytes: 0`

不是硬件故障。Reader Key 还没配置，库主动暂停 ECP 轮询。处理：

1. 确认 `homeKey.addNFCAccessService()` 已调用，且在同一 `SpanAccessory` 下。
2. 在 Apple Home 里为配件添加门钥匙。
3. 观察日志直到出现 `Paired controller issuer records: 1` 和 `GID bytes: 8`。

## 4.4 重启后凭证消失、`issuers: 0`

先确认上传时 **Tools → Erase All Flash Before Sketch Upload = Disabled**。若被清空，配对和 Reader Key 都会一起消失，只能重新配对。

如果没清空仍然丢：早期版本在 `setup()` 里提前同步控制器，会把“尚未加载的空列表”当成取消配对而删除 Reader Key。1.0.0 已改为在 `loop()` 首次 `poll()` 之后同步。看到下面两行说明恢复正常：

```
[HomeKey] Reconciling issuers after HomeSpan restored its paired-controller list.
[HomeKey] Reader Key: present; GID bytes: 8; sub-ID bytes: 8; issuers: 1; endpoints: 1
```

## 4.5 iPhone 可以，Apple Watch 认证失败

历史现象是 `ENVELOPE 2 failed: SW=6F00` + `ATTESTATION failed`。根因是 PN532 返回较长 APDU 响应时使用扩展帧（16 位长度），旧解析只处理了 8 位长度的标准帧。1.0.0 的适配层已同时支持两种帧并校验长度与校验和。

如果仍复现，请提供：

```
[NFC] APDU transport failed (INS=0x.., command=.. bytes): ...
```

有这行说明 PN532 根本没交付响应；没有这行而直接 `SW=6F00`，则要看终端返回的 APDU 状态，方向不同。

## 4.6 认证成功后手机没拿走，又被二次识别

`INRelease` 只释放 PN532 当前登记的目标，不代表设备已经离开感应区。库内用 TagRemovalGuard 处理：认证结束后不再立刻重开 ECP，而是连续检测不到目标才重新武装，日志为：

```
[NFC] Target removed; reader re-armed.
```

偶发 `Auth0 response invalid` / `reason 1` 通常就是这种同一张卡在场内被再次触发的一次独立认证尝试，不是凭证失效。

## 4.7 Home App 里锁状态不同步

- 只 `setVal()` 到 `LockCurrentState` 才会通知 Controller；改 `LockTargetState` 不会。
- 不要自己再造一个 `Characteristic::LockCurrentState` 对象，一个服务里只应有一个。
- 回调中访问 characteristic 需要保存指针（示例用全局 `currentState` / `targetState`）。
- 如果 `update()` 里已打印日志但 App 不刷新，问题在事件通知或 HomeKit 连接，而不是 NFC。

## 4.8 卡面颜色不生效

`HardwareFinish`（UUID `0x026C`）需要在 `AccessoryInformation` 创建之后立即调用 `setCardFinish()`。另外，同一 Apple Home 家庭中，最先添加的门锁的样式可能影响整个家庭的 Home Key 卡面，已经添加到 Wallet 的钥匙不一定随固件更新立即变色。

## 4.9 空闲时日志刷屏

早期版本会在空闲轮询时反复打印 `InCommunicateThru status byte` 的诊断。1.0.0 已只在异常时输出，并去掉了重复的凭证摘要行。若仍频繁出现，说明 ECP 轮询确实在持续失败，结合 4.1 检查硬件。

***

# 5. 版权与许可

## 5.1 本库许可证：MIT License

本库采用 **MIT License**，允许使用、修改、再分发，也允许用于商业项目；再分发时需保留版权声明和许可证文本。完整文本见根目录 `LICENSE`，其中同时保留了上游 HomeKey-ESP32 的版权声明。

采用 MIT 不代表可以删除上游项目已有的版权声明。随库分发的文件对应的许可证都在根目录保留：

| 文件 | 内容 |
| --- | --- |
| `LICENSE` | 本库 MIT 许可 + 上游 HomeKey-ESP32 版权声明 |
| `LICENSE-DigitalDoorKey` | DigitalDoorKey（MIT） |
| `LICENSE-HomeSpan-reference` | HomeSpan 参考许可（HomeSpan 本身作为外部依赖安装） |
| `LICENSE-Seeed-PN532` | Seeed-Studio/PN532（BSD 3-Clause） |
| `THIRD_PARTY_NOTICES.md` | 第三方组件与来源汇总 |

## 5.2 上游项目与第三方组件

- [HomeKey-ESP32](https://github.com/rednblkx/HomeKey-ESP32)：HomeKey 在 ESP32 上的开源实现与架构参考（MIT）。
- [DigitalDoorKey](https://github.com/rednblkx/DigitalDoorKey)：HomeKey 协议与认证会话实现（MIT）。
- [HomeSpan](https://github.com/HomeSpan/HomeSpan)：Arduino-ESP32 的 HomeKit 框架（MIT），作为外部依赖安装。
- [Seeed-Studio PN532](https://github.com/Seeed-Studio/PN532) 1.1.0：SPI 传输层子集内置在 `src/third_party/SeeedPN532/`（BSD 3-Clause）。
- TinyCBOR、libsodium、mbedTLS：来自 ESP32 Arduino Core 的平台组件，不随本库复制。

## 5.3 Apple 商标与非官方声明

Apple、Apple Home、HomeKey、iPhone 和 Apple Watch 等名称及相关商标归其各自权利人所有。HomeKeyESP32 是独立的开源开发项目，与 Apple Inc. 没有隶属、赞助、认可或官方合作关系。

本项目围绕公开资料、开源实现和协议研究成果开发，不代表 Apple 官方实现，也不代表获得 Apple 认证。Apple 可能随系统版本调整相关行为，未来版本的兼容性不作保证。

## 5.4 安全与免责声明

本项目是个人学习和开发项目。认证通过、HomeKit 状态更新和真实机械机构完成动作，是三个不同层次的结果。接入真实门禁前，开发者必须自行评估设备、电源、执行器、机械结构、传感器、故障处理、应急进入方式和网络安全。

本项目按“现状”提供，不对适销性、特定用途适用性、持续兼容性或物理门锁安全作出保证。请勿仅依赖未经完整安全评估的开发板和实验代码保护人员或财产安全。

***

# 6. 感谢

感谢所有让这个项目成为可能的开发者和研究者：

- **rednblkx**：HomeKey-ESP32 与 DigitalDoorKey，为 ESP32 上的 HomeKey 实现提供了最重要的开源基础。
- **HomeSpan / Gregg Elliott**：提供了易用的 Arduino HomeKit 框架。
- **Seeed Studio、Adafruit 及 PN532 社区贡献者**：提供 PN532 硬件资料和 Arduino 驱动生态。
- **HomeKey 协议研究社区**：包括上游项目致谢中提到的 kormax、kupa22 等研究者，他们的工作帮助更多开发者理解 HomeKey 与 HomeKit 机制。
- **Arduino、ESP32 与开源硬件社区**：提供工具、示例、讨论和问题排查经验。

最后，也感谢愿意尝试、反馈问题和改进 HomeKeyESP32 的每一位使用者。这个项目来自一个高中生的业余兴趣，希望它也能成为其他人学习 NFC、ESP32、HomeKit 和嵌入式开发的一个起点。

***

# 7. 问题反馈与发布信息

作者：**Leo Yuan（袁睿强）**


邮箱：**yuanruiqiang2022@icloud.com**


GitHub：[`https://github.com/nhyrq`](https://github.com/nhyrq)

报告问题时，建议提供：

- ESP32 开发板型号与 Arduino-ESP32 Core 版本；
- HomeSpan 版本；
- PN532 模块类型、供电方式、拨码状态与引脚配置；
- 完整的编译错误或串口日志（尤其是 `HomeKey error N` 与实际认证结果）；
- 使用的是 iPhone 还是 Apple Watch，问题发生在发现、认证、凭证配置还是 HomeKit 状态同步阶段。

请勿在公开 issue、截图或日志中粘贴私钥、完整凭证材料、配对秘密或其他敏感数据。

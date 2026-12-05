# Third-party notices

## HomeKeyESP32 Arduino integration

Copyright (c) 2026 Leo Yuan (袁睿强).

The original Arduino port, integration work, and modifications authored by Leo
Yuan are licensed under the MIT License. See the repository-root `LICENSE`.
The root MIT notice also retains the upstream HomeKey-ESP32 copyright notice;
this does not replace the separate notices and licenses below.

## HomeKey-ESP32

Source URL: https://github.com/rednblkx/HomeKey-ESP32
License: MIT. Portions derived from this project retain the upstream copyright
and license notice in `LICENSE`.

## DigitalDoorKey

The HomeKey protocol engine source subset is included from the upstream
DigitalDoorKey component. License: MIT. See `LICENSE-DigitalDoorKey`.

## HomeSpan

HomeSpan is an external Arduino library dependency and is not included in this
archive. The NFCAccess adapter follows the HomeSpan API and the original
HomeKey-ESP32 integration. The reference license is retained in
`LICENSE-HomeSpan-reference`.

## Seeed Studio PN532 Arduino library (SPI transport subset)

This library vendors the SPI transport implementation and its interface headers
from Seeed-Studio/PN532, Arduino branch version 1.1.0:
https://github.com/Seeed-Studio/PN532

Only the SPI transport files required by HomeKeyESP32 are included under
`src/third_party/SeeedPN532/`. The HomeKey adapter issues the required PN532
commands through that transport. Unused I2C, HSU, SWHSU, NDEF and general-purpose
MIFARE helpers are not bundled.

License: BSD 3-Clause. See `LICENSE-Seeed-PN532`. The upstream copyright notices
and license conditions are retained.

## TinyCBOR / libsodium

The HomeKey cryptographic/CBOR code uses the ESP32 Arduino core's bundled
platform components where available. These components are not copied into this
library; their upstream license and notice files remain with the ESP32 Arduino
core distribution.

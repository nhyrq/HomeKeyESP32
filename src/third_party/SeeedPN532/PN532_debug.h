/*
 * Copyright (c) 2012, Adafruit Industries
 * Copyright (c) 2013, Seeed Technology Inc.
 * SPDX-License-Identifier: BSD-3-Clause
 * Source adapted from Seeed-Studio/PN532 v1.1.0.
 */
#ifndef __DEBUG_H__
#define __DEBUG_H__

#include "Arduino.h"

#ifdef SEEED_XIAO_M0
    #define PN532_DEBUG_SERIAL Serial
#elif defined(ARDUINO_SAMD_VARIANT_COMPLIANCE)
    #define PN532_DEBUG_SERIAL SerialUSB
#else
    #define PN532_DEBUG_SERIAL Serial
#endif

#ifdef DEBUG
#define DMSG(args...) PN532_DEBUG_SERIAL.print(args)
#define DMSG_STR(str) PN532_DEBUG_SERIAL.println(str)
#define DMSG_HEX(num)                                 \
    PN532_DEBUG_SERIAL.print(' ');                    \
    PN532_DEBUG_SERIAL.print((num >> 4) & 0x0F, HEX); \
    PN532_DEBUG_SERIAL.print(num & 0x0F, HEX)
#define DMSG_INT(num)              \
    PN532_DEBUG_SERIAL.print(' '); \
    PN532_DEBUG_SERIAL.print(num)
#else
#define DMSG(args...)
#define DMSG_STR(str)
#define DMSG_HEX(num)
#define DMSG_INT(num)
#endif

#endif

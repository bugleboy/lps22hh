/*****************************************************************************
* Product: LPS22HH driver tests - register-level device model
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*
* Models the documented behaviour the driver relies on and records a
* violation when the driver breaks a datasheet rule. It cannot prove timing or
* electrical behaviour; the hardware tests do that.
*****************************************************************************/
#ifndef FAKE_DEV_H
#define FAKE_DEV_H

#include "lps22hh.h"

typedef struct {
    int32_t press;
    int16_t temp;
} FakeSample;

typedef enum {
    FAKE_FAIL_BEFORE = 0,       /* the device never saw the transaction */
    FAKE_FAIL_AFTER,            /* it took full effect, then an error */
    FAKE_FAIL_PARTIAL           /* reads stop after failBytes; writes are
                                * as FAKE_FAIL_BEFORE */
} FakeFailMode;

typedef struct {
    uint8_t regs[128];
    FakeSample fifo[LPS22HH_FIFO_DEPTH];
    uint32_t fifoHead;
    uint32_t fifoLevel;
    bool fifoOvr;
    uint32_t nowMs;
    uint32_t bootEndMs;         /* no register access before this time */
    uint32_t bootOnEndMs;       /* BOOT_ON reads 1 until this time */
    uint32_t busyEndMs;         /* end of the software reset */
    uint32_t shotEndMs;         /* end of the one-shot conversion */
    bool shotBusy;
    bool stuck;                 /* reset and one-shot never finish */
    FakeSample next;            /* result of the next one-shot */
    uint32_t transactions;
    uint32_t failAt;            /* 1-based transaction to fail; 0 = none */
    uint32_t failCount;         /* transactions in a row that fail */
    FakeFailMode failMode;
    uint32_t failBytes;
    uint32_t midAt;             /* new sample before this 1-based byte of
                                * the next burst read; 0 = none */
    FakeSample mid;
    bool holdPress;             /* BDU freeze, separate per output */
    bool holdTemp;
    bool pendPress;             /* conversion finished during the freeze */
    bool pendTemp;
    FakeSample pend;
    uint32_t maxBurst;
    bool fssRead;
    char const *violation;      /* first broken rule, or NULL */
} FakeDev;

void FakeDev_ctor(FakeDev *me);
LPS22HH_Bus FakeDev_bus(FakeDev *me);
void FakeDev_push(FakeDev *me, int32_t press, int16_t temp);
bool FakeDev_intPin(FakeDev const *me);

#endif /* FAKE_DEV_H */

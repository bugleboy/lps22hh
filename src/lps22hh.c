/*****************************************************************************
* Product: LPS22HH pressure sensor driver (I2C)
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*
* DS = ST datasheet DocID030890 Rev 2, AN = ST AN5209 Rev 2.
*****************************************************************************/
#include "lps22hh.h"                                          /* driver API */
#include "lps22reg.h"                                       /* register map */

#include <stddef.h>

/* Local-scope objects -----------------------------------------------------*/
#define BOOT_MS             5U      /* boot takes 4.5 ms at most (AN 6) */
#define RESET_POLLS         5U      /* reset takes tens of us (AN 6) */
#define ONE_SHOT_POLLS      40U     /* typ. 13.2 ms, low noise (AN Table 3) */
#define SAMPLE_BYTES        5U      /* pressure 3, temperature 2 */
#define CHUNK_SAMPLES       8U      /* FIFO samples per bus transaction */

#define INT_ALL             (LPS22HH_INT_DRDY | LPS22HH_INT_FIFO_OVR \
                             | LPS22HH_INT_FIFO_WTM | LPS22HH_INT_FIFO_FULL)

static LPS22HH_Status readRegs(LPS22HH const *me, uint8_t reg,
                               uint8_t *buf, uint16_t len);
static LPS22HH_Status writeReg(LPS22HH const *me, uint8_t reg, uint8_t val);
static LPS22HH_Status writeIntOff(LPS22HH const *me, uint8_t reg,
                                  uint8_t val);
static LPS22HH_Status waitBits(LPS22HH const *me, uint8_t reg, uint8_t mask,
                               uint8_t want, uint32_t polls);
static LPS22HH_Status dropSample(LPS22HH const *me);
static LPS22HH_Status checkReady(LPS22HH const *me);
static LPS22HH_Status checkConfig(LPS22HH const *me);
static void decode(uint8_t const *raw, LPS22HH_Sample *sample);

/*..........................................................................*/
static LPS22HH_Status readRegs(LPS22HH const *me, uint8_t reg,
                               uint8_t *buf, uint16_t len)
{
    return (me->bus.read(me->bus.ctx, reg, buf, len) == 0)
           ? LPS22HH_OK : LPS22HH_E_BUS;
}
/*..........................................................................*/
static LPS22HH_Status writeReg(LPS22HH const *me, uint8_t reg, uint8_t val) {
    return (me->bus.write(me->bus.ctx, reg, &val, 1U) == 0)
           ? LPS22HH_OK : LPS22HH_E_BUS;
}
/*..........................................................................*/
/* For writes that can switch the interrupt output off. If an interrupt is
* active at that moment, the device carries out the write but does not
* acknowledge it. ST does not document this; it was measured on the real part,
* see docs/design.md. Repeating these writes is harmless, and by then the
* output is off. A real bus fault fails twice.
*/
static LPS22HH_Status writeIntOff(LPS22HH const *me, uint8_t reg, uint8_t val)
{
    LPS22HH_Status st = writeReg(me, reg, val);

    if (st != LPS22HH_OK) {
        st = writeReg(me, reg, val);
    }
    return st;
}
/*..........................................................................*/
/* Wait at least 1 ms, then read; repeat until the bits in mask read as want,
* or give up after the given number of polls.
*/
static LPS22HH_Status waitBits(LPS22HH const *me, uint8_t reg, uint8_t mask,
                               uint8_t want, uint32_t polls)
{
    LPS22HH_Status st = LPS22HH_E_TIMEOUT;
    uint32_t i;

    for (i = 0U; (i < polls) && (st == LPS22HH_E_TIMEOUT); ++i) {
        uint8_t val = 0U;

        me->bus.delayMs(me->bus.ctx, 1U);
        st = readRegs(me, reg, &val, 1U);
        if ((st == LPS22HH_OK) && ((val & mask) != want)) {
            st = LPS22HH_E_TIMEOUT;                      /* still busy */
        }
    }
    return st;
}
/*..........................................................................*/
/* Throw away any unread sample. This also ends a register freeze left by a
* burst that failed part way: BDU holds back new data until the high bytes
* have been read (AN 5.5).
*/
static LPS22HH_Status dropSample(LPS22HH const *me) {
    uint8_t raw[SAMPLE_BYTES];

    return readRegs(me, REG_PRESS_OUT_XL, raw, SAMPLE_BYTES);
}
/*..........................................................................*/
static LPS22HH_Status checkReady(LPS22HH const *me) {
    LPS22HH_Status st = LPS22HH_OK;

    if (me == NULL) {
        st = LPS22HH_E_ARG;
    }
    else if (!me->initDone) {
        st = LPS22HH_E_STATE;
    }
    else {
        /* ready */
    }
    return st;
}
/*..........................................................................*/
/* As checkReady(), and me->odr must match the device. */
static LPS22HH_Status checkConfig(LPS22HH const *me) {
    LPS22HH_Status st = checkReady(me);

    if ((st == LPS22HH_OK) && !me->configValid) {
        st = LPS22HH_E_STATE;
    }
    return st;
}
/*..........................................................................*/
/* Both fields are two's complement, least significant byte first. */
static void decode(uint8_t const *raw, LPS22HH_Sample *sample) {
    int32_t press = (int32_t)((uint32_t)raw[0]
                              | ((uint32_t)raw[1] << 8)
                              | ((uint32_t)raw[2] << 16));
    int32_t temp = (int32_t)((uint32_t)raw[3] | ((uint32_t)raw[4] << 8));

    if (press >= 0x800000) {
        press -= 0x1000000;
    }
    if (temp >= 0x8000) {
        temp -= 0x10000;           /* keeps the int16_t cast well defined */
    }
    sample->pressRaw = press;
    sample->pressPa = LPS22HH_rawToPa(press);
    sample->tempCentiC = (int16_t)temp;             /* 100 LSB/degC */
}
/*..........................................................................*/
int32_t LPS22HH_rawToPa(int32_t raw) {
    /* 100 Pa/hPa / 4096 LSB/hPa = 25 / 1024 Pa/LSB. A 24-bit raw value times
    * 25 fits in 32 bits.
    */
    int32_t scaled = raw * 25;

    return (scaled >= 0) ? ((scaled + 512) / 1024) : ((scaled - 512) / 1024);
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_ctor(LPS22HH *me, LPS22HH_Bus const *bus) {
    LPS22HH_Status st = LPS22HH_E_ARG;

    if ((me != NULL) && (bus != NULL)) {
        if ((bus->read != NULL) && (bus->write != NULL)
            && (bus->delayMs != NULL))
        {
            me->bus = *bus;
            me->odr = LPS22HH_ODR_OFF;
            me->initDone = false;
            me->configValid = false;
            st = LPS22HH_OK;
        }
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_init(LPS22HH *me) {
    LPS22HH_Status st;
    uint8_t id = 0U;

    if (me == NULL) {
        return LPS22HH_E_ARG;
    }
    me->initDone = false;
    me->configValid = false;
    me->odr = LPS22HH_ODR_OFF;

    /* Registers are not accessible during boot, so wait before any access */
    me->bus.delayMs(me->bus.ctx, BOOT_MS);

    st = readRegs(me, REG_WHO_AM_I, &id, 1U);
    if ((st == LPS22HH_OK) && (id != WHO_AM_I_VALUE)) {
        st = LPS22HH_E_ID;
    }
    if (st == LPS22HH_OK) {
        /* BOOT and SWRESET must never overlap (AN 6) */
        st = waitBits(me, REG_INT_SOURCE, INT_SOURCE_BOOT_ON, 0U,
                      RESET_POLLS);
    }
    if (st == LPS22HH_OK) {
        st = writeIntOff(me, REG_CTRL2, CTRL2_ADD_INC | CTRL2_SWRESET);
    }
    if (st == LPS22HH_OK) {
        st = waitBits(me, REG_CTRL2, CTRL2_SWRESET, 0U, RESET_POLLS);
    }
    if (st == LPS22HH_OK) {
        /* INT_DRDY selects I3C until this is set, see NOTE01 */
        st = writeReg(me, REG_IF_CTRL, IF_CTRL_I3C_DIS);
    }
    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_CTRL1, CTRL1_BDU);
    }
    if (st == LPS22HH_OK) {
        /* SWRESET does not clear the pressure offset (AN 6) */
        st = writeReg(me, REG_RPDS_L, 0U);
    }
    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_RPDS_H, 0U);
    }
    me->initDone = (st == LPS22HH_OK);
    me->configValid = me->initDone;
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_configure(LPS22HH *me, LPS22HH_Config const *cfg) {
    LPS22HH_Status st = checkReady(me);
    uint8_t ctrl1 = CTRL1_BDU;
    uint8_t ctrl2 = CTRL2_ADD_INC;

    if (st != LPS22HH_OK) {
        return st;
    }
    if ((cfg == NULL)
        || ((uint32_t)cfg->odr > (uint32_t)LPS22HH_ODR_200HZ)
        || ((uint32_t)cfg->bandwidth > (uint32_t)LPS22HH_BW_ODR_20)
        || (cfg->lowNoise && (cfg->odr >= LPS22HH_ODR_100HZ)))
    {
        return LPS22HH_E_ARG;
    }

    if (cfg->bandwidth != LPS22HH_BW_ODR_2) {
        ctrl1 |= CTRL1_EN_LPFP;
    }
    if (cfg->bandwidth == LPS22HH_BW_ODR_20) {
        ctrl1 |= CTRL1_LPFP_CFG;
    }
    if (cfg->lowNoise) {
        ctrl2 |= CTRL2_LOW_NOISE;
    }
    if (cfg->intActiveLow) {
        ctrl2 |= CTRL2_INT_LOW;
    }
    if (cfg->intOpenDrain) {
        ctrl2 |= CTRL2_OPEN_DRAIN;
    }

    /* A failed write may still have reached the device, so its settings are
    * unknown until every step below has succeeded.
    */
    me->configValid = false;

    /* LOW_NOISE_EN may only change in power-down (DS 9.7) */
    st = writeReg(me, REG_CTRL1, ctrl1);
    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_CTRL2, ctrl2);
    }
    if (st == LPS22HH_OK) {
        st = dropSample(me);                /* belongs to the old settings */
    }
    if ((st == LPS22HH_OK) && (cfg->odr != LPS22HH_ODR_OFF)) {
        ctrl1 |= (uint8_t)((uint32_t)cfg->odr << CTRL1_ODR_POS);
        st = writeReg(me, REG_CTRL1, ctrl1);
    }
    if (st == LPS22HH_OK) {
        me->odr = cfg->odr;
        me->configValid = true;
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_setInterrupts(LPS22HH const *me, uint8_t sources) {
    LPS22HH_Status st = checkReady(me);

    if (st == LPS22HH_OK) {
        if ((sources & (uint8_t)~INT_ALL) != 0U) {
            st = LPS22HH_E_ARG;
        }
        else {
            /* INT_* values match the CTRL_REG3 bits; INT_S stays 00 */
            st = writeIntOff(me, REG_CTRL3, sources);
        }
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_read(LPS22HH const *me, LPS22HH_Sample *sample,
                            bool *overrun)
{
    LPS22HH_Status st = checkConfig(me);
    uint8_t flags = 0U;
    uint8_t raw[SAMPLE_BYTES] = { 0U };

    if (st != LPS22HH_OK) {
        return st;
    }
    if (sample == NULL) {
        return LPS22HH_E_ARG;
    }
    if (me->odr == LPS22HH_ODR_OFF) {
        return LPS22HH_E_STATE;
    }

    /* P_DA alone decides, because it alone drives INT_DRDY. If a sample
    * arrives during a burst, P_DA can stay set with T_DA clear; waiting for
    * both would then leave the pin active for good.
    */
    st = readRegs(me, REG_STATUS, &flags, 1U);
    if ((st == LPS22HH_OK) && ((flags & STATUS_P_DA) == 0U)) {
        st = LPS22HH_NOT_READY;
    }
    if (st == LPS22HH_OK) {
        /* Ascending order in one burst: required by BDU (AN 5.5) */
        st = readRegs(me, REG_PRESS_OUT_XL, raw, SAMPLE_BYTES);
    }
    if (st == LPS22HH_OK) {
        decode(raw, sample);
        if (overrun != NULL) {
            *overrun = ((flags & (STATUS_P_OR | STATUS_T_OR)) != 0U);
        }
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_readOneShot(LPS22HH const *me,
                                   LPS22HH_Sample *sample)
{
    LPS22HH_Status st = checkConfig(me);
    uint8_t ctrl2 = 0U;
    uint8_t raw[SAMPLE_BYTES] = { 0U };

    if (st != LPS22HH_OK) {
        return st;
    }
    if (sample == NULL) {
        return LPS22HH_E_ARG;
    }
    if (me->odr != LPS22HH_ODR_OFF) {
        return LPS22HH_E_STATE;
    }

    st = dropSample(me);
    if (st == LPS22HH_OK) {
        st = readRegs(me, REG_CTRL2, &ctrl2, 1U);    /* keep pin settings */
    }
    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_CTRL2, (uint8_t)(ctrl2 | CTRL2_ONE_SHOT));
    }
    if (st == LPS22HH_OK) {
        /* Wait for the data flags, which dropSample() cleared. ONE_SHOT is no
        * guide: AN 3.2 says it clears when the outputs are updated, but the
        * real part clears it milliseconds earlier (docs/design.md).
        */
        st = waitBits(me, REG_STATUS, STATUS_P_DA | STATUS_T_DA,
                      STATUS_P_DA | STATUS_T_DA, ONE_SHOT_POLLS);
    }
    if (st == LPS22HH_OK) {
        st = readRegs(me, REG_PRESS_OUT_XL, raw, SAMPLE_BYTES);
    }
    if (st == LPS22HH_OK) {
        decode(raw, sample);
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_fifoStart(LPS22HH const *me, uint8_t watermark) {
    LPS22HH_Status st = checkConfig(me);

    if (st != LPS22HH_OK) {
        return st;
    }
    if ((watermark == 0U) || (watermark > LPS22HH_WTM_MAX)) {
        return LPS22HH_E_ARG;
    }

    /* Bypass clears the FIFO, and the watermark must not change while the
    * FIFO is running (AN 9.2.1)
    */
    st = writeReg(me, REG_FIFO_CTRL, FIFO_MODE_BYPASS);
    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_FIFO_WTM, watermark);
    }
    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_FIFO_CTRL, FIFO_MODE_STREAM);
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_fifoStop(LPS22HH const *me) {
    LPS22HH_Status st = checkReady(me);

    if (st == LPS22HH_OK) {
        st = writeReg(me, REG_FIFO_CTRL, FIFO_MODE_BYPASS);
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_fifoStatus(LPS22HH const *me,
                                  LPS22HH_FifoStatus *status)
{
    LPS22HH_Status st = checkReady(me);
    uint8_t raw[2] = { 0U };

    if (st != LPS22HH_OK) {
        return st;
    }
    if (status == NULL) {
        return LPS22HH_E_ARG;
    }

    /* With BDU set, STATUS1 must be read before STATUS2 (AN 5.5) */
    st = readRegs(me, REG_FIFO_STATUS1, raw, 2U);
    if (st == LPS22HH_OK) {
        status->level = raw[0];
        status->watermark = ((raw[1] & FIFO_ST2_WTM) != 0U);
        status->overrun = ((raw[1] & FIFO_ST2_OVR) != 0U);
        status->full = ((raw[1] & FIFO_ST2_FULL) != 0U);
    }
    return st;
}
/*..........................................................................*/
LPS22HH_Status LPS22HH_fifoRead(LPS22HH const *me, LPS22HH_Sample *samples,
                                uint8_t max, uint8_t *count,
                                LPS22HH_FifoStatus *status)
{
    LPS22HH_Status st = checkReady(me);
    LPS22HH_FifoStatus before = { 0U, false, false, false };
    uint8_t raw[CHUNK_SAMPLES * SAMPLE_BYTES];
    uint8_t total;
    uint8_t done = 0U;

    if (count != NULL) {
        *count = 0U;              /* so it is valid after any early return */
    }
    if (st != LPS22HH_OK) {
        return st;
    }
    if ((samples == NULL) || (count == NULL)) {
        return LPS22HH_E_ARG;
    }

    st = LPS22HH_fifoStatus(me, &before);
    total = (before.level < max) ? before.level : max;

    while ((st == LPS22HH_OK) && (done < total)) {
        uint8_t left = (uint8_t)(total - done);
        uint8_t n = (left < CHUNK_SAMPLES) ? left : (uint8_t)CHUNK_SAMPLES;

        /* The address wraps from 7Ch to 78h within a burst (DS 5.7) */
        st = readRegs(me, REG_FIFO_OUT_XL, raw,
                      (uint16_t)((uint16_t)n * SAMPLE_BYTES));
        if (st == LPS22HH_OK) {
            uint8_t i;

            for (i = 0U; i < n; ++i) {
                decode(&raw[(uint16_t)i * SAMPLE_BYTES], &samples[done]);
                ++done;
            }
        }
    }
    *count = done;
    if (status != NULL) {
        *status = before;
    }
    return st;
}
/*****************************************************************************
* NOTE01:
* INT_DRDY powers up as an input with a pull-down that chooses between I2C and
* I3C. DS 7.5 recommends setting I3C_DISABLE during configuration when I2C is
* used with INT_DRDY as an interrupt output. The board must leave the pin
* floating or low at sensor power-up; if it is high, only I3C is active and
* LPS22HH_init() returns LPS22HH_E_BUS.
*/

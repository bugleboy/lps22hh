/*****************************************************************************
* Product: LPS22HH driver tests - register-level device model
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*
* Addresses and bits are literals from the datasheet on purpose: sharing the
* driver's register header would hide a mistake in it.
*****************************************************************************/
#include "fake_dev.h"

#include <string.h>

#define LOW_NOISE_MS 14U
#define LOW_CURRENT_MS 5U

/*..........................................................................*/
static void violate(FakeDev *me, char const *why) {
    if (me->violation == NULL) {
        me->violation = why;
    }
}
/*..........................................................................*/
static void outPress(FakeDev *me, int32_t press) {
    uint32_t p = (uint32_t)press;

    me->regs[0x27] |= ((me->regs[0x27] & 0x01U) != 0U) ? 0x11U : 0x01U;
    me->regs[0x28] = (uint8_t)(p & 0xFFU);
    me->regs[0x29] = (uint8_t)((p >> 8) & 0xFFU);
    me->regs[0x2A] = (uint8_t)((p >> 16) & 0xFFU);
}
/*..........................................................................*/
static void outTemp(FakeDev *me, int16_t temp) {
    uint16_t t = (uint16_t)temp;

    me->regs[0x27] |= ((me->regs[0x27] & 0x02U) != 0U) ? 0x22U : 0x02U;
    me->regs[0x2B] = (uint8_t)(t & 0xFFU);
    me->regs[0x2C] = (uint8_t)(t >> 8);
}
/*..........................................................................*/
/* With BDU, an output that is part way through being read does not change
* until its high byte has been read (AN 5.5). That the held-back sample then
* appears as new data is this model's assumption; ST does not say.
*/
static void output(FakeDev *me, int32_t press, int16_t temp) {
    if (me->holdPress) {
        me->pendPress = true;
        me->pend.press = press;
    }
    else {
        outPress(me, press);
    }
    if (me->holdTemp) {
        me->pendTemp = true;
        me->pend.temp = temp;
    }
    else {
        outTemp(me, temp);
    }
}
/*..........................................................................*/
static void softReset(FakeDev *me) {
    static uint8_t const list[] = {
        0x0BU, 0x0CU, 0x0DU, 0x0EU, 0x10U, 0x12U, 0x13U, 0x14U, 0x27U
    };
    uint32_t i;

    for (i = 0U; i < sizeof(list); ++i) {
        me->regs[list[i]] = 0U;
    }
    me->regs[0x11] = 0x10U;
    me->holdPress = false;
    me->holdTemp = false;
    me->pendPress = false;
    me->pendTemp = false;
    me->fifoLevel = 0U;
    me->fifoOvr = false;
}
/*..........................................................................*/
static void update(FakeDev *me) {
    if (!me->stuck && (me->nowMs >= me->busyEndMs)) {
        if ((me->regs[0x11] & 0x04U) != 0U) {
            softReset(me);
        }
    }
    if (!me->stuck && me->shotBusy && (me->nowMs >= me->shotEndMs)) {
        me->shotBusy = false;
        output(me, me->next.press, me->next.temp);
    }
    me->regs[0x24] = (me->nowMs < me->bootOnEndMs) ? 0x80U : 0x00U;
    me->regs[0x25] = (uint8_t)me->fifoLevel;
    me->regs[0x26] = 0U;
    if ((me->regs[0x14] != 0U) && (me->fifoLevel >= me->regs[0x14])) {
        me->regs[0x26] |= 0x80U;
    }
    if (me->fifoOvr) {
        me->regs[0x26] |= 0x40U;
    }
    else {
        if (me->fifoLevel == LPS22HH_FIFO_DEPTH) {
            me->regs[0x26] |= 0x20U;
        }
    }
}
/*..........................................................................*/
static bool begin(FakeDev *me) {
    ++me->transactions;
    update(me);
    return me->nowMs >= me->bootEndMs;
}
/*..........................................................................*/
static bool faulty(FakeDev const *me) {
    return (me->failAt != 0U) && (me->transactions >= me->failAt)
           && (me->transactions < (me->failAt + me->failCount));
}
/*..........................................................................*/
static bool failing(FakeDev const *me, FakeFailMode mode) {
    return faulty(me) && (me->failMode == mode);
}
/*..........................................................................*/
/* Is an enabled interrupt source active, whatever the pin polarity? */
static bool intActive(FakeDev const *me) {
    uint8_t en = me->regs[0x12];

    return (((en & 0x04U) != 0U) && ((me->regs[0x27] & 0x01U) != 0U))
           || (((en & 0x08U) != 0U) && ((me->regs[0x26] & 0x40U) != 0U))
           || (((en & 0x10U) != 0U) && ((me->regs[0x26] & 0x80U) != 0U))
           || (((en & 0x20U) != 0U) && ((me->regs[0x26] & 0x20U) != 0U));
}
/*..........................................................................*/
static uint8_t readOne(FakeDev *me, uint8_t reg) {
    uint8_t val = me->regs[reg];

    if ((reg < 0x0BU) || (reg == 0x17U) || ((reg > 0x19U) && (reg < 0x24U))
        || ((reg > 0x2CU) && (reg < 0x78U)) || (reg > 0x7CU))
    {
        violate(me, "read of a reserved register");
    }
    if (reg == 0x25U) {
        me->fssRead = true;
    }
    if (reg == 0x26U) {
        if (!me->fssRead) {
            violate(me, "FIFO_STATUS2 read before FIFO_STATUS1");
        }
        me->fssRead = false;
    }
    if ((reg == 0x28U) && ((me->regs[0x10] & 0x02U) != 0U)) {
        me->holdPress = true;
    }
    if ((reg == 0x2BU) && ((me->regs[0x10] & 0x02U) != 0U)) {
        me->holdTemp = true;
    }
    if (reg == 0x2AU) {
        me->regs[0x27] &= (uint8_t)~0x11U;
        me->holdPress = false;
        if (me->pendPress) {
            me->pendPress = false;
            outPress(me, me->pend.press);
        }
    }
    if (reg == 0x2CU) {
        me->regs[0x27] &= (uint8_t)~0x22U;
        me->holdTemp = false;
        if (me->pendTemp) {
            me->pendTemp = false;
            outTemp(me, me->pend.temp);
        }
    }
    if ((reg >= 0x78U) && (reg <= 0x7CU)) {
        FakeSample const *s = &me->fifo[me->fifoHead];
        uint32_t p = (uint32_t)s->press;
        uint16_t t = (uint16_t)s->temp;

        if (me->fifoLevel == 0U) {
            violate(me, "read of an empty FIFO");
        }
        switch (reg) {
            case 0x78U: val = (uint8_t)(p & 0xFFU); break;
            case 0x79U: val = (uint8_t)((p >> 8) & 0xFFU); break;
            case 0x7AU: val = (uint8_t)((p >> 16) & 0xFFU); break;
            case 0x7BU: val = (uint8_t)(t & 0xFFU); break;
            default: {
                val = (uint8_t)(t >> 8);
                me->fifoHead = (me->fifoHead + 1U) % LPS22HH_FIFO_DEPTH;
                me->fifoLevel -= (me->fifoLevel > 0U) ? 1U : 0U;
                me->fifoOvr = false;
                break;
            }
        }
    }
    return val;
}
/*..........................................................................*/
static int32_t busRead(void *ctx, uint8_t reg, uint8_t *buf, uint16_t len) {
    FakeDev *me = ctx;
    uint16_t i;

    if (!begin(me) || failing(me, FAKE_FAIL_BEFORE)) {
        return -1;
    }
    if (((me->regs[0x11] & 0x10U) == 0U) && (len > 1U)) {
        violate(me, "burst without address increment");
    }
    if ((reg >= 0x78U) && ((len % 5U) != 0U)) {
        violate(me, "incomplete FIFO sample read");
    }
    me->maxBurst = (len > me->maxBurst) ? len : me->maxBurst;
    for (i = 0U; i < len; ++i) {
        if (failing(me, FAKE_FAIL_PARTIAL) && (i >= me->failBytes)) {
            return -1;
        }
        if ((len > 1U) && (me->midAt == (i + 1U))) {
            me->midAt = 0U;
            FakeDev_push(me, me->mid.press, me->mid.temp);
        }
        buf[i] = readOne(me, reg);
        reg = (reg == 0x2CU) ? 0x28U
              : ((reg == 0x7CU) ? 0x78U : (uint8_t)(reg + 1U));
    }
    return faulty(me) ? -1 : 0;
}
/*..........................................................................*/
static int32_t busWrite(void *ctx, uint8_t reg,
                        uint8_t const *buf, uint16_t len)
{
    FakeDev *me = ctx;
    uint8_t val = buf[0];
    bool nack = false;

    if (!begin(me) || failing(me, FAKE_FAIL_BEFORE)
        || failing(me, FAKE_FAIL_PARTIAL))
    {
        return -1;
    }
    if (len != 1U) {
        violate(me, "unexpected multi-byte write");
    }
    switch (reg) {
        case 0x0EU: {
            if ((val & 0x61U) != 0U) {
                violate(me, "IF_CTRL reserved bits or I2C disabled");
            }
            break;
        }
        case 0x10U: {
            if ((val & 0x02U) == 0U) {
                violate(me, "BDU cleared");
            }
            if ((val & 0x81U) != 0U) {
                violate(me, "CTRL_REG1 reserved bit or 3-wire SPI set");
            }
            if (((val >> 4) >= 6U) && ((me->regs[0x11] & 0x02U) != 0U)) {
                violate(me, "low noise at 100 or 200 Hz");
            }
            break;
        }
        case 0x11U: {
            if ((val & 0x08U) != 0U) {
                violate(me, "CTRL_REG2 reserved bit set");
            }
            if ((val & 0x84U) == 0x84U) {
                violate(me, "BOOT and SWRESET together");
            }
            if (((val & 0x04U) != 0U) && (me->nowMs < me->bootOnEndMs)) {
                violate(me, "SWRESET during boot");
            }
            if ((me->regs[0x10] & 0x70U) != 0U) {
                if (((val ^ me->regs[0x11]) & 0x02U) != 0U) {
                    violate(me, "LOW_NOISE_EN changed while running");
                }
                if ((val & 0x01U) != 0U) {
                    violate(me, "ONE_SHOT in continuous mode");
                }
            }
            if ((val & 0x04U) != 0U) {
                me->busyEndMs = me->nowMs + 1U;
                /* Measured: an active interrupt output goes off at once and
                * the write is carried out but not acknowledged.
                */
                nack = intActive(me);
                me->regs[0x12] = 0U;
            }
            if ((val & 0x01U) != 0U) {
                /* Measured: the bit reads 0 long before the data is ready */
                val &= 0xFEU;
                me->shotBusy = true;
                me->shotEndMs = me->nowMs + (((val & 0x02U) != 0U)
                                             ? LOW_NOISE_MS : LOW_CURRENT_MS);
            }
            break;
        }
        case 0x12U: {
            if ((val & 0xC0U) != 0U) {
                violate(me, "CTRL_REG3 reserved bits set");
            }
            nack = intActive(me) && ((val & 0x3CU) == 0U);      /* as above */
            break;
        }
        case 0x13U: {
            if ((val & 0xF0U) != 0U) {
                violate(me, "FIFO_CTRL reserved bits set");
            }
            if ((val & 0x03U) == 0U) {
                me->fifoLevel = 0U;
                me->fifoOvr = false;
            }
            break;
        }
        case 0x14U: {
            if ((me->regs[0x13] & 0x03U) != 0U) {
                violate(me, "watermark changed while the FIFO is running");
            }
            break;
        }
        case 0x18U:                                     /* RPDS_L, RPDS_H */
        case 0x19U: {
            break;
        }
        default: {
            violate(me, "write to an unexpected register");
            break;
        }
    }
    me->regs[reg] = val;
    return (nack || failing(me, FAKE_FAIL_AFTER)) ? -1 : 0;
}
/*..........................................................................*/
static void busDelay(void *ctx, uint32_t ms) {
    FakeDev *me = ctx;

    me->nowMs += ms;
}
/*..........................................................................*/
void FakeDev_ctor(FakeDev *me) {
    memset(me, 0, sizeof(*me));
    me->regs[0x0F] = 0xB3U;
    me->regs[0x11] = 0x10U;
    me->bootEndMs = 5U;
    me->failCount = 1U;
}
/*..........................................................................*/
LPS22HH_Bus FakeDev_bus(FakeDev *me) {
    LPS22HH_Bus bus = { &busRead, &busWrite, &busDelay, me };

    return bus;
}
/*..........................................................................*/
/* One new conversion result, as in continuous mode. */
void FakeDev_push(FakeDev *me, int32_t press, int16_t temp) {
    output(me, press, temp);
    if ((me->regs[0x13] & 0x03U) != 0U) {
        uint32_t tail = (me->fifoHead + me->fifoLevel) % LPS22HH_FIFO_DEPTH;

        me->fifo[tail].press = press;
        me->fifo[tail].temp = temp;
        if (me->fifoLevel == LPS22HH_FIFO_DEPTH) {
            me->fifoHead = (me->fifoHead + 1U) % LPS22HH_FIFO_DEPTH;
            me->fifoOvr = true;
        }
        else {
            ++me->fifoLevel;
        }
    }
    update(me);
}
/*..........................................................................*/
bool FakeDev_intPin(FakeDev const *me) {
    return intActive(me) != ((me->regs[0x11] & 0x40U) != 0U);
}

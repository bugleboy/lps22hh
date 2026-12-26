/*****************************************************************************
* Product: LPS22HH pressure sensor driver (I2C)
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*
* Written from ST datasheet DocID030890 Rev 2 ("DS") and application note
* AN5209 Rev 2 ("AN").
*
* - No dynamic allocation, no global state, no HAL dependency.
* - Blocking. Never call it from an interrupt handler: let the handler set a
*   flag, then call the driver from the main loop.
* - Not reentrant. With an RTOS, the caller locks if tasks share one device
*   or one bus.
*****************************************************************************/
#ifndef LPS22HH_H
#define LPS22HH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 7-bit I2C addresses, selected by the SA0 pin (DS 7.2.1) */
#define LPS22HH_ADDR_SA0_LOW    0x5CU
#define LPS22HH_ADDR_SA0_HIGH   0x5DU

#define LPS22HH_FIFO_DEPTH      128U
#define LPS22HH_WTM_MAX         127U

/* Samples to discard after a filter, rate or bandwidth change (AN Table 7) */
#define LPS22HH_SETTLE_SAMPLES  2U

typedef enum {
    LPS22HH_OK = 0,
    LPS22HH_NOT_READY,          /* no new sample yet; not an error */
    LPS22HH_E_ARG,              /* invalid argument or combination */
    LPS22HH_E_STATE,            /* call not valid in the current state */
    LPS22HH_E_BUS,              /* bus callback reported a failure */
    LPS22HH_E_ID,               /* WHO_AM_I did not match */
    LPS22HH_E_TIMEOUT           /* device did not finish in time */
} LPS22HH_Status;

typedef enum {                  /* DS Table 18 */
    LPS22HH_ODR_OFF = 0,        /* power-down; use for one-shot reads */
    LPS22HH_ODR_1HZ,
    LPS22HH_ODR_10HZ,
    LPS22HH_ODR_25HZ,
    LPS22HH_ODR_50HZ,
    LPS22HH_ODR_75HZ,
    LPS22HH_ODR_100HZ,
    LPS22HH_ODR_200HZ
} LPS22HH_Odr;

typedef enum {                  /* device bandwidth, DS Table 19 */
    LPS22HH_BW_ODR_2 = 0,       /* additional low-pass filter off */
    LPS22HH_BW_ODR_9,
    LPS22HH_BW_ODR_20
} LPS22HH_Bandwidth;

/* INT_DRDY sources; combine with |. The device ORs them onto one pin. */
#define LPS22HH_INT_NONE        0x00U
#define LPS22HH_INT_DRDY        0x04U
#define LPS22HH_INT_FIFO_OVR    0x08U
#define LPS22HH_INT_FIFO_WTM    0x10U
#define LPS22HH_INT_FIFO_FULL   0x20U

/*
* Bus callbacks. Transfer len bytes starting at register reg in ONE bus
* transaction (repeated start for reads) and return 0 on success, anything
* else on failure. The I2C address belongs in ctx; the driver never sees it.
*/
typedef int32_t (*LPS22HH_ReadFn)(void *ctx, uint8_t reg,
                                  uint8_t *buf, uint16_t len);
typedef int32_t (*LPS22HH_WriteFn)(void *ctx, uint8_t reg,
                                   uint8_t const *buf, uint16_t len);
/* Must wait at least ms milliseconds. */
typedef void (*LPS22HH_DelayFn)(void *ctx, uint32_t ms);

typedef struct {
    LPS22HH_ReadFn read;
    LPS22HH_WriteFn write;
    LPS22HH_DelayFn delayMs;
    void *ctx;                  /* passed to every callback; may be NULL */
} LPS22HH_Bus;

typedef struct {
    LPS22HH_Odr odr;
    LPS22HH_Bandwidth bandwidth;
    bool lowNoise;              /* not available at 100 and 200 Hz */
    bool intActiveLow;
    bool intOpenDrain;          /* see the pull-up warning below */
} LPS22HH_Config;
/*
* Pull-up warning: the sensor samples INT_DRDY at its power-up to choose
* between I2C and I3C (DS 7.5). The pin must be low or floating at that
* moment. A pull-up to VDD_IO, as an open-drain output normally needs, selects
* I3C only, and LPS22HH_init() then fails with LPS22HH_E_BUS.
*/

typedef struct {
    int32_t pressRaw;           /* 4096 LSB/hPa, full resolution */
    int32_t pressPa;            /* rounded to the nearest pascal */
    int16_t tempCentiC;         /* 0.01 degC */
} LPS22HH_Sample;

typedef struct {
    uint8_t level;              /* unread samples, 0..128 */
    bool watermark;
    bool overrun;               /* a sample was overwritten in the FIFO */
    bool full;
} LPS22HH_FifoStatus;

/* Device object. Allocate one per sensor; treat the members as private. */
typedef struct {
    LPS22HH_Bus bus;
    LPS22HH_Odr odr;
    bool initDone;
    bool configValid;           /* odr matches what the device is doing */
} LPS22HH;

/* Bind the object to a bus. Performs no bus traffic. */
LPS22HH_Status LPS22HH_ctor(LPS22HH *me, LPS22HH_Bus const *bus);

/*
* Wait for boot, check WHO_AM_I, reset the registers and disable I3C. The
* device is left powered down, ready for one-shot reads, with any pressure
* offset (RPDS) cleared. Call again to recover after a device reset.
*/
LPS22HH_Status LPS22HH_init(LPS22HH *me);

/*
* Apply rate, bandwidth, noise mode and pin settings. The device passes
* through power-down, so the filter restarts: see LPS22HH_SETTLE_SAMPLES.
* A sample left over from the old settings is thrown away.
*
* If a bus error interrupts this call, the device settings are unknown. Reads
* and LPS22HH_fifoStart() then return LPS22HH_E_STATE until a later
* LPS22HH_configure() or LPS22HH_init() succeeds.
*/
LPS22HH_Status LPS22HH_configure(LPS22HH *me, LPS22HH_Config const *cfg);

/*
* Select INT_DRDY sources: any combination of LPS22HH_INT_*.
*
* INT_DRDY is a level: it stays active while its condition is true. With an
* edge-triggered interrupt, a level that never drops gives no further edge, so
* after each edge:
* - DRDY: call LPS22HH_read() until it returns LPS22HH_NOT_READY.
* - FIFO: call LPS22HH_fifoRead() until the level is below the watermark.
* Also read after a timeout of a few sample periods, not only after an edge,
* so that a failed read or a missed edge cannot stall the application.
*/
LPS22HH_Status LPS22HH_setInterrupts(LPS22HH const *me, uint8_t sources);

/*
* Read the newest sample in continuous mode. Returns LPS22HH_NOT_READY and
* leaves *sample alone if there is nothing new, and LPS22HH_E_STATE if the
* rate is LPS22HH_ODR_OFF.
*
* overrun may be NULL; it is set true if the device reported that an unread
* sample was overwritten. False does not prove that none was lost: a read that
* ends in LPS22HH_E_BUS can use up a sample, and one can be replaced between
* the status check and the read. Use the FIFO when every sample matters.
*/
LPS22HH_Status LPS22HH_read(LPS22HH const *me, LPS22HH_Sample *sample,
                            bool *overrun);

/*
* Trigger one conversion, wait for it and read it. Needs LPS22HH_ODR_OFF.
* The low-pass filter also acts on one-shot samples (AN 4.1): with it enabled,
* discard LPS22HH_SETTLE_SAMPLES results after LPS22HH_configure().
*/
LPS22HH_Status LPS22HH_readOneShot(LPS22HH const *me,
                                   LPS22HH_Sample *sample);

/* Empty the FIFO and start streaming; watermark is 1..LPS22HH_WTM_MAX. */
LPS22HH_Status LPS22HH_fifoStart(LPS22HH const *me, uint8_t watermark);

/* Stop the FIFO and discard its contents. */
LPS22HH_Status LPS22HH_fifoStop(LPS22HH const *me);

LPS22HH_Status LPS22HH_fifoStatus(LPS22HH const *me,
                                  LPS22HH_FifoStatus *status);

/*
* Read up to max samples, oldest first. *count is the number stored, and it
* stays correct if a bus error ends the read early. status may be NULL; it
* receives the FIFO status from before the read.
*
* Samples move in bursts of up to 8. If a burst fails, the device may already
* have removed some of its samples, so up to 8 can be lost and the overrun
* flag does not show it. After LPS22HH_E_BUS, treat the data as having a gap;
* call LPS22HH_fifoStart() to restart from an empty FIFO.
*/
LPS22HH_Status LPS22HH_fifoRead(LPS22HH const *me, LPS22HH_Sample *samples,
                                uint8_t max, uint8_t *count,
                                LPS22HH_FifoStatus *status);

/*
* Convert raw pressure to pascals, rounding halves away from zero. raw must be
* a 24-bit two's complement value: -8388608..8388607.
*/
int32_t LPS22HH_rawToPa(int32_t raw);

#ifdef __cplusplus
}
#endif

#endif /* LPS22HH_H */

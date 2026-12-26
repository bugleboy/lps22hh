/*****************************************************************************
* Product: LPS22HH driver - STM32U5 HAL I2C port (polling)
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*****************************************************************************/
#include "lps_port.h"

/* The driver's longest burst is 40 bytes, about 4 ms at 100 kHz */
#define TIMEOUT_MS 50U

/*..........................................................................*/
/* cppcheck-suppress constParameterCallback ; type fixed by LPS22HH_Bus */
static int32_t portRead(void *ctx, uint8_t reg, uint8_t *buf, uint16_t len) {
    LpsPort const *port = ctx;

    return (HAL_I2C_Mem_Read(port->hi2c, (uint16_t)(port->addr << 1), reg,
                             I2C_MEMADD_SIZE_8BIT, buf, len, TIMEOUT_MS)
            == HAL_OK) ? 0 : -1;
}
/*..........................................................................*/
/* cppcheck-suppress constParameterCallback ; type fixed by LPS22HH_Bus */
static int32_t portWrite(void *ctx, uint8_t reg,
                         uint8_t const *buf, uint16_t len)
{
    LpsPort const *port = ctx;

    /* The HAL takes a non-const pointer but does not modify the data */
    return (HAL_I2C_Mem_Write(port->hi2c, (uint16_t)(port->addr << 1), reg,
                              I2C_MEMADD_SIZE_8BIT, (uint8_t *)buf, len,
                              TIMEOUT_MS)
            == HAL_OK) ? 0 : -1;
}
/*..........................................................................*/
static void portDelay(void *ctx, uint32_t ms) {
    (void)ctx;
    HAL_Delay(ms);              /* waits at least ms */
}
/*..........................................................................*/
LPS22HH_Bus LpsPort_bus(LpsPort *port) {
    LPS22HH_Bus bus = { &portRead, &portWrite, &portDelay, port };

    return bus;
}

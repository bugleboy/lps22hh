/*****************************************************************************
* Product: LPS22HH driver - STM32U5 HAL I2C port (polling)
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*****************************************************************************/
#ifndef LPS_PORT_H
#define LPS_PORT_H

#include "lps22hh.h"
#include "stm32u5xx_hal.h"

typedef struct {
    I2C_HandleTypeDef *hi2c;    /* initialised by the application */
    uint8_t addr;               /* 7-bit address, LPS22HH_ADDR_SA0_* */
} LpsPort;

/* port must outlive the driver object that uses the returned bus. */
LPS22HH_Bus LpsPort_bus(LpsPort *port);

#endif /* LPS_PORT_H */

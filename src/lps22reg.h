/*****************************************************************************
* Product: LPS22HH pressure sensor driver - register map (private)
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*
* Source: ST datasheet DocID030890 Rev 2, sections 8 and 9.
*****************************************************************************/
#ifndef LPS22REG_H
#define LPS22REG_H

#define REG_IF_CTRL         0x0EU
#define REG_WHO_AM_I        0x0FU
#define REG_CTRL1           0x10U
#define REG_CTRL2           0x11U
#define REG_CTRL3           0x12U
#define REG_FIFO_CTRL       0x13U
#define REG_FIFO_WTM        0x14U
#define REG_RPDS_L          0x18U
#define REG_RPDS_H          0x19U
#define REG_INT_SOURCE      0x24U
#define REG_FIFO_STATUS1    0x25U
#define REG_FIFO_STATUS2    0x26U
#define REG_STATUS          0x27U
#define REG_PRESS_OUT_XL    0x28U
#define REG_FIFO_OUT_XL     0x78U

#define WHO_AM_I_VALUE      0xB3U

#define IF_CTRL_I3C_DIS     0x02U

#define CTRL1_ODR_POS       4U
#define CTRL1_EN_LPFP       0x08U
#define CTRL1_LPFP_CFG      0x04U
#define CTRL1_BDU           0x02U

#define CTRL2_INT_LOW       0x40U
#define CTRL2_OPEN_DRAIN    0x20U
#define CTRL2_ADD_INC       0x10U
#define CTRL2_SWRESET       0x04U
#define CTRL2_LOW_NOISE     0x02U
#define CTRL2_ONE_SHOT      0x01U

#define FIFO_MODE_BYPASS    0x00U
#define FIFO_MODE_STREAM    0x02U

#define INT_SOURCE_BOOT_ON  0x80U

#define FIFO_ST2_WTM        0x80U
#define FIFO_ST2_OVR        0x40U
#define FIFO_ST2_FULL       0x20U

#define STATUS_T_OR         0x20U
#define STATUS_P_OR         0x10U
#define STATUS_T_DA         0x02U
#define STATUS_P_DA         0x01U

#endif /* LPS22REG_H */

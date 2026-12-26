/*****************************************************************************
* Product: LPS22HH driver tests
*
* Copyright (C) 2026 Ron Chase
*
* SPDX-License-Identifier: MIT
*****************************************************************************/
#include "fake_dev.h"
#include "unity.h"

#include <stddef.h>
#include <string.h>

static FakeDev l_dev;
static LPS22HH l_drv;
static LPS22HH_Sample l_buf[LPS22HH_FIFO_DEPTH];

/*..........................................................................*/
static LPS22HH_Config config(LPS22HH_Odr odr) {
    LPS22HH_Config cfg = { LPS22HH_ODR_OFF, LPS22HH_BW_ODR_2,
                           false, false, false };

    cfg.odr = odr;
    return cfg;
}
/*..........................................................................*/
static void start(LPS22HH_Odr odr) {
    LPS22HH_Config cfg = config(odr);

    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
}
/*..........................................................................*/
void setUp(void) {
    LPS22HH_Bus bus;

    FakeDev_ctor(&l_dev);
    bus = FakeDev_bus(&l_dev);
    memset(&l_drv, 0, sizeof(l_drv));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_ctor(&l_drv, &bus));
}
/*..........................................................................*/
void tearDown(void) {
    if (l_dev.violation != NULL) {
        TEST_FAIL_MESSAGE(l_dev.violation);
    }
}
/* construction and init ...................................................*/
static void test_ctor_rejects_bad_arguments(void) {
    LPS22HH_Bus const good = FakeDev_bus(&l_dev);
    LPS22HH_Bus bus = good;

    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_ctor(NULL, &good));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_ctor(&l_drv, NULL));
    bus.read = NULL;
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_ctor(&l_drv, &bus));
    bus = good;
    bus.write = NULL;
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_ctor(&l_drv, &bus));
    bus = good;
    bus.delayMs = NULL;
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_ctor(&l_drv, &bus));
    TEST_ASSERT_EQUAL_UINT32(0U, l_dev.transactions);
}
static void test_init_resets_and_disables_i3c(void) {
    l_dev.regs[0x10] = 0x70U;                       /* left over settings */
    l_dev.regs[0x12] = 0x04U;
    l_dev.regs[0x13] = 0x02U;
    l_dev.regs[0x18] = 0x34U;                     /* old pressure offset */
    l_dev.regs[0x19] = 0x12U;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
    TEST_ASSERT_EQUAL_HEX8(0x02U, l_dev.regs[0x0E]);
    TEST_ASSERT_EQUAL_HEX8(0x02U, l_dev.regs[0x10]);
    TEST_ASSERT_EQUAL_HEX8(0x10U, l_dev.regs[0x11]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, l_dev.regs[0x12]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, l_dev.regs[0x13]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, l_dev.regs[0x18]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, l_dev.regs[0x19]);
}
/* Found on the real part: resetting it with an interrupt active gets no
* acknowledge, although the reset happens.
*/
static void test_init_with_interrupt_active(void) {
    start(LPS22HH_ODR_25HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_DRDY));
    FakeDev_push(&l_dev, 1, 1);
    TEST_ASSERT_TRUE(FakeDev_intPin(&l_dev));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
    TEST_ASSERT_EQUAL_HEX8(0x00U, l_dev.regs[0x12]);
    TEST_ASSERT_EQUAL_HEX8(0x02U, l_dev.regs[0x10]);
}
static void test_init_waits_for_boot_flag(void) {
    l_dev.bootOnEndMs = 8U;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
}
static void test_init_boot_flag_timeout(void) {
    l_dev.bootOnEndMs = 1000U;
    TEST_ASSERT_EQUAL(LPS22HH_E_TIMEOUT, LPS22HH_init(&l_drv));
}
static void test_init_reset_timeout(void) {
    l_dev.stuck = true;
    TEST_ASSERT_EQUAL(LPS22HH_E_TIMEOUT, LPS22HH_init(&l_drv));
}
static void test_init_wrong_id(void) {
    l_dev.regs[0x0F] = 0xB1U;                                  /* LPS22HB */
    TEST_ASSERT_EQUAL(LPS22HH_E_ID, LPS22HH_init(&l_drv));
    TEST_ASSERT_EQUAL_UINT32(1U, l_dev.transactions);   /* and no writes */
}
static void test_init_null(void) {
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_init(NULL));
}
/* state and argument checks ...............................................*/
static void test_calls_before_init_are_rejected(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_1HZ);
    LPS22HH_FifoStatus fs;
    uint8_t n;

    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_setInterrupts(&l_drv, 0U));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_read(&l_drv, l_buf, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_readOneShot(&l_drv, l_buf));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_fifoStart(&l_drv, 1U));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_fifoStop(&l_drv));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_fifoStatus(&l_drv, &fs));
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE,
                      LPS22HH_fifoRead(&l_drv, l_buf, 1U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT32(0U, l_dev.transactions);
}
static void test_null_arguments(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_1HZ);
    LPS22HH_FifoStatus fs;
    uint8_t n;

    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(NULL, &cfg));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_setInterrupts(NULL, 0U));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_read(NULL, l_buf, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_readOneShot(NULL, l_buf));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_fifoStart(NULL, 1U));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_fifoStop(NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_fifoStatus(NULL, &fs));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG,
                      LPS22HH_fifoRead(NULL, l_buf, 1U, &n, NULL));
    start(LPS22HH_ODR_OFF);
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(&l_drv, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_read(&l_drv, NULL, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_readOneShot(&l_drv, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_fifoStatus(&l_drv, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG,
                      LPS22HH_fifoRead(&l_drv, NULL, 1U, &n, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG,
                      LPS22HH_fifoRead(&l_drv, l_buf, 1U, NULL, NULL));
}
/* configuration ...........................................................*/
static void test_configure_every_rate(void) {
    static uint8_t const want[] = {
        0x02U, 0x12U, 0x22U, 0x32U, 0x42U, 0x52U, 0x62U, 0x72U
    };
    uint32_t i;

    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
    for (i = 0U; i < sizeof(want); ++i) {
        LPS22HH_Config cfg = config((LPS22HH_Odr)i);

        TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
        TEST_ASSERT_EQUAL_HEX8(want[i], l_dev.regs[0x10]);
    }
}
static void test_configure_bandwidth_and_pins(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_25HZ);

    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
    cfg.bandwidth = LPS22HH_BW_ODR_9;
    cfg.intActiveLow = true;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL_HEX8(0x3AU, l_dev.regs[0x10]);
    TEST_ASSERT_EQUAL_HEX8(0x50U, l_dev.regs[0x11]);
    cfg.bandwidth = LPS22HH_BW_ODR_20;                /* AN 5.2 example */
    cfg.intActiveLow = false;
    cfg.intOpenDrain = true;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL_HEX8(0x3EU, l_dev.regs[0x10]);
    TEST_ASSERT_EQUAL_HEX8(0x30U, l_dev.regs[0x11]);
}
/* The fake reports a violation if this happens outside power-down. */
static void test_low_noise_toggles_while_running(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_75HZ);

    start(LPS22HH_ODR_200HZ);
    cfg.lowNoise = true;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL_HEX8(0x12U, l_dev.regs[0x11]);
    cfg = config(LPS22HH_ODR_200HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL_HEX8(0x10U, l_dev.regs[0x11]);
}
static void test_configure_rejects_bad_values(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_100HZ);
    uint32_t before;

    start(LPS22HH_ODR_10HZ);
    before = l_dev.transactions;
    cfg.lowNoise = true;
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(&l_drv, &cfg));
    cfg.odr = LPS22HH_ODR_200HZ;
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(&l_drv, &cfg));
    cfg = config((LPS22HH_Odr)8);
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(&l_drv, &cfg));
    cfg = config(LPS22HH_ODR_1HZ);
    cfg.bandwidth = (LPS22HH_Bandwidth)3;
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL_UINT32(before, l_dev.transactions);
}
/* A sample taken with the old settings must not look like a new one. */
static void test_configure_drops_old_sample(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_1HZ);
    LPS22HH_Sample s;
    bool ovr = true;

    start(LPS22HH_ODR_200HZ);
    FakeDev_push(&l_dev, 111, 111);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
    TEST_ASSERT_EQUAL(LPS22HH_NOT_READY, LPS22HH_read(&l_drv, &s, NULL));
    FakeDev_push(&l_dev, 222, 222);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_read(&l_drv, &s, &ovr));
    TEST_ASSERT_EQUAL_INT32(222, s.pressRaw);
    TEST_ASSERT_FALSE(ovr);
}
/* A write can take effect and still be reported as failed. */
static void test_failed_configure_blocks_reads(void) {
    LPS22HH_Config off = config(LPS22HH_ODR_OFF);
    LPS22HH_Config run = config(LPS22HH_ODR_200HZ);
    LPS22HH_Sample s;
    uint32_t step;

    start(LPS22HH_ODR_OFF);
    l_dev.failMode = FAKE_FAIL_AFTER;
    for (step = 1U; step <= 4U; ++step) {
        l_dev.failAt = l_dev.transactions + step;
        TEST_ASSERT_EQUAL(LPS22HH_E_BUS, LPS22HH_configure(&l_drv, &run));
        TEST_ASSERT_EQUAL(LPS22HH_E_STATE,
                          LPS22HH_readOneShot(&l_drv, &s));
        TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_read(&l_drv, &s, NULL));
        TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_fifoStart(&l_drv, 1U));
        TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &off));
        TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_readOneShot(&l_drv, &s));
    }
    /* a rejected argument touches nothing, so the settings stay valid */
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_configure(&l_drv, NULL));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_readOneShot(&l_drv, &s));
}
/* conversion ..............................................................*/
static void test_raw_to_pascal(void) {
    TEST_ASSERT_EQUAL_INT32(0, LPS22HH_rawToPa(0));
    TEST_ASSERT_EQUAL_INT32(100, LPS22HH_rawToPa(4096));
    TEST_ASSERT_EQUAL_INT32(101325, LPS22HH_rawToPa(4150272));
    TEST_ASSERT_EQUAL_INT32(126000, LPS22HH_rawToPa(5160960));
    TEST_ASSERT_EQUAL_INT32(0, LPS22HH_rawToPa(20));          /* 0.488 Pa */
    TEST_ASSERT_EQUAL_INT32(1, LPS22HH_rawToPa(21));          /* 0.513 Pa */
    TEST_ASSERT_EQUAL_INT32(0, LPS22HH_rawToPa(-20));
    TEST_ASSERT_EQUAL_INT32(-1, LPS22HH_rawToPa(-21));
    TEST_ASSERT_EQUAL_INT32(13, LPS22HH_rawToPa(512));   /* 12.5: half up */
    TEST_ASSERT_EQUAL_INT32(-13, LPS22HH_rawToPa(-512));
    TEST_ASSERT_EQUAL_INT32(204800, LPS22HH_rawToPa(8388607));
    TEST_ASSERT_EQUAL_INT32(-204800, LPS22HH_rawToPa(-8388608));
}
/* continuous read .........................................................*/
static void test_read_sample(void) {
    LPS22HH_Sample s;
    bool ovr = true;

    start(LPS22HH_ODR_10HZ);
    FakeDev_push(&l_dev, 4150272, 2345);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_read(&l_drv, &s, &ovr));
    TEST_ASSERT_EQUAL_INT32(4150272, s.pressRaw);
    TEST_ASSERT_EQUAL_INT32(101325, s.pressPa);
    TEST_ASSERT_EQUAL_INT16(2345, s.tempCentiC);
    TEST_ASSERT_FALSE(ovr);
    TEST_ASSERT_EQUAL(LPS22HH_NOT_READY, LPS22HH_read(&l_drv, &s, &ovr));
}
static void test_read_sign_extension(void) {
    static FakeSample const in[] = {
        { -1, -1 }, { -8388608, -32768 }, { 8388607, 32767 }, { 0, -4000 }
    };
    uint32_t i;

    start(LPS22HH_ODR_10HZ);
    for (i = 0U; i < (sizeof(in) / sizeof(in[0])); ++i) {
        LPS22HH_Sample s;

        FakeDev_push(&l_dev, in[i].press, in[i].temp);
        TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_read(&l_drv, &s, NULL));
        TEST_ASSERT_EQUAL_INT32(in[i].press, s.pressRaw);
        TEST_ASSERT_EQUAL_INT16(in[i].temp, s.tempCentiC);
    }
}
static void test_read_reports_overrun(void) {
    LPS22HH_Sample s;
    bool ovr = false;

    start(LPS22HH_ODR_10HZ);
    FakeDev_push(&l_dev, 1, 1);
    FakeDev_push(&l_dev, 2, 2);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_read(&l_drv, &s, &ovr));
    TEST_ASSERT_TRUE(ovr);
    TEST_ASSERT_EQUAL_INT32(2, s.pressRaw);
}
static void test_read_needs_running_rate(void) {
    LPS22HH_Sample s;

    start(LPS22HH_ODR_OFF);
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_read(&l_drv, &s, NULL));
}
/* The pin follows P_DA only. Whatever happens during a burst, reading until
* NOT_READY must release it and end with the newest pressure.
*/
static void test_sample_during_burst_never_sticks_the_pin(void) {
    uint32_t at;

    start(LPS22HH_ODR_10HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_DRDY));
    for (at = 1U; at <= 5U; ++at) {
        LPS22HH_Sample s;
        int32_t last = 0;
        uint32_t reads = 0U;

        FakeDev_push(&l_dev, 0x111111, 0x1111);
        l_dev.mid.press = 0x222222;
        l_dev.mid.temp = 0x2222;
        l_dev.midAt = at;
        while (LPS22HH_read(&l_drv, &s, NULL) == LPS22HH_OK) {
            /* never bytes from two samples */
            TEST_ASSERT_TRUE((s.pressRaw == 0x111111)
                             || (s.pressRaw == 0x222222));
            TEST_ASSERT_TRUE((s.tempCentiC == 0x1111)
                             || (s.tempCentiC == 0x2222));
            last = s.pressRaw;
            ++reads;
            TEST_ASSERT_TRUE(reads <= 2U);
        }
        TEST_ASSERT_EQUAL_INT32(0x222222, last);
        TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
    }
}
/* As above, for a burst that breaks off after each byte. */
static void test_reads_recover_from_partial_burst(void) {
    uint32_t bytes;

    start(LPS22HH_ODR_10HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_DRDY));
    l_dev.failMode = FAKE_FAIL_PARTIAL;
    for (bytes = 0U; bytes <= 5U; ++bytes) {
        LPS22HH_Sample s;
        int32_t last = 0;

        FakeDev_push(&l_dev, 111, 11);
        l_dev.failBytes = bytes;
        l_dev.failAt = l_dev.transactions + 2U;          /* status, FAIL */
        TEST_ASSERT_EQUAL(LPS22HH_E_BUS, LPS22HH_read(&l_drv, &s, NULL));
        if (bytes >= 3U) {        /* pressure used up, T_DA may be set */
            TEST_ASSERT_EQUAL(LPS22HH_NOT_READY,
                              LPS22HH_read(&l_drv, &s, NULL));
        }
        FakeDev_push(&l_dev, 222, 22);
        while (LPS22HH_read(&l_drv, &s, NULL) == LPS22HH_OK) {
            last = s.pressRaw;
        }
        TEST_ASSERT_EQUAL_INT32(222, last);
        TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
    }
}
/* one-shot ................................................................*/
static void test_one_shot_ignores_stale_sample(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_OFF);
    LPS22HH_Sample s;

    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_init(&l_drv));
    cfg.lowNoise = true;
    cfg.intActiveLow = true;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_configure(&l_drv, &cfg));
    FakeDev_push(&l_dev, 111, 111);                  /* old and unread */
    l_dev.next.press = 4096000;
    l_dev.next.temp = -550;
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_readOneShot(&l_drv, &s));
    TEST_ASSERT_EQUAL_INT32(100000, s.pressPa);
    TEST_ASSERT_EQUAL_INT16(-550, s.tempCentiC);
    TEST_ASSERT_EQUAL_HEX8(0x52U, l_dev.regs[0x11]);   /* settings kept */
}
/* A broken-off burst freezes the outputs; the next result must be fresh. */
static void test_one_shot_after_partial_burst(void) {
    LPS22HH_Sample s;
    uint32_t bytes;

    start(LPS22HH_ODR_OFF);
    l_dev.failMode = FAKE_FAIL_PARTIAL;
    for (bytes = 0U; bytes < 5U; ++bytes) {
        l_dev.next.press = 100;
        l_dev.next.temp = 10;
        l_dev.failBytes = bytes;
        l_dev.failAt = l_dev.transactions + 9U;    /* the result burst */
        TEST_ASSERT_EQUAL(LPS22HH_E_BUS, LPS22HH_readOneShot(&l_drv, &s));
        TEST_ASSERT_EQUAL_UINT32(l_dev.failAt, l_dev.transactions);
        l_dev.next.press = 200;
        l_dev.next.temp = 20;
        TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_readOneShot(&l_drv, &s));
        TEST_ASSERT_EQUAL_INT32(200, s.pressRaw);
        TEST_ASSERT_EQUAL_INT16(20, s.tempCentiC);
    }
}
static void test_one_shot_needs_power_down(void) {
    LPS22HH_Sample s;

    start(LPS22HH_ODR_1HZ);
    TEST_ASSERT_EQUAL(LPS22HH_E_STATE, LPS22HH_readOneShot(&l_drv, &s));
}
static void test_one_shot_timeout(void) {
    LPS22HH_Sample s;

    start(LPS22HH_ODR_OFF);
    l_dev.stuck = true;
    TEST_ASSERT_EQUAL(LPS22HH_E_TIMEOUT, LPS22HH_readOneShot(&l_drv, &s));
}
/* interrupts ..............................................................*/
static void test_interrupt_sources(void) {
    LPS22HH_Sample s;

    start(LPS22HH_ODR_10HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_DRDY));
    TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
    FakeDev_push(&l_dev, 1, 1);
    TEST_ASSERT_TRUE(FakeDev_intPin(&l_dev));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_read(&l_drv, &s, NULL));
    TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_setInterrupts(&l_drv,
                      LPS22HH_INT_FIFO_OVR | LPS22HH_INT_FIFO_WTM
                      | LPS22HH_INT_FIFO_FULL));
    TEST_ASSERT_EQUAL_HEX8(0x38U, l_dev.regs[0x12]);
}
static void test_interrupts_off_while_active(void) {
    start(LPS22HH_ODR_25HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_DRDY));
    FakeDev_push(&l_dev, 1, 1);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_NONE));
    TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
}
static void test_interrupts_reject_other_bits(void) {
    start(LPS22HH_ODR_10HZ);
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_setInterrupts(&l_drv, 0x01U));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_setInterrupts(&l_drv, 0x44U));
}
/* FIFO ....................................................................*/
static void test_fifo_watermark_interrupt(void) {
    LPS22HH_FifoStatus fs;
    uint8_t n = 0U;
    int32_t i;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_setInterrupts(&l_drv, LPS22HH_INT_FIFO_WTM));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 20U));
    for (i = 0; i < 19; ++i) {
        FakeDev_push(&l_dev, i * 1000, (int16_t)i);
    }
    TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
    FakeDev_push(&l_dev, 19000, 19);
    TEST_ASSERT_TRUE(FakeDev_intPin(&l_dev));

    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, &fs));
    TEST_ASSERT_EQUAL_UINT8(20U, n);
    TEST_ASSERT_EQUAL_UINT8(20U, fs.level);
    TEST_ASSERT_TRUE(fs.watermark);
    TEST_ASSERT_FALSE(fs.overrun);
    TEST_ASSERT_FALSE(fs.full);
    for (i = 0; i < 20; ++i) {
        TEST_ASSERT_EQUAL_INT32(i * 1000, l_buf[i].pressRaw);
        TEST_ASSERT_EQUAL_INT16(i, l_buf[i].tempCentiC);
    }
    TEST_ASSERT_FALSE(FakeDev_intPin(&l_dev));
    TEST_ASSERT_TRUE(l_dev.maxBurst > 5U);              /* really bursts */
}
static void test_fifo_empty(void) {
    LPS22HH_FifoStatus fs;
    uint8_t n = 99U;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 1U));
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(0U, n);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStatus(&l_drv, &fs));
    TEST_ASSERT_EQUAL_UINT8(0U, fs.level);
    TEST_ASSERT_FALSE(fs.watermark);
}
static void test_fifo_full_then_overrun(void) {
    LPS22HH_FifoStatus fs;
    uint8_t n = 0U;
    int32_t i;

    start(LPS22HH_ODR_200HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoStart(&l_drv, LPS22HH_WTM_MAX));
    for (i = 0; i < 128; ++i) {
        FakeDev_push(&l_dev, i, 0);
    }
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStatus(&l_drv, &fs));
    TEST_ASSERT_EQUAL_UINT8(128U, fs.level);
    TEST_ASSERT_TRUE(fs.full);
    TEST_ASSERT_FALSE(fs.overrun);
    for (; i < 131; ++i) {
        FakeDev_push(&l_dev, i, 0);
    }
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, &fs));
    TEST_ASSERT_TRUE(fs.overrun);
    TEST_ASSERT_EQUAL_UINT8(128U, n);
    TEST_ASSERT_EQUAL_INT32(3, l_buf[0].pressRaw);     /* three lost */
    TEST_ASSERT_EQUAL_INT32(130, l_buf[127].pressRaw);
}
static void test_fifo_read_respects_max(void) {
    uint8_t n = 0U;
    int32_t i;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 5U));
    for (i = 0; i < 12; ++i) {
        FakeDev_push(&l_dev, i, 0);
    }
    l_buf[9].pressRaw = 777;
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 9U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(9U, n);
    TEST_ASSERT_EQUAL_INT32(777, l_buf[9].pressRaw);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 9U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(3U, n);
    TEST_ASSERT_EQUAL_INT32(9, l_buf[0].pressRaw);
}
static void test_fifo_restart_and_stop_clear_contents(void) {
    LPS22HH_FifoStatus fs;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 5U));
    FakeDev_push(&l_dev, 1, 1);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 6U));
    TEST_ASSERT_EQUAL_UINT8(6U, l_dev.regs[0x14]);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStatus(&l_drv, &fs));
    TEST_ASSERT_EQUAL_UINT8(0U, fs.level);
    FakeDev_push(&l_dev, 1, 1);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStop(&l_drv));
    FakeDev_push(&l_dev, 1, 1);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStatus(&l_drv, &fs));
    TEST_ASSERT_EQUAL_UINT8(0U, fs.level);
}
static void test_fifo_watermark_range(void) {
    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_fifoStart(&l_drv, 0U));
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG, LPS22HH_fifoStart(&l_drv, 128U));
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 127U));
}
static void test_fifo_read_bus_error_keeps_count(void) {
    uint8_t n = 0U;
    int32_t i;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 5U));
    for (i = 0; i < 20; ++i) {
        FakeDev_push(&l_dev, i, 0);
    }
    l_dev.failAt = l_dev.transactions + 3U;    /* status, chunk, FAIL */
    TEST_ASSERT_EQUAL(LPS22HH_E_BUS,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(8U, n);
    TEST_ASSERT_EQUAL_INT32(7, l_buf[7].pressRaw);
}
static void test_fifo_count_is_zero_after_early_return(void) {
    uint8_t n = 99U;

    TEST_ASSERT_EQUAL(LPS22HH_E_STATE,
                      LPS22HH_fifoRead(&l_drv, l_buf, 1U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(0U, n);
    n = 99U;
    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_E_ARG,
                      LPS22HH_fifoRead(&l_drv, NULL, 1U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(0U, n);
}
/* The documented limit: a failed burst can lose the 8 samples it carried,
* never more, and a restart gives a clean stream.
*/
static void test_fifo_failed_burst_loses_at_most_eight(void) {
    LPS22HH_FifoStatus fs;
    uint8_t n = 0U;
    int32_t i;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 5U));
    for (i = 0; i < 20; ++i) {
        FakeDev_push(&l_dev, i, 0);
    }
    l_dev.failMode = FAKE_FAIL_AFTER;
    l_dev.failAt = l_dev.transactions + 3U;    /* status, chunk, FAIL */
    TEST_ASSERT_EQUAL(LPS22HH_E_BUS,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(8U, n);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, &fs));
    TEST_ASSERT_EQUAL_UINT8(4U, n);
    TEST_ASSERT_EQUAL_INT32(16, l_buf[0].pressRaw);      /* 8..15 lost */
    TEST_ASSERT_FALSE(fs.overrun);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 5U));
    FakeDev_push(&l_dev, 77, 0);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, &fs));
    TEST_ASSERT_EQUAL_UINT8(1U, n);
    TEST_ASSERT_EQUAL_INT32(77, l_buf[0].pressRaw);
}
/* A sample arriving during the read stays for the next one. */
static void test_fifo_sample_during_burst(void) {
    uint8_t n = 0U;

    start(LPS22HH_ODR_50HZ);
    TEST_ASSERT_EQUAL(LPS22HH_OK, LPS22HH_fifoStart(&l_drv, 5U));
    FakeDev_push(&l_dev, 1, 0);
    FakeDev_push(&l_dev, 2, 0);
    l_dev.mid.press = 3;
    l_dev.midAt = 4U;                  /* beyond the two status bytes */
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(2U, n);
    TEST_ASSERT_EQUAL_INT32(2, l_buf[1].pressRaw);
    TEST_ASSERT_EQUAL(LPS22HH_OK,
                      LPS22HH_fifoRead(&l_drv, l_buf, 128U, &n, NULL));
    TEST_ASSERT_EQUAL_UINT8(1U, n);
    TEST_ASSERT_EQUAL_INT32(3, l_buf[0].pressRaw);
}
/* bus faults: fail each transaction of a whole session in turn ............*/
static LPS22HH_Status session(void) {
    LPS22HH_Config cfg = config(LPS22HH_ODR_OFF);
    LPS22HH_Sample s;
    LPS22HH_FifoStatus fs;
    uint8_t n;
    LPS22HH_Status st = LPS22HH_init(&l_drv);

    st = (st == LPS22HH_OK) ? LPS22HH_configure(&l_drv, &cfg) : st;
    st = (st == LPS22HH_OK) ? LPS22HH_readOneShot(&l_drv, &s) : st;
    cfg.odr = LPS22HH_ODR_25HZ;
    st = (st == LPS22HH_OK) ? LPS22HH_configure(&l_drv, &cfg) : st;
    st = (st == LPS22HH_OK) ? LPS22HH_setInterrupts(&l_drv, 0x10U) : st;
    st = (st == LPS22HH_OK) ? LPS22HH_fifoStart(&l_drv, 2U) : st;
    if (st == LPS22HH_OK) {
        FakeDev_push(&l_dev, 1, 1);
    }
    st = (st == LPS22HH_OK) ? LPS22HH_read(&l_drv, &s, NULL) : st;
    st = (st == LPS22HH_OK) ? LPS22HH_fifoStatus(&l_drv, &fs) : st;
    st = (st == LPS22HH_OK)
         ? LPS22HH_fifoRead(&l_drv, l_buf, 9U, &n, NULL) : st;
    st = (st == LPS22HH_OK) ? LPS22HH_fifoStop(&l_drv) : st;
    return st;
}
static void test_every_bus_failure_is_reported(void) {
    static struct {
        FakeFailMode mode;
        uint32_t bytes;
    } const how[] = {
        { FAKE_FAIL_BEFORE, 0U }, { FAKE_FAIL_AFTER, 0U },
        { FAKE_FAIL_PARTIAL, 1U }, { FAKE_FAIL_PARTIAL, 3U }
    };
    uint32_t total;
    uint32_t k;

    TEST_ASSERT_EQUAL(LPS22HH_OK, session());
    total = l_dev.transactions;
    TEST_ASSERT_TRUE(total > 20U);
    for (k = 0U; k < (sizeof(how) / sizeof(how[0])); ++k) {
        uint32_t i;

        for (i = 1U; i <= total; ++i) {
            setUp();
            l_dev.failAt = i;
            l_dev.failCount = 2U;             /* outlasts the one repeat */
            l_dev.failMode = how[k].mode;
            l_dev.failBytes = how[k].bytes;
            TEST_ASSERT_EQUAL_MESSAGE(LPS22HH_E_BUS, session(),
                                      "a bus failure was not reported");
            TEST_ASSERT_TRUE(l_dev.transactions <= (i + 1U)); /* stopped */
            l_dev.failAt = 0U;
            TEST_ASSERT_EQUAL(LPS22HH_OK, session());       /* recovers */
            TEST_ASSERT_NULL(l_dev.violation);
        }
    }
}
/* Only the writes that can switch the interrupt output off are repeated: the
* reset and CTRL_REG3. Any other single failure must be reported.
*/
static void test_single_failure_hidden_only_where_intended(void) {
    uint32_t hidden = 0U;
    uint32_t total;
    uint32_t i;

    TEST_ASSERT_EQUAL(LPS22HH_OK, session());
    total = l_dev.transactions;
    for (i = 1U; i <= total; ++i) {
        LPS22HH_Status st;

        setUp();
        l_dev.failAt = i;
        st = session();
        if (st == LPS22HH_OK) {
            ++hidden;
        }
        else {
            TEST_ASSERT_EQUAL(LPS22HH_E_BUS, st);
            TEST_ASSERT_EQUAL_UINT32(i, l_dev.transactions);  /* stopped */
        }
    }
    TEST_ASSERT_EQUAL_UINT32(2U, hidden);
}
/*..........................................................................*/
int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_ctor_rejects_bad_arguments);
    RUN_TEST(test_init_resets_and_disables_i3c);
    RUN_TEST(test_init_with_interrupt_active);
    RUN_TEST(test_init_waits_for_boot_flag);
    RUN_TEST(test_init_boot_flag_timeout);
    RUN_TEST(test_init_reset_timeout);
    RUN_TEST(test_init_wrong_id);
    RUN_TEST(test_init_null);
    RUN_TEST(test_calls_before_init_are_rejected);
    RUN_TEST(test_null_arguments);
    RUN_TEST(test_configure_every_rate);
    RUN_TEST(test_configure_bandwidth_and_pins);
    RUN_TEST(test_low_noise_toggles_while_running);
    RUN_TEST(test_configure_rejects_bad_values);
    RUN_TEST(test_configure_drops_old_sample);
    RUN_TEST(test_failed_configure_blocks_reads);
    RUN_TEST(test_raw_to_pascal);
    RUN_TEST(test_read_sample);
    RUN_TEST(test_read_sign_extension);
    RUN_TEST(test_read_reports_overrun);
    RUN_TEST(test_read_needs_running_rate);
    RUN_TEST(test_sample_during_burst_never_sticks_the_pin);
    RUN_TEST(test_reads_recover_from_partial_burst);
    RUN_TEST(test_one_shot_ignores_stale_sample);
    RUN_TEST(test_one_shot_after_partial_burst);
    RUN_TEST(test_one_shot_needs_power_down);
    RUN_TEST(test_one_shot_timeout);
    RUN_TEST(test_interrupt_sources);
    RUN_TEST(test_interrupts_off_while_active);
    RUN_TEST(test_interrupts_reject_other_bits);
    RUN_TEST(test_fifo_watermark_interrupt);
    RUN_TEST(test_fifo_empty);
    RUN_TEST(test_fifo_full_then_overrun);
    RUN_TEST(test_fifo_read_respects_max);
    RUN_TEST(test_fifo_restart_and_stop_clear_contents);
    RUN_TEST(test_fifo_watermark_range);
    RUN_TEST(test_fifo_read_bus_error_keeps_count);
    RUN_TEST(test_fifo_count_is_zero_after_early_return);
    RUN_TEST(test_fifo_failed_burst_loses_at_most_eight);
    RUN_TEST(test_fifo_sample_during_burst);
    RUN_TEST(test_every_bus_failure_is_reported);
    RUN_TEST(test_single_failure_hidden_only_where_intended);
    return UNITY_END();
}

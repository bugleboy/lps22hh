# Design notes

Sources: ST datasheet DocID030890 Rev 2 (DS), ST AN5209 Rev 2 (AN),
UM2839 Rev 4 (board).

## Decisions

| Decision | Reason |
|---|---|
| Bus access through callbacks | No HAL dependency; host tests run the real driver code |
| Status codes, no assertions | A bus fault on a sensor is a run-time event, not a programming error |
| Integer results in Pa and 0.01 degC, plus the raw value | No floating point; nothing is lost to rounding |
| Block data update (BDU) always on | The sensor holds a measurement still until all its bytes have been read, so a result never mixes bytes from two samples (AN 5.5) |
| No interrupt handler in the driver | The application's handler only sets a flag; its main loop then calls the driver, because I2C reads are too slow for a handler. No RTOS is needed |
| Continuous reads check only P_DA (pressure data available) | Only P_DA drives the interrupt pin. A sample arriving mid-read can leave P_DA set and T_DA (temperature data available) clear; waiting for both would leave the pin stuck high and stop further interrupts |
| Settings marked unknown while `configure()` runs | A write can take effect and still report an error. Reads are refused until the settings are known again |
| Unread sample dropped on configure and before one-shot | It belongs to the old settings, and a broken-off burst leaves the outputs frozen by BDU (AN 5.5) |
| Reset and CTRL_REG3 writes are repeated once if they fail | They can switch off an active interrupt output, which the device does not acknowledge (see below). Every other failure is reported at once |
| One-shot waits for P_DA and T_DA, not ONE_SHOT | ONE_SHOT clears before the data is ready (see below) |
| `init()` clears the pressure offset | SWRESET does not (AN 6), so an old offset would shift every reading |
| FIFO read in bursts of 8 samples | Limits the stack buffer to 40 bytes and bus time per transaction |

## Device rules the driver enforces

| Rule | Source |
|---|---|
| Registers are not accessible for up to 4.5 ms after power-up | AN 6 |
| BOOT and SWRESET must not overlap | AN 6 |
| Set I3C_DISABLE when INT_DRDY is an interrupt output on I2C | DS 7.5 |
| Change LOW_NOISE_EN only in power-down | DS 9.7 |
| Low-noise mode is not available at 100 and 200 Hz | AN 3.4 |
| Set the watermark before starting the FIFO | AN 9.2.1 |
| Read FIFO_STATUS1 before FIFO_STATUS2 when BDU is on | AN 5.5 |
| One-shot only from power-down | DS 9.6 |

`test/fake_dev.c` fails a test if the driver breaks any of these rules that
it can observe. It can also fail a transaction before, after or part way
through its effect, and deliver a sample in the middle of a burst.

ST does not say what happens to a sample held back by BDU. The model assumes it
appears as new data once the high byte has been read. No test on real hardware
covers this yet.

## Measured on the real part

Measured on 2026-12-24 with the sensor on the B-U585I-IOT02A, using a temporary
diagnostic image. ST's documents do not mention either behaviour.

| Behaviour | Measurement |
|---|---|
| A write that switches the interrupt output off while an interrupt is active is carried out but not acknowledged | 20 of 20 tries in each of 4 cases: SWRESET with DRDY active (active high and active low), SWRESET with the FIFO watermark active, and CTRL_REG3 = 0 with DRDY active. One immediate repeat was acknowledged every time and the registers were correct |
| ONE_SHOT reads 0 at the first poll, about 0.4 ms after it is set | P_DA and T_DA rose together about 4.9 ms after the trigger in low-current mode and 13.8 ms in low-noise mode. AN 3.2 says ONE_SHOT clears when the outputs are updated |

Changing CTRL_REG3 from one source to another, stopping the FIFO, and changing
the pin polarity were all acknowledged normally. `test/fake_dev.c` models both
behaviours.

The [logic analyzer capture](captures/quick-run.sal) of 2026-12-26 shows the
missing acknowledge on the bus: 7 SWRESET writes and 1 CTRL_REG3 = 0 write, all
acknowledged on the first repeat. In 6 of the 7 resets, SDA is low at the start
of the acknowledge bit and goes high about 4.3 us after SCL falls, before SCL
rises. The sensor appears to start the acknowledge and drop it as it resets.

## Board facts (B-U585I-IOT02A)

| Signal | MCU pin | Probe point |
|---|---|---|
| SCL | PH4 (I2C2) | STMod+ CN2 pin 7 |
| SDA | PH5 (I2C2) | STMod+ CN2 pin 10 |
| INT_DRDY | PG2 | none on a connector; mirrored in software on PE6 |
| Interrupt mirror | PE6 | STMod+ CN2 pin 11 |
| GND | | STMod+ CN2 pin 5 or 16 |

The sensor answers at 7-bit address 5Dh (UM2839). The mirror rises inside the
ISR, so it trails the real INT_DRDY edge by the interrupt entry time.

The board has two STMod+ connectors. CN3 carries I2C1 on the same pin numbers
(UM2839 Tables 25 and 26), so probing it shows nothing from this sensor.

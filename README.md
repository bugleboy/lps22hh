# LPS22HH pressure sensor driver

A small driver for the ST LPS22HH barometric pressure sensor over I2C, written
in standard C (C11) and not tied to any microcontroller or vendor library. It
supports continuous, one-shot and FIFO reads, and interrupts.

> **Status: tested on real hardware.** The host checks below pass, and so does
> the full hardware test on a B-U585I-IOT02A, including a 10-minute run with no
> missing samples ([report](docs/reports/hil-20261226-130631.md)).

- No HAL dependency, dynamic allocation, floating point or global state
- Reports bus failures, wrong device, timeouts and overwritten samples
- 1.3 KB of code on Cortex-M33 (GCC 14.3, `-Os`)

## Quick start

```c
#include "lps22hh.h"

LPS22HH_Bus const bus = { myRead, myWrite, myDelayMs, &myI2c };
LPS22HH_Config const cfg = {
    LPS22HH_ODR_25HZ, LPS22HH_BW_ODR_20,
    false,              /* low noise */
    false, false        /* interrupt pin: active high, push-pull */
};
LPS22HH lps;
LPS22HH_Sample s;
LPS22HH_Status st;
uint32_t n = 0U;

if ((LPS22HH_ctor(&lps, &bus) == LPS22HH_OK)
    && (LPS22HH_init(&lps) == LPS22HH_OK)
    && (LPS22HH_configure(&lps, &cfg) == LPS22HH_OK))
{
    do {                /* real code should also give up after a timeout */
        st = LPS22HH_read(&lps, &s, NULL);
        if (st == LPS22HH_OK) {
            ++n;
        }
        /* the filter needs two samples to settle, so use the third */
    } while ((st == LPS22HH_NOT_READY)
             || ((st == LPS22HH_OK) && (n <= LPS22HH_SETTLE_SAMPLES)));
    if (st == LPS22HH_OK) {
        /* s.pressPa is in pascals, s.tempCentiC in 0.01 degC */
    }
}
```

With an edge-triggered interrupt on INT_DRDY, read until the driver returns
`LPS22HH_NOT_READY` and keep a timeout as a fallback. The pin is a level, so
an unread sample would otherwise prevent the next edge.

## Porting

Add `src/lps22hh.c` and `include/` to your build and supply three functions:

| Callback | Must do |
|---|---|
| `read` | Read `len` bytes from register `reg` in one transaction (repeated start). Return 0 on success |
| `write` | Write `len` bytes to register `reg` in one transaction. Return 0 on success |
| `delayMs` | Wait at least `ms` milliseconds |

`examples/stm32u5_hal/` is a complete port for the STM32U5 HAL. Do not call the
driver from an interrupt handler. No RTOS is needed; if you use one, lock
around the driver when tasks share it or the bus.

## Running the checks

Needs GCC, Make, Python 3, Cppcheck and `arm-none-eabi-gcc`. No hardware.

```sh
make test     # unit tests only
make check    # everything below
```

| Check | What it shows | Result |
|---|---|---|
| `make test` | Unit tests against a model of the sensor, with address and undefined-behaviour sanitizers | 42 of 42 pass |
| `make coverage` | Driver code exercised by the tests | 100% of lines and branches |
| `make mutate` | Known bugs planted in the driver are caught by the tests | 35 of 35 caught |
| `make fw-check` | Cortex-M33 build, strict warnings as errors | Clean; 1,336 bytes, largest stack frame 96 bytes |
| `make analyze` | Cppcheck | No findings |

## Hardware tests

`tools/hil_run.py` (needs `pyserial`) talks to a test image on a
B-U585I-IOT02A Discovery kit and writes a report to `docs/reports/`. The image
is built from the separate `u585-app` firmware project, which is not included
here. The test covers identification, one-shot reads,
every data rate, the FIFO watermark interrupt, overrun detection, response to
height, and a 10-minute soak that checks for missing samples.

Results from the [full run on 2026-12-26](docs/reports/hil-20261226-130631.md),
one board, 15 of 15 cases passed:

| Measurement | Result |
|---|---|
| Sample period, 1 to 200 Hz | 0.7% to 0.9% shorter than nominal by the board's own clock, about 1.2% to 1.4% by the logic analyzer; no samples lost |
| 10-minute FIFO run at 50 Hz | 30,272 samples; no gaps, overruns or implausible values |
| Raising the board about 2 m | Pressure fell 24 Pa, then rose 24 Pa on the way down (about 24 Pa expected) |
| One-shot read, low-current mode | 8.2 ms including bus traffic at 100 kHz |

### Bus capture

A Saleae Logic Pro 8 recorded SCL, SDA and the interrupt mirror at 50 MS/s
during a quick run on 2026-12-26
([capture](docs/captures/quick-run.sal),
[decoded I2C](docs/captures/quick-run-i2c.csv)). The board was not raised in
that run, so its height case failed as expected; the other 14 cases passed.

| Observation | Result |
|---|---|
| ID register `0x0F` | `0xB3` in all 13 reads |
| FIFO read at the watermark | 25 samples in bursts of 40, 40, 40 and 5 bytes |
| Interrupt mirror to the start of the next I2C read | Typically 3.5 us, not counting interrupt entry |

| Bus timing | Measured | Datasheet limit, standard mode |
|---|---|---|
| Clock frequency | About 97.7 kHz | 100 kHz max |
| Clock low | 6.12 us min | 4.7 us min |
| Clock high | 4.06 us min | 4.0 us min |
| Data setup | 1.86 us min | 0.25 us min |
| START hold | 4.04 us min | 4.0 us min |
| Repeated START setup | 6.04 us min | 4.7 us min |
| STOP setup | 4.22 us min | 4.0 us min |
| Bus free | 6.02 us min | 4.7 us min |

These diagrams show one real example of each, drawn to scale from the captured
edges. Their values are typical, so some are longer than the shortest times in
the table.

![I2C START and first address bits](docs/diagrams/i2c-start-and-data.svg)

![I2C repeated START](docs/diagrams/i2c-repeated-start.svg)

![I2C STOP, bus free and the next START](docs/diagrams/i2c-stop-and-bus-free.svg)

Clock high and START hold have little margin. The analyzer times edges at one
voltage threshold with 20 ns resolution, while the datasheet measures at 20%
and 80% of the supply, so this is not a compliance test. Data hold stayed below
the 3.45 us maximum except in six acknowledge bits that the sensor dropped
while resetting (about 4.3 us).

The real sensor also showed two behaviours that ST's documents do not mention,
and the driver handles both: see
[Measured on the real part](docs/design.md#measured-on-the-real-part).

## Limitations

- I2C only: no SPI or I3C.
- Blocking calls. `LPS22HH_readOneShot()` waits for the conversion, typically
  5 to 14 ms.
- No I2C bus recovery. If a device holds the bus low, the driver returns
  `LPS22HH_E_BUS`, and your own code must free the bus, usually by pulsing SCL,
  then call `LPS22HH_init()` and `LPS22HH_configure()` again. The example
  STM32U5 port does not do this.
- Threshold interrupts, AUTOZERO and offset calibration are not implemented.
- Discard the first two samples after enabling the low-pass filter. This
  applies to one-shot reads too.
- A bus error during a FIFO read can lose up to 8 samples, and the overrun flag
  does not show it. After `LPS22HH_E_BUS`, assume a gap; `LPS22HH_fifoStart()`
  restarts cleanly.
- A pull-up on INT_DRDY at sensor power-up selects I3C and disables I2C. This
  affects open-drain use; see the note in `include/lps22hh.h`.

## License

MIT. Unity, in `third_party/unity`, has its own MIT license.

#!/usr/bin/env python3
"""Plant known bugs in a copy of the driver and confirm the tests fail.

Usage: tools/mutate.py      (from the repository root)
"""
import os
import pathlib
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
MUTANTS = [
    ("skip boot wait", "BOOT_MS             5U", "BOOT_MS             0U"),
    ("ignore wrong ID", "id != WHO_AM_I_VALUE", "id == 0U"),
    ("no BOOT_ON wait", "INT_SOURCE_BOOT_ON, 0U", "0U, 0U"),
    ("leave I3C on", "REG_IF_CTRL, IF_CTRL_I3C_DIS", "REG_IF_CTRL, 0U"),
    ("BDU off", "uint8_t ctrl1 = CTRL1_BDU", "uint8_t ctrl1 = 0U"),
    ("no address increment", "uint8_t ctrl2 = CTRL2_ADD_INC",
     "uint8_t ctrl2 = 0U"),
    ("low noise at 100 Hz", "cfg->odr >= LPS22HH_ODR_100HZ",
     "cfg->odr > LPS22HH_ODR_100HZ"),
    ("wrong rate shift", "<< CTRL1_ODR_POS", "<< 3U"),
    ("no power-down before CTRL_REG2",
     "st = writeReg(me, REG_CTRL1, ctrl1);\n    if (st == LPS22HH_OK) {\n"
     "        st = writeReg(me, REG_CTRL2, ctrl2);",
     "if (st == LPS22HH_OK) {\n"
     "        st = writeReg(me, REG_CTRL2, ctrl2);"),
    ("pressure offset low byte kept", "st = writeReg(me, REG_RPDS_L, 0U);",
     ""),
    ("pressure offset high byte kept", "st = writeReg(me, REG_RPDS_H, 0U);",
     ""),
    ("settings trusted after a failed configure",
     "me->configValid = false;\n\n    /* LOW_NOISE_EN",
     "/* LOW_NOISE_EN"),
    ("old sample survives configure",
     "st = dropSample(me);                /*", "/*"),
    ("one-shot leaves outputs frozen",
     "st = dropSample(me);\n    if (st == LPS22HH_OK) {\n"
     "        st = readRegs(me, REG_CTRL2",
     "if (st == LPS22HH_OK) {\n        st = readRegs(me, REG_CTRL2"),
    ("no pressure sign extension", "press -= 0x1000000", "press -= 0"),
    ("temperature bytes swapped", "(uint32_t)raw[3] | ((uint32_t)raw[4]",
     "(uint32_t)raw[4] | ((uint32_t)raw[3]"),
    ("sign boundary off by one", "press >= 0x800000", "press > 0x800000"),
    ("truncate instead of round", "(scaled + 512)", "(scaled + 0)"),
    ("ready needs both flags", "(flags & STATUS_P_DA) == 0U",
     "(flags & (STATUS_P_DA | STATUS_T_DA))"
     " != (STATUS_P_DA | STATUS_T_DA)"),
    ("either flag means ready", "(flags & STATUS_P_DA) == 0U",
     "(flags & (STATUS_P_DA | STATUS_T_DA)) == 0U"),
    ("read allowed in power-down", "me->odr == LPS22HH_ODR_OFF", "false"),
    ("overrun ignored", "(STATUS_P_OR | STATUS_T_OR)) != 0U",
     "0U) != 0U"),
    ("one-shot does not wait", "REG_STATUS, STATUS_P_DA | STATUS_T_DA,\n"
     "                      STATUS_P_DA | STATUS_T_DA",
     "REG_STATUS, 0U, 0U"),
    ("one-shot trusts the ONE_SHOT bit",
     "REG_STATUS, STATUS_P_DA | STATUS_T_DA,\n"
     "                      STATUS_P_DA | STATUS_T_DA",
     "REG_CTRL2, CTRL2_ONE_SHOT, 0U"),
    ("reset not repeated", "writeIntOff(me, REG_CTRL2",
     "writeReg(me, REG_CTRL2"),
    ("interrupts off not repeated", "writeIntOff(me, REG_CTRL3",
     "writeReg(me, REG_CTRL3"),
    ("every write repeated",
     "return (me->bus.write(me->bus.ctx, reg, &val, 1U) == 0)",
     "return ((me->bus.write(me->bus.ctx, reg, &val, 1U) == 0)"
     " || (me->bus.write(me->bus.ctx, reg, &val, 1U) == 0))"),
    ("one-shot drops settings", "(uint8_t)(ctrl2 | CTRL2_ONE_SHOT)",
     "(uint8_t)(CTRL2_ADD_INC | CTRL2_ONE_SHOT)"),
    ("one-shot poll too short", "ONE_SHOT_POLLS      40U",
     "ONE_SHOT_POLLS      10U"),
    ("no bypass before watermark",
     "st = writeReg(me, REG_FIFO_CTRL, FIFO_MODE_BYPASS);\n"
     "    if (st == LPS22HH_OK) {\n        st = writeReg(me, REG_FIFO_WTM",
     "if (st == LPS22HH_OK) {\n        st = writeReg(me, REG_FIFO_WTM"),
    ("watermark 128 accepted", "watermark > LPS22HH_WTM_MAX",
     "watermark > 128U"),
    ("max ignored", "(before.level < max) ? before.level : max",
     "before.level"),
    ("count not cleared early", "*count = 0U;", ""),
    ("count lost on error", "*count = done;",
     "*count = (st == LPS22HH_OK) ? done : 0U;"),
    ("extra interrupt bits accepted", "(uint8_t)~INT_ALL", "0U"),
]


def is_caught(source, name, old, new):
    """Build and run the tests against one mutant in its own directory."""
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "lps22hh.c").write_text(source.replace(old, new))
        build = subprocess.run(
            ["gcc", "-std=c11", "-w", "-g", "-fsanitize=address,undefined",
             "-fno-sanitize-recover=all", f"-I{ROOT}/include",
             f"-I{ROOT}/src", f"-I{ROOT}/test", f"-I{ROOT}/third_party/unity",
             str(tmp / "lps22hh.c"), f"{ROOT}/test/fake_dev.c",
             f"{ROOT}/test/test_drv.c", f"{ROOT}/third_party/unity/unity.c",
             "-o", str(tmp / "t")], capture_output=True, text=True)
        if build.returncode != 0:
            sys.exit(f"mutant '{name}' does not build:\n{build.stderr}")
        run = subprocess.run([str(tmp / "t")], capture_output=True,
                             timeout=60)
        return run.returncode != 0


def main():
    source = (ROOT / "src/lps22hh.c").read_text()
    for name, old, _ in MUTANTS:
        if source.count(old) != 1:
            sys.exit(f"mutant '{name}' no longer matches the source")
    # Leave some cores free for whatever else is running.
    workers = max(1, (os.cpu_count() or 2) // 2)
    with ThreadPoolExecutor(workers) as pool:
        results = list(pool.map(lambda m: is_caught(source, *m), MUTANTS))
    for (name, _, _), caught in zip(MUTANTS, results):
        print(f"{'caught  ' if caught else 'SURVIVED'}  {name}")
    print(f"{sum(results)} of {len(MUTANTS)} planted bugs caught")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())

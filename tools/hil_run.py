#!/usr/bin/env python3
"""Run the LPS22HH hardware test over serial and write a Markdown report.

The board must already run the HIL image; this script never flashes anything.

    tools/hil_run.py --quick                 # iterate; report in build/
    tools/hil_run.py --elf path/to/app.elf   # full run; report in docs/reports/

A full run is evidence, so it needs --elf, and it starts only if the image on
the board was built from the committed sources that are checked out now.

Exit status: 0 all cases passed, 1 a case failed or is missing, 2 no result.
"""
import argparse
import datetime
import hashlib
import pathlib
import subprocess
import sys
import time

import serial

ROOT = pathlib.Path(__file__).resolve().parent.parent
RATES = (1, 10, 25, 50, 75, 100, 200)
EXPECTED = (["init_id_reset", "wrong_address_is_bus_error",
             "one_shot_plausible"]
            + [f"rate_{hz}hz" for hz in RATES]
            + ["interrupt_off_while_active",
               "fifo_watermark_interrupt", "fifo_overrun_detected",
               "pressure_falls_with_height"])

# What goes into the image. Keep in step with cmake/hil_version.cmake in
# u585-app, which compiles the same two versions into the image.
DRIVER_PATHS = ("src", "include", "examples")
APP_PATHS = ("App", "Core", "Drivers", "cmake", "CMakeLists.txt",
             "CMakePresets.json", "*.s", "*.ld")


# RCC_CSR reset flags of the STM32U585
RESET_FLAGS = ((25, "option byte load"), (26, "reset pin"),
               (27, "power loss or brown-out"), (28, "software"),
               (29, "independent watchdog"), (30, "window watchdog"),
               (31, "low-power"))


class NoResult(Exception):
    """The run could not produce a verdict."""


def source_version(repo, paths):
    """Last commit that changed paths, plus -dirty if they are modified."""
    def git(*args):
        out = subprocess.run(["git", "-C", str(repo), *args, "--", *paths],
                             capture_output=True, text=True)
        if out.returncode != 0:
            raise NoResult(f"git failed in {repo}: {out.stderr.strip()}")
        return out.stdout.strip()

    commit = git("log", "-1", "--abbrev=12", "--format=%h")
    return (commit or "none") + ("-dirty" if git("status", "--porcelain")
                                 else "")


def repo_root(path):
    out = subprocess.run(["git", "-C", str(path), "rev-parse",
                          "--show-toplevel"], capture_output=True, text=True)
    if out.returncode != 0:
        raise NoResult(f"{path} is not in a git repository")
    return pathlib.Path(out.stdout.strip())


def check_versions(image, local, quick):
    """Compare what is on the board with what is checked out."""
    problems = [f"{part}: board has {image[part]}, checkout is {want}"
                for part, want in local.items() if image[part] != want]
    problems += [f"{part}: image was built from uncommitted changes"
                 for part, have in image.items() if have.endswith("-dirty")]
    for text in problems:
        print(f"warning: {text}", file=sys.stderr)
    if problems and not quick:
        raise NoResult("a full run needs an image built from the committed "
                       "sources; rebuild and reflash")
    return problems


def reset_cause(text):
    """Name the reset flags. Every reset also pulses the reset pin."""
    try:
        csr = int(text, 16)
    except ValueError:
        return "unknown cause"
    names = [name for bit, name in RESET_FLAGS if csr >> bit & 1]
    if len(names) > 1 and "reset pin" in names:
        names.remove("reset pin")
    return " + ".join(names) or "no flags set"


def capture(port, quick, limit_s, local):
    """Return (image versions, problems, cases, the board's own counts)."""
    image, problems, cases, started = None, [], {}, False
    cause = "cause not received"
    deadline = time.monotonic() + limit_s
    with serial.Serial(port, 115200, timeout=1) as link:
        link.reset_input_buffer()
        while time.monotonic() < deadline:
            line = link.readline().decode("ascii", "replace").strip()
            kind, _, rest = line.partition(",")
            if kind == "HIL" and rest.startswith("BOOT,"):
                cause = reset_cause(rest[5:])
                if started:
                    raise NoResult("the board restarted during the run: "
                                   + cause)
            elif kind == "HIL" and rest.startswith("READY,"):
                if started:
                    raise NoResult("the board restarted during the run: "
                                   + cause)
                fields = rest.split(",")
                if len(fields) != 3:
                    continue                    # garbled; it repeats
                if image is None:
                    image = {"driver": fields[1], "app": fields[2]}
                    problems = check_versions(image, local, quick)
                # Sent again for every READY in case one is lost
                link.write(b"q" if quick else b"g")
            elif kind == "HIL" and rest == "START" and image is not None:
                started = True
                print("started", flush=True)
            elif not started:
                continue                        # left over from an old run
            elif kind == "PROMPT":
                print(f"\a>>> {rest}", flush=True)
            elif kind == "CASE" and rest.count(",") >= 2:
                name, verdict, detail = rest.split(",", 2)
                cases[name] = (verdict, detail)
                print(f"{verdict}  {name}  {detail}", flush=True)
            elif kind == "END":
                passed, failed = rest.split(",")
                return image, problems, cases, (int(passed), int(failed))
    if started:
        raise NoResult("the board stopped answering before the end")
    raise NoResult("the board never became ready: check the port and image, "
                   "and press the board's reset button if an earlier run was "
                   "interrupted")


def report(quick, digest, image, problems, cases, missing, ok):
    lines = [
        "# LPS22HH hardware test report", "",
        f"- **Result:** {'PASS' if ok else 'FAIL'}",
        f"- **Date:** {datetime.datetime.now():%Y-%m-%d %H:%M}",
        "- **Board:** B-U585I-IOT02A (STM32U585AII6Q), on-board LPS22HH",
        f"- **Mode:** {'quick' if quick else 'full'}",
        f"- **Driver version, reported by the image:** {image['driver']}",
        f"- **Test app version, reported by the image:** {image['app']}",
    ]
    if digest:
        lines += [f"- **Local ELF SHA-256:** `{digest}`"]
    lines += [f"- **Warning:** {text}" for text in problems]
    lines += ["", "| Case | Result | Measurements |", "|---|---|---|"]
    lines += [f"| {n} | {v} | `{d}` |" for n, (v, d) in cases.items()]
    lines += [f"| {n} | MISSING | |" for n in missing]
    lines += ["", "Pass limits are defined in the test app's "
              "`App/lps_hil.c`; they are this test's acceptance limits, not "
              "datasheet guarantees.", ""]
    return "\n".join(lines)


def run(args):
    # Everything that can fail on this side happens before the long run.
    local = {"driver": source_version(ROOT, DRIVER_PATHS)}
    digest = None
    if args.elf:
        elf = pathlib.Path(args.elf).resolve()
        digest = hashlib.sha256(elf.read_bytes()).hexdigest()
        local["app"] = source_version(repo_root(elf.parent), APP_PATHS)
    folder = ROOT / ("build" if args.quick else "docs/reports")
    out = pathlib.Path(args.out) if args.out else (
        folder / f"hil-{datetime.datetime.now():%Y%m%d-%H%M%S}.md")
    out.parent.mkdir(parents=True, exist_ok=True)

    image, problems, cases, end = capture(
        args.port, args.quick, 180 if args.quick else 810, local)
    wanted = EXPECTED + ["soak_quick" if args.quick else "soak_10_min"]
    missing = [name for name in wanted if name not in cases]
    ok = (not missing and end == (len(cases), 0)
          and all(verdict == "PASS" for verdict, _ in cases.values()))
    out.write_text(report(args.quick, digest, image, problems, cases,
                          missing, ok))
    print(f"{'PASS' if ok else 'FAIL'}: {out}")
    return 0 if ok else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", default="/dev/ttyACM0")
    parser.add_argument("--quick", action="store_true",
                        help="30-second soak instead of 10 minutes")
    parser.add_argument("--elf", help="flashed image; required for a full run")
    parser.add_argument("--out", help="report path")
    args = parser.parse_args()
    if not args.quick and not args.elf:
        parser.error("a full run needs --elf")
    try:
        return run(args)
    except (NoResult, OSError, ValueError) as err:
        # serial.SerialException is an OSError
        print(f"no result: {err}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())

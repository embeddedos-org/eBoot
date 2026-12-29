# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The esp32 port reports each reset cause as what it was.

The cause numbers are those of RESET_REASON in ESP-IDF's esp32/rom/rtc.h. The
watchdog resets of the RTC and of the CPUs came back as UNKNOWN, and a
deep-sleep wake as a pin reset.
"""

import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
CC = shutil.which(os.environ.get("CC", "cc"))
pytestmark = pytest.mark.skipif(CC is None or os.name == "nt",
                                reason="needs a cc-style compiler")

MAIN = """
uint32_t eboot_test_regs[64];
int main(void)
{
    for (uint32_t cause = 0; cause < 64; cause++) {
        /* bits 11:6 hold the cause of the other CPU: must be ignored */
        eboot_test_regs[0x34 / 4] = cause | (1u << 6);
        printf("%u %d\\n", (unsigned)cause,
               (int)board_esp32_get_ops()->get_reset_reason());
    }
    return 0;
}
"""


def run_board(tmp_path):
    """Build the shipped board file with its registers in an array, and run it."""
    source = (ROOT / "boards/esp32/board_esp32.c").read_text(encoding="utf-8")
    source, bases = re.subn(r"(#define RTC_CNTL_BASE\s+).*",
                            r"\1((uintptr_t)eboot_test_regs)", source)
    assert bases == 1
    program = tmp_path / "board.c"
    program.write_text("#include <stdint.h>\n#include <stdio.h>\n"
                       "extern uint32_t eboot_test_regs[];\n" + source + MAIN,
                       encoding="utf-8")
    exe = tmp_path / "board"
    subprocess.run([CC, "-w", "-I", str(ROOT / "include"), str(program),
                    "-o", str(exe)], check=True)
    out = subprocess.run([str(exe)], check=True, capture_output=True, text=True,
                         timeout=30).stdout
    return dict(tuple(map(int, line.split())) for line in out.splitlines())


def test_every_reset_cause(tmp_path):
    types = (ROOT / "include/eos_types.h").read_text(encoding="utf-8")
    code = {name: int(value, 0) for name, value in
            re.findall(r"EOS_RESET_(\w+)\s*=\s*(\w+)", types)}
    named = {1: "POWER_ON", 3: "SOFTWARE", 12: "SOFTWARE", 15: "BROWNOUT"}
    named.update(dict.fromkeys((4, 7, 8, 9, 11, 13, 16), "WATCHDOG"))

    assert run_board(tmp_path) == {
        cause: code[named.get(cause, "UNKNOWN")] for cause in range(64)}

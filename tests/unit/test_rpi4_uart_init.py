# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The rpi4 port turns the PL011 FIFOs on.

With LCRH.FEN (bit 4) clear the receiver holds one character, and the next one
overruns it when the reader is one character late.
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
uint32_t eboot_test_regs[32];
int main(void)
{
    int rc = board_rpi4_get_ops()->uart_init(115200);
    printf("%d %u %u\\n", rc, (unsigned)eboot_test_regs[0x2C / 4],
           (unsigned)eboot_test_regs[0x30 / 4]);
    return 0;
}
"""


def run_board(tmp_path):
    """Build the shipped board file with its registers in an array, and run it."""
    source = (ROOT / "boards/rpi4/board_rpi4.c").read_text(encoding="utf-8")
    source, bases = re.subn(r"(#define BCM2711_UART0_BASE\s+).*",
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
    return tuple(map(int, out.split()))


def test_uart_init_selects_8_bits_and_enables_the_fifos(tmp_path):
    rc, lcrh, cr = run_board(tmp_path)
    assert rc == 0
    assert lcrh == 0x70      # WLEN = 8 bits, FEN
    assert cr == 0x301       # UARTEN, TXE, RXE

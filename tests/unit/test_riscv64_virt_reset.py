# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""A reset on the riscv64_virt board must restart the machine.

The board once asked SBI for a shutdown instead: QEMU powered off under
OpenSBI, and hung in M-mode, where no SBI firmware answers the call.

The first test runs the board code in QEMU and needs a RISC-V compiler and
qemu-system-riscv64. The second one only reads the source, so it also runs
where these tools are not installed.
"""

import re
import shutil
import subprocess
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
BOARD = ROOT / "boards" / "riscv64_virt" / "board_riscv64_virt.c"

GCC = next(filter(None, map(shutil.which, (
    "riscv64-unknown-elf-gcc", "riscv64-elf-gcc", "riscv64-linux-gnu-gcc"))), None)
QEMU = shutil.which("qemu-system-riscv64")

START = """
.section .text.start
.globl _start
_start:
    la sp, stack_top
    call main
.bss
.align 4
.space 8192
stack_top:
"""

LINKER_SCRIPT = """
ENTRY(_start)
SECTIONS
{
    . = LOAD_ADDR;
    .text   : { *(.text.start) *(.text*) }
    .rodata : { *(.rodata*) *(.srodata*) }
    .data   : { *(.data*) *(.sdata*) }
    .bss    : { *(.bss*) *(.sbss*) *(COMMON) }
}
"""

# Prints a line on every start, then asks the board for a reset.
MAIN = """
#include "eos_hal.h"
#include <string.h>
const eos_board_ops_t *board_riscv64_virt_get_ops(void);

void *memcpy(void *d, const void *s, size_t n)
{
    for (size_t i = 0; i < n; i++) ((volatile char *)d)[i] = ((const char *)s)[i];
    return d;
}

void *memset(void *d, int c, size_t n)
{
    for (size_t i = 0; i < n; i++) ((volatile char *)d)[i] = (char)c;
    return d;
}

int main(void)
{
    const eos_board_ops_t *ops = board_riscv64_virt_get_ops();
    ops->uart_init(115200);
    ops->uart_send("BOOT\\n", 5);
    ops->system_reset();
    return 0;
}
"""

# A bare-metal compiler may come without a C library.
STRING_H = """
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
"""


@pytest.mark.skipif(GCC is None or QEMU is None,
                    reason="needs a RISC-V compiler and qemu-system-riscv64")
@pytest.mark.parametrize("bios, load_addr", [
    pytest.param("none", "0x80000000", id="m-mode"),
    pytest.param("default", "0x80200000", id="opensbi"),
])
def test_reset_starts_the_program_again(tmp_path, bios, load_addr):
    for name, text in (("start.S", START), ("main.c", MAIN), ("string.h", STRING_H),
                       ("link.ld", LINKER_SCRIPT.replace("LOAD_ADDR", load_addr))):
        (tmp_path / name).write_text(text)
    elf = tmp_path / "reset.elf"
    subprocess.run(
        [GCC, "-march=rv64gc_zicsr", "-mabi=lp64", "-mcmodel=medany", "-Os",
         "-ffreestanding", "-fno-pie", "-no-pie", "-static", "-nostdlib",
         "-I", str(tmp_path), "-I", str(ROOT / "include"),
         str(tmp_path / "start.S"), str(tmp_path / "main.c"), str(BOARD),
         "-T", str(tmp_path / "link.ld"), "-Wl,--build-id=none", "-o", str(elf)],
        check=True)

    log = tmp_path / "uart.log"
    with log.open("wb") as out:
        qemu = subprocess.Popen(
            [QEMU, "-M", "virt", "-nographic", "-monitor", "none", "-serial", "stdio",
             "-bios", bios, "-kernel", str(elf)],
            stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT)
        try:
            end = time.monotonic() + 10
            while (log.read_bytes().count(b"BOOT") < 2 and qemu.poll() is None
                   and time.monotonic() < end):
                time.sleep(0.05)
            state = "still running" if qemu.poll() is None else "powered off"
        finally:
            qemu.kill()
            qemu.wait()

    starts = log.read_bytes().count(b"BOOT")
    assert starts >= 2, f"the program started {starts} time(s); QEMU: {state}"


def test_reset_uses_the_test_device():
    source = BOARD.read_text(encoding="utf-8")
    body = source[source.index("static void rv64_system_reset(void)"):]
    body = body[:body.index("\n}")]

    assert "ecall" not in body
    assert re.search(r"VIRT_TEST_DEVICE\s*=\s*VIRT_TEST_RESET;", body)
    assert re.search(r"#define VIRT_TEST_DEVICE\s+\(\*\(volatile uint32_t \*\)0x00100000\)", source)
    assert re.search(r"#define VIRT_TEST_RESET\s+0x7777\b", source)

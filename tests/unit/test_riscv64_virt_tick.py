# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The millisecond clock of the riscv64_virt board must run.

The board once returned a counter that nothing incremented, so every wait on
the clock, and every UART receive with a timeout, went on forever.

The first test runs the board code in QEMU and needs a RISC-V compiler and
qemu-system-riscv64. The second one only reads the source, so it also runs
where these tools are not installed.
"""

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

# Waits for a byte that never comes. "OK" means that the receive timed out and
# that the clock moved on by about the timeout.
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
    uint8_t byte;
    ops->uart_init(115200);
    ops->uart_send("START\\n", 6);
    uint32_t start = ops->get_tick_ms();
    int rc = ops->uart_recv(&byte, 1, 1000);
    uint32_t elapsed = ops->get_tick_ms() - start;
    if (rc != EOS_ERR_TIMEOUT)
        ops->uart_send("NO TIMEOUT\\n", 11);
    else if (elapsed < 1000 || elapsed > 5000)
        ops->uart_send("WRONG TIME\\n", 11);
    else
        ops->uart_send("OK\\n", 3);
    while (1) {}
}
"""

# A bare-metal compiler may come without a C library.
STRING_H = """
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
"""


def wait_for_line(log, *lines):
    """Return the time at which one of the lines is in the log, or None after 10 s."""
    end = time.monotonic() + 10
    while time.monotonic() < end:
        if set(lines) & set(log.read_bytes().splitlines()):
            return time.monotonic()
        time.sleep(0.01)
    return None


@pytest.mark.skipif(GCC is None or QEMU is None,
                    reason="needs a RISC-V compiler and qemu-system-riscv64")
@pytest.mark.parametrize("bios, load_addr", [
    pytest.param("none", "0x80000000", id="m-mode"),
    pytest.param("default", "0x80200000", id="opensbi"),
])
def test_receive_times_out(tmp_path, bios, load_addr):
    for name, text in (("start.S", START), ("main.c", MAIN), ("string.h", STRING_H),
                       ("link.ld", LINKER_SCRIPT.replace("LOAD_ADDR", load_addr))):
        (tmp_path / name).write_text(text)
    elf = tmp_path / "tick.elf"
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
            started = wait_for_line(log, b"START")
            finished = started and wait_for_line(log, b"OK", b"NO TIMEOUT", b"WRONG TIME")
        finally:
            qemu.kill()
            qemu.wait()

    assert started, "the program did not start"
    assert finished, "the receive did not end within 10 s; its timeout is 1 s"
    assert log.read_bytes().splitlines()[-1] == b"OK"
    # About the same second on the clock of the host, so the unit is milliseconds.
    assert 0.5 < finished - started < 5


def test_clock_reads_the_time_csr():
    source = BOARD.read_text(encoding="utf-8")
    body = source[source.index("static uint32_t rv64_get_tick_ms(void)\n{"):]
    body = body[:body.index("\n}")]

    assert "rdtime" in body
    assert "#define VIRT_TICKS_PER_MS   10000U" in source

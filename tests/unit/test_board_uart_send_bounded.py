# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""uart_send() returns on a UART that never becomes ready.

Every port here polled a transmit-ready bit with no bound, so a UART that is
not clocked, held in reset or wedged hung the bootloader. x86_64_efi was fixed
first and has its own suite, test_x86_uart_send_bounded.c.

Each test builds the shipped board file for the host with its UART registers in
an array (x86: its port reads answered by a hook), and calls uart_send(). The
array keeps what is written to it and nothing else changes it, so a status
register holds the value the test gave it for the whole call.
"""

import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
CC = shutil.which(os.environ.get("CC", "cc"))

# port: (macro with the UART base, status offset, value while busy, value when
#        ready, transmit register offset)
PORTS = {
    "am64x": ("AM64X_UART0_BASE", 0x14, 0x00, 0x20, 0x00),
    "cortex_r5": ("R5_SCI_BASE", 0x1C, 0x000, 0x100, 0x38),
    "esp32": ("UART0_BASE", 0x1C, 0x10000, 0x0, 0x00),
    "imx8m": ("IMX8M_UART1_BASE", 0x94, 0x0, 0x2000, 0x40),
    "riscv64_virt": ("VIRT_UART0_BASE", 0x04, 0x0000, 0x2000, 0x00),
    "rpi4": ("BCM2711_UART0_BASE", 0x18, 0x20, 0x00, 0x00),
    # the "full" flag is in the register that also takes the data
    "sifive_u": ("SIFIVE_UART0_BASE", 0x00, 0x80000000, 0x0, 0x00),
    "stm32f4": ("USART2_BASE", 0x00, 0x00, 0xC0, 0x04),
    "x86": (None, 0x00, 0x00, 0x20, 0x04),
}
OK, TIMEOUT = 0, -7

MAIN = """
uint32_t eboot_test_regs[64];
#include <stdlib.h>
int main(int argc, char **argv)
{
    (void)argc;
    unsigned status = (unsigned)atoi(argv[1]), data = (unsigned)atoi(argv[3]);
    eboot_test_regs[status / 4] = (uint32_t)strtoul(argv[2], NULL, 0);
    int rc = %s()->uart_send("ab", 2);
    printf("%%d %%u\\n", rc, (unsigned)(eboot_test_regs[data / 4] & 0xFF));
    return 0;
}
"""

pytestmark = pytest.mark.skipif(CC is None or os.name == "nt",
                                reason="needs a cc-style compiler")


def rewritten(text, base):
    if base:
        text = re.sub(r"(#define %s\s+).*" % base,
                      r"\1((uintptr_t)eboot_test_regs)", text)
    # An AArch64 host defines __ARM_ARCH too, but cannot assemble this code.
    return text.replace("defined(__ARM_ARCH)", "0")


def send(tmp_path, port, status_value):
    base, status, _, _, data = PORTS[port]
    board = ROOT / "boards" / port
    for path in board.glob("*.h"):
        (tmp_path / path.name).write_text(
            rewritten(path.read_text(encoding="utf-8"), base), encoding="utf-8")
    source = rewritten((board / f"board_{port}.c").read_text(encoding="utf-8"),
                       base)
    if port == "x86":
        source = source.replace(
            "static inline void outb(uint16_t port, uint8_t val)\n{",
            "static inline void outb(uint16_t port, uint8_t val)\n{\n"
            "    if (port == 0x3F8) eboot_test_regs[1] = val;\n    return;")
        source = source.replace(
            "static inline uint8_t inb(uint16_t port)\n{",
            "static inline uint8_t inb(uint16_t port)\n{\n"
            "    return (uint8_t)eboot_test_regs[0];")
        # the device table is not under test
        source += """
int eos_device_table_init(eos_device_table_t *t, const char *n) { return 0; }
int eos_device_table_add_memory(eos_device_table_t *t, const eos_mem_region_t *r) { return 0; }
int eos_device_table_add_peripheral(eos_device_table_t *t, const eos_periph_entry_t *p) { return 0; }
"""
    assert source.count("eboot_test_regs") + sum(
        path.read_text(encoding="utf-8").count("eboot_test_regs")
        for path in tmp_path.glob("*.h")) >= 1
    get_ops = re.search(r"eos_board_ops_t \*(board_\w*get_ops)\(void\)",
                        source).group(1)
    program = tmp_path / "board.c"
    program.write_text("#include <stdint.h>\n#include <stdio.h>\n"
                       "extern uint32_t eboot_test_regs[];\n"
                       + source + MAIN % get_ops, encoding="utf-8")
    exe = tmp_path / "board"
    subprocess.run([CC, "-w", "-I", str(tmp_path), "-I", str(ROOT / "include"),
                    str(program), "-o", str(exe)], check=True)
    out = subprocess.run([str(exe), str(status), hex(status_value), str(data)],
                         check=True, capture_output=True, text=True, timeout=10)
    rc, last = out.stdout.split()
    return int(rc), chr(int(last))


@pytest.mark.parametrize("port", sorted(PORTS))
def test_send_gives_up_on_a_uart_that_is_never_ready(tmp_path, port):
    rc, last = send(tmp_path, port, PORTS[port][2])
    assert rc == TIMEOUT
    assert last not in "ab"


@pytest.mark.parametrize("port", sorted(PORTS))
def test_send_still_delivers_to_a_ready_uart(tmp_path, port):
    assert send(tmp_path, port, PORTS[port][3]) == (OK, "b")


def test_stm32f4_gives_up_when_the_last_byte_never_leaves(tmp_path):
    # TXE set, TC clear: both bytes are written, then the final wait expires
    assert send(tmp_path, "stm32f4", 0x80) == (TIMEOUT, "b")

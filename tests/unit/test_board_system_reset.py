# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""A board's system_reset() has to ask the hardware for a reset.

Four ports had one that only looped: am64x, qemu_arm64 and stm32mp1 did nothing
else, and cortex_r5 waited for a watchdog that may not be running. A caller
that asked for a restart stopped the device instead.

The first test reads every port. The last one compiles the reset code of the
memory-mapped ports for the host, with the register block in an array and the
final loop removed, and checks what reached the registers. Neither shows that a
real device resets.
"""

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import board_ops_status as bos  # noqa: E402

CC = shutil.which(os.environ.get("CC", "cc"))
LOOP = re.compile(r"while\s*\(\s*1\s*\)\s*\{\s*\}")


def reset_body(source):
    """Body of the function the ops table names as system_reset, or None."""
    text = bos.strip_comments(source)
    entry = re.search(r"\.system_reset\s*=\s*(\w+)", text)
    if entry is None or entry.group(1) == "NULL":
        return None
    head = re.search(r"static void %s\(void\)\s*\{" % entry.group(1), text)
    end = text.index("\n}", head.end())
    return text[head.end():end]


def test_no_port_answers_a_reset_request_with_a_loop_alone():
    bodies = {path.parent.name: reset_body(path.read_text(encoding="utf-8"))
              for path in sorted((ROOT / "boards").glob("*/board_*.c"))}
    checked = {name: body for name, body in bodies.items() if body is not None}
    assert "stm32f4" in checked
    only_loop = [name for name, body in checked.items()
                 if not LOOP.sub("", body).strip()]
    assert only_loop == []


def test_qemu_arm64_asks_psci_for_a_reset():
    source = (ROOT / "boards/qemu_arm64/board_qemu_arm64.c").read_text(
        encoding="utf-8")
    assert re.search(r"#define PSCI_SYSTEM_RESET\s+0x84000009u\b", source)
    body = reset_body(source)
    assert '__asm("x0") = PSCI_SYSTEM_RESET;' in body
    assert '"hvc #0"' in body and '"smc #0"' in body


SEED = 0xF0F0F
# port, macro that holds the register base, {offset: value} after the call
PORTS = [
    # RST_CTRL starts as SEED: only SW_MAIN_WARMRST, bits 3:0, may change
    ("am64x", "CTRL_MMR0_BASE", "board_am64x_get_ops",
     {0x19008: 0x68EF3490, 0x1900C: 0xD172BC5A, 0x18170: 0xF0F06}),
    ("stm32mp1", "RCC_BASE", "board_stm32mp1_get_ops",
     {0x404: 0x1, 0x18170: SEED}),
    ("cortex_r5", "SYS1_BASE", "board_get_ops",
     {0xE0: 0x8000, 0x18170: SEED}),
]

MAIN = """
uint32_t eboot_test_regs[0x8000];
int eos_board_register(const eos_board_info_t *info) { (void)info; return 0; }
int main(void)
{
    eboot_test_regs[0x18170 / 4] = %d;
    %s()->system_reset();
    for (unsigned i = 0; i < 0x8000; i++)
        if (eboot_test_regs[i])
            printf("%%x %%x\\n", i * 4, (unsigned)eboot_test_regs[i]);
    return 0;
}
"""


@pytest.mark.skipif(CC is None or os.name == "nt",
                    reason="needs a cc-style compiler")
@pytest.mark.parametrize("port, base, get_ops, expected", PORTS,
                         ids=[p[0] for p in PORTS])
def test_the_reset_request_reaches_the_registers(tmp_path, port, base, get_ops,
                                                 expected):
    source = (ROOT / "boards" / port / f"board_{port}.c").read_text(
        encoding="utf-8")
    source, bases = re.subn(r"(#define %s\s+).*" % base,
                            r"\1((uintptr_t)eboot_test_regs)", source)
    assert bases == 1, f"{port} defines no {base}"
    source = LOOP.sub("return;", source)
    # An AArch64 host defines __ARM_ARCH too, but cannot assemble Cortex-R code.
    source = source.replace("defined(__ARM_ARCH)", "0")
    program = tmp_path / "reset.c"
    program.write_text("#include <stdint.h>\n#include <stdio.h>\n"
                       '#include "eos_board_registry.h"\n'
                       "extern uint32_t eboot_test_regs[];\n"
                       + source + MAIN % (SEED, get_ops), encoding="utf-8")
    exe = tmp_path / "reset"
    subprocess.run([CC, "-w", "-I", str(ROOT / "include"),
                    "-I", str(ROOT / "boards" / port), str(program),
                    "-o", str(exe)], check=True)
    out = subprocess.run([str(exe)], check=True, capture_output=True, text=True,
                         timeout=30).stdout
    written = {int(a, 16): int(v, 16)
               for a, v in (line.split() for line in out.splitlines())}
    assert written == expected

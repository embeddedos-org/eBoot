# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""eos_hal_set_msp() must hand a 64-bit core a zero-extended address.

The parameter is a uint32_t. RV64 keeps a 32-bit value sign-extended in a
register (RISC-V psABI, integer calling convention), so `mv sp, %0` on the bare
parameter loads 0xFFFFFFFF80100000 for a stack at 0x80100000 -- and the RAM of
riscv64_virt and sifive_u starts at 0x80000000. The AArch64 branch already
casts. A source check, so it needs no RISC-V compiler.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def _branches():
    """{condition: operand of the asm statement} for eos_hal_set_msp()."""
    text = (ROOT / "include" / "eos_hal.h").read_text(encoding="utf-8")
    start = text.index("static inline void eos_hal_set_msp(")
    body = text[start:text.index("\n}", start)]
    body = re.sub(r"/\*.*?\*/", " ", body, flags=re.DOTALL)
    parts = re.split(r"^#\s*(?:if|elif)\b(.*)$", body, flags=re.MULTILINE)
    found = {}
    for condition, code in zip(parts[1::2], parts[2::2]):
        operand = re.search(r':\s*:\s*"r"\s*\((.*)\)\s*\)\s*;', code)
        assert operand, f"no asm operand under: {condition.strip()}"
        found[condition.strip()] = operand.group(1).strip()
    return found


def _operand(macro):
    matches = [op for cond, op in _branches().items() if macro in cond]
    assert len(matches) == 1, f"expected one branch for {macro}: {matches}"
    return matches[0]


def test_riscv_widens_the_address_to_the_register():
    assert re.fullmatch(r"\((?:uintptr_t|uint64_t)\)\s*addr", _operand("__riscv")), (
        f"the RISC-V branch passes `{_operand('__riscv')}`; RV64 sign-extends it")


def test_aarch64_widens_the_address_to_the_register():
    assert re.fullmatch(r"\((?:uintptr_t|uint64_t)\)\s*addr", _operand("__aarch64__"))

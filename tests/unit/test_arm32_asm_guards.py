# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""32-bit Arm instructions must not reach a 64-bit Arm assembler.

The unit tests compile board_stm32f4.c for the host. Its MSR MSP, BX and CPSID
were guarded by __ARM_ARCH, which AArch64 compilers define too, so the
documented host build failed on an Apple Silicon Mac and on arm64 Linux.
board_cortex_r5.c had the same guard.

The guards are evaluated here for each kind of compiler, so the check runs on
any host.
"""

import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
FILES = ("boards/stm32f4/board_stm32f4.c",
         "boards/cortex_r5/board_cortex_r5.c")

# The macros of these compilers that the guards may look at.
ARM32 = {"__ARM_ARCH": 7, "__arm__": 1}
AARCH64 = {"__ARM_ARCH": 8, "__aarch64__": 1}
X86_64 = {"__x86_64__": 1}


def _holds(condition, macros):
    text = re.sub(r"defined\s*\(?\s*(\w+)\s*\)?",
                  lambda m: str(m.group(1) in macros), condition)
    text = re.sub(r"\b__\w+\b", lambda m: str(macros.get(m.group(0), 0)), text)
    text = text.replace("&&", " and ").replace("||", " or ")
    text = re.sub(r"!(?!=)", " not ", text)
    assert re.fullmatch(r"(?:True|False|and|or|not|\d+|[()<>=\s])+", text), (
        f"cannot evaluate the guard: {condition}")
    return bool(eval(text, {"__builtins__": {}}))


def _compiled_asm(path, macros):
    """The asm statements left after conditional compilation."""
    active, out = [], []
    for line in (ROOT / path).read_text(encoding="utf-8").splitlines():
        directive = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b\s*(.*)",
                             line)
        if not directive:
            if "__asm" in line and all(taken for taken, _ in active):
                out.append(line.strip())
            continue
        kind, rest = directive.groups()
        if kind == "endif":
            active.pop()
        elif kind == "else":
            _, before = active.pop()
            active.append((not before, True))
        elif kind == "elif":
            _, before = active.pop()
            now = not before and _holds(rest, macros)
            active.append((now, before or now))
        else:
            now = (_holds(rest, macros) if kind == "if"
                   else (rest.split()[0] in macros) == (kind == "ifdef"))
            active.append((now, now))
    assert not active, f"{path}: unbalanced #if"
    return out


@pytest.mark.parametrize("path", FILES)
@pytest.mark.parametrize("macros", (AARCH64, X86_64), ids=("aarch64", "x86_64"))
def test_a_64_bit_host_sees_no_arm32_instruction(path, macros):
    assert _compiled_asm(path, macros) == []


@pytest.mark.parametrize("path, count", (
    (FILES[0], 4),       # MSR MSP, BX, CPSID, CPSIE
    (FILES[1], 2),       # cpsid, cpsie
))
def test_the_target_build_keeps_every_instruction(path, count):
    assert len(_compiled_asm(path, ARM32)) == count

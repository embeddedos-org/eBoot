# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The Cortex-M toolchain file compiles for the core of the selected board.

Every port got Cortex-M4F code. On a Cortex-M0, M0+, M3 or M23 that code uses
instructions and an FPU the core does not have. This checks the flags, not a
compiled image.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
TOOLCHAIN = ROOT / "toolchains" / "arm-none-eabi.cmake"

pytestmark = pytest.mark.skipif(
    shutil.which("cmake") is None, reason="cmake is not on PATH")


def flags(tmp_path, *options):
    """The initial flags the file gives with these -D options, per variable."""
    names = ("CMAKE_C_FLAGS_INIT", "CMAKE_CXX_FLAGS_INIT", "CMAKE_ASM_FLAGS_INIT",
             "CMAKE_EXE_LINKER_FLAGS_INIT")
    script = tmp_path / "print.cmake"
    script.write_text('include("%s")\n' % TOOLCHAIN.as_posix() + "".join(
        'message(STATUS "%s=${%s}")\n' % (name, name) for name in names),
        encoding="utf-8")
    out = subprocess.run(["cmake", *options, "-P", str(script)], check=True,
                         capture_output=True, text=True, timeout=60).stdout
    found = dict(line[3:].split("=", 1) for line in out.splitlines()
                 if line.startswith("-- CMAKE_"))
    return {name: found[name].split() for name in names}


M4F = ["-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=hard", "-mfpu=fpv4-sp-d16"]
COMMON = ["--specs=nosys.specs", "-ffunction-sections", "-fdata-sections",
          "-fno-common"]


@pytest.mark.parametrize("board", [None, "none", "stm32f4", "nrf52", "samd51",
                                   "stm32h7"])
def test_boards_that_run_m4f_code_keep_their_flags(tmp_path, board):
    options = [] if board is None else [f"-DEBLDR_BOARD={board}"]
    assert flags(tmp_path, *options)["CMAKE_C_FLAGS_INIT"] == M4F + COMMON


@pytest.mark.parametrize("board, cpu", [
    ("cortex_m0", "cortex-m0"), ("cortex_m0plus", "cortex-m0plus"),
    ("cortex_m3", "cortex-m3"), ("cortex_m23", "cortex-m23")])
def test_a_core_without_an_fpu_gets_its_own_flags(tmp_path, board, cpu):
    found = flags(tmp_path, f"-DEBLDR_BOARD={board}")
    for name in ("CMAKE_C_FLAGS_INIT", "CMAKE_CXX_FLAGS_INIT"):
        assert found[name] == [f"-mcpu={cpu}", "-mthumb",
                               "-mfloat-abi=soft"] + COMMON


def test_the_flags_can_be_given_by_hand(tmp_path):
    found = flags(tmp_path, "-DEBLDR_BOARD=cortex_m0",
                  "-DEBLDR_CPU_FLAGS=-mcpu=cortex-m33 -mthumb")
    assert found["CMAKE_C_FLAGS_INIT"] == ["-mcpu=cortex-m33", "-mthumb"] + COMMON

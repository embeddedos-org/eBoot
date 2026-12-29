# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The Cortex-R5 toolchain file can build for a big-endian TMS570.

It named TMS570 as a target and only ever produced little-endian code, which
such a core cannot execute. This checks the flags, not a compiled image.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
TOOLCHAIN = ROOT / "toolchains" / "arm-none-eabi-r5.cmake"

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


def test_the_default_is_little_endian_as_before(tmp_path):
    for values in flags(tmp_path).values():
        assert not {"-mbig-endian", "-mbe32"} & set(values)


def test_the_option_makes_every_language_big_endian(tmp_path):
    found = flags(tmp_path, "-DEBLDR_ARM_BIG_ENDIAN=ON")
    for name in ("CMAKE_C_FLAGS_INIT", "CMAKE_CXX_FLAGS_INIT",
                 "CMAKE_ASM_FLAGS_INIT"):
        assert "-mbig-endian" in found[name], name
        assert "-mcpu=cortex-r5" in found[name], name
    # CMake passes the C flags to the link as well, where -mbe32 acts
    assert "-mbe32" in found["CMAKE_C_FLAGS_INIT"]

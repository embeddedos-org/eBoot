# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The bare-metal RISC-V toolchain file fits the two RISC-V ports.

They use CSR instructions, which GCC 12 and later accept only with the Zicsr
extension named in -march, and their RAM starts at 0x80000000, out of reach of
the default code model. This checks the flags, not a compiled image.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
TOOLCHAIN = ROOT / "toolchains" / "riscv64-unknown-elf.cmake"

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


@pytest.mark.parametrize("name", ["CMAKE_C_FLAGS_INIT", "CMAKE_CXX_FLAGS_INIT"])
def test_csr_instructions_and_high_addresses_are_allowed(tmp_path, name):
    found = flags(tmp_path)[name]
    march = [flag for flag in found if flag.startswith("-march=")]
    assert len(march) == 1
    base, *extensions = march[0][len("-march="):].split("_")
    assert base == "rv64imac"
    assert "zicsr" in extensions
    assert "-mcmodel=medany" in found
    assert "-mabi=lp64" in found

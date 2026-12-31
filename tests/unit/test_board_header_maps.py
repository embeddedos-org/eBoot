# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""A board header and its .c file describe the same memory map.

Many ports define their constants in both files and include neither in the
other, so the compiler does not see a difference. Eight headers kept the slot
addresses that #199 had removed from the .c files.
"""

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import board_memory_map as bmm  # noqa: E402
import board_ops_status as bos  # noqa: E402

HEADERS = sorted((ROOT / "boards").glob("*/board_*.h"))

#: The ports whose map #199 changed.
CHANGED = ("8051", "avr", "cortex_m0", "cortex_m0plus", "pic16", "pic18",
           "pic24", "pru")


def values(path):
    """{macro: value} for the integer constants a file defines itself."""
    defined = bmm.macros(bos.strip_comments(path.read_text(encoding="utf-8")))
    out = {}
    for name in defined:
        try:
            out[name] = bmm.evaluate(name, defined)
        except ValueError:
            pass    # not an integer constant, such as a register accessor
    return out


@pytest.mark.parametrize("header", HEADERS, ids=lambda p: p.parent.name)
def test_a_constant_defined_in_both_files_has_one_value(header):
    in_header, in_source = values(header), values(header.with_suffix(".c"))
    different = {name: (hex(in_header[name]), hex(in_source[name]))
                 for name in in_header.keys() & in_source.keys()
                 if in_header[name] != in_source[name]}
    assert different == {}


@pytest.mark.parametrize("port", CHANGED)
def test_the_header_names_no_region_outside_the_flash(port):
    header = values(ROOT / "boards" / port / f"board_{port}.h")
    base = next(v for k, v in header.items() if k.endswith("_FLASH_BASE"))
    size = next(v for k, v in header.items() if k.endswith("_FLASH_SIZE"))
    outside = {}
    for name, addr in header.items():
        if not name.endswith(("_SLOT_A_ADDR", "_SLOT_B_ADDR", "_RECOVERY_ADDR",
                              "_BOOTCTL_ADDR", "_BOOTCTL_BACKUP_ADDR",
                              "_LOG_ADDR")):
            continue
        length = header.get(name[:-len("ADDR")] + "SIZE", 1)
        if addr < base or addr + length > base + size:
            outside[name] = hex(addr)
    assert outside == {}

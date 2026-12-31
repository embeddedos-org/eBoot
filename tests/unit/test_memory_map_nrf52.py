# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The nRF52840 example in docs/memory-map.md is the map the port declares.

It put slot B over the port's recovery region and boot control at addresses the
port does not use.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
REGIONS = {
    "Slot A": "SLOT_A", "Slot B": "SLOT_B", "Recovery": "RECOVERY",
    "Boot Log": "LOG", "Boot Backup": "BOOTCTL_BACKUP", "Boot Ctrl": "BOOTCTL",
}


def documented(text):
    block = text[text.index("Example for nRF52840"):].split("```")[1]
    rows = re.findall(r"^([\w -]+?): +0x([0-9A-F]+) - 0x([0-9A-F]+)  \((\d+)K\)$",
                      block, re.M)
    return [(name, int(lo, 16), int(hi, 16), int(kib)) for name, lo, hi, kib in rows]


def declared():
    header = (REPO / "boards" / "nrf52" / "board_nrf52.h").read_text(encoding="utf-8")
    addr = {k: int(v, 16) for k, v in re.findall(r"NRF52_(\w+)_ADDR\s+(0x[0-9A-F]+)", header)}
    size = {k: int(v) for k, v in re.findall(r"NRF52_(\w+)_SIZE\s+\((\d+) \* 1024\)", header)}
    return addr, size


def test_the_example_matches_the_port():
    addr, size = declared()
    for name in ("docs/memory-map.md", "llms-full.txt"):
        rows = documented((REPO / name).read_text(encoding="utf-8"))
        assert set(REGIONS) <= {r[0] for r in rows}, (name, rows)
        end = 0
        for region, lo, hi, kib in rows:
            assert lo == end, f"{name}: gap or overlap before {region}"
            assert hi - lo + 1 == kib * 1024, f"{name}: size of {region}"
            end = hi + 1
            macro = REGIONS.get(region)
            if macro:
                assert lo == addr[macro], f"{name}: address of {region}"
                assert kib == size.get(macro, kib), f"{name}: size of {region}"
        assert end == 1024 * 1024, name

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Every option in eos_boot_menu_config_t is read by core/boot_menu.c.

show_version, show_slot_info and baudrate were in the struct and nothing read
them, so a caller could set them and get no version, no slot line and no
change of baud rate, with no error.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def test_every_menu_option_is_read():
    header = (REPO / "include" / "eos_boot_menu.h").read_text(encoding="utf-8")
    source = (REPO / "core" / "boot_menu.c").read_text(encoding="utf-8")

    match = re.search(r"typedef struct \{([^}]*)\} eos_boot_menu_config_t;", header)
    assert match, "eos_boot_menu_config_t not found"
    fields = re.findall(r"(\w+);", match.group(1))
    assert fields

    unread = [name for name in fields if f"cfg->{name}" not in source]
    assert not unread, f"core/boot_menu.c ignores these options: {unread}"

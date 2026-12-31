# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Every field of eos_secure_boot_config_t has to be read by eos_secure_boot().

`enable_attestation` was in the struct and in no source file: a caller that
set it to false still got an attestation log. A policy field nothing reads
looks like a switch and is not one.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HEADER = REPO / "include" / "eos_secure_boot.h"
SOURCE = REPO / "core" / "secure_boot.c"


def _config_fields():
    text = re.sub(r"/\*.*?\*/", "", HEADER.read_text(encoding="utf-8"), flags=re.S)
    body = re.search(r"typedef struct \{([^}]*)\}\s*eos_secure_boot_config_t;", text)
    assert body, "eos_secure_boot_config_t not found in eos_secure_boot.h"
    return re.findall(r"(\w+)\s*;", body.group(1))


def test_every_config_field_is_read():
    fields = _config_fields()
    assert "image_addr" in fields

    source = re.sub(r"/\*.*?\*/", "", SOURCE.read_text(encoding="utf-8"), flags=re.S)
    read = set(re.findall(r"cfg->(\w+)", source))
    unread = [name for name in fields if name not in read]
    assert not unread, f"declared but never read by core/secure_boot.c: {unread}"

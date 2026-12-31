# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""A reset on the sifive_u board must ask SBI for a reboot, not a shutdown.

SBI System Reset takes the reset type in a0: 0 is shutdown, 1 is cold reboot,
2 is warm reboot. This reads the source only; the call itself needs RISC-V
hardware or an emulator with SBI firmware.
"""

import re
from pathlib import Path

BOARD = (Path(__file__).resolve().parents[2]
         / "boards" / "sifive_u" / "board_sifive_u.c")


def test_the_sbi_reset_type_is_a_reboot():
    source = BOARD.read_text(encoding="utf-8")
    body = source[source.index("static void sifive_system_reset(void)"):]
    body = body[:body.index("\n}")]
    args = {reg: int(value, 0) for reg, value in re.findall(
        r'__asm\("(a\d)"\) = (\w+);', body)}

    assert args["a7"] == 0x53525354     # EID "SRST"
    assert args["a6"] == 0              # FID system_reset
    assert args["a0"] in (1, 2), "reset type 0 powers the board off"
    assert args["a1"] == 0              # no reason

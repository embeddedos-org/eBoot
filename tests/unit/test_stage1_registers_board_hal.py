# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Stage-1 has to register the board HAL before it enters eboot_main().

Stage-1 is linked as an image of its own, so the ops pointer stage-0 stored is
gone and its .bss starts at zero. Its reset entry went straight to
eboot_main(), where every HAL call then failed: no flash read, no slot, no
UART. stage1/reset_entry.c is only compiled by a cross build, so this reads the
source, like test_stage0_reset_entry.py.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def _reset_handler():
    text = (ROOT / "stage1" / "reset_entry.c").read_text(encoding="utf-8")
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.DOTALL)
    start = text.index("void Reset_Handler(void)")
    return text[start:text.index("\n}", start)]


def _at(body, call):
    match = re.search(call, body)
    assert match, f"Reset_Handler() of stage-1 has no call matching {call}"
    return match.start()


def test_the_board_is_registered_before_eboot_main():
    body = _reset_handler()
    register = _at(body, r"\beos_hal_init\s*\(\s*board_get_ops\s*\(\s*\)\s*\)")
    assert register < _at(body, r"\beboot_main\s*\(")


def test_the_board_is_registered_after_bss_is_zeroed():
    """The ops pointer lives in .bss: zeroing it later would drop the board."""
    body = _reset_handler()
    assert _at(body, r"dst\s*<\s*&\s*_ebss") < _at(body, r"\beos_hal_init\s*\(")


def test_the_tick_runs_before_eboot_main():
    """Stage-0 hands over with the tick stopped and interrupts masked."""
    body = _reset_handler()
    register = _at(body, r"\beos_hal_init\s*\(")
    early = _at(body, r"\bboard_early_init\s*\(")
    enable = _at(body, r"\beos_hal_enable_interrupts\s*\(")
    assert register < early < enable < _at(body, r"\beboot_main\s*\(")


def test_every_board_with_a_stage1_script_provides_the_entry_points():
    scripts = sorted(ROOT.glob("boards/*/*_stage1.ld"))
    assert scripts, "no stage-1 linker scripts found"
    for script in scripts:
        source = script.parent / f"board_{script.parent.name}.c"
        text = source.read_text(encoding="utf-8")
        for definition in (r"^void board_early_init\(void\)\s*\{",
                           r"^const eos_board_ops_t \*board_get_ops\(void\)\s*\{"):
            assert re.search(definition, text, re.MULTILINE), (
                f"{source.name} does not define {definition}, which "
                f"stage1/reset_entry.c calls")

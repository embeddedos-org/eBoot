# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The samd51 erase command must belong to the flash driver its target uses.

OpenOCD's target/atsame5x.cfg declares its flash bank with the `atsame5`
driver. `at91samd` is the driver for the Cortex-M0+ SAM D/L/C parts.
"""

from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]


def test_samd51_erase_uses_the_atsame5_driver():
    config = yaml.safe_load(
        (REPO_ROOT / "configs" / "flash_tools.yaml").read_text(encoding="utf-8"))
    erase = config["boards"]["samd51"]["erase_command"]
    assert "-f target/atsame5x.cfg" in erase
    assert "; atsame5 chip-erase;" in erase
    assert "at91samd" not in erase

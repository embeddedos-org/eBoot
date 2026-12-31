# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""boot.schema.yaml must offer only image formats the bootloader accepts.

image.schema.yaml is generated from include/eos_image.h and lists what
core/image_verify.c verifies.
"""

from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

CONFIGS = Path(__file__).resolve().parents[2] / "configs"


def _load(name):
    return yaml.safe_load((CONFIGS / name).read_text(encoding="utf-8"))


IMAGE_OPTIONS = _load("boot.schema.yaml")["boot"]["image"]["properties"]
IMAGE_SCHEMA = _load("image.schema.yaml")


def test_sign_algorithms_are_the_supported_ones():
    supported = [a["name"] for a in IMAGE_SCHEMA["signing"]["supported_algorithms"]]
    assert IMAGE_OPTIONS["sign_algo"]["enum"] == supported
    assert IMAGE_OPTIONS["sign_algo"]["default"] in supported


def test_hash_algorithm_is_the_one_with_a_header_flag():
    flags = IMAGE_SCHEMA["image_header"]["flags"]
    offered = IMAGE_OPTIONS["hash_algo"]["enum"]
    assert ["HASH_" + name.upper() for name in offered] \
        == [flag for flag in flags if flag.startswith("HASH_")]
    assert IMAGE_OPTIONS["hash_algo"]["default"] in offered


def test_header_version_default_is_the_current_format():
    assert IMAGE_OPTIONS["header_version"]["default"] \
        == IMAGE_SCHEMA["image_header"]["version"]

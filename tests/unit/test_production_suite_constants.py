# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""tests/production_test_suite.py models the C code, so it must share its values.

The script says its constants mirror eos_types.h and eos_image.h. Nothing
compared them, and the minimum header size, most flag bits, the boot control
magic and six error codes had drifted from the headers. These tests read the
headers and compare every constant the script declares.
"""

import importlib.util
import re
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tests" / "production_test_suite.py"
TYPES_H = (REPO / "include" / "eos_types.h").read_text(encoding="utf-8")
IMAGE_H = (REPO / "include" / "eos_image.h").read_text(encoding="utf-8")


def _load():
    spec = importlib.util.spec_from_file_location("production_test_suite", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


SUITE = _load()


def _c_value(name):
    """Value of a `#define NAME value` or `NAME = value` in the C headers."""
    m = re.search(r"\b%s\b\s*=?\s*(\([^)]*\)|-?0[xX][0-9A-Fa-f]+|-?\d+)" % name,
                  TYPES_H)
    assert m, f"{name} not found in include/eos_types.h"
    text = m.group(1)
    shift = re.fullmatch(r"\(1U << (\d+)\)", text)
    return 1 << int(shift.group(1)) if shift else int(text, 0)


def _python_constants():
    """(name in the script, name in the C headers) for every shared constant."""
    pairs = []
    for name, value in vars(SUITE).items():
        if not isinstance(value, int) or isinstance(value, bool):
            continue
        if name.startswith("EOS_ERR_") or name in (
                "EOS_OK", "EOS_IMG_MAGIC", "EOS_BOOTCTL_MAGIC",
                "EOS_HASH_SIZE", "EOS_SIG_MAX_SIZE"):
            pairs.append((name, name))
        elif name.startswith(("IMG_FLAG_", "FLAG_", "SLOT_", "SIG_")):
            pairs.append((name, "EOS_" + name))
    return pairs


@pytest.mark.parametrize("py_name,c_name", _python_constants())
def test_constant_matches_the_c_header(py_name, c_name):
    assert getattr(SUITE, py_name) == _c_value(c_name)


def test_minimum_header_size_is_the_c_struct_size():
    widths = {"uint32_t": 4, "uint16_t": 2, "uint8_t": 1}
    lengths = {"EOS_HASH_SIZE": _c_value("EOS_HASH_SIZE"),
               "EOS_SIG_MAX_SIZE": _c_value("EOS_SIG_MAX_SIZE"),
               "EOS_IMG_TLV_HASH_LEN": int(re.search(
                   r"#define EOS_IMG_TLV_HASH_LEN\s+(\d+)", IMAGE_H).group(1))}
    body = re.search(r"typedef struct \{(.*?)\} eos_image_header_t;",
                     IMAGE_H, re.S).group(1)
    size = sum(widths[ctype] * (lengths[length] if length else 1)
               for ctype, length in
               re.findall(r"^\s*(uint\d+_t)\s+\w+(?:\[(\w+)\])?;", body, re.M))
    assert SUITE.EOS_HDR_MIN_SIZE == size


def test_header_keeps_the_whole_signature():
    signature = bytes(range(64))
    header = SUITE.make_image_header(signature=signature)
    assert header[92:] == signature


def test_model_checks_pass(monkeypatch, capsys):
    """Every category that depends only on the model.

    Left out: performance, whose floors depend on the host, and static
    analysis, which also reads whatever else is in the working directory.
    """
    monkeypatch.setattr(SUITE, "PASS_COUNT", 0)
    monkeypatch.setattr(SUITE, "FAIL_COUNT", 0)
    monkeypatch.setattr(SUITE, "FAIL_DETAILS", [])
    for run in (SUITE.run_unit_tests, SUITE.run_functional_tests,
                SUITE.run_security_tests, SUITE.run_integration_tests,
                SUITE.run_fuzz_tests, SUITE.run_cross_platform_tests):
        run()
    capsys.readouterr()
    assert SUITE.FAIL_DETAILS == []
    assert SUITE.PASS_COUNT > 0

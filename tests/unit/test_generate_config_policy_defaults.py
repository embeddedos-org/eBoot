# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Policy keys that boot.yaml leaves out get the default the schema gives them.

configs/boot.schema.yaml says `default: true` for require_signature and
anti_rollback. generate_config.py wrote 0 for a key that was not there.
"""

import subprocess
import sys
from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
KEYS = ("require_signature", "anti_rollback")


def _generate(tmp_path, policy):
    """{macro: value} of the header generated from example_boot.yaml with its
    policy replaced by `policy`, or removed if that is None."""
    boot = yaml.safe_load((REPO_ROOT / "configs" / "example_boot.yaml")
                          .read_text(encoding="utf-8"))
    del boot["boot"]["policy"]
    if policy is not None:
        boot["boot"]["policy"] = policy
    source = tmp_path / "boot.yaml"
    source.write_text(yaml.safe_dump(boot), encoding="utf-8")
    subprocess.run([sys.executable, str(REPO_ROOT / "scripts" / "generate_config.py"),
                    str(source), str(tmp_path / "out")], check=True)
    header = (tmp_path / "out" / "eboot_generated_layout.h").read_text()
    return dict(line.split(None, 2)[1:] for line in header.splitlines()
                if line.startswith("#define ") and len(line.split(None, 2)) == 3)


@pytest.mark.parametrize("key", KEYS)
def test_schema_default_is_true(key):
    schema = yaml.safe_load((REPO_ROOT / "configs" / "boot.schema.yaml")
                            .read_text(encoding="utf-8"))
    assert schema["boot"]["policy"]["properties"][key]["default"] is True


@pytest.mark.parametrize("policy", [None, {}, dict.fromkeys(KEYS)],
                         ids=["no policy", "empty policy", "keys without a value"])
def test_omitted_keys_are_on(tmp_path, policy):
    macros = _generate(tmp_path, policy)
    assert [macros["EBOOT_" + key.upper()] for key in KEYS] == ["1", "1"]


@pytest.mark.parametrize("value", [True, False])
@pytest.mark.parametrize("key", KEYS)
def test_a_given_value_is_kept(tmp_path, key, value):
    macros = _generate(tmp_path, {key: value})
    assert macros["EBOOT_" + key.upper()] == str(int(value))

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""generate_config.py must refuse a boot.yaml it cannot render usefully.

It rendered whatever it was given: a region called slot-a became
`#define EBOOT_SLOT-A_OFFSET`, a size of "16K" was copied as it was, and
overlapping regions were accepted, all with exit 0. A missing, empty or
malformed file ended in a traceback.
"""

import subprocess
import sys
from pathlib import Path

import pytest

yaml = pytest.importorskip("yaml")

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT = REPO_ROOT / "scripts" / "generate_config.py"
EXAMPLE = REPO_ROOT / "configs" / "example_boot.yaml"


def _generate(source, out):
    return subprocess.run([sys.executable, str(SCRIPT), str(source), str(out)],
                          capture_output=True, text=True)


def _assert_refused(result, out, *words):
    assert result.returncode == 1, result.stdout + result.stderr
    assert "Traceback" not in result.stderr
    assert result.stderr.startswith("Error: ")
    for word in words:
        assert word in result.stderr
    assert not out.exists()


def _set(path, value):
    """An edit of the boot mapping: set the value at a dotted path."""
    def edit(boot):
        *parents, last = path.split(".")
        for key in parents:
            boot = boot.setdefault(key, {})
        boot[last] = value
    return edit


def _delete(path):
    def edit(boot):
        *parents, last = path.split(".")
        for key in parents:
            boot = boot[key]
        del boot[last]
    return edit


def _write(tmp_path, edit):
    data = yaml.safe_load(EXAMPLE.read_text(encoding="utf-8"))
    edit(data["boot"])
    source = tmp_path / "boot.yaml"
    source.write_text(yaml.safe_dump(data), encoding="utf-8")
    return source


@pytest.mark.parametrize("edit, words", [
    (_set("layout.slot-c", {"offset": "0x10000", "size": 4096}),
     ["layout.slot-c", "C identifier"]),
    (_set("layout.stage0.size", "16K"), ["layout.stage0.size", "16K"]),
    (_set("layout.stage0.size", 0), ["layout.stage0.size"]),
    (_set("layout.stage0.size", True), ["layout.stage0.size"]),
    (_set("layout.slot_a.offset", "zz"), ["layout.slot_a.offset", "zz"]),
    (_set("layout.slot_a.offset", -4096), ["layout.slot_a.offset"]),
    (_set("layout.stage0.size", 16385), ["layout.stage0", "layout.stage1", "overlap"]),
    (_set("layout.bootctl_backup.size", 131073), ["layout.bootctl_backup", "flash_size"]),
    (_set("layout.slot_a", None), ["layout.slot_a", "mapping"]),
    (_delete("layout.slot_a.size"), ["layout.slot_a.size", "missing"]),
    (_delete("layout.slot_a.offset"), ["layout.slot_a.offset", "missing"]),
    (_delete("layout"), ["layout is missing"]),
    (_delete("flash_size"), ["flash_size is missing"]),
    (_set("flash_base", "flash"), ["flash_base"]),
    (_set("policy.max_boot_attempts", "x; y"), ["policy.max_boot_attempts"]),
    (_set("policy", [1]), ["policy must be a mapping"]),
    (_set("image.sign_algo", 'a"b'), ["image.sign_algo"]),
    (_set("rtos", {"tick_rate_hz": "fast"}), ["rtos.tick_rate_hz"]),
])
def test_unusable_value_is_refused(tmp_path, edit, words):
    out = tmp_path / "out"
    _assert_refused(_generate(_write(tmp_path, edit), out), out, *words)


@pytest.mark.parametrize("text", [
    None,                       # no such file
    "",
    "boot: [unclosed",
    "- a list",
    "boot:",
], ids=["missing", "empty", "syntax error", "not a mapping", "boot without a value"])
def test_unusable_file_is_a_clean_error(tmp_path, text):
    source, out = tmp_path / "boot.yaml", tmp_path / "out"
    if text is not None:
        source.write_text(text, encoding="utf-8")
    _assert_refused(_generate(source, out), out)


def test_output_path_that_is_a_file_is_a_clean_error(tmp_path):
    out = tmp_path / "out"
    out.write_text("keep me")
    r = _generate(EXAMPLE, out)
    assert r.returncode == 1
    assert "Traceback" not in r.stderr
    assert out.read_text() == "keep me"


@pytest.mark.parametrize("edit", [
    lambda boot: None,
    _set("policy", None),
    _set("rtos", {"type": "freertos", "tick_rate_hz": 1000}),
    _set("layout.stage0.size", "0x4000"),
    _set("layout.stage0.offset", 0),
    _delete("layout.slot_b"),
], ids=["example", "policy without a value", "rtos", "hex string size",
        "integer offset", "single slot"])
def test_usable_config_is_generated(tmp_path, edit):
    r = _generate(_write(tmp_path, edit), tmp_path / "out")
    assert r.returncode == 0, r.stderr
    assert (tmp_path / "out" / "eboot_generated_layout.h").is_file()
    assert (tmp_path / "out" / "eboot_generated_memory.ld").is_file()


def test_typical_layouts_of_the_schema_are_accepted(tmp_path):
    schema = yaml.safe_load((REPO_ROOT / "configs" / "flash_layout.schema.yaml")
                            .read_text(encoding="utf-8"))
    for name, layout in schema["flash_layout"]["typical_layouts"].items():
        source = tmp_path / f"{name}.yaml"
        size = layout.pop("flash_size")
        source.write_text(yaml.safe_dump({"flash_size": size, "layout": layout}))
        r = _generate(source, tmp_path / name)
        assert r.returncode == 0, r.stderr

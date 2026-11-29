# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The image schema is generated from the image header, not written by hand.

`configs/image.schema.yaml` once contradicted `include/eos_image.h` in every
field — magic "EBOOT" vs "EOSI", version 1 vs 2, 128 bytes vs 156, the hash
at offset 12 vs 28, the signature at 55 vs 92, flags that matched nothing,
and an RSA-2048 entry whose 256-byte signature cannot fit the 64-byte
signature area — while nothing in the repo read the YAML, so the drift was
silent (#221). The header is now the single source of truth:
`tools/gen_image_schema.py` compiles it and emits the schema, and these
tests fail CI the moment the two disagree.

The regeneration test deliberately does not `importorskip("yaml")`: a
missing PyYAML must not silently skip the pin that exists to catch drift.
Only the tests that parse the YAML need it, and they import it lazily.
"""

import os
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
GENERATOR = REPO_ROOT / "tools" / "gen_image_schema.py"
SCHEMA = REPO_ROOT / "configs" / "image.schema.yaml"
HEADER = REPO_ROOT / "include" / "eos_image.h"
HANDOFF = REPO_ROOT / "docs" / "design" / "stage1-payload-handoff.md"
CONFIGS_README = REPO_ROOT / "configs" / "README.md"


def _regenerate(tmp_path):
    out = tmp_path / "image.schema.yaml"
    result = subprocess.run(
        [sys.executable, str(GENERATOR), "--out", str(out),
         "--cc", os.environ.get("CC", "cc")],
        cwd=REPO_ROOT, capture_output=True, text=True)
    assert result.returncode == 0, (
        "the schema generator failed against the current header — the "
        "header changed in a way the generator cannot express; update "
        "tools/gen_image_schema.py alongside it:\n" + result.stderr)
    return out.read_bytes()


def test_generated_schema_matches_committed(tmp_path):
    """Regenerating the schema from the header must reproduce the committed file."""
    assert HEADER.is_file(), "include/eos_image.h is the source of truth"
    assert SCHEMA.is_file(), "configs/image.schema.yaml must exist"
    regenerated = _regenerate(tmp_path)
    committed = SCHEMA.read_bytes()
    assert regenerated == committed, (
        "configs/image.schema.yaml drifts from include/eos_image.h — "
        "regenerate it with `python tools/gen_image_schema.py` and commit "
        "the result; do not edit the schema by hand")


def test_schema_fields_tile_the_header():
    """The committed schema's field table covers 0..total_size with no gaps.

    No-compiler defence in depth for the byte-diff test above: a field the
    generator forgot would leave a hole here, and a stale total_size would
    show up as a field table that ends somewhere else.
    """
    import pytest
    yaml = pytest.importorskip("yaml")
    schema = yaml.safe_load(SCHEMA.read_text(encoding="utf-8"))
    header = schema["image_header"]
    assert header["magic"] == "EOSI"
    assert header["version"] == 2
    assert header["total_size"] == 156
    fields = header["fields"]
    assert [f["name"] for f in fields] == [
        "magic", "hdr_version", "hdr_size", "image_size", "load_addr",
        "entry_addr", "image_version", "flags", "hash", "sig_type",
        "sig_len", "tlv_len", "tlv_hash", "signature",
    ]
    # A type spelling carries its width: uint8[N] is N bytes, uintN is N/8.
    cursor = 0
    for field in fields:
        assert field["offset"] == cursor, (
            "%s starts at %d, expected %d — the field table has a gap or "
            "an overlap" % (field["name"], field["offset"], cursor))
        type_ = field["type"]
        if type_.startswith("uint8["):
            width = int(type_[len("uint8["):-1])
        else:
            width = int(type_[len("uint"):]) // 8
        cursor += width
    assert cursor == header["total_size"] == 156
    assert header["fields"][0]["value"] == "EOSI"
    assert schema["signing"]["signed_prefix_bytes"] == 92
    assert "rsa2048" not in str(schema["signing"]), (
        "a 256-byte RSA signature cannot fit the 64-byte signature area; "
        "it must not be listed as supported")


def test_schema_names_no_field_the_header_does_not_have():
    """The old schema's phantom fields (build_timestamp, target_slot, reserved) stay gone."""
    text = SCHEMA.read_text(encoding="utf-8")
    for phantom in ("build_timestamp", "target_slot", "reserved"):
        assert phantom not in text, (
            "%s is not a field of eos_image_header_t; it must not reappear "
            "in the schema" % phantom)


def test_configs_readme_names_the_generator():
    """The documented regeneration command names the generator that runs it."""
    readme = CONFIGS_README.read_text(encoding="utf-8")
    assert "python tools/gen_image_schema.py" in readme
    assert "128-byte" not in readme, (
        "configs/README.md still states the old 128-byte header")


def test_handoff_contract_is_written_down():
    """The stage1→payload handoff lives in docs, not only in jump_app.c."""
    assert HANDOFF.is_file(), (
        "docs/design/stage1-payload-handoff.md must exist — the handoff "
        "contract is written down there, not only implied by stage1/jump_app.c")
    text = HANDOFF.read_text(encoding="utf-8")
    for required in ("eboot_jump_to_app", "entry_addr", "EOS_IMG_SIGNED_LEN",
                     "stage1/jump_app.c"):
        assert required in text, "handoff contract must state %s" % required
    header_text = HEADER.read_text(encoding="utf-8")
    assert "tools/gen_image_schema.py" in header_text
    assert "docs/design/stage1-payload-handoff.md" in header_text

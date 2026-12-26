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


def test_handoff_gates_match_jump_app_order():
    """The handoff doc's §2 gate list runs in the order jump_app.c runs them.

    The schema gets a byte-diff test; the prose gets this one. A gate the
    document lists out of order, or a gate it omits, fails here — the doc
    once started at Parse and skipped the slot-address check entirely,
    and once promised a boot-log entry for gates that return silently.
    """
    jump_app = (REPO_ROOT / "stage1" / "jump_app.c").read_text(encoding="utf-8")
    text = HANDOFF.read_text(encoding="utf-8")
    # §2 gate headings, in the order the document lists them.
    gates = ["Slot address", "Parse", "Fit", "Integrity", "Signature",
             "Payload form",
             "Anti-rollback", "Jump-op pre-flight", "Stage", "Bookkeeping",
             "Watchdog", "MPU lockdown"]
    positions = [text.index("**%s**" % gate) for gate in gates]
    assert positions == sorted(positions), (
        "handoff §2 gates are out of order: %s"
        % [g for g, _ in sorted(zip(gates, positions), key=lambda p: p[1])])
    # The same gates' calls, in the same order, in stage1/jump_app.c.
    calls = ["eos_hal_slot_addr", "eos_image_parse_header",
             "eos_image_fits_slot", "eos_image_verify_integrity",
             "eos_image_verify_signature", "eos_image_check_runnable",
             "eos_rollback_read_image_counter",
             "eos_rollback_verify", "eos_hal_has_jump", "eos_rollback_stage",
             "eos_bootctl_increment_attempts", "eos_bootctl_save",
             "eos_hal_watchdog_feed", "eos_mpu_init", "eos_mpu_set_default",
             "eos_mpu_apply"]
    call_positions = [jump_app.index(call) for call in calls]
    assert call_positions == sorted(call_positions), (
        "jump_app.c call order drifted from the handoff §2 gate order")
    # §3's entry-address fallback chain matches the code's, in order.
    doc_chain = ["hdr.entry_addr", "hdr.load_addr", "slot_base + hdr.hdr_size"]
    code_chain = ["hdr.entry_addr", "hdr.load_addr", "addr + hdr.hdr_size"]
    for chain, names in ((text, doc_chain), (jump_app, code_chain)):
        positions = [chain.index(name) for name in names]
        assert positions == sorted(positions), (
            "entry-address fallback chain out of order: %s" % names)
    # The document states the two deliberate non-guarantees, not the old ones.
    assert "deliberately" in text and "unchecked" in text, (
        "the bootctl save is deliberately unchecked — the doc must say so")
    assert "pending IRQs are cleared" not in text
    assert "pending IRQ bits are **not** cleared" in text
    # §4/§5 name the no-jump-op outcome: the pre-flight fails the handoff
    # with EOS_ERR_NOT_SUPPORTED before any handoff mutation, so the
    # torn-down, no-payload state #228 tracked is closed, not live.
    assert "Jump-op pre-flight" in text
    assert "EOS_ERR_NOT_SUPPORTED" in text
    assert "closed by #228" in text
    assert "returns instead of jumping" not in text
    assert "tracked in #228" not in text


def test_schema_lists_no_unverifiable_signature():
    """supported_algorithms lists only what image_verify.c can verify.

    EOS_SIG_ECDSA is a wire identifier (value 4) with no verification path
    in core/image_verify.c — only Ed25519 verifies — so ecdsa_p256 must not
    appear as a supported algorithm; it stays in signature_types, which
    mirrors the header enum.
    """
    import pytest
    yaml = pytest.importorskip("yaml")
    schema = yaml.safe_load(SCHEMA.read_text(encoding="utf-8"))
    supported = [a["name"] for a in schema["signing"]["supported_algorithms"]]
    assert supported == ["ed25519"], (
        "supported_algorithms must list only verifiable algorithms, got %s"
        % supported)
    assert [t["name"] for t in schema["image_header"]["signature_types"]] == [
        "none", "crc32", "sha256", "ed25519", "ecdsa"], (
        "signature_types still mirrors the header enum, ECDSA included")

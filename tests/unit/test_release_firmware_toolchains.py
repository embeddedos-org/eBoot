# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""release.yml builds each board with that board's compiler.

The ARM job installed gcc-arm-none-eabi and then configured with no toolchain
file, so CMake picked the runner's x86 compiler, CMAKE_CROSSCOMPILING was
false, and no stage-0 or stage-1 image was built for a release whose notes
advertised firmware images.
"""

import re
from pathlib import Path

import yaml

REPO = Path(__file__).resolve().parents[2]
RELEASE = REPO / ".github" / "workflows" / "release.yml"
#: Built with the runner's own compiler: the target is the host architecture.
HOST_ARCH_BOARDS = {"x86_64_efi"}


def board_builds():
    """{board: (configure step text, value of EBLDR_VERIFY_STAGE1)}"""
    out = {}
    for job in yaml.safe_load(RELEASE.read_text(encoding="utf-8"))["jobs"].values():
        for step in job["steps"]:
            run = step.get("run", "")
            m = re.search(r"-DEBLDR_BOARD=(\$\{\{ matrix\.board \}\}|\S+)", run)
            if not m:
                continue
            verify = re.search(r"-DEBLDR_VERIFY_STAGE1=(\$\{\{.*?\}\}|\S+)", run)
            verify = verify.group(1) if verify else "ON"
            if m.group(1).startswith("${{"):
                for leg in job["strategy"]["matrix"]["include"]:
                    out[leg["board"]] = (
                        run, leg.get("verify_stage1", "ON") if "matrix" in verify else verify)
            else:
                out[m.group(1)] = (run, verify)
    return out


def test_every_cross_built_board_names_a_toolchain_file():
    builds = board_builds()
    assert {"stm32f4", "rpi4", "riscv64_virt"} <= set(builds)
    for board, (run, _) in builds.items():
        if board in HOST_ARCH_BOARDS:
            continue
        m = re.search(r"-DCMAKE_TOOLCHAIN_FILE=(\S+)", run)
        assert m, f"{board}: no toolchain file, so the runner's compiler is used:\n{run}"
        if m.group(1).startswith("toolchains/"):
            assert (REPO / m.group(1)).is_file(), m.group(1)


def test_stage1_verification_is_off_only_where_there_is_no_stage1_image():
    """ON does not configure without a stage-1 linker script; OFF on a board
    that has one would ship a stage-0 that skips the check."""
    for board, (_, verify) in board_builds().items():
        if board in HOST_ARCH_BOARDS:
            continue
        has_stage1 = (REPO / "boards" / board / f"{board}_stage1.ld").is_file()
        assert verify == ("ON" if has_stage1 else "OFF"), board


def test_the_release_notes_claim_images_only_for_boards_that_have_them():
    text = RELEASE.read_text(encoding="utf-8")
    images = [line for line in text.splitlines() if "stage-0 and stage-1 images" in line]
    assert len(images) == 1, images
    named = {b for b in board_builds() if f"`{b}`" in images[0]}
    assert named == {b for b in board_builds()
                     if (REPO / "boards" / b / f"{b}_stage1.ld").is_file()}

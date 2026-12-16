"""Regression tests for the EBLDR_BOARD dispatch in CMakeLists.txt.

A duplicated dispatch chain once left a stray message(FATAL_ERROR ...) inside
the "kalimba" branch, so `cmake -DEBLDR_BOARD=kalimba` aborted configuration
for a supported board. The dispatch is now one EBLDR_BOARDS list and a single
IN_LIST test. These parse it statically, so no cmake or cross-compiler is
needed.
"""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CMAKELISTS = ROOT / "CMakeLists.txt"

BOARD_LIST_RE = re.compile(r"^set\(EBLDR_BOARDS\b(.*?)^\)", re.M | re.S)


def _cmake_text():
    return CMAKELISTS.read_text(encoding="utf-8")


def _board_list():
    found = BOARD_LIST_RE.findall(_cmake_text())
    assert len(found) == 1, "expected exactly one set(EBLDR_BOARDS ...) in CMakeLists.txt"
    return found[0].split()


def _read_dispatch():
    text = _cmake_text()
    start = text.index("if(EBLDR_BOARD IN_LIST EBLDR_BOARDS)")
    end = text.index("endif()", start)
    return text[start:end]


def test_board_list_has_no_duplicates():
    boards = _board_list()

    assert boards, "expected to find board names in EBLDR_BOARDS"

    seen = set()
    duplicates = set()
    for board in boards:
        if board in seen:
            duplicates.add(board)
        seen.add(board)

    assert not duplicates, f"duplicate EBLDR_BOARDS entries found: {sorted(duplicates)}"


def test_board_list_matches_the_ports_under_boards():
    ports = {p.name for p in (ROOT / "boards").iterdir() if p.is_dir()}
    listed = set(_board_list())
    assert listed == ports, (
        f"EBLDR_BOARDS and boards/ disagree; listed but missing: "
        f"{sorted(listed - ports)}, present but unlisted: {sorted(ports - listed)}"
    )


def test_every_listed_board_has_its_source_file():
    missing = [b for b in _board_list()
               if not (ROOT / "boards" / b / f"board_{b}.c").is_file()]
    assert not missing, f"listed boards without boards/<name>/board_<name>.c: {missing}"


def test_board_dispatch_only_errors_in_final_else():
    chain = _read_dispatch()

    fatal_error_count = chain.count("message(FATAL_ERROR")
    assert fatal_error_count == 1, (
        f"expected exactly one message(FATAL_ERROR ...) in the board dispatch, "
        f"found {fatal_error_count}"
    )

    else_index = chain.rindex("else()")
    fatal_error_index = chain.index("message(FATAL_ERROR")
    assert fatal_error_index > else_index, (
        "message(FATAL_ERROR ...) must live in the final else() branch"
    )


def test_kalimba_board_is_reachable():
    assert _board_list().count("kalimba") == 1

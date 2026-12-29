# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Every public header that declares functions needs an extern "C" guard.

CONTRIBUTING.md asks for it. Without the guard a C++ file compiles against the
header and then fails to link, because the compiler mangles the names. No C
suite can notice that.
"""

import re
from pathlib import Path

INCLUDE = Path(__file__).resolve().parents[2] / "include"

GUARD_OPEN = re.compile(r'#ifdef __cplusplus\s+extern "C" \{\s+#endif')
GUARD_CLOSE = re.compile(r"#ifdef __cplusplus\s+\}\s+#endif")
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
DIRECTIVE = re.compile(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", re.M)
PROTOTYPE = re.compile(r"^[A-Za-z_][\w \t*]*?\b\w+[ \t]*\([^;{}]*\)[ \t]*;", re.M)


def _blank(match):
    """Same length, so positions still refer to the original text."""
    return re.sub(r"[^\n]", " ", match.group(0))


def _prototypes(source):
    code = COMMENT.sub(_blank, source)
    code = DIRECTIVE.sub(_blank, code)
    return [m for m in PROTOTYPE.finditer(code) if not m.group(0).startswith("typedef")]


def _unguarded(source):
    """Prototypes that lie outside the header's extern "C" block."""
    opened = GUARD_OPEN.search(source)
    closed = list(GUARD_CLOSE.finditer(source))
    start = opened.end() if opened else len(source)
    end = closed[-1].start() if closed else 0
    return [m.group(0) for m in _prototypes(source) if not start <= m.start() < end]


def test_prototypes_are_recognised():
    """The scan must see the declarations, or the test below checks nothing."""
    source = (INCLUDE / "eos_ecc.h").read_text(encoding="utf-8")
    assert len(_prototypes(source)) == 4
    assert _unguarded("int eos_x(void);\n") == ["int eos_x(void);"]


def test_every_declared_function_is_inside_an_extern_c_block():
    headers = sorted(INCLUDE.glob("*.h"))
    assert headers, f"no headers under {INCLUDE}"

    offenders = {}
    for path in headers:
        found = _unguarded(path.read_text(encoding="utf-8"))
        if found:
            offenders[path.name] = found
    assert not offenders, f"functions declared outside extern \"C\": {offenders}"

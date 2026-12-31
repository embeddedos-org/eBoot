# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""git must ignore the private keys the documented commands write.

docs/key_lifecycle.md 2.3: private keys must never be committed. After
`sign_image.py --genkey --output keys/`, `git add -A` staged keys/private.pem.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]

pytestmark = pytest.mark.skipif(
    shutil.which("git") is None or not (REPO_ROOT / ".git").exists(),
    reason="needs git and a git checkout")


def _is_ignored(path):
    return subprocess.run(["git", "check-ignore", "-q", path],
                          cwd=REPO_ROOT).returncode == 0


@pytest.mark.parametrize("path", [
    "keys/private.pem",             # sign_image.py --genkey, from the root
    "tools/keys/private.pem",       # the same from tools/, docs/quickstart.md
    "private.pem",                  # sign_image.py --genkey --output .
    "eos_key_private.pem",          # eos_sign.py keygen
    "eboot_signing_key.pem",        # openssl, docs/key_lifecycle.md 2.2
])
def test_private_key_is_ignored(path):
    assert _is_ignored(path)


def test_no_tracked_file_matches_the_ignore_rules_for_keys():
    tracked = subprocess.run(["git", "ls-files", "-ci", "--exclude-standard"],
                             cwd=REPO_ROOT, capture_output=True, text=True, check=True)
    assert not [f for f in tracked.stdout.splitlines()
                if f.endswith(".pem") or "keys/" in f]

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The pull request checks CONTRIBUTING.md lists have to exist.

It listed "Build (ubuntu-latest)", "Build (windows-latest)" and others as
required; no pull request job had those names.
"""

import re
from pathlib import Path

import yaml

REPO = Path(__file__).resolve().parents[2]


def pull_request_job_names():
    names = set()
    for path in (REPO / ".github" / "workflows").glob("*.yml"):
        doc = yaml.safe_load(path.read_text(encoding="utf-8"))
        # PyYAML reads the bare key `on` as True.
        if "pull_request" in (doc.get("on") or doc.get(True) or {}):
            names |= {job.get("name", job_id) for job_id, job in doc["jobs"].items()}
    return names


def test_every_listed_check_is_a_pull_request_job():
    text = (REPO / "CONTRIBUTING.md").read_text(encoding="utf-8")
    section = text[text.index("## CI Requirements"):text.index("### How to Verify Locally")]
    listed = re.findall(r"^\| \*\*(.+?)\*\* \|", section, re.M)
    assert listed
    missing = sorted(set(listed) - pull_request_job_names())
    assert not missing, f"no pull request job is named {missing}"

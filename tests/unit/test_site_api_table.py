# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Every header named on the product page must exist.

The API table used to list eight eboot/*.h headers. None of them existed.
"""

import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def test_headers_on_the_product_page_exist():
    page = (REPO / "docs" / "site" / "index.html").read_text(encoding="utf-8")
    headers = sorted(set(re.findall(r"<code>([\w/]+\.h)</code>", page)))
    assert headers, "no header named on the page"
    missing = [h for h in headers if not (REPO / h).is_file()]
    assert not missing, f"named on the page, not in the tree: {missing}"

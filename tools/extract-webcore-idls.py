#!/usr/bin/env python3
from __future__ import annotations
"""Extract WebCore_IDL_FILES lists from WebKitGTK 2.44.4 Source/WebCore/CMakeLists.txt.

Outputs one relative .idl path per line (semicolon-separated when --cmake-list is set)
so chromilla/webcore/CMakeLists.txt stays 100% synced with upstream WebKit 2.44.4
without duplicating 1,200+ IDL paths.
"""
import re
import sys
from pathlib import Path


def extract_block(text: str, header_regex: str) -> list[str]:
    out: list[str] = []
    for m in re.finditer(header_regex, text, re.MULTILINE):
        start = m.end()
        depth = 1
        i = start
        while i < len(text) and depth > 0:
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
            i += 1
        body = text[start : i - 1]
        for raw_line in body.splitlines():
            line = raw_line.split("#", 1)[0].strip()
            if not line:
                continue
            for tok in line.split():
                if tok.endswith(".idl") and not tok.startswith("${"):
                    out.append(tok)
    return out


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: extract-webcore-idls.py <WebCore/CMakeLists.txt> [--cmake-list]", file=sys.stderr)
        return 2

    cmake_path = Path(sys.argv[1])
    as_cmake = "--cmake-list" in sys.argv[2:]
    text = cmake_path.read_text(encoding="utf-8", errors="replace")

    idls: list[str] = []
    seen: set[str] = set()
    patterns = [
        r"^\s*set\s*\(\s*WebCore_NON_SVG_IDL_FILES\b",
        r"^\s*list\s*\(\s*APPEND\s+WebCore_NON_SVG_IDL_FILES\b",
        r"^\s*set\s*\(\s*WebCore_SVG_IDL_FILES\b",
        r"^\s*list\s*\(\s*APPEND\s+WebCore_SVG_IDL_FILES\b",
        r"^\s*list\s*\(\s*APPEND\s+WebCore_IDL_FILES\b",
    ]
    for pat in patterns:
        for item in extract_block(text, pat):
            if item not in seen:
                seen.add(item)
                idls.append(item)

    if as_cmake:
        sys.stdout.write(";".join(idls))
    else:
        for item in idls:
            sys.stdout.write(item + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

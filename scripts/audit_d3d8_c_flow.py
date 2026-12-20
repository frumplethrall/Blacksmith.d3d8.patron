#!/usr/bin/env python3
"""C and C++ function size, parameter, and control-flow audit rules for d3d8.patron."""

from __future__ import annotations

import re

MAX_FN_LINES = 80
MAX_SWITCH_CASES = 6
MAX_ELIF_ARMS = 4

SWITCH_RE = re.compile(r"\bswitch\s*\(")
ELIF_RE = re.compile(r"\belse\s+if\s*\(")
CASE_RE = re.compile(r"\bcase\s+")


def strip_c_noise(text: str) -> str:
    pat = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'')
    return pat.sub(lambda m: "\n" * m.group(0).count("\n"), text)


def match_brace(text: str, pos: int) -> int:
    if pos < 0 or pos >= len(text) or text[pos] != "{":
        return -1
    depth = 0
    for idx in range(pos, len(text)):
        ch = text[idx]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return idx
    return -1


def check_functions(clean: str) -> list[str]:
    lines = clean.splitlines()
    out: list[str] = []
    depth = 0
    ns = 0
    name = ""
    start = 0
    for i, raw in enumerate(lines, 1):
        opens = raw.count("{")
        closes = raw.count("}")
        if opens > 0 and not name:
            head = "\n".join(lines[max(0, i - 6):i])
            if re.search(r"\bnamespace\b|\bextern\s*\{", head) and depth == ns:
                ns += opens
            elif (
                depth == ns
                and "(" in head
                and not re.search(r"\b(struct|enum|union|class|typedef)\b[^{]*\{|=\s*\{", head)
            ):
                m = re.search(r"([A-Za-z_][A-Za-z0-9_]*)\s*\([^;]*$", head.split("{")[0])
                name = m.group(1) if m else f"line_{i}"
                start = i
        depth += opens - closes
        if name and depth <= ns:
            flen = i - start + 1
            if flen > MAX_FN_LINES:
                out.append(f"fn>{MAX_FN_LINES}L: {name}() = {flen}L (L{start})")
            name = ""
        ns = min(ns, max(0, depth))
    return out


def check_control_flow(clean: str) -> list[str]:
    out: list[str] = []
    for m in SWITCH_RE.finditer(clean):
        pos = clean.find("{", m.end())
        end = match_brace(clean, pos)
        if end != -1 and len(CASE_RE.findall(clean[pos:end + 1])) > MAX_SWITCH_CASES:
            ln = clean[:m.start()].count("\n") + 1
            out.append(f"switch>{MAX_SWITCH_CASES} cases at L{ln}")
    elifs = [i for i, ln in enumerate(clean.splitlines(), 1) if ELIF_RE.search(ln)]
    groups: list[list[int]] = []
    for ln in elifs:
        if groups and ln - groups[-1][-1] <= 15:
            groups[-1].append(ln)
        else:
            groups.append([ln])
    for grp in groups:
        if len(grp) + 1 > MAX_ELIF_ARMS:
            out.append(f"else-if>{MAX_ELIF_ARMS} arms at L{grp[0]} ({len(grp) + 1} arms)")
    return out

#!/usr/bin/env python3
"""C and C++ function size, parameter, and control-flow audit rules for d3d8.patron."""

from __future__ import annotations

import re

MAX_FN_LINES = 80
MAX_SWITCH_CASES = 6
MAX_ELIF_ARMS = 4
MAX_PARAMS = 6
MAX_BOOL_PARAMS = 1

SWITCH_RE = re.compile(r"\bswitch\s*\(")
ELIF_RE = re.compile(r"\belse\s+if\s*\(")
CASE_RE = re.compile(r"\bcase\s+")
C_BOOL_PARAM_RE = re.compile(r"\b(?:bool|_Bool|BOOL)\b")
ACCESS_LBL_RE = re.compile(r"^(?:public|private|protected)\s*:\s*")
CTOR_INIT_RE = re.compile(r"\)\s*(?<!:):(?!:)[\s\S]*$")
CONTAINER_RE = re.compile(r"\b(?:namespace|extern|class|struct|union)\b")
ENUM_RE = re.compile(r"\benum\b")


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


def _split_c_params(sig: str) -> list[str]:
    lo = sig.find("(")
    hi = sig.rfind(")")
    if lo == -1 or hi <= lo:
        return []
    inner = sig[lo + 1:hi].strip()
    if not inner or inner == "void":
        return []
    params: list[str] = []
    depth = 0
    cur: list[str] = []
    for ch in inner:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth = max(0, depth - 1)
        if ch == "," and depth == 0:
            item = "".join(cur).strip()
            if item:
                params.append(item)
            cur = []
        else:
            cur.append(ch)
    tail = "".join(cur).strip()
    if tail:
        params.append(tail)
    return params


def _check_sig_params(name: str, head: str, line_no: int) -> list[str]:
    params = _split_c_params(head.split("{", 1)[0])
    out: list[str] = []
    if len(params) > MAX_PARAMS:
        out.append(f"params>{MAX_PARAMS}: {name}() has {len(params)} params (L{line_no})")
    bools = sum(1 for p in params if C_BOOL_PARAM_RE.search(p) and "*" not in p)
    if bools > MAX_BOOL_PARAMS:
        out.append(f"bool flags>{MAX_BOOL_PARAMS}: {name}() has {bools} bool params (L{line_no})")
    return out


def _fn_decl_before_brace(lines: list[str], line_idx: int, raw: str) -> str:
    prefix = lines[max(0, line_idx - 6):line_idx - 1] + [raw.split("{", 1)[0]]
    joined = "\n".join(prefix)
    decl = joined.rsplit(";", 1)[-1].rsplit("}", 1)[-1].rsplit("{", 1)[-1].strip()
    decl = ACCESS_LBL_RE.sub("", decl).strip()
    return CTOR_INIT_RE.sub(")", decl).strip()


def _is_fn_decl(decl: str) -> bool:
    if not decl or "(" not in decl:
        return False
    if not re.search(r"\)\s*(?:const|noexcept|override|final|\s)*$", decl):
        return False
    return not re.match(r"^(?:if|for|while|switch|catch)\b", decl)


def _is_container_decl(decl: str) -> bool:
    if not decl or "=" in decl or ENUM_RE.search(decl):
        return False
    return CONTAINER_RE.search(decl) is not None


def check_functions(clean: str) -> list[str]:
    lines = clean.splitlines()
    out: list[str] = []
    depth = 0
    scopes: list[int] = []
    name = ""
    start = 0
    fn_depth = 0
    for i, raw in enumerate(lines, 1):
        opens = raw.count("{")
        closes = raw.count("}")
        at_decl_scope = depth == 0 or (bool(scopes) and depth == scopes[-1])
        if opens > 0 and not name and at_decl_scope:
            decl = _fn_decl_before_brace(lines, i, raw)
            if _is_fn_decl(decl):
                m = re.search(r"(~?[A-Za-z_][A-Za-z0-9_]*)\s*\([^;]*$", decl)
                name = m.group(1) if m else f"line_{i}"
                start = i
                fn_depth = depth
                out.extend(_check_sig_params(name, decl, i))
            elif _is_container_decl(decl):
                scopes.append(depth + opens)
        depth += opens - closes
        if name and depth <= fn_depth:
            flen = i - start + 1
            if flen > MAX_FN_LINES:
                out.append(f"fn>{MAX_FN_LINES}L: {name}() = {flen}L (L{start})")
            name = ""
        while scopes and depth < scopes[-1]:
            scopes.pop()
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

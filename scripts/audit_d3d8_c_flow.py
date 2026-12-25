#!/usr/bin/env python3
"""C and C++ function size, parameter, and control-flow audit rules for d3d8.patron."""

from __future__ import annotations

import re

MAX_FN_LINES = 80
MAX_ABI_THUNK_LINES = 15
MAX_SWITCH_CASES = 6
MAX_ELIF_ARMS = 4
MAX_PARAMS = 6
MAX_BOOL_PARAMS = 1
COM_OVERRIDE_RE = re.compile(
    r"\b(?:STDMETHODCALLTYPE|__stdcall|WINAPI)\b[\s\S]*(?:\boverride\b|[A-Za-z_][A-Za-z0-9_]*::)"
)
RPC_ABI_THUNK_RE = re.compile(r"\bcall_rpc_abi\s*\(")

SWITCH_RE = re.compile(r"\bswitch\s*\(")
IF_RE = re.compile(r"\bif\s*\(")
ELSE_IF_RE = re.compile(r"\s*else\s+if\s*\(")
CASE_RE = re.compile(r"\bcase\b")
C_BOOL_PARAM_RE = re.compile(r"\b(?:bool|_Bool|BOOL)\b")
ACCESS_LBL_RE = re.compile(r"^(?:public|private|protected)\s*:\s*")
CTOR_INIT_RE = re.compile(r"\)\s*(?:noexcept\s*)?(?<!:):(?!:)[\s\S]*$")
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
    sig = head.split("{", 1)[0]
    params = _split_c_params(sig)
    out: list[str] = []
    is_ext_abi = bool(COM_OVERRIDE_RE.search(sig) or RPC_ABI_THUNK_RE.search(sig))
    if len(params) > MAX_PARAMS and not is_ext_abi:
        out.append(f"params>{MAX_PARAMS}: {name}() has {len(params)} params (L{line_no})")
    bools = sum(1 for p in params if C_BOOL_PARAM_RE.search(p) and "*" not in p)
    if bools > MAX_BOOL_PARAMS and not is_ext_abi:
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
            lim = MAX_ABI_THUNK_LINES if name == "call_rpc_abi" else MAX_FN_LINES
            if flen > lim:
                out.append(f"fn>{lim}L: {name}() = {flen}L (L{start})")
            name = ""
        while scopes and depth < scopes[-1]:
            scopes.pop()
    return out


def _match_paren(text: str, pos: int) -> int:
    if pos < 0 or pos >= len(text) or text[pos] != "(":
        return -1
    depth = 0
    for idx in range(pos, len(text)):
        if text[idx] == "(":
            depth += 1
        elif text[idx] == ")":
            depth -= 1
            if depth == 0:
                return idx
    return -1


def _skip_stmt(text: str, pos: int) -> int:
    n = len(text)
    while pos < n and text[pos].isspace():
        pos += 1
    if pos >= n:
        return n
    if text[pos] == "{":
        end = match_brace(text, pos)
        return (end + 1) if end != -1 else n
    depth = 0
    for idx in range(pos, n):
        ch = text[idx]
        if ch in "({":
            depth += 1
        elif ch in ")}":
            depth = max(0, depth - 1)
        elif ch == ";" and depth == 0:
            return idx + 1
    return n


def _count_direct_cases(text: str, open_pos: int, close_pos: int) -> int:
    idx = open_pos + 1
    count = 0
    while idx < close_pos:
        sw = SWITCH_RE.match(text, idx)
        if sw:
            inner = text.find("{", sw.end(), close_pos)
            end = match_brace(text, inner) if inner != -1 else -1
            if end != -1 and end < close_pos:
                idx = end + 1
                continue
        cm = CASE_RE.match(text, idx)
        if cm:
            count += 1
            idx = cm.end()
            continue
        idx += 1
    return count


def check_control_flow(clean: str) -> list[str]:
    out: list[str] = []
    for m in SWITCH_RE.finditer(clean):
        pos = clean.find("{", m.end())
        end = match_brace(clean, pos)
        if end != -1 and _count_direct_cases(clean, pos, end) > MAX_SWITCH_CASES:
            ln = clean[:m.start()].count("\n") + 1
            out.append(f"switch>{MAX_SWITCH_CASES} cases at L{ln}")
    for m in IF_RE.finditer(clean):
        if re.search(r"\belse$", clean[:m.start()].rstrip()):
            continue
        cond_end = _match_paren(clean, m.end() - 1)
        if cond_end == -1:
            continue
        pos = _skip_stmt(clean, cond_end + 1)
        arms = 1
        while True:
            em = ELSE_IF_RE.match(clean, pos)
            if not em:
                break
            arms += 1
            ec = _match_paren(clean, em.end() - 1)
            if ec == -1:
                break
            pos = _skip_stmt(clean, ec + 1)
        if arms > MAX_ELIF_ARMS:
            ln = clean[:m.start()].count("\n") + 1
            out.append(f"else-if>{MAX_ELIF_ARMS} arms at L{ln} ({arms} arms)")
    return out

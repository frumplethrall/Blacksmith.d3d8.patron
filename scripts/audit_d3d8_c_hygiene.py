#!/usr/bin/env python3
"""C and C++ encapsulation, readability, and Blacksmith boundary rules for d3d8.patron."""

from __future__ import annotations

import re

from audit_d3d8_c_flow import match_brace

MAX_LINE_CHARS = 120
MAX_FILE_LINES = 500

RAW_LIBC_RE = re.compile(
    r"(?<![A-Za-z0-9_.>])(malloc|calloc|realloc|free|memcpy|memmove|"
    r"memset|memcmp|getenv|pthread_mutex_lock|os_unfair_lock_lock)\s*\("
)
RAW_METAL_RE = re.compile(
    r"#include\s*<metal_|MTL4LibraryDescriptor|newLibraryWithSource"
)
RING_HACK_RE = re.compile(
    r"\b(?:D3D8_RING_[A-Z0-9_]*|ring_buf|ring_cap|ring_off|dummy_buf)\b|\bring_alloc\s*\("
)
STATIC_INLINE_RE = re.compile(r"^\s*static\s+inline\b", re.MULTILINE)
GOD_REACH_RE = re.compile(r"->\s*ctx\s*->")
PRIV_LEAK_RE = re.compile(r"\b[A-Za-z0-9_]*_priv_[A-Za-z0-9_]*\b|_priv\.h\b")
STRUCT_BODY_RE = re.compile(r"\bstruct\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{")
FOR_HDR_RE = re.compile(r"\bfor\s*\(")
STRUCT_CLOSE_RE = re.compile(r"\}\s*[A-Za-z0-9_,\s*]*;\s*$")
PRIV_MARKERS = (
    "bs_lock_t",
    "pthread_mutex_t",
    "bs_waitword_t",
    "bs_anvil",
    "bs_tongs",
    "bs_forge_services",
)


def _is_multi_stmt_line(line: str) -> bool:
    if FOR_HDR_RE.search(line):
        return False
    check = STRUCT_CLOSE_RE.sub("", line) if re.search(r"\b(struct|union)\b.*\{", line) else line
    return check.count(";") >= 2


def _check_header_rules(clean: str, rel: str) -> list[str]:
    out: list[str] = []
    if STATIC_INLINE_RE.search(clean):
        out.append("static inline forbidden in C header")
    for m in STRUCT_BODY_RE.finditer(clean):
        sname = m.group(1)
        if sname.endswith(("_deps", "_deps_t")):
            continue
        end = match_brace(clean, m.end() - 1)
        body = clean[m.end():end] if end != -1 else ""
        has_priv = any(tok in body for tok in PRIV_MARKERS)
        is_god = rel.endswith("_internal.h") and sname.endswith(("_ctx", "_dev"))
        if has_priv or is_god:
            out.append(f"exposed non-opaque struct {sname} in header")
    return out


def check_c_hygiene(raw: str, clean: str, rel: str) -> list[str]:
    out: list[str] = []
    raw_lines = raw.splitlines()
    if len(raw_lines) > MAX_FILE_LINES:
        out.append(f"file>{MAX_FILE_LINES}L: {len(raw_lines)} lines")
    if rel.endswith(".h"):
        out.extend(_check_header_rules(clean, rel))
    if GOD_REACH_RE.search(clean):
        out.append("god-struct reach-through (->ctx->)")
    if PRIV_LEAK_RE.search(clean):
        out.append("encapsulation backdoor (*_priv_* / *_priv.h)")
    if not rel.startswith("tests/") and RAW_LIBC_RE.search(clean):
        out.append("raw libc/OS/mem call outside tests (use Bellows or Forge)")
    if RAW_METAL_RE.search(raw):
        out.append("raw Metal header or runtime MSL forbidden (use Smelter AIR)")
    if rel.startswith("src/") and RING_HACK_RE.search(clean):
        out.append("hand-rolled ring/dummy buffer forbidden (use Tongs)")
    cram = sum(1 for ln in clean.splitlines() if _is_multi_stmt_line(ln))
    wide = [len(ln) for ln in raw_lines if len(ln) > MAX_LINE_CHARS]
    if cram:
        out.append(f"multi-statement crammed lines: {cram}")
    if wide:
        out.append(f"lines>{MAX_LINE_CHARS} chars: {len(wide)} (max {max(wide)})")
    return out

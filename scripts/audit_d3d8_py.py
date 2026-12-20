#!/usr/bin/env python3
"""Python readability, coupling, and hygiene audit rules for d3d8.patron scripts."""

from __future__ import annotations

import ast

from audit_d3d8_c_flow import MAX_BOOL_PARAMS, MAX_ELIF_ARMS, MAX_FN_LINES, MAX_PARAMS
from audit_d3d8_c_hygiene import MAX_FILE_LINES, MAX_LINE_CHARS

MAX_TUPLE_UNPACK = 3
COMPOUND_NODES = (ast.If, ast.For, ast.AsyncFor, ast.While, ast.With, ast.AsyncWith)


def _if_arms(node: ast.If) -> int:
    arms = 1
    cur = node
    while len(cur.orelse) == 1 and isinstance(cur.orelse[0], ast.If):
        arms += 1
        cur = cur.orelse[0]
    return arms


def _bool_params(node: ast.FunctionDef | ast.AsyncFunctionDef) -> int:
    pos = list(node.args.posonlyargs) + list(node.args.args)
    defs = [None] * (len(pos) - len(node.args.defaults)) + list(node.args.defaults)
    pairs = list(zip(pos, defs)) + list(zip(node.args.kwonlyargs, node.args.kw_defaults))
    count = 0
    for arg, default in pairs:
        if arg.arg in ("self", "cls"):
            continue
        ann = arg.annotation
        is_ann = (isinstance(ann, ast.Name) and ann.id == "bool") or (
            isinstance(ann, ast.Constant) and ann.value == "bool"
        )
        is_def = isinstance(default, ast.Constant) and isinstance(default.value, bool)
        if is_ann or is_def:
            count += 1
    return count


def _check_py_functions(tree: ast.AST) -> list[str]:
    out: list[str] = []
    for node in ast.walk(tree):
        if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        flen = (node.end_lineno or node.lineno) - node.lineno + 1
        if flen > MAX_FN_LINES:
            out.append(f"fn>{MAX_FN_LINES}L: {node.name}() = {flen}L")
        args = [
            a.arg for a in (node.args.posonlyargs + node.args.args + node.args.kwonlyargs)
            if a.arg not in ("self", "cls")
        ]
        if len(args) > MAX_PARAMS:
            out.append(f"params>{MAX_PARAMS}: {node.name}() has {len(args)} params")
        bools = _bool_params(node)
        if bools > MAX_BOOL_PARAMS:
            out.append(f"bool flags>{MAX_BOOL_PARAMS}: {node.name}() has {bools} bool params")
        for sub in ast.walk(node):
            if isinstance(sub, ast.If) and _if_arms(sub) > MAX_ELIF_ARMS:
                out.append(f"if/elif>{MAX_ELIF_ARMS} arms in {node.name}() L{sub.lineno}")
    return out


def _check_py_cramming(tree: ast.AST) -> list[str]:
    out: list[str] = []
    multi: set[int] = set()
    for node in ast.walk(tree):
        for attr in ("body", "orelse", "finalbody"):
            blk = getattr(node, attr, None)
            if isinstance(blk, list):
                seen: set[int] = set()
                for st in blk:
                    if isinstance(st, ast.stmt) and st.lineno in seen:
                        multi.add(st.lineno)
                    if isinstance(st, ast.stmt):
                        seen.add(st.lineno)
        if isinstance(node, COMPOUND_NODES) and node.body and node.body[0].lineno == node.lineno:
            multi.add(node.lineno)
        elif isinstance(node, ast.Assign) and node.lineno == (node.end_lineno or node.lineno):
            if isinstance(node.value, (ast.Tuple, ast.List)) and any(
                isinstance(t, (ast.Tuple, ast.List)) and len(t.elts) > MAX_TUPLE_UNPACK
                for t in node.targets
            ):
                out.append(f"tuple-packed assignment (>{MAX_TUPLE_UNPACK} vars) at L{node.lineno}")
        elif isinstance(node, ast.Expr) and isinstance(node.value, ast.IfExp):
            out.append(f"side-effect ternary statement at L{node.lineno} (use if/else)")
    if multi:
        out.append(f"multi-statement crammed lines: {len(multi)}")
    return out


def check_python_source(text: str) -> list[str]:
    try:
        tree = ast.parse(text)
    except SyntaxError as exc:
        return [f"Python syntax error at L{exc.lineno}: {exc.msg}"]
    out = _check_py_functions(tree) + _check_py_cramming(tree)
    lines = text.splitlines()
    if len(lines) > MAX_FILE_LINES:
        out.append(f"file>{MAX_FILE_LINES}L: {len(lines)} lines")
    wide = [len(ln) for ln in lines if len(ln) > MAX_LINE_CHARS]
    if wide:
        out.append(f"lines>{MAX_LINE_CHARS} chars: {len(wide)} (max {max(wide)})")
    for node in tree.body:
        if isinstance(node, ast.Assign) and isinstance(node.value, (ast.List, ast.Dict, ast.Set)):
            out.append(f"mutable module global at L{node.lineno}")
    return out

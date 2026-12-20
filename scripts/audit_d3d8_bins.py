#!/usr/bin/env python3
"""Compiled object symbol checks (nm -m / nm -u / COFF nm) and version alignment."""

from __future__ import annotations

import os
from pathlib import Path
import re
import subprocess

MUTABLE_SEC_RE = re.compile(r"\(__DATA,(?:__data|__bss|__common)\)")
PE_CRT_BAD_RE = re.compile(
    r"\bU\s+_?(memcpy|memset|memmove|memcmp|malloc|calloc|realloc|free)\b"
)
HOST_LIBC_BAD_RE = re.compile(
    r"(?:^|\s)_(getenv|malloc|calloc|realloc|free|memcpy|memmove|memset|memcmp|"
    r"pthread_mutex_[A-Za-z0-9_]*|os_unfair_lock_[A-Za-z0-9_]*)\b"
)
HOST_INTERNAL_RE = re.compile(
    r"(?:^|\s)_(?:bs_(?:core|host|ingress|window|surface_window|anvil|tongs|"
    r"cast|smelter)_|core_(?:sync|resource|shader|cmd|polish|display)_)[A-Za-z0-9_]*"
)


def _pe_nm_candidates() -> list[str]:
    out: list[str] = []
    mingw = os.environ.get("LLVM_MINGW_BIN", "").strip()
    cache = Path.home() / "Library/Application Support/Blacksmith/Cache/wine-build/llvm-mingw/bin"
    for base in ([Path(mingw)] if mingw else []) + [cache]:
        for name in ("i686-w64-mingw32-nm", "arm64ec-w64-mingw32-nm", "llvm-nm"):
            cand = base / name
            if cand.is_file():
                out.append(str(cand))
    out.extend(("i686-w64-mingw32-nm", "arm64ec-w64-mingw32-nm", "llvm-nm"))
    return out


def _run_pe_nm(obj: Path) -> tuple[bool, str]:
    for tool in _pe_nm_candidates():
        try:
            proc = subprocess.run([tool, "-u", str(obj)], capture_output=True, text=True)
            if proc.returncode == 0:
                return True, proc.stdout
        except OSError:
            continue
    return False, ""


def _check_host_obj(obj: Path, rel: str) -> list[str]:
    errs: list[str] = []
    nm_m = subprocess.run(["nm", "-m", str(obj)], capture_output=True, text=True)
    if nm_m.returncode != 0:
        return [f"{rel}: nm -m failed (exit {nm_m.returncode})"]
    for ln in nm_m.stdout.splitlines():
        if MUTABLE_SEC_RE.search(ln) and "undefined" not in ln and "__const" not in ln:
            if "non-external ltmp" not in ln:
                errs.append(f"{rel}: mutable global {ln.strip()}")
    nm_u = subprocess.run(["nm", "-u", str(obj)], capture_output=True, text=True)
    if nm_u.returncode != 0:
        errs.append(f"{rel}: nm -u failed (exit {nm_u.returncode})")
        return errs
    for ln in nm_u.stdout.splitlines():
        if not obj.name.startswith("test_") and HOST_LIBC_BAD_RE.search(ln):
            errs.append(f"{rel}: forbidden raw libc/OS symbol {ln.strip()}")
        if HOST_INTERNAL_RE.search(ln):
            errs.append(f"{rel}: forbidden internal Blacksmith symbol {ln.strip()}")
    return errs


def check_binaries(root: Path) -> list[str]:
    obj_dir = root / "build" / "obj"
    if not obj_dir.is_dir():
        return []
    errs: list[str] = []
    for obj in sorted(obj_dir.rglob("*.o")):
        rel = str(obj.relative_to(root)).replace("\\", "/")
        if obj.name.startswith("pe_") or "pe_" in obj.parent.name:
            ok, out = _run_pe_nm(obj)
            if not ok:
                errs.append(f"{rel}: unable to inspect PE symbols (set LLVM_MINGW_BIN)")
                continue
            for m in PE_CRT_BAD_RE.finditer(out):
                errs.append(f"{rel}: forbidden PE CRT symbol {m.group(1)}")
        else:
            errs.extend(_check_host_obj(obj, rel))
    return errs

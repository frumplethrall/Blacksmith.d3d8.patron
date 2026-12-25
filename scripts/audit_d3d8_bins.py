#!/usr/bin/env python3
"""Compiled object symbol checks (nm -m / nm -u / COFF nm) and version alignment."""

from __future__ import annotations

import json
import os
from pathlib import Path
import re
import subprocess

MUTABLE_SEC_RE = re.compile(r"\(__DATA,(?:__data|__bss|__common)\)")
PE_CRT_BAD_RE = re.compile(
    r"\bU\s+_?(memcpy|memset|memmove|memcmp|malloc|calloc|realloc|free|"
    r"_Znwj|_Znaj|_ZdlPv|_ZdaPv|_ZdlPvj|_ZdaPvj|"
    r"__cxa_pure_virtual|__cxa_throw|__gxx_personality_v0|__cxa_guard_acquire)\b"
)
HOST_LIBC_BAD_RE = re.compile(
    r"(?:^|\s)_(getenv|malloc|calloc|realloc|free|memcpy|memmove|memset|memcmp|"
    r"pthread_mutex_[A-Za-z0-9_]*|os_unfair_lock_[A-Za-z0-9_]*)\b"
)
HOST_CPP_BAD_RE = re.compile(
    r"(?:^|\s)_(?:_Znwm|_Znam|_ZdlPv|_ZdaPv|_ZdlPvm|_ZdaPvm|"
    r"__cxa_throw|__cxa_begin_catch|__cxa_guard_acquire|__cxa_pure_virtual|"
    r"__gxx_personality_v0|_ZTI[A-Za-z0-9_]+)\b"
)
HOST_INTERNAL_RE = re.compile(
    r"(?:^|\s)_(?:bs_(?:core|host|ingress|window|surface_window|anvil|tongs|"
    r"cast|smelter)_|core_(?:sync|resource|shader|cmd|polish|display)_)[A-Za-z0-9_]*"
)
MAKE_VER_RE = re.compile(r"^\s*PATRON_VERSION\s*[:?]?=\s*([^\s#]+)", re.MULTILINE)


def _pe_tool_dirs(root: Path) -> list[Path]:
    dirs: list[Path] = []
    mingw = os.environ.get("LLVM_MINGW_BIN", "").strip()
    if mingw:
        dirs.append(Path(mingw))
    dirs.append(Path.home() / "Library/Application Support/Blacksmith/Cache/wine-build/llvm-mingw/bin")
    for base in (root.parent.parent / "deps", Path.home() / "Blacksmith/deps"):
        if base.is_dir():
            dirs.extend(sorted(base.glob("llvm-mingw-*/llvm-mingw-*/bin")))
    dirs.extend((Path("/opt/homebrew/opt/llvm-mingw/bin"), Path("/usr/local/opt/llvm-mingw/bin")))
    return dirs


def find_pe_tools(root: Path, names: tuple[str, ...]) -> list[str]:
    out: list[str] = []
    for base in _pe_tool_dirs(root):
        for name in names:
            cand = base / name
            if cand.is_file():
                out.append(str(cand))
    out.extend(names)
    return out


def _run_pe_nm(root: Path, obj: Path) -> tuple[bool, str]:
    names = ("i686-w64-mingw32-nm", "arm64ec-w64-mingw32-nm", "llvm-nm")
    for tool in find_pe_tools(root, names):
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
    is_test = obj.name.startswith("test_")
    for ln in nm_u.stdout.splitlines():
        if not is_test and HOST_LIBC_BAD_RE.search(ln):
            errs.append(f"{rel}: forbidden raw libc/OS symbol {ln.strip()}")
        if not is_test and HOST_CPP_BAD_RE.search(ln):
            errs.append(f"{rel}: forbidden C++ heap/RTTI/exception symbol {ln.strip()}")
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
            ok, out = _run_pe_nm(root, obj)
            if not ok:
                errs.append(f"{rel}: unable to inspect PE symbols (set LLVM_MINGW_BIN)")
                continue
            for m in PE_CRT_BAD_RE.finditer(out):
                errs.append(f"{rel}: forbidden PE CRT/C++ symbol {m.group(1)}")
        else:
            errs.extend(_check_host_obj(obj, rel))
    return errs


def check_version_alignment(root: Path) -> list[str]:
    mk = root / "Makefile"
    src_json = root / "blacksmith-source.json"
    if not mk.is_file() or not src_json.is_file():
        return []
    m = MAKE_VER_RE.search(mk.read_text(encoding="utf-8", errors="replace"))
    try:
        jver = str(json.loads(src_json.read_text(encoding="utf-8")).get("version") or "")
    except (OSError, json.JSONDecodeError) as exc:
        return [f"blacksmith-source.json invalid JSON: {exc}"]
    mver = m.group(1) if m else ""
    if mver and jver and mver != jver:
        return [f"version mismatch: Makefile={mver} vs blacksmith-source.json={jver}"]
    return []

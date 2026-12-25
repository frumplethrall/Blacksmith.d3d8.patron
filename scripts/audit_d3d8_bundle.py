#!/usr/bin/env python3
"""Final .patron MH_BUNDLE, manifest, codesign, and i386 PE DLL audit rules."""

from __future__ import annotations

import json
import os
from pathlib import Path
import re
import subprocess

from audit_d3d8_bins import find_pe_tools

BAD_RES_EXTS = frozenset({".dylib", ".so"})
REQ_PROVIDES = ("driver.d3d8", "guest.rpc.d3d8")
REQ_PE_EXPORTS = ("Direct3DCreate8", "ValidateVertexShader", "ValidatePixelShader", "DebugSetMute")
BAD_PE_IMPORTS = ("user32.dll", "libc++.dll", "libstdc++-6.dll", "libunwind.dll", "libgcc_s_dw2-1.dll")


def _run(cmd: list[str]) -> tuple[int, str]:
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True)
        return proc.returncode, (proc.stdout + proc.stderr)
    except OSError as exc:
        return -1, str(exc)


def _check_macho_bundle(binary: Path) -> list[str]:
    errs: list[str] = []
    rc, hv = _run(["otool", "-hv", str(binary)])
    if rc != 0 or "BUNDLE" not in hv:
        errs.append("d3d8.patron binary is not MH_BUNDLE")
    rc, exp_out = _run(["nm", "-gU", str(binary)])
    exps = sorted(ln.split()[2] for ln in exp_out.splitlines() if len(ln.split()) >= 3)
    if rc != 0 or exps != ["_bs_forge_plugin_get_abi_v1"]:
        errs.append(f"d3d8.patron exports must be strictly _bs_forge_plugin_get_abi_v1 (got {exps})")
    rc, deps_out = _run(["otool", "-L", str(binary)])
    if rc != 0:
        return errs + ["otool -L failed on d3d8.patron binary"]
    libs = [ln.strip().split()[0] for ln in deps_out.splitlines()[1:] if ln.strip()]
    if "@rpath/blacksmith.bsmith" not in libs:
        errs.append("d3d8.patron missing @rpath/blacksmith.bsmith dependency")
    for lib in libs:
        if lib.startswith("/System/Library/Frameworks/"):
            errs.append(f"d3d8.patron links forbidden Apple framework: {lib}")
        elif not lib.startswith(("/usr/lib/", "@rpath/", "@loader_path/")):
            errs.append(f"d3d8.patron unexpected dylib dependency: {lib}")
        elif lib.endswith(".dylib") and not lib.startswith(("/System/", "/usr/lib/")):
            errs.append(f"d3d8.patron legacy non-system .dylib dep: {lib}")
    return errs


def _check_manifest(root: Path, manifest: Path) -> list[str]:
    errs: list[str] = []
    text = manifest.read_text(encoding="utf-8", errors="replace")
    src_path = root / "blacksmith-source.json"
    if src_path.is_file():
        meta = json.loads(src_path.read_text(encoding="utf-8"))
        for key in ("version", "min_sdk_version"):
            want = str(meta.get(key) or "")
            if want and not re.search(rf"^{key}\s*=\s*{re.escape(want)}$", text, re.MULTILINE):
                errs.append(f"manifest.conf {key} does not match blacksmith-source.json ({want})")
    for cap in REQ_PROVIDES:
        if not re.search(rf"^provides\s*=.*{re.escape(cap)}", text, re.MULTILINE):
            errs.append(f"manifest.conf missing provides capability {cap}")
    sdk = Path(os.environ.get("BLACKSMITH_SDK", str(Path.home() / "Library/Application Support/Blacksmith/SDK")))
    auditor = sdk / "bin" / "bs-source-audit"
    if src_path.is_file() and auditor.is_file():
        rc, out = _run(["python3", str(auditor), "--check-source", str(src_path), "--patron-manifest", str(manifest)])
        if rc != 0:
            errs.append(f"bs-source-audit failed: {out.strip()}")
    return errs


def _run_readobj(root: Path, flag: str, dll: Path) -> tuple[bool, str]:
    for tool in find_pe_tools(root, ("llvm-readobj",)):
        rc, out = _run([tool, flag, str(dll)])
        if rc == 0:
            return True, out
    return False, ""


def _check_pe_dll(root: Path, bundle: Path, manifest_text: str) -> list[str]:
    dll = bundle / "Contents" / "Resources" / "wine" / "i386" / "d3d8.dll"
    if not dll.is_file():
        return []
    errs: list[str] = []
    if not re.search(r"^wine_dlls\s*=.*d3d8\.dll", manifest_text, re.MULTILINE):
        errs.append("manifest.conf missing wine_dlls = d3d8.dll")
    if not re.search(r"^wine_override\s*=\s*native$", manifest_text, re.MULTILINE):
        errs.append("manifest.conf missing wine_override = native")
    ok_hdr, hdr = _run_readobj(root, "--file-headers", dll)
    if not ok_hdr or "IMAGE_FILE_MACHINE_I386" not in hdr:
        errs.append("wine/i386/d3d8.dll is not IMAGE_FILE_MACHINE_I386")
    ok_exp, exp = _run_readobj(root, "--coff-exports", dll)
    if not ok_exp:
        errs.append("unable to inspect wine/i386/d3d8.dll exports (set LLVM_MINGW_BIN)")
    else:
        for sym in REQ_PE_EXPORTS:
            if not re.search(rf"Name:\s*{re.escape(sym)}$", exp, re.MULTILINE):
                errs.append(f"wine/i386/d3d8.dll missing export {sym}")
        if re.search(r"Name:\s*D3d8Rpc", exp):
            errs.append("wine/i386/d3d8.dll leaks internal D3d8Rpc* export")
    ok_imp, imp = _run_readobj(root, "--coff-imports", dll)
    if not ok_imp:
        errs.append("unable to inspect wine/i386/d3d8.dll imports (set LLVM_MINGW_BIN)")
    else:
        imp_low = imp.lower()
        for bad in BAD_PE_IMPORTS:
            if f"name: {bad}" in imp_low:
                errs.append(f"wine/i386/d3d8.dll imports forbidden DLL {bad}")
    return errs


def check_bundle(root: Path) -> list[str]:
    bundle = root / "build" / "d3d8.patron"
    if not bundle.is_dir():
        return []
    errs: list[str] = []
    binary = bundle / "Contents" / "MacOS" / "d3d8"
    plist = bundle / "Contents" / "Info.plist"
    manifest = bundle / "Contents" / "Resources" / "manifest.conf"
    if not binary.is_file():
        errs.append("d3d8.patron missing Contents/MacOS/d3d8")
    else:
        errs.extend(_check_macho_bundle(binary))
    if not plist.is_file():
        errs.append("d3d8.patron missing Contents/Info.plist")
    manifest_text = ""
    if not manifest.is_file():
        errs.append("d3d8.patron missing Contents/Resources/manifest.conf")
    else:
        manifest_text = manifest.read_text(encoding="utf-8", errors="replace")
        errs.extend(_check_manifest(root, manifest))
    errs.extend(_check_pe_dll(root, bundle, manifest_text))
    res_dir = bundle / "Contents" / "Resources"
    if res_dir.is_dir():
        for p in sorted(res_dir.rglob("*")):
            if p.is_file() and p.suffix in BAD_RES_EXTS:
                errs.append(f"TN2206 violation: Mach-O binary in Resources: {p.name}")
    rc, out = _run(["codesign", "--verify", "--deep", "--strict", str(bundle)])
    if rc != 0:
        errs.append(f"codesign verify failed on d3d8.patron: {out.strip()}")
    return errs

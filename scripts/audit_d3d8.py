#!/usr/bin/env python3
"""Repository-wide zero-tolerance structural audit runner for d3d8.patron."""

from __future__ import annotations

from pathlib import Path
import sys

from audit_d3d8_bins import check_binaries, check_version_alignment
from audit_d3d8_bundle import check_bundle
from audit_d3d8_c_flow import check_control_flow, check_functions, strip_c_noise
from audit_d3d8_c_hygiene import STRUCT_BODY_RE, check_c_hygiene
from audit_d3d8_py import check_python_source

ACTIVE_C_DIRS = ("include", "src", "kit_d3d8", "wine", "tests")
SOURCE_EXTS = frozenset({".c", ".h", ".cpp", ".hpp"})
IMPL_EXTS = frozenset({".c", ".cpp"})
SKIP_DIRS = frozenset({"Archive", "build", ".git"})


def _check_banned_files(root: Path) -> list[str]:
    errs: list[str] = []
    for p in sorted(root.rglob("*")):
        rel = p.relative_to(root)
        if any(part in SKIP_DIRS for part in rel.parts) or not p.is_file():
            continue
        if p.suffix == ".metal":
            errs.append(f"{rel}: raw .metal shader forbidden (use Smelter AIR)")
        if p.name == "wine_bridge.conf":
            errs.append(f"{rel}: legacy wine_bridge.conf forbidden (use direct SDK bridge)")
    return errs


def _check_c_sources(root: Path) -> tuple[int, list[str]]:
    errs: list[str] = []
    count = 0
    struct_owners: dict[str, list[str]] = {}
    for sub in ACTIVE_C_DIRS:
        base = root / sub
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file() or p.suffix not in SOURCE_EXTS:
                continue
            count += 1
            rel = str(p.relative_to(root)).replace("\\", "/")
            raw = p.read_text(encoding="utf-8", errors="replace")
            clean = strip_c_noise(raw)
            hits = check_functions(clean) + check_control_flow(clean) + check_c_hygiene(raw, clean, rel)
            errs.extend(f"{rel}: {h}" for h in hits)
            if p.suffix in IMPL_EXTS:
                for sn in set(STRUCT_BODY_RE.findall(clean)):
                    struct_owners.setdefault(sn, []).append(rel)
    for sn, owners in sorted(struct_owners.items()):
        if len(owners) > 1:
            errs.append(f"duplicate struct {sn} across implementation files: {', '.join(owners)}")
    return count, errs


def _check_python_scripts(root: Path) -> tuple[int, list[str]]:
    scripts_dir = root / "scripts"
    if not scripts_dir.is_dir():
        return 0, []
    errs: list[str] = []
    count = 0
    for p in sorted(scripts_dir.rglob("*.py")):
        count += 1
        rel = str(p.relative_to(root)).replace("\\", "/")
        raw = p.read_text(encoding="utf-8", errors="replace")
        errs.extend(f"{rel}: {h}" for h in check_python_source(raw))
    return count, errs


def main(argv: list[str]) -> int:
    root = Path(argv[1]).resolve() if len(argv) > 1 else Path(__file__).resolve().parent.parent
    c_count, c_errs = _check_c_sources(root)
    py_count, py_errs = _check_python_scripts(root)
    total = c_count + py_count
    errs = (
        _check_banned_files(root)
        + c_errs
        + py_errs
        + check_binaries(root)
        + check_bundle(root)
        + check_version_alignment(root)
    )
    if errs:
        print(f"AUDIT FAILED ({len(errs)} violation(s) across {total} files):")
        print("\n".join(f"  - {e}" for e in errs))
        return 1
    print(f"AUDIT PASS ({total} active files audited, 0 violations)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))

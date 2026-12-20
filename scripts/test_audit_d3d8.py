#!/usr/bin/env python3
"""Real-boundary self-tests for scripts/audit_d3d8.py across C, Python, and object rules."""

from __future__ import annotations

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

AUDIT = Path(__file__).resolve().parent / "audit_d3d8.py"


def _run_audit(root: Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run([sys.executable, str(AUDIT), str(root)], capture_output=True, text=True)


class TestAuditD3D8(unittest.TestCase):
    def test_clean_di_archive_exemption_and_version_alignment_pass(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            for sub in ("include", "src", "scripts", "Archive/shaders"):
                (root / sub).mkdir(parents=True)
            (root / "Archive" / "shaders" / "legacy.metal").write_text("kernel void k() {}\n", encoding="utf-8")
            (root / "Archive" / "wine_bridge.conf").write_text("dll = d3d8.dll\n", encoding="utf-8")
            (root / "Makefile").write_text("PATRON_VERSION := 0.3.0.0\n", encoding="utf-8")
            (root / "blacksmith-source.json").write_text('{"version": "0.3.0.0"}\n', encoding="utf-8")
            (root / "include" / "p_d3d8_mod.h").write_text(
                "typedef struct p_d3d8_mod p_d3d8_mod_t;\n"
                "typedef struct p_d3d8_mod_deps { struct bs_tongs *tongs; } p_d3d8_mod_deps_t;\n"
                "p_d3d8_mod_t *p_d3d8_mod_create(const p_d3d8_mod_deps_t *deps);\n",
                encoding="utf-8",
            )
            (root / "src" / "p_d3d8_mod.c").write_text(
                "struct p_d3d8_mod {\n    int ok;\n};\n"
                "int helper(int n, bool *out_ok) {\n    int s = 0;\n"
                "    for (int i = 0; i < n; i++) s += i;\n    *out_ok = true;\n    return s;\n}\n",
                encoding="utf-8",
            )
            (root / "scripts" / "ok.py").write_text("VALUE = 1\n", encoding="utf-8")
            proc = _run_audit(root)
            self.assertEqual(proc.returncode, 0, proc.stdout)

    def test_forbidden_source_script_and_version_patterns_fail(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            for sub in ("include", "src", "kit_d3d8", "shaders", "scripts"):
                (root / sub).mkdir(parents=True)
            (root / "Makefile").write_text("PATRON_VERSION := 0.3.0.0\n", encoding="utf-8")
            (root / "blacksmith-source.json").write_text('{"version": "0.1.0.0"}\n', encoding="utf-8")
            (root / "shaders" / "bad.metal").write_text("kernel void k() {}\n", encoding="utf-8")
            (root / "wine_bridge.conf").write_text("dll = d3d8.dll\n", encoding="utf-8")
            (root / "include" / "bad_pub.h").write_text(
                "static inline int f(void) { return 0; }\n"
                "struct leaked { bs_lock_t lock; };\n",
                encoding="utf-8",
            )
            (root / "src" / "p_d3d8_internal.h").write_text("struct p_d3d8_ctx { int x; };\n", encoding="utf-8")
            (root / "kit_d3d8" / "a.cpp").write_text("struct dup { int a; };\n", encoding="utf-8")
            body = "\n".join(f"    x += {i};" for i in range(82))
            cases = "\n".join(f"    case {i}: return {i};" for i in range(8))
            elifs = "\n".join(f"    else if (x == {i}) return {i};" for i in range(5))
            wide = "int v = " + " + ".join(["1"] * 45) + ";"
            (root / "src" / "b.c").write_text(
                "#include <metal_stdlib>\n"
                "struct dup { int a; };\n"
                f"int big(int a, int b, int c, int d, int e, int f, int g, bool f1, bool f2) {{\n"
                f"    int x = a + b + c + d + e + f + g;\n{body}\n"
                f"    if (f1 && f2) return 1;\n{elifs}\n"
                f"    switch (x) {{\n{cases}\n    default: break;\n    }}\n"
                f"    int p = 1; int q = 2;\n    {wide}\n"
                "    void *m = malloc(8); memcpy(m, &v, 4); (void)ring_alloc(4);\n"
                "    (void)m->ctx->x; return p_mod_priv_get(p + q);\n}\n",
                encoding="utf-8",
            )
            (root / "scripts" / "bad.py").write_text(
                "a = 1; b = 2\np, q, r, s = 1, 2, 3, 4\n(print(a) if a else print(b))\n",
                encoding="utf-8",
            )
            proc = _run_audit(root)
            self.assertNotEqual(proc.returncode, 0)
            for needle in (
                ".metal", "wine_bridge.conf", "static inline", "leaked", "p_d3d8_ctx",
                "duplicate struct dup", "fn>80L", "params>6", "bool flags>1", "switch>6",
                "else-if>4", "->ctx->", "_priv_", "raw libc/OS/mem", "raw Metal",
                "hand-rolled ring", "crammed", "lines>120", "tuple-packed",
                "side-effect ternary", "version mismatch",
            ):
                self.assertIn(needle, proc.stdout)


if __name__ == "__main__":
    unittest.main()

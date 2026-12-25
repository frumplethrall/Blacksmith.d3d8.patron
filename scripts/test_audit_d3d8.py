#!/usr/bin/env python3
"""Real-boundary self-tests for scripts/audit_d3d8.py across C, Python, and object rules."""

from __future__ import annotations

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from audit_d3d8_bins import find_pe_tools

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
            (root / "src" / "bad_deps.hpp").write_text(
                "struct BadDeps { const bs_forge_services_v1_t *forge_svc; };\n", encoding="utf-8"
            )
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
                "side-effect ternary", "version mismatch", "bs_forge_services_v1_t*",
            ):
                self.assertIn(needle, proc.stdout)

    def test_compiled_object_symbol_checks_and_loud_pe_failure(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            obj_sub = root / "build" / "obj" / "sub"
            obj_sub.mkdir(parents=True)
            clean_c = root / "clean_tmp.c"
            clean_c.write_text("int add_one(int x) { return x + 1; }\n", encoding="utf-8")
            subprocess.run(
                ["clang", "-c", str(clean_c), "-o", str(obj_sub / "clean.o")],
                check=True, capture_output=True,
            )
            ok_proc = _run_audit(root)
            self.assertEqual(ok_proc.returncode, 0, ok_proc.stdout)

            dirty_c = root / "dirty_tmp.c"
            dirty_c.write_text(
                "int g_mut = 1;\n"
                "extern void *malloc(unsigned long);\n"
                "extern void bs_core_bad(void);\n"
                "void *dirty(void) { g_mut++; bs_core_bad(); return malloc(4); }\n",
                encoding="utf-8",
            )
            subprocess.run(
                ["clang", "-c", str(dirty_c), "-o", str(obj_sub / "dirty.o")],
                check=True, capture_output=True,
            )
            (root / "build" / "obj" / "pe_bad.o").write_bytes(b"NOT_A_COFF_OBJECT")
            bad_proc = _run_audit(root)
            self.assertNotEqual(bad_proc.returncode, 0)
            for needle in (
                "mutable global",
                "forbidden raw libc/OS symbol",
                "forbidden internal Blacksmith symbol",
                "unable to inspect PE symbols",
            ):
                self.assertIn(needle, bad_proc.stdout)

    def test_cpp20_class_methods_and_control_flow_precision(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "src").mkdir(parents=True)
            (root / "src" / "clean.cpp").write_text(
                "#include <array>\n"
                "#include <new>\n"
                "namespace d3d8 {\n"
                "class Good {\n"
                "public:\n"
                "    Good(int a) : a_(a) {}\n"
                "    Good(const Good &) = delete;\n"
                "    int dispatch(int a, int b) const noexcept {\n"
                "        switch (a) {\n"
                "        case 0:\n"
                "            switch (b) {\n"
                "            case 1:\n"
                "                return 1;\n"
                "            case 2:\n"
                "                return 2;\n"
                "            default:\n"
                "                break;\n"
                "            }\n"
                "            break;\n"
                "        case 1:\n"
                "            return 3;\n"
                "        case 2:\n"
                "            return 4;\n"
                "        default:\n"
                "            break;\n"
                "        }\n"
                "        if (a == 0) return 0;\n"
                "        else if (a == 1) return 1;\n"
                "        else if (a == 2) return 2;\n"
                "        if (b == 0) return 3;\n"
                "        else if (b == 1) return 4;\n"
                "        else if (b == 2) return 5;\n"
                "        return a_;\n"
                "    }\n"
                "private:\n"
                "    int a_;\n"
                "};\n"
                "Good *place(void *raw) { return ::new (raw) Good(1); }\n"
                "} // namespace d3d8\n",
                encoding="utf-8",
            )
            ok_proc = _run_audit(root)
            self.assertEqual(ok_proc.returncode, 0, ok_proc.stdout)

            long_body = "\n".join(f"        x += {i};" for i in range(82))
            (root / "src" / "p_d3d8_internal.hpp").write_text(
                "struct p_d3d8_ctx { int x; };\n", encoding="utf-8"
            )
            (root / "src" / "bad.cpp").write_text(
                "#include <vector>\n"
                "class Bad {\n"
                "public:\n"
                "    int huge(int a, int b, int c, int d, int e, int f, int g) {\n"
                f"        int x = a + b + c + d + e + f + g;\n{long_body}\n"
                "        int *p = new int(x);\n"
                "        delete p;\n"
                "        if (x < 0) throw 1;\n"
                "        return x;\n"
                "    }\n"
                "};\n",
                encoding="utf-8",
            )
            bad_proc = _run_audit(root)
            self.assertNotEqual(bad_proc.returncode, 0)
            for needle in (
                "exposed god struct p_d3d8_ctx",
                "fn>80L: huge()",
                "params>6: huge()",
                "STL heap/OS header",
                "raw C++ new",
                "raw C++ delete",
                "C++ exceptions/RTTI",
            ):
                self.assertIn(needle, bad_proc.stdout)

    def test_cpp20_compiled_objects_and_bundle_gates(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            obj_dir = root / "build" / "obj"
            obj_dir.mkdir(parents=True)
            good_cpp = root / "good_tmp.cpp"
            good_cpp.write_text(
                "struct Pair { int a; int b; };\n"
                "extern \"C\" int sum_pair(Pair p) { return p.a + p.b; }\n",
                encoding="utf-8",
            )
            subprocess.run(
                [
                    "clang++", "-arch", "arm64", "-O2", "-std=c++20", "-fno-exceptions",
                    "-fno-rtti", "-fno-threadsafe-statics", "-fno-builtin",
                    "-c", str(good_cpp), "-o", str(obj_dir / "good_cpp.o"),
                ],
                check=True, capture_output=True,
            )
            ok_proc = _run_audit(root)
            self.assertEqual(ok_proc.returncode, 0, ok_proc.stdout)

            bad_cpp = root / "bad_tmp.cpp"
            bad_cpp.write_text("int *leak(int x) { return new int(x); }\n", encoding="utf-8")
            subprocess.run(
                ["clang++", "-arch", "arm64", "-O2", "-std=c++20", "-c", str(bad_cpp),
                 "-o", str(obj_dir / "bad_cpp.o")],
                check=True, capture_output=True,
            )
            res_dir = root / "build" / "d3d8.patron" / "Contents" / "Resources"
            res_dir.mkdir(parents=True)
            (res_dir / "manifest.conf").write_text("version = 0.3.0.0\n", encoding="utf-8")
            (res_dir / "bad.dylib").write_bytes(b"FAKE")
            bad_proc = _run_audit(root)
            self.assertNotEqual(bad_proc.returncode, 0)
            for needle in (
                "forbidden C++ heap/RTTI/exception symbol",
                "missing Contents/MacOS/d3d8",
                "missing Contents/Info.plist",
                "missing provides capability driver.d3d8",
                "TN2206 violation",
                "codesign verify failed",
            ):
                self.assertIn(needle, bad_proc.stdout)

    def test_i386_pe_cpp20_com_object_checks(self) -> None:
        repo_root = Path(__file__).resolve().parent.parent
        cands = [p for p in find_pe_tools(repo_root, ("i686-w64-mingw32-g++",)) if Path(p).is_file()]
        if not cands:
            self.skipTest("i686-w64-mingw32-g++ not installed")
        pe_cxx = cands[0]
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            obj_dir = root / "build" / "obj"
            obj_dir.mkdir(parents=True)
            ok_src = root / "pe_ok.cpp"
            ok_src.write_text(
                "#include <new>\n#include <stdint.h>\n"
                "struct IUnk { virtual uint32_t __stdcall AddRef() = 0; };\n"
                "struct Impl final : IUnk { uint32_t __stdcall AddRef() override { return 1u; } };\n"
                "extern \"C\" void * __stdcall mk(void *p) { return ::new (p) Impl(); }\n",
                encoding="utf-8",
            )
            subprocess.run(
                [pe_cxx, "-O2", "-std=c++20", "-fno-exceptions", "-fno-rtti",
                 "-fno-threadsafe-statics", "-fno-builtin", "-c", str(ok_src),
                 "-o", str(obj_dir / "pe_ok.o")],
                check=True, capture_output=True,
            )
            ok_proc = _run_audit(root)
            self.assertEqual(ok_proc.returncode, 0, ok_proc.stdout)

            bad_src = root / "pe_bad.cpp"
            bad_src.write_text("int *bad_new(int x) { return new int(x); }\n", encoding="utf-8")
            subprocess.run(
                [pe_cxx, "-O2", "-std=c++20", "-fno-exceptions", "-fno-rtti",
                 "-c", str(bad_src), "-o", str(obj_dir / "pe_bad.o")],
                check=True, capture_output=True,
            )
            bad_proc = _run_audit(root)
            self.assertNotEqual(bad_proc.returncode, 0)
            self.assertIn("forbidden PE CRT/C++ symbol _Znwj", bad_proc.stdout)


if __name__ == "__main__":
    unittest.main()

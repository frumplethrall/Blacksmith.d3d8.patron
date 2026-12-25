# Blacksmith Direct3D 8 Patron (`d3d8.patron`)

Clean-slate Direct3D 8.0 / 8.1 translation Patron built in **freestanding C++20** behind **sealed pure-C23 ABI boundaries**, strictly against the Blacksmith SDK (`>= 0.4.5.0`) and Forge Metal 4 doorways.

> Legacy `v0.1.0.0` / `v0.2.0.0` monolith code lives untouched in `Archive/` (and read-only tag `archive/v0.2.0.0-monolith`) for reference only.

## Architecture (Strict One-Way DAG, First-Class `constexpr` Tables)

1. **`wine/d3d8_pe/`** — Freestanding C++20 (`-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-builtin`) 32-bit (`i386` / WoW64) COM `d3d8.dll` shell matching Microsoft's DirectX 8.0 (`D3D_SDK_VERSION = 120`) and DirectX 8.1 (`D3D_SDK_VERSION = 220`) single-inheritance `__stdcall` vtables over the SDK Wine bridge (`bs_wine_patron_bridge`) and SDK display/input layer (`bs_wpb_display`), with zero CRT/C++ runtime imports.
2. **`include/`** — Sealed pure-C23 POD wire structs (`p_d3d8_wire.h`) and Patron service contract (`p_d3d8_contract.h`) shared cleanly across 32-bit `i386` and 64-bit `arm64`.
3. **`src/`** — Small encapsulated C++20 host managers (O(1) table-driven RPC router, Temper caps, `constexpr` format/state/state-block tables, RAII Bellows resource and UMA pools via `bs_bellows_mem_cpp.hpp`, Tongs bindings, PSO cache, Anvil draw and present) calling Forge doorways only.
4. **`kit_d3d8/`** — Table-driven C++20 lowering of Direct3D 8 fixed-function and shader model `vs_1_1` / `ps_1_1`–`ps_1_4` straight to Blacksmith Smelter AIR (zero `.metal` files, zero GPU bytecode interpreter).

## How to Use (Build, Audit & Test)

Run zero-tolerance structural audits before tests (builds `build/d3d8.patron` + `build/wine/i386/d3d8.dll`, enforces C/C++ method/function/switch/else-if caps, Bellows-only memory with zero global `new`/`delete`/STL heap/exceptions/RTTI, `scripts/*.py` hygiene, compiled arm64/PE `.o` symbol checks, final `.patron` bundle/PE/codesign/manifest gates, banned files, and version alignment):

```sh
make          # build build/d3d8.patron (MH_BUNDLE + i386 wine/d3d8.dll)
make audit    # run full C23 header, C++20/Python, object, bundle, PE & codesign audit
make test     # run audit self-tests, live Metal 4 host RPC/batch test, and i386 PE link test
make install  # install audited bundle into ~/Library/Application Support/Blacksmith/Patrons/
```

### Kind 2 & Kind 3 Modules Active Now
- **`include/p_d3d8_wire.h` / `include/p_d3d8_contract.h`** — Sealed pure-C23 fixed-layout POD wire contract covering bridge handshake/batching, Group A adapter/caps/mode/format queries (`10..18`), Group B device/swapchain/reset/present/gamma lifecycle (`20..28`), all 43 official DX8.0/8.1 `D3DFORMAT` constants, and `"d3d8.v1"` service ABI.
- **`src/p_d3d8_formats.hpp`, `src/p_d3d8_caps.{hpp,cpp}`** — Single-source `constexpr` table of all 39 DX8.0/8.1 pixel formats (with `consteval` uniqueness check) and Temper-backed `CapsOracle` (`ps_1_3` for DX8.0 `120`, `ps_1_4` + `DYNAMICTEXTURES` for DX8.1 `220`, clamped display modes, table-driven `Check*` queries).
- **`src/p_d3d8_device.{hpp,cpp}`** — Move-only RAII `ForgeTexGuard` and `DeviceMgr` implementing Metal 4 backbuffer/depth allocation, `Reset` validation (failing when additional swapchains or `D3DPOOL_DEFAULT` resources remain live), `Present`, additional swapchains, and per-swapchain 256-entry RGB gamma LUTs over Forge doorways.
- **`src/p_d3d8_raii.hpp`, `src/p_d3d8_rpc.{hpp,cpp}`, `src/p_d3d8_patron.cpp`** — Freestanding C++20 Bellows RAII lock guard, O(1) `constexpr` RPC dispatch table (20 live opcodes + 8-byte batch walker), Forge doorway resolution (`resource`, `display`, `sync`, `window`, `temper`), and `"d3d8"` `"0.3.0.0"` active-Patron announcement.
- **`wine/d3d8_pe/`** — Freestanding C++20 32-bit `d3d8.dll` COM base (`ComObject<Iface, Derived>`), shared Win32-to-wire converters (`d3d8_pe_conv`), `IDirect3D8`, `IDirect3DDevice8` (all 97 COM slots), `IDirect3DSwapChain8`, `IDirect3DSurface8`, `DisplayHook`, and official DirectX 8.0/8.1 exports (`Direct3DCreate8`, `ValidateVertexShader`, `ValidatePixelShader`, `DebugSetMute`).
- **`tests/`** — Live Metal 4 GPU host suites (`test_p_d3d8_kind2_host.c`, `test_p_d3d8_kind3_gpu.c` under `MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1`) and 32-bit Win32 PE COM smoke test (`tests/win32/test_d3d8_pe_kind2.c`).

## Box Documentation Rules

Every new public feature or module added in Kinds 2–7 must be documented here (or under `docs/`) with what it does and how to use it in the same commit.

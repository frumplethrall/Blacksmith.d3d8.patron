# Blacksmith Direct3D 8 Patron (`d3d8.patron`)

Clean-slate Direct3D 8.0 / 8.1 translation Patron built in **freestanding C++20** behind **sealed pure-C23 ABI boundaries**, strictly against the Blacksmith SDK (`>= 0.4.5.0`) and Forge Metal 4 doorways.

> Legacy `v0.1.0.0` / `v0.2.0.0` monolith code lives untouched in `Archive/` (and read-only tag `archive/v0.2.0.0-monolith`) for reference only.

## Architecture (Strict One-Way DAG, First-Class `constexpr` Tables)

1. **`wine/d3d8_pe/`** — Freestanding C++20 (`-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-builtin`) 32-bit (`i386` / WoW64) COM `d3d8.dll` shell matching Microsoft's DirectX 8.0 (`D3D_SDK_VERSION = 120`) and DirectX 8.1 (`D3D_SDK_VERSION = 220`) single-inheritance `__stdcall` vtables over the SDK Wine bridge (`bs_wine_patron_bridge`) and SDK display/input layer (`bs_wpb_display`), with zero CRT/C++ runtime imports.
2. **`include/`** — Sealed pure-C23 POD wire structs (`p_d3d8_wire.h`) and Patron service contract (`p_d3d8_contract.h`) shared cleanly across 32-bit `i386` and 64-bit `arm64`.
3. **`src/`** — Small encapsulated C++20 host managers (O(1) table-driven RPC router, Temper caps, `constexpr` format/state/state-block tables, RAII Bellows resource and UMA pools via `bs_bellows_mem_cpp.hpp`, Tongs bindings, PSO cache, Anvil draw and present) calling Forge doorways only.
4. **`kit_d3d8/`** — Table-driven C++20 lowering of Direct3D 8 fixed-function and shader model `vs_1_1` / `ps_1_1`–`ps_1_4` straight to Blacksmith Smelter AIR (zero `.metal` files, zero GPU bytecode interpreter).

## How to Use (Audit & Test)

Run zero-tolerance structural audits before tests (enforces C/C++ method/function/switch/else-if caps, Bellows-only memory with zero global `new`/`delete`/STL heap/exceptions/RTTI, `scripts/*.py` hygiene, compiled arm64/PE `.o` symbol checks, final `.patron` bundle/PE/codesign/manifest gates, banned files, and version alignment):

```sh
make audit
make test
```

## Box Documentation Rules

Every new public feature or module added in Kinds 2–7 must be documented here (or under `docs/`) with what it does and how to use it in the same commit.

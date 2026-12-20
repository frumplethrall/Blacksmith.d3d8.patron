# Blacksmith Direct3D 8 Patron (`d3d8.patron`)

Clean-slate Direct3D 8 translation Patron built strictly against the Blacksmith SDK and Forge Metal 4 doorways.

> Legacy `v0.1.0.0` code lives untouched in `Archive/` (and read-only tag `archive/v0.2.0.0-monolith`) for reference only.

## Architecture (Strict One-Way DAG)

1. **`wine/d3d8_pe/`** — Thin 32-bit (`i386` / WoW64) COM `d3d8.dll` shell over the SDK Wine bridge (`bs_wine_patron_bridge`) and SDK display layer (`bs_wpb_display`). Direct3D 8 is a 32-bit Windows API.
2. **`include/p_d3d8_wire.h`** — Fixed-layout POD wire structs shared between the 32-bit guest DLL and the macOS arm64 host Patron.
3. **`src/`** — Small opaque host managers (RPC router, Temper caps, resource and UMA pools, state, bindings, PSO cache, Anvil draw and present) calling Forge doorways only.
4. **`kit_d3d8/`** — Table-driven C++20 lowering of Direct3D 8 fixed-function and shader model 1.x straight to Blacksmith Smelter AIR (zero `.metal` files).

## How to Use (Audit & Test)

Run zero-tolerance structural audits before tests (checks C/C++ sources, `scripts/*.py`, compiled `.o` symbols, banned files, and version alignment):

```sh
make audit
make test
```

## Box Documentation Rules

Every new public feature or module added in Kinds 2–7 must be documented here (or under `docs/`) with what it does and how to use it in the same commit.

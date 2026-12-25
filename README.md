# Blacksmith Direct3D 8 Patron (`frumplethrall/Blacksmith.d3d8.patron`)

[![Latest Release](https://img.shields.io/github/v/release/frumplethrall/Blacksmith.d3d8.patron?display_name=tag&label=Release)](https://github.com/frumplethrall/Blacksmith.d3d8.patron/releases/latest)

**Blacksmith Direct3D 8 Patron (`d3d8.patron`)** translates legacy 32-bit Windows Direct3D 8.0 and 8.1 titles directly onto [Blacksmith Forge](https://github.com/frumplethrall/Blacksmith.forge)'s Metal 4 pipeline—with no intermediate Vulkan layer and no runtime shader text generation.

The Patron pairs a bundled 32-bit `d3d8.dll` Wine guest bridge with a native Apple Silicon `MH_BUNDLE` host built strictly against the [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk). Fixed-function pipeline states and early shader model programs lower straight into Blacksmith Smelter's binary Metal 4 AIR compiler, while devices, swapchains, resources, and presentation execute directly through Forge's sealed C23 doorways.

- **Capabilities Provided:** `driver.d3d8`, `guest.rpc.d3d8`
- **Dependencies:** Standalone (requires no other Patron)
- **License:** [MIT License](LICENSE)

---

## How It Works

```mermaid
flowchart LR
    Game["32-bit Windows Game\n(Direct3D 8.0 / 8.1)"]
    PE["Bundled d3d8.dll\n(32-bit COM Bridge & Display Hook)"]
    RPC["Batched Wine Patron Bridge\n(32-bit Guest → 64-bit Host)"]
    Host["d3d8.patron Host\n(Caps · Device · Resources · State)"]
    Kit["D3D8 Shader Lowering\n(Fixed-Function & Shader Models → AIR)"]
    Forge["Blacksmith Forge\n(Smelter · Tongs · Anvil · Metal 4)"]

    Game -->|"Direct3D 8 COM"| PE
    PE -->|"Batched RPC"| RPC
    RPC --> Host
    Host --> Kit
    Host --> Forge
    Kit --> Forge
```

- **Guest Bridge (`d3d8.dll`):** Implements the complete 32-bit DirectX 8.0/8.1 COM interfaces (all 97 `IDirect3DDevice8` methods, resources, swapchains, and shader validators) inside the Wine prefix, sending zero-copy uploads and draws across the SDK Wine Patron bridge to the native host.
- **Native Host (`d3d8.patron`):** Owns adapter capability reporting backed by Forge Hardware Tempers, Metal 4 swapchain and resource lifecycles (vertex/index buffers, 2D/Cube/3D textures, legacy & 8-bit paletted pixel conversion, GPU blits, and render targets), Direct3D 8 render-state and state-block tracking, direct lowering of fixed-function and `vs_1_1`/`ps_1_x` shaders into Smelter binary AIR, and Tongs/Anvil Metal 4 rendering (including triangle-fan lowering, user-pointer draws, `ProcessVertices`, and surface patches).
- **Standalone Isolation:** Compiled exclusively against an installed Blacksmith SDK with zero source dependency on `Blacksmith.forge` and zero runtime CRT or C++ standard-library heap dependencies.

---

## Installation & Build

- **Blacksmith App:** Install and update `d3d8.patron` from the **Patrons** tab in [Blacksmith.app](https://github.com/frumplethrall/Blacksmith). Blacksmith verifies the release archive against [`blacksmith-source.json`](blacksmith-source.json) and installs it into `~/Library/Application Support/Blacksmith/Patrons/`.
- **Building from Source:** Requires Apple Silicon macOS, an installed [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk), and `llvm-mingw` for the 32-bit `d3d8.dll` bridge:
  ```sh
  make          # Build d3d8.patron (MH_BUNDLE + bundled i386 d3d8.dll)
  make audit    # Run structural, ABI, symbol, bundle, PE, and codesign audits
  make test     # Run self-tests, live Metal 4 host suites, and 32-bit PE checks
  make install  # Install into ~/Library/Application Support/Blacksmith/Patrons/
  ```

---

## Licensing

- **Blacksmith Direct3D 8 Patron (`frumplethrall/Blacksmith.d3d8.patron`):** [MIT License](LICENSE).

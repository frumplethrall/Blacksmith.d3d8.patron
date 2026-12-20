# Blacksmith Direct3D 8 Patron (`frumplethrall/Blacksmith.d3d8.patron`)

The **Direct3D 8 Patron (`d3d8.patron`)** runs classic **32-bit Direct3D 8** Windows games directly on Apple Silicon **Metal 4** — no Vulkan intermediate layer required. It translates Direct3D 8 fixed-function lighting/texturing, programmable `vs_1_1` / `ps_1_x` shaders, N-patch tessellation, and render states straight onto Blacksmith Forge's Metal 4 doorways, with a bundled 32-bit `i386/d3d8.dll` Wine bridge.

- **Patron Version:** `0.1.0.0` (Minimum Blacksmith SDK: `0.4.0.0`, `sdk_abi = 1`)
- **Provides:** `driver.d3d8`, `guest.rpc.d3d8`
- **Requires:** None (Blacksmith Forge Runtime only — runs standalone without `vk.patron` or `dxvk.patron`)
- **Bundled Wine Payload:** `i386/d3d8.dll` (`wine_override = native`)
- **Category:** Graphics Driver

---

## How `d3d8.patron` Works

```mermaid
flowchart LR
    GAME["Classic 32-bit Direct3D 8 Game\n(i386 Windows .exe)"]
    DLL["Bundled i386/d3d8.dll\n(64 KiB Batch Ring + WoW64 ptr_mask)"]
    ING["Shopkeep Ingress\n(guest.rpc.d3d8)"]
    D3D8["d3d8.patron (MH_BUNDLE)\nAOT FFP AIR · vs_1_1/ps_1_x Shader Kit · State & Draw"]
    FG["Blacksmith Forge Doorways\nshader · pso · frame · resource · display · sync"]
    MTL["Apple Silicon Metal 4\n(Direct Native Execution)"]

    GAME --> DLL
    DLL --> ING
    ING --> D3D8
    D3D8 --> FG
    FG --> MTL
```

- **Direct-to-Metal 4 Path:** Talks straight to Forge's `"forge.resource.v1"`, `"forge.shader.v1"`, `"forge.pso.v1"`, `"forge.frame.v1"`, and `"forge.display.v1"` doorways with AOT-compiled fixed-function Apple AIR shaders and zero runtime MSL.
- **Zero-CRT 32-Bit PE Bridge:** Uses Blacksmith SDK's `bs-patron-winegen` + `bs_wine_patron_bridge.c` so 32-bit WoW64 calls batch into 64 KiB packets with automatic bidirectional `ptr_mask` translation.

---

## Installing (Players)

- **Recommended (1-Click):** Open [Blacksmith](https://github.com/frumplethrall/Blacksmith) → **03 PATRONS** → click **Install** next to **Blacksmith Direct3D 8 Patron**.
- **Manual:** Download `d3d8.patron.zip` from [Releases](https://github.com/frumplethrall/Blacksmith.d3d8.patron/releases), unzip `d3d8.patron`, and drop it into `~/Library/Application Support/Blacksmith/Patrons/`.

---

## Building, Auditing & Testing (Developers)

Built strictly against an installed **[Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk)** (`BLACKSMITH_SDK`, default `~/Library/Application Support/Blacksmith/SDK`) + `llvm-mingw` (`i686-w64-mingw32-gcc`):

```sh
make          # build build/d3d8.patron (MH_BUNDLE + i386 wine/d3d8.dll)
make audit    # verify MH_BUNDLE, 1 export, 0 frameworks, 0 globals, 0 CRT relocs, AOT MTLB, deep codesign
make test     # run Direct3D 8 headless GPU & Wine bridge test suites (MTL_DEBUG_LAYER=1)
make release  # stage verified Release Build/Patrons/d3d8.patron
make install  # install into ~/Library/Application Support/Blacksmith/Patrons/
```

---

## Valid Source & Releases

Ships a verified `blacksmith-source.json` (`kind = "patron"`) stamped with live SHA-256 checksums on every GitHub Release for one-click updates in Blacksmith.

# Assassin's Creed Enhanced

## Introduction

Optional PC graphical enhancements across the supported Assassin's Creed titles. Each game uses its own rendering path and artifact; no universal installer.

| Supported game | Graphics enhancements |
| --- | --- |
| [III Remastered](https://github.com/takagiginjo/AC-Enhanced/tree/ac3-remastered) | Camera and per-object vector motion blur. |
| [IV: Black Flag (original)](https://github.com/takagiginjo/AC-Enhanced/tree/black-flag) | 32-bit native-style blur with adjustable length, intensity and thin-geometry recovery. |
| [Black Flag Resynced](https://github.com/takagiginjo/AC-Enhanced/tree/black-flag-resynced) | Separate camera/object motion-blur gains, fog, adjustable native contact shadows, GTAO, lens controls and RenoDX-based grading. |
| [Unity](https://github.com/takagiginjo/AC-Enhanced/tree/unity-syndicate) | Experimental native DLAA, character-aware blur and lens/colour adjustments. |
| [Syndicate](https://github.com/takagiginjo/AC-Enhanced/tree/unity-syndicate) | DLAA and character-aware vector blur, fog, bloom, vignette, CA and defocus. |
| [Origins](https://github.com/takagiginjo/AC-Enhanced/tree/origins-odyssey) | Adaptive camera/object blur, independent lens defocus and chromatic aberration. |
| [Odyssey](https://github.com/takagiginjo/AC-Enhanced/tree/origins-odyssey) | Adaptive camera/object blur, independent lens defocus and chromatic aberration. |
| [Valhalla](https://github.com/takagiginjo/AC-Enhanced/tree/valhalla) | NVIDIA DLSS replacement of native TAA on supported RTX hardware. |

Features vary by branch and build; successful compilation does not imply in-game validation. Experimental effects may need adjustment or fallback to native rendering.

## How to install

1. Back up your existing mod files and configuration. Close the game.
2. Download the package for your exact game and branch from [Releases](../../releases) or a successful [Actions build](../../actions). Extract the archive; do not install probe/debug artifacts.
3. Install [ReShade 6.8 with full add-on support](https://github.com/crosire/reshade/releases/tag/v6.8.0), where the selected package requires it. Only use add-ons where permitted (offline/single-player recommended).
4. Follow the game's package instructions for the exact directory. Remove previous versions of the same addon; preserve any required companion folders and DLLs. Only install the game-specific binary.
5. Launch and open the ReShade overlay (Home by default). Verify that the mod's panel appears before enabling effects.

An RTX GPU and a compatible separately obtained NVIDIA runtime are required for DLSS/DLAA, where offered; they are not requirements for standalone effects unless the selected build specifically says so.

Black Flag original: use the 32-bit `AC4MotionBlur.addon32` beside `AC4BFSP.exe`. III Remastered, Origins and Odyssey use their game-specific `.addon64` beside the executable. Resynced uses the combined package (both add-ons and `BlackFlagAtmosphere-DXC/`), not the old standalone RenoDX addon. Valhalla requires its own runtime DLL. Keep the native game motion-blur pass enabled where the package requires it.

## Menus and sliders

Vector Motion Blur: shutter, intensity and rejection; 8/16 samples on adaptive versions. Lens/lighting: CA, defocus, vignette and bloom where implemented. Resynced exposes separate GTAO/contact-shadow and color panels. Valhalla has an ACV DLSS panel. Not all menus apply to every title. Start with neutral lens settings and the lower sample preset where offered.

## Acknowledgements

Special thanks to [RenoDX](https://github.com/clshortfuse/renodx) for the Black Flag Resynced color module and to the original Valhalla DLSS project's contributors. The original Valhalla source attribution is preserved on its source branch.

Thanks to [crosire and the ReShade contributors](https://github.com/crosire/reshade) and the maintainers of the underlying SDKs. Custom rendering and testing by the Enhanced project, with AI-assisted development. All upstream credits and license notices remain applicable. Unofficial community mods.


# Assassin's Creed III Remastered — Vector Motion Blur

**Vector Motion Blur** is our cross-game family of centered velocity-based camera and per-object motion blur shaders. Each port retains game-specific velocity decoding and integration. See the [reference library](https://github.com/takagiginjo/Shader-References) for lineage.

> **Status: Stable — tested in-game by the maintainer.** Use the tested build; development snapshots and experimental revisions may require separate validation.

## Downloads

- [Releases](https://github.com/takagiginjo/AC3-Remastered-Motion-Blur/releases) — published packages, when available.
- [Successful GitHub Actions build](https://github.com/takagiginjo/AC3-Remastered-Motion-Blur/actions/runs/46009033336) — artifact `motionblur`. Sign in to GitHub to download the ZIP, then extract it before installation. Workflow success confirms compilation, not independent gameplay validation of that exact binary.
- [ReShade 6.8.0](https://github.com/crosire/reshade/releases/tag/v6.8.0) — use the installer with full add-on support.


A ReShade motion blur add-on for Assassin's Creed III Remastered.

## Installation

Install ReShade with full add-on support for the game and place `00-AC3Remastered-MotionBlur.addon64` beside the game executable. Keep the `00-` prefix for load ordering. Use the maintainer-tested build.

## Configuration

Open the ReShade overlay (Home by default) and locate **Vector Motion Blur**.

| Setting | Description |
| --- | --- |
| Enabled | Turns the effect on or off. |
| Motion blur intensity | Intensity, 0–100%. |
| Overall scale | Multiplier, 10–100%. |
| Maximum blur length | 1–3% of screen height. |
| Keep near things sharp | Near-distance attenuation (0–20 in the overlay). |
| Show motion (debug) | Visualizes motion vectors; leave disabled for normal play. |

## Build from source

The CMake project uses C++17, Windows SDK FXC and ReShade and ImGui headers under `deps/`. The output is `00-AC3Remastered-MotionBlur.addon64`.

### Windows build

Run from the repository root with Visual Studio 2022 and the Windows SDK installed:

```powershell
git clone --depth 1 --branch v6.8.0 https://github.com/crosire/reshade.git deps/reshade
git clone https://github.com/ocornut/imgui.git deps/imgui
git -C deps/imgui checkout 3912b3d9a9c1b3f17431aebafd86d2f40ee6e59c
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Alternatively run the Build workflow in GitHub Actions.

## Troubleshooting

Install only one version of this add-on at a time. If the effect does not appear, confirm ReShade was installed with full add-on support and check `ReShade.log`. Include the game version, GPU, add-on build and relevant logs when reporting issues.

## Unified controls
Vector Motion Blur panel: fixed 32 taps in the custom renderer; existing strength/scale, length, and near-camera protection retain their saved values. Maximum blur length is 1–3% of screen height (native fallback behavior may differ). This revision changes sampling count and UI; compilation and gameplay need validation.

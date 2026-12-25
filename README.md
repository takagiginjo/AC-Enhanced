# Assassin’s Creed Enhanced

PC graphics mods for Assassin’s Creed. **Choose a game below** to open its source branch. These are separate builds, not a single installer. Experimental branches may differ from published packages.

## Supported games and development builds

| Game | Graphics enhancements |
| --- | --- |
| [III Remastered](https://github.com/takagiginjo/AC-Enhanced/tree/ac3-remastered) | Centered camera and per-object blur uses the game’s velocity data. |
| [IV: Black Flag](https://github.com/takagiginjo/AC-Enhanced/tree/black-flag) | The original 32-bit port preserves the native mask and adds live blur length, intensity and thin-geometry recovery. |
| [Black Flag Resynced](https://github.com/takagiginjo/AC-Enhanced/tree/black-flag-resynced) | Adjust tone mapping and lens effects. Experimental ambient occlusion and contact shadows add depth around nearby surfaces. |
| [Unity](https://github.com/takagiginjo/AC-Enhanced/tree/unity-syndicate) | DLAA smooths edges. Vector blur uses character masking, with optional Bleak London grading and lens effects. |
| [Syndicate](https://github.com/takagiginjo/AC-Enhanced/tree/unity-syndicate) | Character-aware motion blur and DLAA, plus controls for fog, bloom, vignette and chromatic aberration. |
| [Origins](https://github.com/takagiginjo/AC-Enhanced/tree/origins-odyssey) | Vector motion blur for camera pans and moving objects, with separate lens defocus and color fringing. |
| [Odyssey](https://github.com/takagiginjo/AC-Enhanced/tree/origins-odyssey) | The shared Origins/Odyssey port combines velocity-based blur with independent defocus and chromatic aberration. |
| [Valhalla](https://github.com/takagiginjo/AC-Enhanced/tree/valhalla) | Replaces native TAA with NVIDIA DLSS on RTX hardware. |

## Choosing a build

Check the selected branch for requirements, then open [Actions](https://github.com/takagiginjo/AC-Enhanced/actions) and match the workflow and branch to your game. A successful run may have a downloadable artifact. Do not mix files from different titles.

**Vector motion blur** uses motion vectors to blur moving objects independently of camera movement. Rejection limits how much neighboring surfaces bleed into each other. Where available, start with **Performance (8 samples)** and compare **Quality (16 samples)** on the same scene.

Black Flag and Black Flag Resynced use different rendering paths. Choose the branch for your edition.

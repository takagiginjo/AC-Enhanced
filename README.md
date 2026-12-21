# Assassin's Creed IV Black Flag — Vector Motion Blur

Modern centered camera and per-object blur for the original 32-bit PC game. Uses native RG8 velocity, preserves the native alpha mask, and provides live intensity, length, samples, motion rejection and thin-geometry recovery. Camera and object motion confirmed in maintainer testing. Missing particle/bird velocities and edge artifacts may remain.

Install AC4MotionBlur.addon32 beside AC4BFSP.exe with ReShade 6.8 full add-on support. Keep the game's native blur pass enabled. Remove the probe for normal gameplay. [Builds](https://github.com/takagiginjo/AC4-BlackFlag-MotionBlur/actions).

The [temporal AA branch](https://github.com/takagiginjo/AC4-BlackFlag-MotionBlur/tree/experiment/temporal-aa) includes an optional experimental companion; v0.6 depth rejection is not yet gameplay-validated. Motion blur does not require it. See the [reference library](https://github.com/takagiginjo/Shader-References) for lineage.

The separate shader probe writes diagnostics under %LOCALAPPDATA%/AC4ShaderProbe/AC4BFSP. Do not publish proprietary captured shader bytecode.

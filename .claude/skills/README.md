# Project skills

Claude Code loads every folder here automatically when it is started inside this repository. Nothing here is installed in a user account or in global settings.

Copied on 31 December 2026, unmodified except for one rename: `image-to-3d-blender` is called `blender-image-to-3d` at its source. Under that name its `bake_maps.py` clashes with the one in `blender-texture-baking` and stops the `blender-core` tool runner. Licence texts are in [`../third-party-licenses`](../third-party-licenses).

| Skills | Source and commit | Licence |
|---|---|---|
| `unreal-mcp`, `create-toolset`, `unreal-skill` | [EpicGames/unreal-engine-skills-for-claude-code-plugin](https://github.com/EpicGames/unreal-engine-skills-for-claude-code-plugin) `0e27bde` | MIT |
| `ue-*` (19) | [quodsoler/unreal-engine-skills](https://github.com/quodsoler/unreal-engine-skills) `f3742d7` | MIT |
| `game-feel`, `physics-tuning`, `audio-design`, `level-design`, `performance-optimization`, `game-ui-ux`, `game-visuals`, `unreal-packaging`, `game-loop`, `prototype-fast` | [gamedev-skills/awesome-gamedev-agent-skills](https://github.com/gamedev-skills/awesome-gamedev-agent-skills) `1963ef1` | Apache-2.0 |
| `blender-*` (15) | [EL4CTEO/blender-skills](https://github.com/EL4CTEO/blender-skills) `b41afe2` | MIT |
| `image-to-3d-blender` | [majidmanzarpour/blender-game-skills](https://github.com/majidmanzarpour/blender-game-skills) `f5a1a73` | MIT |

## Limits to know

- **Unreal version.** The `ue-*` skills were written against UE 5.8 headers. This project is on 5.9, so check a signature in the 5.9 headers before relying on it.
- **Live editor control.** `unreal-mcp` only works while the Unreal Editor is running with the `ModelContextProtocol` and `AllToolsets` plugins enabled and its server started. This repository does not enable them. See `unreal-mcp/references/setup.md`.
- **Blender version.** The EL4CTEO skills state support for Blender 5.2 LTS and 5.3. Older versions may fail.
- **Missing siblings.** Some skills mention others that were left out because this game does not need them (Unity, Godot, networking, character rigging and similar).
- **`game-loop`** sets its own improvement budget (8 passes by default). A limit Hector gives takes priority.

To update, copy the folder again from its source, reread the changes, and update the commit above.

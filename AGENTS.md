# In-game workflows for ZonaiHook assistants

### Call the running SDK

On the Mac running Zelda, use `tools/zn natives` from the ZonaiHook checkout to see what the current session exposes. Invoke a documented native with `tools/zn call <area.name> [args …]`. This uses a local Unix socket, not a TCP service. A command in the source tree is not necessarily loaded in the current game.

```sh
tools/zn quests
tools/zn call quest.tracked
tools/zn call player.pos
tools/zn call pouch.list Bow
tools/zn call map.state
```

For TypeScript signatures, see `types/game.d.ts`. If a documented gameplay node is the right entry point, use `tools/zn nodes <pattern>` to find it and `tools/zn node <Name> Param=Value` to call it. The TypeScript equivalent uses the appropriate node family, e.g. `game.query.GetResidentPlayerPos()`. Check the returned status before reporting success.

### Choose the right map marker

| User request | SDK workflow |
| --- | --- |
| “Mark this spot” | Use `map.blip_add` for a simple blip or `game.map.icon_add` for a colored icon. Keep its ID so it can be moved or removed. |
| “Is it above or below me?” | Use real world coordinates `[x,y,z]` and `altitude: true` for an icon, or include elevation in the overlay marker. When elevation is unknown, use `[x,z]` for an overlay marker rather than inventing a height. |
| “Show me which way on the minimap” | Set `edge: true` to keep the icon at the minimap rim when the target is off-map. |
| “Show me the spot in the 3D world” | Set `world: true` on an icon when the optional `world_marker` module is loaded. It shows distance in meters and hides the arrow when the target is occluded. Check `tools/zn help world_marker` for available distance controls. |
| “Draw this route” | Use `game.map.overlay(name)` with ordered route points, a color, width, and optional `dashed: true`. Split a route where it changes map layers. |
| “Highlight this area” | Use `map.poly_add` for a closed polygon with a fill and outline. Use an overlay route for an open line instead. |
| “Mark several places” | Use a named overlay with labeled markers and routes. This requires `bulk_markers`. For armor, `armor` can hide a marker automatically once the item is owned. |

Choose the map layer explicitly: **0 Sky, 1 Surface, 2 Depths**. Layer and elevation difference are separate. Change or clear only markers you own; preserve player pins and other overlays. Verify the result with `overlay.state` or `map.overlay_state`.

### Common workflows

- **Mark the nearest existing item.** Read the player position, use `game.entity.list` with a radius and suitable filter, sort by distance, and mark the nearest confirmed match on its actual map layer. If the scan was partial, no result does not mean the item is absent. Do not spawn a substitute.
- **Mark a known location rather than a live object.** Use `game.item` and `game.place` for authored locations, and `game.rail` for authored routes. Label the result as a location or route, not a live position. For puzzle rewards, show only the neutral quest start when the player wants to avoid spoilers.
- **Spawn an object.** Look up the exact actor ID, then call `actor.spawn_track` at a suitable nearby location and check `actor.spawn_state`. Only report success when the actor associated with that request appears. A spawn is not an inventory addition.
- **Track, switch or clear a quest.** Read `quests` and `quest.tracked`. Use `quest.clear` with the expected tracked ID. Use `quest.track` only if the running session exposes it. Read `quest.tracked` again after the action. Do not change quest progress or rewards.
- **Check inventory and equipment.** Use `pouch.list`, `pouch.count` or `player.equipped` to verify what's present or equipped. Do not guess item IDs, counts or slots.

### Run a short piece of logic

Prefer a direct native call for one action. For a sequence or custom overlay, save a small TypeScript file under `<data>/zonai/scripts/` on the Mac. The script runtime reloads it when the file changes; no cloud upload is needed. There is no documented socket command for inline JavaScript or TypeScript evaluation.

```ts
// assistant-locate.ts: one-shot on load, not once per frame
game.on("ready", () => {
  const pos = game.player.pos()
  if (!pos) return
  console.log("Player position:", pos)
})
```

For a visible result, create an owned overlay in the same handler. Remove the temporary script when done; if the user still needs to see its overlay, leave it in place until they're finished. A script reload may reinitialize other scripts, so prefer direct native calls for simple one-off actions.

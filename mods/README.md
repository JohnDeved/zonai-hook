# mods: the mods

Each C file here is one mod library: `make` builds `mods/<lib>.c` into `build/mods/<lib>.dylib`, which the loader
loads, reloads and unloads on its own while the game runs (a header here is a part one of them includes, kept apart
for its size). A file holds one or more mods, each a `ZN_MOD(...)`
registration with its switch. What each mod does for the player, and its switches and values:
[docs/using.md](../docs/using.md). Writing one: [docs/c/getting-started.md](../docs/c/getting-started.md)
(`python3 tools/zn.py new mod <name>` adds a file here).

| File | Its switches | What it does |
| --- | --- | --- |
| `freecam.c` | `freecam`, `freecam_map`, `freecam_world` | the free camera: a hook on the look-at camera's update drives the gameplay camera from the controller it takes from the game (key 0, a touchpad tap or the command `freecam`), only while the world runs and no menu or settings panel is up (no take-off then; a menu while it flies gives the controller back once the world has stood a few frames, the camera held till the world runs again); its state in kept memory, so a reload keeps it flying, and it lands before an unload (`ZN_STOP`). Children: the minimap follows the camera (a prefix that returns the camera's place), the world streams in around it (hooks around the streaming call); the field of view: a flight starts from the game's own play view (never `follow_cam`'s degrees or an earlier flight's zoom; a zoom found: the game's default 50 degrees, `PlayerCameraAIParam`'s `Normal`), the take-over one camera update after the toggle, landing puts the game's own back; the surface `freecam` (`flying`) tells the hooks before its own (`follow_cam`) that the field of view is the camera's from the toggle till it has landed |
| `cart_surf.c` | `cart_surf` | no shield wear surfing on carts, sleds and ice: the surf wear ratio the game loads is made 0 for a shield fused with something slippery (two after-hooks) |
| `korok.c` | `korok_map`, `korok_minimap` | every Korok on the map, the found ones checked, and on the minimap too: hooks that steer the game's own found tests and icon loops, and patched words |
| `prompts.c` | `ps_prompts` | PlayStation button prompts as the player's button icon mod draws them (`h->on_prompt`); in only when that mod's font is there |
| `bow.c` | `bow_trigger` | the DualSense's R2 bowstring builds up as Link draws, over a live value's time, instead of at full strength (`h->on_slope`, `h->on_trigger_off`) |
| `durability.c` | `durability` | each weapon's, bow's and shield's durability in the inventory: a gauge in its cell (the panes `tools/gen/durability_ui.py` adds to the cell layout, shown and scaled after each tab's item pass), "left/most" beside its attack in the details (the game's own message, as the cells write their attack); hits left from game data, most from `<data>/zonai/durability.txt` |
| `bow_fuse.c` | `bow_fuse` | a material fused to one bow: its arrows get it free; shown and destroyed in the pouch like a fused shield (its stand-in attachment answered through the SDK's game data fields, the pause menu's tests steered), its cell the bow's icon with the material's in its corner (the game's icon, loaded as a cell loads its item's), its fuses the SDK's pouch tags (kept with the save, followed as the pouch changes) |
| `stowed_gear.c` | `stowed_gear` | the gear on Link's back hidden, the gear in his hands left alone: each frame the weapon, bow and shield slots' actors and their equipment state (script nodes as the gear's actor), sheathed gear faded out (the model's alpha) then its slot made invisible, given back the frame it is drawn; each weapon's scabbard and the bow's quiver follow them (`data/game/sheaths.txt`'s names, found in the player's static equipment; none, or two, and it stays), shield surfing keeps the shield (three surf queries, visible when unsure); a toggle chord of controller buttons through `h->on_pad` (Minus + Plus, remapped in `<data>/zonai/stowed_gear.txt`) |
| `follow_cam.c` | `follow_cam`, `follow_cam_select` | the camera behind Link in four places (close shoulder, close, the game's, far), eased between: a hook where freecam drives the camera (before freecam's) moves the game's eye along its own line to Link and sideways, rays (`QueryPhysicsRayCastEntity`) keeping it off walls; the game's camera back for menus, events, lock-on, aiming and abilities (queries each frame), and eased back while Link climbs (his action `Climb`, `ClimbLadder` or `WaterfallClimbing`; `WallJump`, `WallSlip`, `Clamber`, `DashUp` only keep a climb's, which ends 0.5 s after its last: Player.pack's `AI/Player.scheduler.*` show which follow which); `follow_cam_bow` off: ordinary bow aiming in the shoulder place framed instead (the eye moved forward on the game's own aiming line to the shoulder's distance from Link, the field of view before aiming held through `CONTROLLER_FOV`, the game's own within 1 m of Link: a zoom, first person); holding Select cycles (`h->on_pad` after `stowed_gear`'s, so its Minus + Plus stays), a short Select still the game's |
| `follow_cam.c` | `follow_cam`, `follow_cam_select` | the camera behind Link in four places (close shoulder, close, the game's, far), eased between: a hook where freecam drives the camera (before freecam's) moves the game's eye along its own line to Link and sideways, rays (`QueryPhysicsRayCastEntity`) keeping it off walls; the game's camera back for menus, events, lock-on, aiming and abilities (queries each frame: Link's action in the Main slot, and only when that is ordinary the Sub slot's, for his bow and scope: `docs/game.md`, Link's state), and eased back while Link climbs, glides, shield-surfs or uses an ability (his action `Climb`, `ClimbLadder`, `WaterfallClimbing`, `ParasailGlide`, `Surf` (`AI/Player.scheduler.shieldsurf`'s; a raised shield's are others) in the Main slot, `UseSpecialPower` in the Sub slot; `WallJump`, `WallSlip`, `Clamber`, `DashUp` only keep a climb's, which ends 0.5 s after its last: Player.pack's `AI/Player.scheduler.*` show which follow which); `follow_cam_bow` off: ordinary bow aiming in the shoulder place framed instead (the eye moved forward on the game's own aiming line to the shoulder's distance from Link, the field of view before aiming held through `CONTROLLER_FOV`, the game's own within 1 m of Link: a zoom, first person); holding Select cycles (`h->on_pad` after `stowed_gear`'s, so its Minus + Plus stays), a short Select still the game's; each place's own field of view (`follow_cam_fov.h`) |
| `follow_cam_fov.h` | (`follow_cam.c`'s part) | the right stick in a finished Select hold (up and down the place, left and right its field of view; one step a push, rearmed in the middle, a diagonal waiting) and each place's field of view: degrees on the game's own, a live value each that a push sets through the loader's `value` command (saved as the panel saves it), shown through `CONTROLLER_FOV` in the camera hook (no query) only while the game's own is an ordinary view (40 to 65 degrees: a bow's, a zoom's or the scope's are the game's), eased; nothing written while a place adds none, the game's own put back after; the game's camera (climbing, the paraglider, shield surfing, an ability, events, throws...) takes it back with the place; the bow's hold of the view before aiming (`follow_cam.c`) followed only on top of degrees of ours, else left the bow's alone; while freecam flies (its surface `freecam`) the field of view is freecam's: ours taken out at once with the game's own back, nothing read or written till it has landed, then eased in again |

The SDK (`sdk`) and the scripts library (`scripts`) are libraries too, built from [src/sdk](../src/sdk/README.md) and
[src/scripts](../src/scripts/README.md).

## bow_fuse: how the game does it (1.4.3)

- The pick: the menu's pick is pouch_use(mgr, index, category 5) (main+0x20afab4); while aiming it asks the player's
  EquipmentUser ([[player+0x228]+0x230]) to attach the material, which attaches itself to the nocked arrow; the
  arrow's code checks the pouch (bl pouch_can_remove_by_name, main+0x1d1fdf8) and takes one (bl
  pouch_remove_by_name, main+0x1d1fa58). It gives an unshot arrow's material back when another is picked (bl
  pouch_add, main+0x1d1ffd4) and when the draw ends unused (bl pouch_add, main+0x1c95a2c). equipment_arrow_attachment
  (main+0x4daa94, x0 the user) is hooked to follow the player's nocked arrow (main+0x4dae80 its handle).
- The pouch is game data: Pouch.Bow.Content[i] has Name, Effect, Life only; a sword's and a shield's also have an
  attachment struct (field 0x42a18401: Name, Life, 0xe1754905 its icon captured, 0x559d3210 the icon's number,
  icon/<Category>_%03d.png in <profile>/cache/0/icon). Here the struct getter (main+0x16fac0) answers that field
  for a fused bow with a stand-in entry ({descriptor, index, 1}, its descriptor zeroed so every other getter finds
  no field), and the string and bool getters answer the stand-in's fields (its name; no captured icon). The pause
  menu then takes bows through its fused paths: the details pane and the title let category 1
  through their weapon-or-shield checks (main+0x2114184, main+0x2177088), the item menu's actions take a fused
  bow's to the weapons' case (main+0x217830c, br x10 to main+0x2178310: "Destroy fused material", action 25), and
  destroying (pouch_destroy_attachment, main+0x20ab6c8) a bow's unfuses it. A bow has no "<actor>_BaseName" for
  the fused name's item word (a shield's is "Shield"): its "_Name" is looked up instead (main+0x20d4e40,
  main+0xce22c0).
- A cell's icon: the cell setup (main+0x20932dc) loads a fused item's captured icon (its info +0x29 set: the
  overlay path, icon/<Category>_%03d.png) or the item's own, UI/Tex/Icon/<actor>.bntx (main+0x2108258), both through
  a resource binder: res_load (main+0x214ea8: binder, {path, size}, a load argument {vtable main+0x371ff98, 2, 2, 1,
  tag, path, 0}) and res_get (main+0xa30e24: the resource once loaded; a texture's TextureInfo at +0x38). That
  res_load only finds an icon the game has loaded; any other it refuses at once (status 8), and the cell's frame
  (pause_item_overlay_frame, main+0x21079f0) then loads it in full (res_load_full, main+0x215360: a kind-1 argument
  {vtable, 1, 2, 1, tag, flags, the UI's icon heap +0x30, "" +0x60}) and binds it once loaded (res_loaded
  main+0x288efec, res_bind main+0x217134); res_get answers only a bound binder. The SDK's icon.texture does the same
  on the game's main thread, so a fused material's icon loads before any menu shows it. A fused
  bow's cell keeps the bow's own icon (its fused flag left alone: a captured icon written by a mod never drew), and
  the mod loads the material's icon the same way into a binder of its own and puts it on the cell's P_HeartMark_00
  (a food's heart, hidden for bows; the material's texture block +0x18, its first TextureInfo * at +8), placed and
  sized in the top right corner, and puts the pane's own values back before the cell is set up for anything else.
  The icon's corner sparkle, P_Effect_00, is driven by an animation that keeps it hidden. The layouts' calculation
  (main+0x593090, on other threads) writes a pane's flags back as it read them, so a show made meanwhile can be lost:
  the mod shows its panes again each frame.

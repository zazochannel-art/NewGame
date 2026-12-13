# MOUSE: Life in the House (Rust + Bevy 0.20.1)

Milo, a small mouse, explores a big family house, sneaks past the homeowner and completes missions.
Rust port of the old LOST ISLAND game (the Unreal project in the repo root is untouched). The executable is
still `lost_island` so the existing desktop shortcut keeps working.

## Run
```
cargo run --release
```
Needs Rust >= 1.97.1 (see `rust-toolchain.toml`). `cargo test` runs the logic tests (movement, collision,
camera, sight, settings, meshes).

## Controls
WASD move · Mouse look (click to grab) · Space jump (hold for higher) · Left Shift sprint (noisy) ·
Left Ctrl walk · C crouch (quiet) · Q hide in a hiding spot · run into a tablecloth/towel/cable to climb it (W/S, Space jumps off, C lets go) · E pick up / carry / drop · Tab inventory (1-8 select, F eat, X drop) · Wheel camera zoom · Esc pause + settings (also volume -/+ and music M) ·
F10 graphics quality · F1 hide help.

## Code
| Module | What |
|---|---|
| `world/house.rs` | rooms, detailed kitchen, furniture colliders, hiding spots, climbables (tablecloth, tea towel, TV cable, bed sheet, charger cable), sub-stepped collision |
| `world/materials.rs` | PBR materials with procedural tiling textures (tiles, boards, wood, plaster, stone, fabric) |
| `world/objects.rs` | meshes for the parts; `assets/models/<name>.glb` replaces an object if present |
| `world/mod.rs` | floors, ceiling, garden, sun and room lamps |
| `player/` | Milo: movement (accel, walk/run/sprint/crouch, coyote time, jump buffer, variable jump, landing, climbing hanging things with a grip that runs out), model, procedural animation |
| `camera/` | third-person camera: smoothing, sensitivity, collision |
| `ai/` | the homeowner: `body.rs` jointed body from rounded primitives (glasses, moustache, sweater, jeans, slippers, broom) with procedural walk/run/search/work/swat animation (`assets/models/owner.glb` replaces it), `family.rs` routine + states Idle/Walking/Routine/Suspicious/Investigating/Searching/Chasing/Returning, `perception.rs` sight and hearing (rough guesses only), `navigation.rs` doorways and steering |
| `stealth/` | `noise.rs` noise events muffled by walls, `detection.rs` visibility + on-screen indicator, `hiding.rs` Q in hiding spots |
| `missions/` | `menu.rs` main menu (choose an unlocked mission, best stars; Enter from pause or after winning), `progress.rs` saved progress in `progress.cfg` (unlocked missions, best stars; stars = finished + never chased + within par time); `new_home.rs` first mission "A New Home" (enter, explore 3 kitchen spots, find 3 food, take the cheese, bring it to the nest; stars for no chase and under 5 min), then crumbs, cookie, key; loot, traps, the nest (safe spot), HUD |
| `audio/` | `synth.rs` generates every sound at start-up (WAV in memory, no files): Milo's steps, landing, climbing rustle, the owner's steps/voice/broom (quieter with distance and walls), trap, pickup, eating, caught, mission done, fridge hum + clock, calm and chase music that crossfade. `LI_SOUND_DIR=out cargo test dump_sounds -- --ignored` writes them as .wav |
| `settings.rs` | quality Low/Medium/High/Ultra (Ultra: SSAO + TAA + bloom), `settings.cfg` |
| `ui/` | font, pause menu, prompt and toast messages |
| `items.rs` | item kinds (food, wood, fabric, household), their models and where they lie |
| `interaction/` | focus on the nearest thing in reach, E to pick up (inventory) or carry in the mouth (slows Milo) |
| `inventory/` | 8 stacked slots, Tab panel, eat / drop |
| `survival.rs` | satiety: runs down, food fills it; hungry = no sprint, starving = slower |
| `demo.rs` | `LI_SHOT=out.png LI_SCENE=garden|kitchen|kitchen_wide|milo|items|carry|hide|home|home_done|owner|living|run LI_QUALITY=ultra` screenshots |

## Models
Object names that can be replaced by GLB files: `kitchen_counter`, `wall_cabinets`, `fridge`, `kitchen_table`,
`chair`, `rug`, `table_food`, `bin`, `cardboard_box`, `sofa`, `armchair`, `coffee_table`, `tv_stand`,
`dining_table`, `bed`, `nightstand`, `toy_box`, `dresser`, `bookshelf`, and `milo` for the mouse. Origin at
the bottom centre of the object, metres, Y up. Collision stays the built-in boxes. Also `tv`, and
`item_cheese`, `item_cookie`, `item_key` for the mission pickups.

The furniture in `assets/models/` is from Poly Haven (realistic, CC0, 2k PBR textures packed into the GLBs);
the fridge, bin, TV and the cheese/cookie are from Kenney's Furniture Kit and Food Kit (CC0).
More Poly Haven categories come from the same mirror (repos polyhaven-models-<category>, linked in the sources
dir as `ph_<category>`), and ambientCG scans (zuujis-cc0/ambientcg-models, .obj converted with
`tools/blender_obj_to_glb.py`). Small props get 1k/512 px textures. `trap.glb` replaces the mousetraps (the steel
bar then shows only when one snaps); small props (`Level::prop`) are looks only.

Milo walks on two legs: he is Quaternius' platformer character (CC0, mirror: github.com/trebeljahr/quaternius-showcase,
public/glb/platformer_game_pack/Character.glb) turned into a mouse by `tools/blender_milo_biped.py` (Blender 5.3;
`pip install bpy` works headless): round ears instead of long ones, pink nose, whiskers, a long tail bound to the
hips, fur colours. Its Idle/Walk/Run/Jump clips follow the movement (`player/clips.rs`) and he climbs upright.
`python3 tools/blender_milo_biped.py Character.glb <sources>/blender/milo_biped.glb`, then run the baker.
The earlier four-legged Milo (Quaternius' Rat, `tools/blender_milo_ultra.py`) is in the git history (bcdbc92).
Delete `milo.glb` to get the built-in procedural mouse back.
`tools/bake_models.py` fits them to the game's boxes (scale + bottom-centre origin); to redo it:
`cargo test dump_model_boxes -- --ignored --nocapture | grep ^BOX | python3 tools/bake_models.py <sources> assets/models`
where `<sources>/kenney` is Kenney's 3d folder (mirror: github.com/shorepine/kenney, 3d/furniture and 3d/food) and
`<sources>/polyhaven` is github.com/zuujis-cc0/polyhaven-models-furniture (2k folders).
Delete a GLB to get the built-in shape back.

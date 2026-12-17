# Tile2D — the 2D framework under the mine game

Tile2D is the layer between the Ore rendering framework and the game: a chunked **tile map** with
multiple layers and layer-aware collision, a **font and text engine** with localisation tables, a
strict **configuration reader**, and a **semi-separated channel** (shared memory for a local client,
KCP over UDP for remote ones, one framing and handshake for both).

It was built to carry the mine game in `games/mine` (`docs/GAME_DESIGN.md`). The side-scrolling demo that once proved the
pieces — a platformer world, its snapshots, prediction and art — is **gone**: it was never the target,
and carrying a platformer-shaped simulation and wire format would have pushed the game's own design in
that direction. What is left is what the game actually uses, and it is all tested.

## What is in the box

| Module | What it does | Tested by |
|---|---|---|
| `t2d/core` | types, logging, deterministic RNG (xoshiro256**), 2D math, the **2D camera** (pan, zoom about an anchor, fit, clamp, world↔screen, the cell range a viewport touches), byte streams with varints, the `.ecfg` reader, the dynamic loader, **where the running program is** (so a game can find what travels with it), the **object reader and code tables** (see below), CLI | `test_ecfg`, `test_module`, `test_camera2d`, `test_executable`, `test_code_table` |
| `t2d/sim` | the tile map (chunked, 1..32 layers, collision with layer masks, RLE serialisation, checksum, ASCII authoring), the tileset (what a tile id means for physics, where it lives in an atlas) and the **open world** — an optional facility for Mefemma: unbounded 32×32 chunks in **relative coordinates** around a movable origin, loading/unloading margins, generation, and a **version-2 file-backed chunk store** (in-file hash index with per-slot CRCs, append-only CRC records, corruption reports and game-chosen policy) keyed by **absolute** chunk keys | `test_tilemap`, `test_open_world`, `test_chunk_store` |
| `t2d/text` | the font engine: sfnt/TTC containers, cmaps, TrueType `glyf` **and** CID-keyed CFF outlines, analytic anti-aliased rasterising, UTF-8 layout, language tables | `test_font`, `test_cff`, `test_text` |
| `t2d/net` | the channel: shared-memory rings, KCP over UDP, framing, the session handshake, map chunk transfer | `test_kcp`, `test_protocol` |
| `t2d/save` | the save archive: a versioned `.t2dsave` container (magic, game name and version, chunks with id/version/size/CRC-32) with encode/decode, file helpers and payload reader/writer; **header only**, so a game compiles it into itself | `test_save` |
| `t2d/render` | one batched quad pipeline for tiles, rectangles and text, a glyph atlas, a tile map renderer that draws a bounded `TileMap` (absolute authored cells) or a resident `OpenWorld` (relative space, chunk culling and chunk/tile stats), the procedural bitmap font | `test_render_offscreen`, `test_sprite_projection` |
| `games/mine` | the game: session shell, content registry with per-save id tables, the **packed map grid** and the **world** built on it (layers, plots, the refresh and tick passes), the sandbox, the mod host (manifests, load order, the native ABI), task blocks with stable task ids, the tutorial sub-object (key, build, container, research and dialog detectors, dump_position variables, container probes, read-error `on_error` branches and research probes, the judge delay, retry/branch, the top-left panel with dialog preset texts and a clickable blue NEXT, the TUTS save chunk) — and the **launcher** that runs all of it out of a code table | `test_mine_menu`, `test_registry`, `test_component_runtime`, `test_content_runtime`, `test_mod_runtime`, `test_content_loader`, `test_content_grid`, `test_mine_types`, `test_world`, `test_sandbox`, `test_content_pack`, `test_mod_package`, `test_mine_table`, `test_tasks`, `test_sys_building`, `test_events`, `test_tutorial`, `test_game_save`, `test_research`, `test_research_state`, `test_text_input`, `test_save_library`, `test_save_list` |
| `games/mefemma` | a **second, independent game project**: its own scene stack, DrawList, 2D renderer, assets, input and settings — the framework a game is written on, with no world model and no content of its own (its first-run scene asks once for a save directory and records it in `redirect.ecfg`; the Settings menu saves the language in that save directory's `config.ecfg`; the optional engine open world is shown working by its `openworld` scene: two test tiles, two test chunks, streamed, saved, and placeable at an ultra-far absolute chunk; see below) | `test_draw_list`, `test_scene_stack`, `test_settings`, `test_input`, `test_data_paths`, `test_first_run`, `test_scenes`, `test_open_world_scene` |

## Layout

    include/t2d/core      types, log, deterministic RNG, 2D math, the 2D camera, byte streams, .ecfg, CLI
    include/t2d/sim       tile map (chunked, multi-layer, collision), tileset, open world (relative-coordinate streamed chunks)
    include/t2d/text      font engine (TrueType + CFF), rasterising, UTF-8, language tables
    include/t2d/net       ILink, shared-memory link (mmap + lock-free SPSC rings), KCP, UDP, protocol
    include/t2d/save      the save archive: .t2dsave encode/decode, chunk payload writer/reader, CRC-32
    include/t2d/render    sprite batch, glyph atlas, text renderer, tile map renderer, bitmap font
    games/mine            the sandbox/industrial-automation game: registry, content packs, mod host, map grid, sandbox
    games/mefemma         the second game project: scene stack, DrawList, 2D renderer, assets, settings, example scenes
    tools/codetab         the code table toolchain: source -> compiler -> object -> .codetab
    assets/text           the interface strings (ui.ecfg), looked for beside the executable at run time
    engine.api            the published surface: what a code table may ask the engine for
    packs/                the pack template and the guide; a run also loads the packs beside its executable
    tests                 unit tests and the shader fixture the offscreen render test needs

## Build and test

    cmake --preset mine-debug      # mine: mine-debug, mine-release, mine-asan, mine-tsan
    cmake --build build/mine/debug
    ctest --test-dir build/mine/debug --output-on-failure

    cmake --preset mefemma-debug   # the second game has its own tree: build/mefemma/debug

    tools/verify.sh           # every mine preset at once, plus the engine's own suite
    tools/verify.sh mefemma-debug mefemma-release mefemma-asan mefemma-tsan   # the second game

`tools/verify.sh` verifies the six targets (five mine presets here and the engine's suite next door) **in
parallel** - the build trees are independent, and each target's tests run with `ctest -j` - so a run that
takes about three minutes one at a time finishes in well under one. The job count is split between the
targets (`VERIFY_JOBS=8 tools/verify.sh` to say how many cores to use); logs land in `build/verify/`.

The whole suite is pure CPU work and finishes in about eight seconds (49 suites, measured with `ctest` on
the `mine-debug` preset): the deterministic parts run in milliseconds, and the slowest suite is the CFF
interpreter comparing every glyph of the Noto CJK collections (3.5 s). The `no-renderer` preset builds the tile map, the text engine and the networking
without Vulkan, GLFW or either game — the split that lets a dedicated server exist later.

    tests/test_tilemap            17 cases / 359 checks  chunked storage, tile layers, masks, collision, serialisation, ASCII
    tests/test_open_world         36 cases / 736 checks  relative coordinates and a movable origin: active rebasing, absolute chunk keys for generation/store, margins, edits, resident-only queries, and the near-limit far origin
    tests/test_chunk_store        29 cases / 6200 checks  a single-file chunk store (v2): hash index with per-slot CRCs, corruption isolation, fetch/scan reports, resync, growth/compaction and game-chosen policy
    tests/test_camera2d            7 cases /1986 checks  screen/world mapping, zooming about an anchor, fitting a 512² map, bounding the view
    tests/test_ecfg               29 cases / 180 checks  the configuration format, `__include`, `__not_main`, and the shipped example.ecfg
    tests/test_save               11 cases / 158 checks  the .t2dsave container: chunks, CRC-32, the limits, and two unrelated games sharing it
    tests/test_executable          2 cases /  18 checks  the running program's path, and the directory rule that finds what is beside it
    tests/test_font               10 cases / 101 checks  sfnt containers, cmaps, metrics, TrueType outlines
    tests/test_cff                16 cases / 374 checks  CFF Type 2 outlines, against fontTools as an oracle
    tests/test_text                9 cases / 525 checks  UTF-8, language tables, the line box, the shipped interface strings
    tests/test_module              5 cases /  33 checks  loading a library at run time, symbols, unloading
    tests/test_code_table         33 cases / 333 checks  real compiler output packed into a table, two tables merged, a mod replacing what it was loaded by, and every hazard docs/ABI.md measured
    tests/test_kcp                11 cases / 213 checks  reliability over a lossy link, 1 MiB transfer, wire format
    tests/test_protocol           15 cases /1265 checks  framing, every payload, truncation, the shared-memory rings
    tests/test_sprite_projection   3 cases /  39 checks  the 2D projection, without a GPU
    tests/test_render_offscreen   17 cases / 169 checks  real rendering with pixel readback, text inside its line box, a 512² map culled to the view, and a relative-coordinate open world culled by chunk and by view, including one a million chunks and one at the near-limit absolute origin (skips without a device)
    games/mine/tests/test_mine_menu      12 cases / 274 checks  the start screen as a state machine: the save submenu and its pages, too
    games/mine/tests/test_registry       10 cases / 132 checks  content ids and the per-save name -> id table
    games/mine/tests/test_content_loader  6 cases /  36 checks  .ecfg content file -> registry -> save table
    games/mine/tests/test_content_grid    5 cases / 105 checks  four byte cells, layers allocated on first write, O(1) fill counts
    games/mine/tests/test_component_runtime  12 cases / 211 checks  data-only objects: registry, archetypes, object bytes, active interface tables and overrides
    games/mine/tests/test_content_runtime  12 cases / 425 checks  built-in C component tables: container, click, drag, ticker, preview, drill, task, sys_building, tutorial
    games/mine/tests/test_mod_runtime       6 cases / 110 checks  a real dlopen mod registering a custom component/tile, shared state, save/load, an override and the event-table triggers of mod API v3
    games/mine/tests/test_mine_types     13 cases / 169 checks  plots as data: identity, footprints, the two kinds, runtime definitions, floors and ore
    games/mine/tests/test_world          21 cases / 230 checks  a layer built out of content: plots, footprints, the dice, the two passes, the spatial index, placed blocks
    games/mine/tests/test_layer_rules    28 cases / 912 checks  the story's layers in data: the size, the floor creator, placed blocks (and their tutorial chains), the scatter generator, the depth a HUD shows
    games/mine/tests/test_entities        8 cases / 129 checks  things that are not on a cell: free positions, movement, the cadence, the quadtree a radius query walks
    games/mine/tests/test_drops           7 cases / 151 checks  what lies in a layer and is not updated by it, its `drop::` definer, and the pointer drag
    games/mine/tests/test_drills         10 cases / 136 checks  the entity plot that mines the ore under it: hardness / power, and the drop it throws out
    games/mine/tests/test_tasks          21 cases / 248 checks  the task chain: tasks:: data, stable task ids, deliver and rate steps, windows and holds, and the TASK save chunk
    games/mine/tests/test_sys_building   10 cases / 187 checks  the system building in the middle of a sweep, the completion event, and the target it turns into
    games/mine/tests/test_warehouses      7 cases / 114 checks  the runtime warehouse: container component, click, drag link, and the drag
    games/mine/tests/test_double_click    8 cases /  28 checks  two presses on one cell inside a window: the gesture a selection is made of
    games/mine/tests/test_build_sidebar   4 cases /  63 checks  the build sidebar: categories, picking, where its parts are, the pages
    games/mine/tests/test_building_unlocks  8 cases / 100 checks  which buildings a save has unlocked: the data's defaults, a reload, and the save blob
    games/mine/tests/test_events         14 cases /  87 checks  the game's event table: named events, four trigger shapes, contexts and removal
    games/mine/tests/test_tutorial       106 cases / 2864 checks  the tutorial sub-object: key, build, container, research and dialog detectors, dump_position variables, container probes, on_error read-error branches and research probes, description interpolation, persistence, the judge delay, retry/branch, requirement text, dialog texts and the clickable blue NEXT, the layer listener, the container lookups and the TUTS chunk
    games/mine/tests/test_game_save     22 cases / 388 checks  a mine saved to a .t2dsave and read back: session, world, plots, containers, drops, sweeps, unlocks, research, tasks (by id), tutorials (by id), custom components - all of it or none of it
    games/mine/tests/test_research       15 cases / 172 checks  the technology tree: research:: fields, parents, cycles, depth and layout, visibility, one multi-node tree revealed a level at a time, 1-based layers, and research_researched (named kind, omitted kind, unknown content/kind, non-research content)
    games/mine/tests/test_research_state  5 cases /  35 checks  which nodes a save has studied: the RST1 blob, the name remap and its refusals
    games/mine/tests/test_text_input      7 cases /  81 checks  the save name field: UTF-8 text, the caret, CJK/emoji as one character, the limit, tab as text
    games/mine/tests/test_save_library    8 cases /  92 checks  a directory per save slot, one auto.t2dsave in it, and the names a file system takes (a tab is one)
    games/mine/tests/test_save_list       8 cases /  66 checks  the save list: a row per slot, the recent automatic save under an open one, the selection
    games/mine/tests/test_sandbox        28 cases / 719 checks  the sandbox: map, palette, camera, reload by name, layouts, the playtest pointer
    games/mine/tests/test_content_pack   19 cases / 366 checks  packs: a directory per pack, several files each, headers, order, collisions, art, includes
    games/mine/tests/test_content_search  5 cases /  41 checks  the packs and content directories beside the executable, and a pack and a mod sharing one
    games/mine/tests/test_mod_package     9 cases / 104 checks  mod manifests, dependency order, collisions, a native module
    games/mine/tests/test_content_list    9 cases / 238 checks  the list of sources a load came from, failures included
    games/mine/tests/test_mine_table      3 cases /  17 checks  the game's own registry.cpp packed, merged, run, and overridden by a mod's table

## The tile map

Storage is chunked (32 x 32) and allocated lazily: a 4096 x 4096 map costs one empty vector per chunk
until something is written into that chunk, and chunks belong to a layer, so a layer nothing was
written into costs those headers and nothing else. `allocated_chunks()` says how many chunks really
hold storage — a 512×512×4 map that nobody wrote to reports 0, one written cell reports 1, and filling
a layer with `kEmptyTile` gives them all back (`test_tilemap` asserts exactly that).

* **Layers.** A map holds 1..32 tile layers, each an independent grid of the same size, drawn bottom to
  top. What a layer *means* — ground, ore, structures, logistics — is the game's business; the map only
  numbers them. The constructor takes the layer count and defaults to 1.
* **Layer masks.** Every collision query takes a `LayerMask`: `is_solid`, `is_one_way`, `is_hazard`,
  `overlaps_solid`, `is_on_ground`, `raycast_solid` and `move_aabb`. "Walls and machines block, the ground
  layer does not" is therefore the game's decision, not the map's, and the default (every layer) is
  exactly what a one layer map has always meant. `topmost()` answers "what is on this cell".
* **Collision is exact.** `move_aabb()` moves one axis at a time in sub-steps of at most half a tile,
  snaps the box out of the tiles it hit with single-ulp nudges, and reports what it landed on (solid,
  one-way, ceiling). The invariant "a resolved box never overlaps a solid tile" holds bit for bit, and
  the tests check it against an independent re-implementation of the query.
* **Serialisation** is version 2: magic, flags, size, layer count, tile size, then one RLE run list per
  layer bottom to top. A run never spans two layers, so a layer can be decoded without touching the
  ones around it, and a blob that is truncated, mis-sized, has an impossible layer count or trailing
  bytes is refused rather than half read. The checksum covers the dimensions, the layer count and every
  tile, so two maps that differ only in how many layers they have do not collide.
* **Authoring**: `from_ascii()` builds a one layer map from art, `stamp_ascii()` draws art into one layer of an
  existing map at an offset, and `to_ascii(layer, ...)` dumps one back out. Unknown characters are
  reported with their position and left empty — silently dropping them once cost a demo level its
  entire ground.

## The open world (an optional facility for Mefemma)

A fixed map has edges; `t2d::OpenWorld` (`t2d/sim/open_world.h`) does not. It is **not the mine's map
model**: it is an optional engine facility intended for the Mefemma shell, and ordinary maps —
`TileMap`, the mine's fixed layers — keep their absolute authored cell coordinates and do not use it
at all. What it adds is a streamed tile plane whose gameplay, query and render coordinates are
**relative to a movable origin**, so f32 geometry stays small and precise however far the world
extends.

* **Two coordinate spaces, on purpose.** `ChunkKey` (i64) is the ABSOLUTE chunk identity: generation
  (`ChunkGenerator`, `chunk_seed`, `chunk_rng`), the byte store callbacks and the resident map use it,
  so the same absolute chunk always regenerates the same content and keeps the same store key.
  `ChunkCoord` (i32) and i32 relative cells are what every streaming, query and render call takes;
  `chunks_in`, `update`, `find_chunk`, `ensure_chunk`, `unload_chunk`, `flush(coord)`, `at`, `set`,
  `topmost`, the collision queries, `cell_bounds` and `draw_world` are all relative. `absolute_of` /
  `relative_of` (nullopt outside i32) and `absolute_cell_x/y` convert between the two; the default
  origin is absolute chunk {0, 0}.
* **The origin moves; identity does not.** `set_origin(key)` clamps to ±2^35 absolute chunks and
  returns an `OriginShift` (new − old, in absolute cells); `OriginShift::position_delta(tile_size)`
  is the offset to add to every relative position (`-shift * tile`) so the camera and entities keep
  looking at the same absolute place. `recenter(camera)` is the convenience: the new origin is the
  absolute chunk containing the camera's relative centre. Resident chunks are re-addressed, never
  reloaded — content and dirty flags survive a rebase — and because generation and the store use
  absolute keys, a save key does not change either.
* **Coordinates and storage.** Relative chunk coordinates are floor division by 32 (negative safe), and
  a relative cell's local coordinate is always 0..31. A `WorldChunk` is 32 × 32 cells on 1..32 layers,
  and a chunk blob carries no dimensions — just tiles.
* **Streaming.** `update(view)` (or `update(camera)`) takes a relative view, translates the load and
  keep rings to absolute keys, evicts chunks whose absolute key left the unload ring, then loads the
  missing relative chunks nearest the view centre first (Manhattan distance, ties by y then x). The
  two margins give hysteresis; `max_loaded_chunks` is a soft cap that first gives up clean chunks the
  load does not need and otherwise counts `budget_refusals`. A view outside the practical relative
  range — or touching more than 2^20 chunks — is a no-op.
* **Deterministic generation.** `chunk_seed(seed, key)` is splitmix64-style mixing and
  `chunk_rng(key)` is the generator's stream, both keyed by the ABSOLUTE chunk, so the same (seed,
  chunk) produces the same chunk in any load order, on any platform and under any origin. A generator
  may write through `set()`, `fill()` or the raw `tiles()`; the world clears the dirty flag afterwards,
  so a generated chunk is never saved.
* **Edits and the store.** `set(relative_x, relative_y, id)` makes the chunk resident first and marks
  it dirty. `update()` saves a dirty chunk before evicting it, and a failed save — or a missing
  saver — keeps it resident: an edit is never dropped. `flush()` clears dirty only on success and
  returns true iff nothing is dirty. The store callbacks receive the ABSOLUTE key, so an edit survives
  any rebase; a malformed payload is reported, counted (`restore_failures`) and regenerated.
* **Chunk bytes.** magic `T2DC`, u8 version 1, varint layer count, then per layer RLE runs (varint run
  length > 0, u16 tile id) over the row major 32 × 32 grid; a run never crosses a layer. The format did
  not change with the coordinate model. Bad magic or version, a mismatched layer count, a zero or
  overlong run, truncation and trailing bytes are refused.
* **A file-backed store.** `t2d::ChunkStore` (`t2d/sim/chunk_store.h`, format v2) is the engine's own
  byte store when one file is enough: a CRC-protected double header, a 72-byte-slot open-addressing hash
  index whose halves each carry a CRC, and append-only self-describing CRC records. A lookup hashes the
  absolute key, reads one slot and one record — never a scan; a write appends a record, flips one slot half
  and commits the other header; growth, `compact()` and index recovery share one temp-file rewrite, and
  unfinished tail records are recovered on open. One damaged chunk cannot take the others down: a poisoned
  slot never ends a probe or impersonates a key, `fetch()` tells Ok/Missing/Corrupt apart, `scan()` reports
  the damaged slots/records (resynchronising past a corrupt header), and `compact(policy)` lets the game
  choose Abort or Drop for each corruption. `ChunkStore::loader()`/`saver()` plug straight into
  `world.set_store()`; edits survive reopen and untouched generated chunks are never stored. See
  docs/OPEN_WORLD.md section 7.
* **Resident-only queries.** `at`, `topmost`, `is_solid`, `is_one_way`, `is_hazard`, `overlaps_solid`
  and `overlaps_hazard` take relative cells, read loaded chunks only and never start a load: a missing
  chunk reads empty. Layer masks work exactly as on `TileMap`, and there is no out-of-bounds-solid.
* **Drawing.** `TilemapRenderer::draw_world(batch, world, tileset, relative_view, mask, tint)` walks
  only `world.chunks_in(view, 0)`, skips non-resident chunks (holes, counted as `chunks_culled`) and
  draws each resident chunk's layers bottom to top, only the cells that intersect the view; geometry is
  `OpenWorld::cell_bounds(relative cell)` and the uv comes from `tile_uv_rect()`, exactly as in
  `draw_map()`. No absolute coordinate reaches the batch, so a chunk a million chunks from the absolute
  origin draws exactly like one at the origin. `draw_map()` and its absolute authored cells are
  unchanged. Call `world.update(camera)` first: drawing never loads.
* **Memory.** A tile id is 2 bytes, so one 32 × 32 layer is 2 KiB: the default 2048 chunk cap is about
  4 MiB for a one layer world and 16 MiB for four layers, however far the world extends.
* **Limits.** The relative space is bounded (±2^30 cells, ±2^25 chunks) so f32 stays meaningful; the
  origin is clamped to ±2^35 absolute chunks; a view touching more than 2^20 chunks is refused rather
  than materialised. Single threaded, no global state, no new dependencies.
* **Mefemma.** The shell still ships **no world model**, but its `openworld` scene
  (`--scene openworld [--world-file <path>] [--world-origin <x,y>]`) is the opt-in shown working: two
  test tiles in two test chunks streamed around the camera, a click editing a cell, S/leaving saving
  through `ChunkStore`, and the camera recentring (`C`) so the original chunk is later reloaded by its
  **absolute** key. `--world-origin` moves the content to an absolute chunk (up to
  `{2^35 - 4, -(2^35 - 4)}`); the scene sets the world's origin there before streaming, so the frame is
  identical and only the HUD's origin line changes. That scene's 25 engine symbols are in `engine.api`
  (tier B; `t2d/sim` 23, `t2d/core` 2). Checking the
  mine's table against the same list uncovered six symbols it already needed but the surface had missed
  (the text-input field, `t2d::utf8_*`, `t2d::Rng::next_float`); they are in tier B too, and now both
  game tables report 0 symbols outside the surface.

`test_open_world` pins all of it (36 cases / 736 checks): relative coordinates and the i32 extremes,
origin shift/clamp, a rebase keeping resident content and dirty flags, generation and store keys stable
across rebases, `recenter`, a far absolute origin keeping relative geometry small, plus every
streaming/edit/query rule from the first iteration. The near-limit case
(`near_the_absolute_limit_the_relative_world_streams_edits_and_restores`) puts the origin four chunks
inside the ±2^35 clamp (about ±1.1e12 cells from the default origin, where absolute f32 cannot name a
cell): the relative view, geometry, generation identity by absolute key, an edit through a real
`ChunkStore` and a restore by the far absolute key, and the exact clamp at ±kMaxAbsoluteChunk all still
hold. `test_render_offscreen` (17 cases / 169 checks)
adds the far cases (four `draw_world` and one `draw_map` counter regression), including one whose
absolute origin is a million chunks away and one at the near-limit clamp: both report the near-origin
stats and pixels. `test_chunk_store` (29 cases / 6200 checks)
pins the v2 file store: exact bytes and empty payloads, i64 extreme keys, 2048 chunks across index growth,
space reclaim and idempotent compaction, corrupt payload/record/header handling, one-corrupt-header
fallback, tail recovery, damaged-index rebuild, a real `OpenWorld` edit → flush → reopen → restore round
trip, and corruption isolation: a damaged slot half or record never returns wrong bytes and never hides
other chunks, `fetch()` reports Ok/Missing/Corrupt/NotOpen, `scan()` reports and resynchronises, and the
game's policy decides Abort or Drop for each damaged chunk (then writes a replacement or lets the world
regenerate it). `games/mefemma/tests/test_open_world_scene` (10 cases / 130 checks) is the in-game end of
the same story: it drives the Mefemma scene against a real store file in a temporary directory — both test
chunks generated and drawn through the two atlas uv rectangles, a click cycling A/B/empty, an edit saved
and reopened while unedited cells regenerate, S and leaving saving, an unwritable path reported but
harmless, and a camera that pans away, recentres and comes back so the edited chunk is read back under its
absolute key. Its near-limit case builds the scene with `content_origin = {kMaxAbsoluteChunk - 4,
-(kMaxAbsoluteChunk - 4)}`, edits one tile in each of the two far chunks, saves/reopens with the same
origin, recentres there, and still reads the same absolute edits through the new relative addresses.

## The camera and big maps

The game is a god view (docs/GAME_DESIGN.md §1.11): there is no player character, so the camera *is*
where the player is looking and the pointer is what they act with. Both are framework types, and both
are pure logic, so a picking bug is a test failure in milliseconds rather than something seen on
screen.

* **`t2d::Camera2D`** (`t2d/core/camera2d.h`) owns a viewport, a world position and a zoom in pixels
  per world unit; a tile game uses one world unit per cell, which makes zoom "pixels per cell" and the
  camera's centre a cell coordinate. `screen_of()`/`world_of()` are exact inverses, `zoom_at()` keeps
  the world point under the pointer exactly where it is, `fit()` frames a map (with a margin),
  `clamp_to()` stops a bounded view at the edge of the world and centres a world smaller than the
  viewport, and `visible_cells()` is the half-open cell range a renderer walks — the culling primitive
  a big map needs. It never decides what may be visible: a camera can look past the edge of a map,
  and only the caller knows what to draw there.
* **`mine::ContentGrid`** (`games/mine/include/mine/content_grid.h`) is the map the game is made of:
  32 bits a cell (a 20 bit content id, a 4 bit kind, a "this content is gone" flag), layers allocated
  on first write, and fill counts kept as counters. A 512×512 layer is 1 MiB, a 1024×1024×8 map is
  32 MiB of cells *if every layer is written* — the storage the sandbox used to carry (a name per
  cell) was 37 bytes a cell and a heap allocation for every painted one.
* **Drawing a map that is bigger than the screen** is culling plus, at low zoom, sampling: the
  sandbox walks only `visible_cells()`, and when the visible cells of *all* layers exceed a quad
  budget it draws one quad per block of cells (named by the cell in the middle) instead of one per
  cell. At 0.99 pixels per cell a 512×512 map on a 1280×720 screen is 832×512 visible cells over four
  layers: drawn cell by cell that is 1.7M quads, drawn sampled (one quad per 11×11 cells) it is 14k.

Measured on the real device (Intel Arc Pro 130T/140T, debug build, headless, 1280×720):

| Map | Cells | Storage | Frame |
|---|---|---|---|
| 40×24, 1 layer, scatter | 960 | 3 KiB | ~9 ms |
| 512×512, 4 layers, scatter | 1.05M | 4096 KiB | ~10 ms |
| 1024×1024, 8 layers, scatter | 8.4M | 32768 KiB | ~9 ms |

The frame cost stops following the map size because nothing walks the map: it follows the *screen*.
The framework's own tile path is held to the same rule by
`test_render_offscreen::the_tile_renderer_walks_the_view_and_not_the_map`: a 512×512×4 map and a
128×128×4 map, drawn through the same camera, walk the same 256 cells, the camera's `visible_cells()`
and the renderer's `visible_tiles()` agree cell for cell, and pixels come back lit.
(These are CPU-bound debug numbers with the frame paced to 60 Hz; the ring peak for the 512² case is
682 KiB of the 4 MiB the game asks for.)

## The channel

The framework's other half is the link between a server and its clients. It carries bytes and
sessions, not a game:

| Link | Used for |
|---|---|
| `SharedLink` | two lock-free SPSC rings in one `mmap`: a local client and a server thread in the same process, no sockets |
| `UdpLink` | KCP over a real UDP socket, for a client in another process or on another machine |

Both implement the same `ILink`, so a game's transport choice is one line. On top of them:

* **Framing** is `[u8 type][u16 size][payload]`; a frame whose size does not match, a payload that is
  truncated, and an oversized payload are all refused.
* **The handshake** is `Hello` (protocol version, name, client token) → `Welcome` (assigned player id, tick
  rate, map geometry, echoed token) or `Reject` (with a reason). `PlayerJoined`/`PlayerLeft`, `Ping`/`Pong`,
  `Disconnect` and `ServerStats` complete the vocabulary.
* **Map transfer** chunks the serialised tile map into 8 KiB `MapData` messages right after the handshake,
  so a big map never blocks anything else.
* **KCP** is an ikcp-compatible implementation (24 byte segment header, PUSH/ACK/WASK/WINS) with
  retransmission, fast resend, RTO estimation, congestion control and zero-window probing;
  `test_kcp` drives it over a deliberately lossy, reordering link.

There is deliberately **no input or state message**: how a player moves, what a snapshot contains and
what a command means belong to the game that rides the link. The mine game's own simulation, snapshots
and prediction are M2/M3 work (`docs/GAME_DESIGN.md` §8).

## Text and languages

The engine renders text with its own font engine — no FreeType, no stb_truetype, no new dependency —
and shows it through string tables, so adding a language means adding a table, not touching code.

    ./build/mine/debug/games/mine/mine_game --lang en
    ./build/mine/debug/games/mine/mine_game --lang zh-Hans
    ./build/mine/debug/games/mine/mine_game --lang zh-Hant

![English](games/mine/docs/images/ui_en.png)

![Simplified Chinese](games/mine/docs/images/ui_zh_hans.png)

![Traditional Chinese](games/mine/docs/images/ui_zh_hant.png)

* **Both outline formats**, because the fonts a game needs are split that way: Latin text ships as
  TrueType (`glyf`) and the CJK families ship as **CID keyed CFF**. An engine that only reads
  `glyf` cannot draw Chinese at all on a normal Linux system.
* **Coverage is computed analytically**, not by supersampling: the exact area of every pixel an edge
  covers is integrated, so CJK strokes stay crisp instead of banding at a sampling grid.
* **The face follows the language**: Noto Sans CJK carries ten faces, and Simplified and Traditional
  Chinese really do draw some characters differently (矿/礦, 语/語). `Font::face_names()` reads only
  the name tables, so choosing a face costs no outline parsing.
* **Strings are looked up by id** from `assets/text/ui.ecfg`, with an English fallback and the id
  itself as the last resort. A half translated file fails `test_text` instead of shipping.
* **The pen is the top left corner of the line box**, and the box comes from the fonts (`t2d::line_box()`:
  the tallest face's `hhea` ascent and descent, never shorter than `line_spacing × size`). `measure()`
  returns the box `draw()` fills, so a row's background is that rectangle and a label and the value
  beside it share a baseline — in any mix of scripts. Layout is CPU work in `t2d::text`, so a server
  without a GPU can measure a string; `test_text` checks rasterised ink against the box and
  `test_render_offscreen` checks the pixels that come back.
* Simplified and Traditional are separate tables: converting between them properly needs a character
  mapping table (data the designer can supply), not a runtime guess.

Details, limits and how to add a language: [docs/TEXT.md](docs/TEXT.md).

## Configuration files (.ecfg)

Game content and settings are written in `.ecfg` files. The format is defined by
[example.ecfg](../example.ecfg) in the repository root and implemented by `t2d/core/ecfg.h`:

    number1:0                 integers, floats, true/false
    string1:"aaa"             strings are always quoted
    table1::                  "::" opens a table; nesting is indentation
        subtable::
            num1:1
        array1:[1,1,1]        "[...]" arrays may span lines
    text1:<<                  "<< ... >>" is a raw text block, verbatim until a line with only ">>"
    title

    content

    end
    >>

The reader rejects what it cannot fully trust, with a line and column: a line without `:`, a bare
word where a value belongs (`aaa` is not a string - quote it), a duplicate key, an indentation that
matches no level, an unclosed array, string or text block, an unknown escape, an integer that does not
fit. `test_ecfg` covers the format (12 cases / 128 checks, and it parses the shipped
`example.ecfg` byte for byte).

### From a config file to a save

`mine_core` fills the content registry from such a file: the tables are named after the content kinds
and every key inside one is a piece of content. The fields under a name are the designer's to define;
the engine only needs the names, because a save stores numbers plus the name -> id table it was
written with.

    item::
        <name>::
            <the designer's fields>

`test_content_loader` walks the whole path: config file -> registry -> the table a save stores ->
loading it back with a registry whose ids have moved, resolving every reference by name.

## Content packs and mod packages

Content — definitions *and* logic — can live outside the game, in two forms:

| Form | What it is | Code? |
|---|---|---|
| **Content pack** | **a directory**: any number of `.ecfg` content files, their resources, and an optional `pack.ecfg` header that says who it is | no |
| **Mod package** | the same directory, plus a `mod.ecfg` manifest that lists its content files, and an optional shared library | yes |

Most content only needs the first. The load order is fixed — **the game's own files, then packs, then
mods** — and all three fill the same registry, so the game's ids stay stable and everything else appends.

    packs/base_pack/
        pack.ecfg                    # optional: id, name, version, requires
        items.ecfg                   # content tables, as many files as you like
        art/wall.png                 # resources, named relative to the file that declares them

    ./build/mine/debug/games/mine/mine_game --world story --start 1 --packs packs
    ./build/mine/debug/games/mine/mine_game --world sandbox --start 1 --packs packs/base_pack

![Packs loaded by the game itself](games/mine/docs/images/session_packs_en.png)

A pack that has to *run* something is a mod package instead:

    mods/example_native/
        mod.ecfg                 id, name, version, api, requires, content, native, data
        libexample_native.so     a shared library exporting mine_mod_entry()

    ./build/mine/debug/games/mine/mine_game --world sandbox --start 1 \
        --content games/mine/tests/data/placeholder_content --mods mods

![Content from the game, from packs and from two mods](games/mine/docs/images/sandbox_mods_en.png)

* **Pictures are one of the two fields the engine reads.** A content entry says `image:"art/wall.png"`,
  a path relative to the file that declares it; the loader checks the file is there and is a PNG, decodes
  it with Ore's own decoder and gives **every content entry its own texture** (no atlas, any size, the
  batch is cut by picture), which the sandbox and the world view draw instead of a stand-in colour. The
  other field is `random_reverse`. The art *style* is polygonal, the resource is an ordinary image - no
  vector rendering.
* **Data first.** A pack is a **directory**: any number of `.ecfg` files whose tables are content exactly
  as in the game's own files, the art they name, and an optional `pack.ecfg` whose top level keys are
  metadata (id, name, version, requires) — the same shape a mod's `mod.ecfg` has. `--packs <dir>` takes a
  directory: the directory itself when it is a pack, otherwise every pack directly inside it, so one
  directory is a workspace of packs. Files inside a pack load in path order, packs in directory order and
  then by what they require. A loose `.ecfg` file in a workspace is **reported** — a pack is a directory
  now, and a file that is silently not loaded is content that disappeared. Everything lands in the same
  registry the game's own content does, so ids, saves and the name → id table work the same — and a name
  two sources both declare is **reported, never merged**, with the game's own content always keeping its id.
* **A game finds its own content.** Without any argument, a run looks in the `packs` directory **beside
  its executable** — drop a pack or a mod there and the game loads it wherever you start it from — and
  then in the working directory's own `packs`, which is the workspace a designer develops in. One
  directory holds both kinds: a pack directory, and a directory with a `mod.ecfg` in it, which is **not**
  scanned as a pack (its content files belong to the mod host, which loads them in the order its manifest
  gives — otherwise every name in it would be registered twice and reported as a collision). The game's
  **own content follows the same rule**: the `content` directory beside the executable, falling back to
  the source tree when the game is run out of a build directory, which is what keeps "edit the file, press
  F5" working while a copied game still finds itself. Neither default is a promise: a missing one is
  silent, while an explicit `--packs`/`--mods` that is not there is reported. `t2d/core/executable.h` is
  the framework half, `mine/content_search.h` the game's.
* **Code second, and optional.** A native mod is a shared library that exports one symbol. It compiles
  against `mine/mod_api.h` and **links nothing of the game** — nothing but plain data and function
  pointers crosses the line, and the interface grows by appending fields behind a `struct_size` and a
  version number. A module that was built against another ABI, is missing, or whose `on_load` says no is
  reported and skipped while the game keeps running.
* **What it is for.** In the screenshot above `mod_tier_1_drill`…`mod_tier_3_drill` are not written in any
  data file: the native mod generated them from its own parameter (`data:: tiers:3`). Definitions *and*
  logic, outside the binary.
* **Order is a dependency graph.** `requires` is honoured (a missing or cyclic requirement is refused, not
  guessed at), and the order is deterministic, so ids do not move between runs.
* **What loaded is a screen, not a log line.** The start screen's `CONTENT` row, `F6` in the sandbox and
  `--content-list 1` all open the **content list**: one line per source in load order — including the
  ones that did **not** load, which is the line a designer opens it for — with its version, what it
  contributed, a status of `OK` / `PARTIAL` / `FAILED`, and, opened up, every content entry it
  registered with the id a save would store.

  ![The content list](games/mine/docs/images/content_list_en.png)

  ![One source opened: what it registered](games/mine/docs/images/content_list_fold_en.png)

  ![A pack that does not parse, and the load's own messages](games/mine/docs/images/content_list_broken_en.png)

Guide, ABI and limits: [docs/MODS.md](docs/MODS.md) (§5 is the list). Loading a library is not a sandbox:
a native mod runs with the game's privileges.

### The game's own content

`games/mine/content/` is what the game itself is made of, and it is the first stage of the load order:
it loads with no arguments at all, and `--content` adds to it rather than replacing it. It holds the
game's own content — a **dirt floor** (`floor:: dirt::`, texture `art/floor_dirt.png`), a **stone ore**
(`ore:: stone::`, texture `art/ore_stone.png`), a **stone item** (`item:: stone::`, texture
`art/item_stone.png`: the first thing in the game that is *not* on the map — an item is what a machine
makes, a recipe moves and a demand asks for), a **2×1 task block** (`structure:: task_block::`, texture
`art/task_block.png`: a container with a `task` chain whose deliver steps the block works through — the
plot and its tasks are both built, docs/GAME_DESIGN.md sections 1.51 and 1.52) that the first story layer places at
(52,50) and that **cannot be built** (it declares no `building::`, so it is in no build category and on
no unlock row), and the **first story layer** (`layer:: entrance::`, 100×100, dirt under it, 20 to 35
stone). The task block's `tasks::` in `content/task_blocks.ecfg` bind two **deliver** steps — 10 then
25 stone, with stable ids `deliver_10_stone` and `deliver_25_stone` — and a click on the block
shows the chain's progress (see the task panel below). Its `subobject:: tutorial::` carries the game's
first tutorial chain — `press_b` (press B), `hold_w` (hold W for a second) and `centre_and_zoom` (press C
and =) — shown in a panel at the top left of the world view (docs/GAME_DESIGN.md section 1.59). The task
system has a second step type, **rate**: deliver an item at least at a given speed (items per second)
over a measured window (`window`, one second when it is not written) — the step is done when the last
window's deliveries reach `ceil(rate * window)`, the surplus stays in the container, and the panel shows
the measured rate against the required one (docs/GAME_DESIGN.md section 1.53). A rate step can also ask
for a **hold** (`hold`, seconds, 0 when it is not written): the condition then has to keep holding for
that long, a frame without it resets the count, and the panel adds a third line with the held time
against the required one (section 1.54). The sandbox paints both plots: the palette lists `floor #1 DIRT`
and `ore #1 STONE` (the names the interface uses, docs/TEXT.md), and a cell painted with either draws that texture — an item has no cell to paint, so
it is not in the palette.

    games/mine/content/
        pack.ecfg            id:"mine" name:"Mine"
        floors.ecfg          floor:: dirt::   with image:"art/floor_dirt.png"
        items.ecfg           item:: stone::   with image:"art/item_stone.png"
        ores.ecfg            ore:: stone::    with image:"art/ore_stone.png"
        drills.ecfg          drill:: stone::  base + top, dig_power:1, costs 10 stone (building:: extraction)
        warehouses.ecfg      warehouse:: stone::   capacity:100
        task_blocks.ecfg     structure:: task_block::  2x1, capacity:100, tile_type:"task_block",
                             two deliver tasks with stable ids
        layers.ecfg          layer:: entrance::  100x100, full_flash dirt, scatter stone 20..35,
                             places a stone warehouse and a 2x1 task_block (with its tutorial chain)
        art/floor_dirt.png
        art/item_stone.png
        art/ore_stone.png
        art/drill_stone_drill_base.png
        art/drill_stone_drill_top.png
        art/task_block.png

The ore and the item are both called `stone`, and that is not a clash: ids are handed out **per kind**,
so the stone on the map and the stone you can carry are two entries that never collide.

A few fields are the engine's to read: `image` out of any entry, `random_reverse` out of the kinds that
are drawn on the map (a plot turns itself around; an item is not on the map and has no such field),
`size::` (how many cells a plot covers, 1×1 when it is not written), `tile_type` (which built-in or mod
tile type gives the plot its components) and `capacity` (how much a plot with a container holds).
Everything else in an entry is the designer's. All of them are checked when the content loads: a picture
that is not there, a `random_reverse:1` that is not a boolean, or a footprint outside 1..4096 is
reported rather than quietly ignored. Every source names
its art the same way — relative to the file that declares it — and the atlas is sized to the art that
actually ships, so a 256×256 texture is neither refused nor silently scaled.

### Content logic: `mine::types`

Content has two halves. The **definitions** are data — `.ecfg` tables, ids from the registry. The
**logic** is C++, and it lives in `mine::types`: what a thing *is* and *does* once it is part of a
mine. Nothing in that namespace names a resource, a structure or a machine — what exists is what the
designer's data says exists.

The first type is the **plot** (`types/tile.h`): a fixed thing that occupies cells of one layer — a
floor, an ore vein, a machine. It carries the kind and id a save stores (never a name: the registry
answers that, and content that comes back repairs a plot by name), a **rectangle of cells** whose top
left corner is its anchor, so a 2×2 or 3×3 structure is the same thing as a single cell rather than a
special case, and a **rendering facing**: with `random_reverse` set, the map rolls it once when it is
built — half of them come out mirrored left to right — from the layer's own seeded generator, so the
same mine comes out the same way twice, and what a plot *does* is never mirrored.

Plots are a small inheritance tree, because of how often they have to run: `SceneTile` is scenery and
has **no per-frame path at all** (a dirty flag and `refresh()`, so a frame costs what changed, not
what exists); `EntityTile` **is a scene plot** — it is refreshed the same way when the world around
it changes — **plus** a cadence it owns (`period_seconds()`, 0 meaning every tick), handed the frame's
seconds, carrying the remainder and accounting for a long frame once rather than replaying the ticks it
missed. Since a machine *is* scenery, "does this tick?" is not asked at runtime: the layer keeps what
it ticks in its own list, which is where the saving is.

An **item** (`types/item.h`) is the other half of the content: something the mine *moves* rather than
something that sits in a cell — what a machine makes, what a recipe takes and gives, what a demand asks
for, what the player carries. It is deliberately not a plot: no layer, no footprint, and a cell holds a
plot but never an item. It carries the same identity a plot does (kind + the id the registry handed out,
never a name) plus the one field the engine reads for it, the picture everything that shows an item
draws. `item::` entries are read by their own definer (`types/item_definition.h`) and kept by the load,
so a field the engine cannot read is reported where the file is. Which items *exist* is the designer's
to say, and the game's own content has one (`stone`, `content/items.ecfg`).

An **entity** (`types/entity.h`) is the third thing a layer can hold: not a plot (a plot *is* cells) and
not an item (an item is content that gets carried) — it is a point in a layer that **moves**. Its
position is a pair of floats and **not aligned to the tile grid**: 3.5, 2.25 is a place like any other.
It can be asked to **interact** (both sides of an interaction are asked, and neither has to know what
the other one is), and it is updated while the game runs — **every tick by default**, or on a period it
declares, or never at all (`set_auto_update(false)`, for something driven by a script or a player
action). The cadence is the rule a functional plot already ran on, now shared
(`types/update_cadence.h`): a frame longer than a period runs it once with the whole span in its hand,
because a hitch must not change what the mine produces. Because entities move, the layer indexes them
in a **quadtree** (`mine/quadtree.h`) rather than in the chunk index the plots use — so "what is near
this point" costs what the answer is: ten thousand entities in a 1000×1000 layer, and a radius-20 query
walks 21 nodes and tests **31 entries** instead of ten thousand. Moving tells the layer (an entity knows
the one it is in), so the index cannot go stale. Nothing spawns entities yet — the class and the index
are here, and which entities exist is the designer's to say.

A **drop** (`types/drop.h`) is the first kind of entity that is also content: something lying in the
layer that the layer never updates and the **pointer can drag**. It is declared in a `drop::` table
(its own `image`, and that is the only field the engine reads), it is an entity in every other way —
free position, in the quadtree, identity from the registry — and it is **not a plot**: a plot is cells,
a drop is a point, so it is drawn one cell wide *centred on its position* and lies across the four
cells around it. The drag itself is game logic and not screen code (`mine/pointer_drag.h`): the
nearest draggable thing within 0.75 of a cell is picked up, the offset it was grabbed at is kept so it
does not jump, the move is clamped to the layer, and letting go leaves it there. Measured end to end
over the debug input server: a drop held at (635, 352) and moved +288/+96 pixels ended up
288.1/96.7 pixels away — **9.00 × 3.02 cells** at 32 pixels per cell, exactly the pointer's own
movement. `--layer-drops 1` lays out one of every registered drop so there is something to drag;
**no data places drops yet**, and which things drop what is the designer's to say.

![A drop being dragged: the HUD says what the pointer is holding](games/mine/docs/images/world_drop_drag_en.png)

A **drill** (`types/drill.h`) is the first machine that does something: it is an **entity plot** — a
plot that occupies its cell and runs on a cadence — and what it does is mine the ore **under** it, on a
tile layer below the one it stands on (one plot per cell per layer, so "above" is a higher tile layer).
Two numbers the designer writes decide the rhythm: the ore's `hardness` and the drill's `dig_power`,
and **the period is hardness / dig_power** — 2.00 s for a hardness-2.0 ore under a power-1.0 drill.
Every turn it throws one **drop** of that ore's content out to a neighbouring cell, turning a quarter
each time. Both facts are settled **while the layer is built**, because that is the one moment the
registry (names to ids) and the definitions (the designer's numbers) are both in hand: a drill with no
ore under it, an ore that does not say how hard it is or what it drops, a drill with no power — each is
a **refusal in the build report**, not a machine that quietly does nothing forever. A frame longer than
a period is worth several drops, because a hitch must not change what the mine produces.
`--layer-drills 1` lays one of every registered drill on a cell that has ore. The ore is **not**
consumed: how much a vein holds is the designer's to say.

A **warehouse** (`types/warehouse.h`) is the opposite kind of machine: a **scene plot** that is never
ticked, because nothing about it changes on its own — it does something when something is done to it,
and there are exactly two such things. A **drop dragged onto it** goes into its **container**, and a
**click** opens a panel at the plot's bottom-right corner that says what is inside. It is built out of
three components that are useful on their own (`types/container.h`, `types/drag_into.h`,
`types/click.h`): the container holds kind + id + count with a capacity from the entry and **tells the
caller how much it actually took** (a full one takes nothing, a nearly full one takes what fits), the
draginto takes a dragged drop **whole or not at all** — a refusal changes nothing, which is a rule the
first version of it broke and a test caught — and the click opens on a hit and closes on a click
somewhere else, because one pointer means one thing selected. The drag ends by looking at the cell the
drop was let go in, topmost tile layer first: it goes in and the thing on the ground is gone, or it is
refused and stays where it was put. Measured on the fixture layer: a drop dragged from (642, 372) to a
warehouse at (375, 482) left **no drop pixels on the ground at all** (198 before), the HUD said
`STORED drop #1 chunk`, and clicking the warehouse opened its panel.

What that panel says is **[picture][localized name][count]** per line, with the warehouse's own localized
name as its title (`docs/GAME_DESIGN.md` section 1.28). Content names are the designer's ids — an id is
what a save stores, not a label — so the name shown comes from the interface string table:
`content.name.<kind>.<name>` first, then `content.name.<name>`, then the id itself
(`mine/content_name.h`, `docs/TEXT.md`). The panel is drawn by **two passes** — the words with the
chrome, the pictures with their own textures — and both ask one `warehouse_panel_layout()`, so a row's
picture cannot land beside its name. The game's own warehouse is the designer's:
`warehouse:: stone::`, capacity 100, and the crate they drew themselves.

Guide: [docs/TYPES.md](docs/TYPES.md).

## Code tables: code that can replace the code it was loaded by

A shared library loaded at run time cannot change how the program calls *itself*: those calls were bound
when the program was linked. A **code table** moves that link to start-up. The system compiler still does
the compiling; `codetab` packs what it emitted into one file, and the runtime places the tables in memory,
builds one symbol table out of them, and fills in every relocation **after** the merge — so a mod's
definition of a symbol replaces the game's everywhere, including inside the game's own code and inside
its vtables.

    codetab build <source.cpp>... -o <out.codetab> [--id mine --name Mine --version 1.0 --requires engine@1.0]
                                                   # compiles, links the objects into one program, then packs
    codetab pack  <object.o>...   -o <out.codetab>   # a build system that owns its own flags packs, not builds
    codetab dump  <table.codetab>                    # sections, symbols, relocations, metadata
    codetab api   --surface engine.api <table.codetab>...  # what it asks the engine for, and whether it may
    codetab dumphead <table.codetab> [-o <names.h>]  # what it defines, as an index an editor can read

**The game is one of those tables.** `mine_game` is a launcher: it places `mine.codetab` — which travels
beside it — merges every other table it was given (`--table <path>`, then every `packs/*.codetab` in path
order) and calls the entry symbol `mine_game_main`. The engine stays in the executable: the renderer, the
fonts, the network, the file system, and the runtime that does the merging — which is why the launcher
links the framework with `--whole-archive` and exports its own symbols.

    mine-0.1.0/
        mine_game            the launcher: the engine, and the table runtime
        mine.codetab         the game: 1382 sections, 4 248 symbols, 16 601 relocations / 2.11 MiB (release)
        engine.abi           what the launcher itself was compiled as - the reference a mod is measured against
        engine.api           the published surface, and the version it belongs to
        assets/text/ui.ecfg  the interface strings
        content/  shaders/  packs/

    ./mine_game --headless --frames 2                          # tables: 1 module(s) ... game: Mine, unmodified
    ./mine_game --table mods/demo_mod/mod.codetab ...          # 'mine_game_banner' from 'demo_mod' replaced 'mine'
                                                               #   tables: 2 module(s), 1 override(s) ... Mine, modded

What that buys, measured on real compiler output (`test_code_table`, 33 cases / 333 checks):

* a mod replacing a function the game defined: the game's own call goes to the mod (`use_base()` 11 → **101**),
  and `find_previous()` still reaches the original, so a mod can wrap rather than only replace;
* a mod replacing a **virtual method**: the vtable's entry is a relocation, so the game's virtual call goes
  to the mod too (`machine_output()` 25 → **97**) — no patching, no vtable surgery;
* weak symbols (inline functions, templates, vtables, typeinfo) **coalesce** instead of colliding, which is
  what keeps one C++ program one program. A compiler is allowed to specialize the *same* definition differently
  in each translation unit (GCC does it to libstdc++'s `std::format` sinks at `-O3`: 253 and 744 bytes for one
  function), so `codetab build` links its objects before packing them — one program, one copy, which took the
  game's own table from 845 to 686 sections and left the load with nothing to report. `codetab pack` packs
  objects it did not compile, keeps what it was given, and the load says when two bodies disagree;
* a table calling back into the engine: undefined symbols are resolved from the running program — including
  when the call is more than 2 GiB away, which is what the stub beside the call is for;
* a module that cannot be relocated is reported and skipped, never half loaded;
* **a module built for another engine version is refused, and the rule is about the surface it used**:
  `requires` names an id, or `id@version` for the version it was built against; a module that stays inside
  the published surface (`engine.api`) loads across the whole major version and says nothing, one that
  reaches outside it is held to the same version quietly, one minor either way with a warning, further
  refused — and a different major version is refused whatever it used. The check happens before anything
  of the module is placed.

**The published surface** is `engine.api`: 85 symbols, 40 in tier A (`t2d/core`, `t2d/text` — frozen) and
45 in B (`t2d/render`, `t2d/net`, `ore/*` — provided, and allowed to change). `codetab build|pack --api
engine.api` checks a table **before it is written** — the game's own table is packed that way, and a
symbol outside the surface fails the build where its author can still do something about it —
`codetab api --surface engine.api` checks a table that already exists, and the launcher repeats the check
at load time and names every symbol that is outside. Tier C (the game's own internals, the sandbox, the
mod host) is refused: a mod that wants to change behaviour overrides a symbol of the game's table instead,
which is the point of the merge.

Because the game's own code is in its table, `mine::` is answered inside the merge: the release table asks
the host for **82** engine symbols (all inside the surface — the launcher reports 0 outside) and 92 from
the platform (libc, libstdc++), and defines the other 2 826 itself. `test_mine_table` (3 cases / 17
checks) is the same path in miniature: `mine_core`'s **real `registry.cpp`** is compiled into a table —
not linked into the test — merged, and called; the game's class registers its items (ids 1 and 2,
registering twice changes nothing), the table calls back into the program that loaded it, and a mod table
replaces one of the game's functions (`game_probe()` 110 → **112**).

The demo mod is one function in `games/mine/tests/data/tables/mod_banner.cpp`, packed into
`mods/demo_mod/mod.codetab`, and it is what the run above shows: the game's own call to
`mine_game_banner()` lands in the mod, and the merge report says who replaced what.

### Packaging

Two zips come out of a build, and they are for different people:

    cmake --build build/mine/release --target mine_package   # mine-0.1.0-Release.zip   what a player runs
    cmake --build build/mine/debug   --target builddev       # mine-dev-0.1.0-Debug.zip what a mod author compiles against

The **release package** is the launcher, the game's table, the surface, the interface strings, the game's
own content pack, the shaders and the `packs/` template — stripped, because the debug information is 19.8 MiB
of a 1.23 MiB program and belongs to the build tree, where somebody is actually debugging
(`-DMINE_PACKAGE_DEBUG_SYMBOLS=ON` keeps it for the one case that wants it). The **dev package** is what a
mod is written against: the headers (`ore/`, `t2d/`, `mine/`, generated `config.h` files included),
`engine.api`, the game's own table, the `codetab` binary, the pack template and the documents.

`docs/TABLES.md` is the whole design: the file format, the merge rules, what the runtime does step by step,
the surface and the version rule, the honest limits (x86-64 ELF only, no TLS, no exception unwinding yet,
weak definitions cannot be replaced) and what is next. [`docs/ABI.md`](docs/ABI.md) is the layer under it: twelve measured
ways a name can match while the thing behind it does not (a table's `try`/`catch` never runs, a shifted
vtable slot segfaults, a struct that grew one field reads the wrong element), each with the fix and the
command that proves it.

## The game on top of the framework

`games/mine` is a sandbox/industrial-automation game in progress: a top-down 2D mine of stacked
layers, where every layer generates its own resources and structures and asks the player to deliver
raw materials or products in a specific way before the next layer opens. Its requirements, the
engineering constraints and the list of content the designer still has to supply live in
[docs/GAME_DESIGN.md](docs/GAME_DESIGN.md).

What exists today is the shell and the content debugger, deliberately free of any game content:

    ./build/mine/debug/games/mine/mine_game                      # start screen
    ./build/mine/debug/games/mine/mine_game --world endless --seed 4242 --start 1

![Start screen](games/mine/docs/images/start_screen.png)

![Session screen](games/mine/docs/images/session_screen.png)

* `mine_core` holds the session description, the start screen model, the **content registry** and
  the sandbox model, and depends on nothing but `t2d::core`, so all of it is tested in milliseconds
  without a window or a GPU.
* **Saves store numbers, content is registered by name.** Every save carries the name -> id table it
  was written with, and loading translates the saved ids by name (`ContentRegistry`,
  `ContentTable`, `ContentRemap`). Content the running build no longer has is reported instead of
  being silently remapped onto whichever number took its place - the classic way a save gets
  corrupted. `test_registry` covers it, including that failure spelled out.
* No resource, structure, recipe or machine is hard coded anywhere: those are the designer's data.

The start menu's **START GAME** opens a submenu: **NEW GAME**, **LOAD AUTOSAVE**, **SAVE LIST**, **BACK**.
New Game asks for a save name — CJK and emoji are one character each, backspace/delete/arrows/home/end
edit it, Up/Down walk the Input / Create / Back focus, and Tab inserts a tab while the field has it
(the field draws the tab as a gap); the caret is drawn where the next character goes. Creating it
makes `saves/<name>/auto.t2dsave`, builds the mine and writes it once before play. Load Autosave opens
the newest automatic save of any slot; Save List shows every slot with its latest automatic save under
it (`Right` or `Enter` opens one, `Enter` on the sub row loads it, `Esc` goes back). A game started that
way keeps writing its own slot — and `--save`/`--load` still outrank it. Leaving the mine with `Esc`
saves it first and comes back to this submenu; `Esc` from the main menu still quits.

On Linux the window defaults to Wayland, and text input is the engine's own: GLFW has no Wayland text
input, so Ore speaks `zwp_text_input_v3` itself, which is what lets fcitx5 compose Chinese in the name
field (the committed text arrives like typing, the pre-edit is drawn under the caret). A compositor
without the protocol is a no-op; `--platform x11` falls back to GLFW's X11 path and its XIM.

### The world

A **layer** of the mine is what the game plays on: its own map, its own content, its own dice. It is
built when it is entered — and only the layer being played is held, so a mine of a hundred layers
costs one layer. What it is built *from* is a **layer description** (`LayerSpec`): the shape of the
map and the content that goes in it. That is what a generator produces, the designer's data in story
mode and a derivation from `(seed, index)` in endless mode, and both produce the same thing — so
nothing downstream knows which mode it is.

A story's layers **are data** (`mine/layer_rules.h`): one entry per layer under `layer::`, and the
order they are written in is the mine's order — the same order the registry hands out layer ids in, so
the nth story layer is content id n+1 and a save keeps pointing at it by name. Three tables are the
engine's, and a layer's **creators run in a fixed order** whatever order the file writes them in: the
floor first, the scatters after it.

* `size::` — `width` / `height` 1..4096, `tile_layers` 1..32; anything left out is the session's shape.
* `floor::`, the floor creator, whose one rule today is `full_flash:"<floor name>"`: every cell of
  that tile layer becomes that floor, one plot per cell, so each cell can be replaced on its own and
  `random_reverse` means something.
* `scatter::`, one **scatter generator** per entry: it puts a named piece of content (`kind` +
  `content`) on a tile layer, with the four attributes the designer asked for — `min` / `max` (the
  count bounds), `density` (the average fraction of eligible cells that gets one) and `floor` (only
  cells whose floor is that one are eligible). Eligible = inside the map, nothing on that tile layer
  yet, and the floor restriction met; the count is `density × eligible` worth of coin flips, clamped
  into `[min, max]` and then to what fits — **the map wins over `min`**, and what that cost is said
  out loud (`LayerSpec::problems` → the build report → the screen). Where they land comes from the
  layer's own dice, so the same seed scatters the same way and another seed moves the ore without
  changing how much of it there is.

The world view says which layer the player is on, top left, as `LAYER 1/2` (`层1/2` in Chinese):
counted **from one**, the way a player counts, with the story's own layer count after the slash — and
only the layer alone when nothing says how many there are (an endless mine, or a layer past the end of
the story). The **mode** decides that, not the data (`layer_depth_for`, `mine/layer_rules.h`): only a
story has a total to count to, so an endless mine is not turned into "1/1" by the game's own content
describing a first layer. The line at the bottom is the engine's numbering, from zero, which is what
`--mine-layer` and a bug report use.

Ore is its own kind of thing: `ContentKind::Ore` (appended, so an older save table still reads) and
`mine::types::SingleOre`, a scene plot whose one addition is `is_ore()` — one cell per ore, which is
what makes "this cell has ore" and "this plot is that ore" the same question.

The game's own pack is the worked example: `games/mine/content/layers.ecfg` describes the first layer
(100×100, the game's own dirt under it, 20 to 35 `stone` scattered on tile layer 1) and
`content/ores.ecfg` declares the ore with the picture it is drawn with. The same layer places the
game's own **task block** at (52,50), right of the stone warehouse: a 2×1 `structure:: task_block::`
that binds two deliver tasks in `content/task_blocks.ecfg` (10 then 25 stone). Clicking it opens the
**task panel** at its corner — `TASK 1 / 2` and `STONE 0 / 10` while the first step is open,
`TASK 2 / 2` and `ALL TASKS DONE` once both are done. Items are delivered by dragging a drop onto the
block: what is in its container while a step is open is that step's progress, and a full step's items
are consumed when it completes (docs/GAME_DESIGN.md section 1.52). A **rate** step is measured instead:
the same block's `tasks::` may ask for an item at a speed over a window, and the panel shows the
measured rate against the required one (section 1.53). A pack adds layers **after** the game's own —
that is what the test double under `games/mine/tests/data/story_content/` does. The screenshot/demo
pack under `games/mine/tests/data/task_demo/` also shows a `machine:: task_block::` with `rate:3` over a
`window:5` and `hold:2` on its `rate_progress`, `rate_done` and `rate_hold` layers (10, 15 and 20 stone
placed into it: the condition is unmet, met and then completes, and met while the hold is still
counting).

Placing a building puts a **system building** on the map first: `sys_building` is a built-in plot type that no
content pack defines and no `ContentKind` names - it is sized to its target's footprint and stands on those
cells while the build runs. A sweep is its `SysBuildingData.elapsed` of `seconds`: the layer advances it on
every `tick` (not counted in what `tick` returns), the world view draws the scan line over the **target's**
complete preview below it, and when the sweep ends the layer fires `build.completed` on the **whole game's
event table** (`mine/events.h`, held by the `RuntimeContext` in `ContentPipeline`) and turns the plot into
its target in place - same cells and footprint, the target's ticking and task halves live from then on. Any
object can submit a trigger to that table: a `void()` or a `void(std::string_view info, GridPos position)`
function pointer for a named event (`info` is the target's content name, `position` its anchor cell), and
the same two shapes with a caller-owned context, which is what the mod host bridges C callbacks through. The
world and every layer it plays are handed the one table (`MineWorld::use_events`), so triggers live across
new worlds, loads and layer changes; the screen submits its own trigger once at startup and it logs
`world: built <name> at x,y`. Native mods submit C callbacks through mod API version 3
(`MineModApi::submit_event_trigger` / `submit_event_info_trigger` on `build.completed` /
`kModBuildCompletedEvent`): a `void()` or a `void(const char* info, i32 x, i32 y)` function pointer
submitted from `on_load()`, which the host removes before unloading the library or after an `on_load()` that
refuses the module. Triggers are code, not save state (docs/GAME_DESIGN.md sections 1.57 and 1.58). While it
is going up the system building has no click, drag, container or ticker - it cannot be selected, dropped on or
run - and placing logs `world: building <name> at x,y (<seconds>s)`; an entry whose build time is 0 appears
as its target at once.

The demo pack under `games/mine/tests/data/build_demo/` shows the whole path: a 16x9 `build_showcase` layer
with a stone warehouse at (5,4) holding 10 stone and stone ore at (9,4) - double-click the warehouse, press
`B`, pick the stone drill under extraction and click the ore. The sweep runs for five seconds paid out of
the warehouse; when it ends the log says `world: built stone at 9,4` and the drill sits on the ore.

![A system building going up](games/mine/docs/images/sys_building_progress_en.png)

![The target after the sweep](games/mine/docs/images/sys_building_done_en.png)

**Tutorials.** The task block's `subobject:: tutorial::` (docs/GAME_DESIGN.md section 1.59) is a chain of
small detector scripts. Each tutorial has a stable `id`, a `description`, a detector expression
(`key` with press/hold/down/release, and/or/xor/not over any number of children, nested; persistent
nodes latch once true, temporary ones only look at the current frame), an optional judge delay (after
the root turns true, wait `judge` seconds before deciding — still true advances, now false fails),
and on failure either `retry:true` (reset and try again) or `on_fail:"<id>"` (branch to another
tutorial). The layer ticks the chain once per frame from the keyboard state, and the panel at the top
left of the world view — its position is `ui:: x,y`, a 0–1 screen fraction from the map data —
shows `TUTORIAL current/total`, what the detector asks for (`PRESS B`, `HOLD W FOR 1s`,
`ONLY ONE OF: PRESS A / PRESS D` — the interface never says "xor") and the tutorial's description.
Progress is saved in the `TUTS` chunk and restored by tutorial id; task steps have stable ids too
(`TASK` v3). The game's own story layer ships three tutorials (`press_b`, `hold_w`,
`centre_and_zoom`), and the `tutorial_demo` pack under
`games/mine/tests/data/tutorial_demo/` shows a 16x9 `tutorial_showcase` layer with `warm_up`,
`hold_space` and `choose_one` (`xor` with a 0.6 s judge and retry).

A second leaf kind watches **builds**: `op:"build"` with a required `content` (the built content name)
and an optional `kind` (the content kind — needed when one name means two things, as `drill::stone` and
`warehouse::stone` both do; without it any kind of that name matches). Every layer puts one internal
`build.completed` listener on its event table, collects what finished into a per-frame batch and hands
it to the tutorial system inside `tick_tutorials`; the event still fires before the system building is
replaced by its target, so the layer can name the built kind. A build leaf may write where the block
went into a named variable (`dump_position:"built_at"`); variables belong to the task block, survive
tutorial advances, retries and branches, are saved in **TUTS v2** (version 1 saves still load) and are
restored by name. The UI interpolates `{name}` in the tutorial's localized description with `(x, y)`,
so the second tutorial of the `build_tutorial_demo` pack under
`games/mine/tests/data/build_tutorial_demo/` reads `Drill built at (9, 4). Press C to centre the view.`
after the drill went up on the ore at (9,4). Its first tutorial's requirement is `BUILD STONE` — the
`tutorial.requirement.build` template over the content's display name.

![The tutorial panel on the game's first layer: TUTORIAL 1/3, PRESS B](docs/images/tutorial_press_en.png)

![A build tutorial before the build: TUTORIAL 1/2, BUILD STONE](docs/images/tutorial_build_en.png)

![The same chain after the build: TUTORIAL 2/2, PRESS C, Drill built at (9, 4)](docs/images/tutorial_build_done.png)

A third leaf tracks a **container**: `op:"container"` names a target variable (`target:"crate_at"` —
one declared by a `dump_position` somewhere in the block, possibly in a later tutorial), a `track`
(`"add"` for new stock of an item, `"count"` for the item reaching a count), an `item` (the item
content name, resolved to its ContentId through the registry when the program is attached) and, for
`count`, the `count` itself. A container leaf reads the cell the target variable holds and asks the
layer's probe for the stock of that item in the topmost plot with a container there (plots without a
container do not hide one below); `count` checks the current stock (`>= count`; persistent latches
once true, temporary only while it holds), `add` compares the stock with the leaf's own last look,
taking a fresh baseline on the first look, a new target cell or a reappearing container, so stock
already present never counts as added. The observation memory is transient and is not saved: after a
load an `add` leaf takes a new baseline and a `count` leaf checks the current stock at once (`TUTS`
stays version 2). The requirement reads `ADD STONE TO THE CONTAINER` / `HAVE 5 STONE IN THE
CONTAINER` (`tutorial.requirement.container.add` / `.count` over the item display name), and the
variable now serves both the `{name}` description interpolation and the `target` lookup. The
`container_tutorial_demo` pack under `games/mine/tests/data/container_tutorial_demo/` adds a
buildable `warehouse::crate` and two 16x9 layers — one where dropping a stone into the built crate
completes `add_stone`, one where five stone in it complete `hold_five` — both starting from
`build_crate` (which dumps the crate's position into `crate_at`).

![A container tutorial before the stone is dropped: TUTORIAL 2/2, ADD STONE TO THE CONTAINER, Drop a stone on the crate at (7, 4).](docs/images/tutorial_container_add_en.png)

![The count tutorial before five stone are in: TUTORIAL 2/2, HAVE 5 STONE IN THE CONTAINER, Put 5 stone into the crate at (7, 4).](docs/images/tutorial_container_count_en.png)

A container leaf can also name an **error branch**: optional `on_error:"<tutorial id>"` names another
tutorial of the same block (either direction; not itself; validated after every tutorial is parsed —
`on_error must be a string`, `on_error must not be empty`, `on_error '<id>' must name another
tutorial`, `on_error '<id>' does not name a tutorial`; other operations reject the field as
`field 'on_error' is not allowed in a '<op>' detector`). It is compiled to the target tutorial's
index (`TutorialLeaf.on_error`) and adds no requirement text or interface string. A leaf with a
valid `on_error` target treats any failed read as an error — its `target` variable is unset or not a
Position, the frame has no probe, or the probe reports no container covering the cell (a plot without
one, empty cell, off-map, or a container that is gone); a found container is a normal read even
with `item_id = 0` or stock 0. A read error branches **immediately**: `current` becomes the target
tutorial, the latched bits, judge countdown, elapsed seconds and container observations are cleared,
the variables are kept, and `tick` returns `TutorialTick::ReadError = 5` — the rest of the tree, the
root, the judge and success/failure do not run that frame, the target tutorial starts on the next
tick, and the error wins over the root, the judge and any other and/or/xor/not child. Several
`on_error` leaves branch at the first failing leaf in evaluation order. A persistent container leaf
that already latched still resolves its target and calls the probe every tick when it has a valid
`on_error` (so a vanished container is seen): a true read keeps the latch without comparing stock
or updating the add memory, a failed read branches; without `on_error` a latched leaf stops probing
and a failed read is just false (add memory cleared, no `ReadError`). The layer counts a `ReadError`
as one event and logs `world: tutorial '<from>' read error; branching to '<to>'`; no new listener or
trigger is added, and `TUTS` stays version 2 (a read-error branch is an ordinary change of the
current tutorial, saved by id). The `container_error_tutorial_demo` pack under
`games/mine/tests/data/container_error_tutorial_demo/` adds a buildable `warehouse::crate` and one
16x9 `container_error_showcase` layer: `await_crate` (container count 5, `on_error:"build_crate"`,
its `crate_at` target declared forward by `build_crate`) → `build_crate` (build the crate and dump
`crate_at`) → `hold_five` (container count 5). On the first frame `await_crate` fails to read its
unset target, branches to `build_crate` and the panel already shows `TUTORIAL 2/3` / `BUILD crate`;
after the crate is built at (7,4) the panel reads `TUTORIAL 3/3` / `HAVE 5 STONE IN THE CONTAINER`,
and dragging five stone drops from the drill into it completes `hold_five` (headless input run:
read-error line, `built crate at 7,4`, five `STORED item #1 STONE`, `hold_five` and `all tutorials
completed`). `test_tutorial` had 86 cases / 2142 checks at this step (97 / 2429 once the research detector below is counted); the other counts were unchanged at that step.

![A container tutorial after the read-error branch: TUTORIAL 2/3, BUILD crate, Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell.](docs/images/tutorial_container_error_en.png)

A fourth leaf checks **research**: `op:"research"` takes a required `content` (the research node's
content name) and an optional `kind` (a known kind name; `kind must be a string` / `kind must not be
empty` / `unknown kind '<v>'`, stored canonical lowercase — kind omitted matches any kind with that
name) plus the optional `mode` (default persistent, same as the other leaves); any other field is
`field '<f>' is not allowed in a 'research' detector` — notably there is no `dump_position`, no
variable and no `on_error` (the read-error branch stays container-only), and the unknown op message
lists `key, build, container, research, and, or, xor and not`. The leaf is a state check, not an
event: it asks the app's per-tick `TutorialResearchProbe` (`TutorialInput.research`, filled in the
app's world-screen update and passed through untouched by the layer's `tick_tutorials`) whether the
save has researched that content — the callback calls `research_researched(registry, state, content,
kind)` (`include/mine/research.h`), which reads only the registry and the save's `ResearchState`
(RSCH): empty kind scans every content kind for a researched content of that name, unknown
names/kinds and content without a research node are false, and no `ResearchTree` needs to have been
built, so a loaded save answers before the technology screen was ever opened. A missing probe reads
false and is never a read error; a persistent research leaf that latches stops asking the probe, a
temporary one asks every tick, and judge/retry/on_fail and and/or/xor/not work as for any leaf.
Research done in the technology screen (which pauses the tutorial tick) is seen on the frame Esc
returns to the world. The requirement reads `RESEARCH STONE WAREHOUSE` / `研究石头仓库` / `研究石頭倉庫`
for `kind:"warehouse" content:"stone"` (or `RESEARCH STONE` without a kind, the raw name for an
unknown content) through `tutorial.requirement.research` and the shared content display name
fallback; `mode` and the probe are not shown, and nothing extra is interpolated. The
`research_tutorial_demo` pack under `games/mine/tests/data/research_tutorial_demo/` adds one 16x9
`research_showcase` layer with no new content definitions: a stone warehouse bank holding 50 stone
and a task block with `study_storage` (`op:"research" content:"stone" kind:"warehouse"`) → `press_c`
(key C press). With real input: double-click the warehouse at (470,365), press B, click the TECH
button in the sidebar's top row at (1018,178), press Enter to research the root stone warehouse
(20 stone, RSCH saved), press Esc — the log shows `world: tutorial 'study_storage' completed` on
that frame — press B to close the sidebar and the panel reads `TUTORIAL 2/2` / `PRESS C`, then C
finishes `press_c` and `all tutorials completed`. `test_tutorial` had 97 cases / 2429 checks at
this step (106 / 2864 once the dialog detector below is counted), `test_research` 15/172 and
`test_text` 9/523; `TUTS` stays version 2 (research lives in RSCH).

![A research tutorial before researching: TUTORIAL 1/2, RESEARCH STONE WAREHOUSE, Select the stone warehouse, open TECHNOLOGY and research the stone warehouse.](docs/images/tutorial_research_en.png)

![The research tutorial after researching and returning to the world: TUTORIAL 2/2, PRESS C, Press C to centre the view.](docs/images/tutorial_research_done_en.png)

A fifth leaf is a **dialog**, which is not a task: `op:"dialog"` takes only `texts` (a required
array of 1..16 non-empty strings; `a dialog detector needs texts`, `texts must be an array`,
`texts needs at least one text`, `at most 16 dialog texts are allowed`,
`a dialog text must be a string`, `a dialog text must not be empty`; any other field is
`field '<f>' is not allowed in a 'dialog' detector`) and must be the whole detector of its own
tutorial (nesting or mixing is refused: `a dialog detector must be the whole detector of its tutorial`). A dialog tutorial may omit `description` (a non-dialog tutorial still requires one),
accepts no `judge`/`retry`/`on_fail` (`judge is not allowed in a dialog tutorial` etc.), has no
requirement text (no new requirement key) and shares the eight-leaf budget; the unknown op message
now lists `key, build, container, research, dialog, and, or, xor and not`. Each preset text is a
literal or a string-table id, localized with `locale.text` then interpolated like a description
(`Tutorial::interpolate`). The panel shows the title (accent), the optional description (dim), the
current preset text (body colour) and, on every page including the last, the blue
`tutorial.dialog.next` line (`NEXT` / `下一段` / `下一段`, palette RGB 110,180,255); non-dialog
panels keep the old three-line text layout. Clicking the blue NEXT is the only way to move on:
`handle_world_input` checks the shared `tutorial_panel_layout` hit box (the line's measured box
plus a small margin) before the map and sidebar clicks, calls `dialog_advance()` and consumes that
left press (no selection, drag, placement or map/sidebar click); the same frame's `tick_tutorials`
then either shows the next text or, after the last text was clicked, advances the tutorial
(`world: tutorial '<id>' completed`) and switches the panel at once. A dialog leaf reads as
satisfied only once every preset text is shown; it has no mode, no variables, no read errors and
no `on_error`; its page is transient and is not in `TUTS` (still version 2: a load shows the first
text again); there is no keyboard shortcut for NEXT and no avatar, sound or typewriter animation.
The `dialog_tutorial_demo` pack under `games/mine/tests/data/dialog_tutorial_demo/` adds one 16x9
`dialog_showcase` layer with no new content definitions: a task block at (7,1) with `welcome` (no
description; texts "Welcome to the mine.", "Drag drops onto a warehouse to store them.", "Click
NEXT to continue.") → `press_c` (key C press, "Press C to centre the view."). With real input: the
initial panel is `TUTORIAL 1/2` / `Welcome to the mine.` / blue NEXT; clicking NEXT at (50,147)
shows the second text, then "Click NEXT to continue."; the third click (last page) logs `world:
tutorial 'welcome' completed` on the same frame and the panel becomes `TUTORIAL 2/2` / `PRESS C` /
`Press C to centre the view.`; C logs `world: tutorial 'press_c' completed` and `world: all
tutorials completed`. `test_tutorial` now has 106 cases / 2864 checks and `test_text` 9/525;
`test_content_runtime` stays 12/425.

![A dialog tutorial on its first text: TUTORIAL 1/2, Welcome to the mine., and a blue NEXT.](docs/images/tutorial_dialog_en.png)

![The dialog tutorial after one NEXT click: TUTORIAL 1/2, Drag drops onto a warehouse to store them., and a blue NEXT.](docs/images/tutorial_dialog_second_en.png)

![The tutorial after the last dialog text was clicked: TUTORIAL 2/2, PRESS C, Press C to centre the view.](docs/images/tutorial_dialog_done_en.png)

Everything else under the entry belongs to the designer. A field the engine reads and cannot read is
refused with the file named rather than ignored, and content the registry does not have builds the
layer anyway and says so on screen — once, not once per cell. Endless mode still derives its layers
from `(seed, index)` (its rules are §7.9, not designed yet), so it enters an empty layer — and an
empty layer is a layer: it can be entered, walked, queried and drawn.

What a layer holds is **plots** (`mine::types`): fixed things that occupy cells. Both halves are
needed and they answer different questions — the **grid** says which content sits on every cell in
four bytes, which is what a save, a routing query and a cull walk cheaply; the **plots** are the
objects content turns into, and they are what carries a footprint (a 3×3 is one plot, not nine), a
cadence and a way of drawing itself. A plot is found through a **chunk index** (32×32 cells, the same
chunking the framework's `TileMap` uses), so a query, a placement check and a frame cost what is on
screen rather than what the layer holds.

The two passes are the reason there are two kinds of plot: `refresh()` walks every plot and pays
only for the dirty ones, `tick(dt)` walks the plots that run and nothing else. Which plots those are
is decided once, when they are created — never by asking a plot at runtime.

    ./build/mine/debug/games/mine/mine_game --world-view 1                    # into the mine, layer 0
    ./build/mine/debug/games/mine/mine_game --world endless --world-view 1    # an endless mine: no rules yet, so an empty layer
    ./build/mine/debug/games/mine/mine_game --world-view 1 --grid 64x40 --layer-fill scatter --seed 1
    ./build/mine/debug/games/mine/mine_game --load save.t2dsave             # start in a save, straight into the mine

![The world view: an empty layer, and it says so](games/mine/docs/images/world_empty_en.png)

![The world view: a layer laid out from the registry](games/mine/docs/images/world_scatter_en.png)

`--layer-fill bands|scatter` is the world's debug fill: it names no content, it lays out whatever the
registry holds — a view of the registry, not a rule about the mine, exactly like the sandbox's own
fills. With it, a layer of the game's own dirt floor shows what the plot machinery does: each plot is
drawn over its whole footprint, and half of the ones whose content allows it come out **mirrored**
(`random_reverse`, rolled once when the map is built). `[ ]` walks the mine's layers, `F5` reloads
the content files and rebuilds the layer out of what is now registered.

`F7` writes the whole mine to `save.t2dsave` (`--save <path>` says where) and `F8` reads it back: the
archive holds the session, the content names, the unlocked buildings, every plot with its container,
the drops, the sweeps in progress and the view ([docs/SAVE.md](docs/SAVE.md)). A run can start in one
with `--load <path>`, which opens the world view directly instead of a new mine. Two things a save
deliberately does not hold: the drill's RNG stream (it reseeds from the content and its anchor, so a
reloaded drill's later drops are not promised bit for bit) and the interface's own state - the
selection, the double click, the drop on the pointer, whether the sidebar is open. A game started from
the menu writes its own slot; `--save` and `--load` still outrank that path.

The build sidebar has a **TECH** button beside its close button: it opens the technology tree of a mine - the
categories on the left, the nodes on the right as icon-only previews laid out bottom-up by the program (root at
the bottom, deeper nodes above, each level centred), orthogonal branches only between nodes both of which are
visible, and a node is visible when it is a root, already researched, or one of its parents is; hovering a node
shows its name and research details.
`Up`/`Down` selects, `Left`/`Right` switches category, `Enter` researches, `Esc` goes back, and `W` `A` `S` `D` pans
the view. Researching takes its `research:: cost` out of the selected warehouse (the same box a build price comes
from): in the game's own content the stone warehouse is the root of the `intro` tree, costs 20 stone and is what
unlocks the warehouse as a building. The state is saved in a `RSCH` chunk ([docs/SAVE.md](docs/SAVE.md)).

While a mine is being played it is also written by itself every five minutes (`--autosave-seconds`,
0 turns it off), and once more when the game is left - closing the window keeps the mine that was on
screen. A headless run does neither unless `--save` or `--load` named a file, so a screenshot or a
script cannot overwrite somebody's save.

![Mirrored floor plots: the same picture, turned around](games/mine/docs/images/world_mirror_en.png)

Guide: [docs/RUNTIME.md](docs/RUNTIME.md), [docs/GAME_DESIGN.md](docs/GAME_DESIGN.md) §4 and §8, [docs/TYPES.md](docs/TYPES.md).

### The sandbox

The sandbox is the **content debugger**: one map, no demands, no progression — the palette is
whatever the designer's data registered (the game's own pack, a pack, or a mod). The map has tile
layers, so ground, ore and structures can be painted and inspected separately.

    ./build/mine/debug/games/mine/mine_game --world sandbox --start 1
    ./build/mine/debug/games/mine/mine_game --world sandbox --start 1 \
        --content games/mine/tests/data/placeholder_content --tile-layers 3 --fill-layer all

![Sandbox, three tile layers](games/mine/docs/images/sandbox_layers_en.png)

![Playtest: the layer as the game draws it](games/mine/docs/images/sandbox_playtest_zh_hans.png)

* **The palette is the registry**, printed with the ids the registry handed out (`structure #3`), so a
  designer can see both the names and the numbers a save would store.
* **F5 reloads the content files without restarting**, and every placed cell is re-pointed at its
  content **by name**. Inserting an entry in the middle of a file shifts every id after it; without
  the name table the map would quietly turn one structure into another. Content that disappeared is
  reported and its cells are marked missing — never handed to whatever now holds that number.
* **The layout round trips through the real save path** (ids plus the name → id table), which is how
  the strategy in [docs/GAME_DESIGN.md](docs/GAME_DESIGN.md) §6 got its end to end evidence: 241 cells
  painted under one version of a content file load back as 241 cells under a version that inserted an
  entry in front of them, and as 200 cells plus 41 explicitly missing ones when content is deleted
  (687 → 687 → 575 + 112 across three tile layers). Reloading the file under a painted layer moves
  **123** cell ids in the one layer case and **331** in the three layer one, and loses none of them.
* **No content in the code**: the placeholder names used by the tool's own tests are marked as such in
  `games/mine/tests/data/placeholder_content/`.
* **Press `P` to playtest the layer** (`--playtest 1` starts in it): the same map, the same camera, drawn the way
  the game draws it — every tile layer bottom to top, no dimming, art edge to edge, no grid lines, no labels, no
  panel, no status bar. The input is the game's input (docs/GAME_DESIGN.md §1.11): the camera and the pointer, and
  nothing else. Holding a direction pans, the wheel zooms about the pointer, and the cell under the pointer is
  outlined with one line of HUD naming it. It is not a game mode — nothing simulates, nothing is demanded and a
  click does nothing yet (the action table is content, §7.14) — it is the engine half, and the sandbox's own
  version of the world view (the game's own one is above).
* **Press `F6` for the content list** (the start screen's `CONTENT` row opens the same screen, `--content-list 1`
  starts in it): every source the registry was filled from, one line each, failures included, with the content
  each one registered underneath it.
* **`--input-server <port>` drives the game over a socket.** A window cannot always be typed into — a Wayland
  session decides who owns the keyboard, a nested compositor takes the events first, a headless run has no window
  at all — but the application only ever reads an `InputState`, so the debug server fills that in instead, on
  loopback, through the same calls the window layer makes. One text command per line (`key`, `mouse`, `scroll`,
  `text`, `shot`, `quit`), and `ok` means the frame loop has *applied* it, so a screenshot taken after a reply
  is a screenshot of the result. This is how every screenshot below was taken, including the headless ones.

* **Code tables are merged and run for real.** `test_code_table` (33 cases / 333 checks) reads objects the
  build compiled from `tests/data/tables/`, packs them into tables, merges two tables in memory and calls
  into the result: a mod's definition of a function the game defined takes over the game's own call (11 → 101),
  a mod's definition of a virtual method takes over the game's virtual call (25 → 97), weak vtable/typeinfo
  symbols coalesce, a static constructor runs, `strlen` is answered by the running program, a module
  asking for something nobody defines is reported and refused, and a module built for another engine version
  is refused before it is merged, and a definition a compiler emitted as two different bodies loads with
  every relocation inside the section it patches. One case drives `codetab` itself, so the compiler is in the
  loop.
  `test_mine_table` (3 cases / 17 checks) does the same with **the game's own `registry.cpp`**: it is
  compiled into a table, run, called back into the host, and overridden by a mod table.

Usage, keys and limits: [docs/SANDBOX.md](docs/SANDBOX.md) (§10 is the list and the debug input server).

## A second game project: mefemma

`games/mefemma` is a **separate game project on the same engine**, not another mode of the mine and not a
copy of its shell. It has its own screens, its own architecture and its own name for what a game is made of:

* **scenes** instead of a start/session/sandbox screen set: a stack where only the top scene updates and
  every scene draws, so a pause menu is one more push and a HUD is a scene that draws nothing else;
* a **DrawList** instead of drawing from the application: a scene asks for rectangles, pictures and text,
  and the renderer turns the list into batches (submission order is drawing order);
* **assets** by name — pictures, interface strings and fonts — instead of the mine's content registry, packs
  and per-save id tables;
* no world, no layers, no plots, no content kinds: those are decisions a game makes, and Mefemma's job is
  to leave the room for them ([games/mefemma/docs/FRAMEWORK.md](games/mefemma/docs/FRAMEWORK.md) says where
  each would attach).

It ships the framework, a **first-run save-location prompt** (asks once for a save folder and records the
absolute path in `redirect.ecfg` beside the executable), the **start screen the designer drew** (a wooden sign
from `assets/textures/start_screen.png`), an **internal settings menu** behind its Settings row (a LANGUAGE
row that switches the interface language - endonyms, all three shipped tables - and a BACK row), a camera
playground and the open-world test scene. The start screen's rows are **New Game, Save List, Settings, Mods
and Quit**: New Game, Save List and Mods open a note that says they are not implemented yet; Settings and
Quit are real. The language choice applies to the running game immediately and is saved in the save
directory's `config.ecfg`; the next run starts with it, and the precedence is `--lang` >
`<save dir>/config.ecfg` > the shipped `assets/config/game.ecfg`. F2 saves it too; a missing file falls back
silently, a corrupt one is logged and ignored, and the shipped assets file is never rewritten.
The save directory feeds the open-world store at `<save dir>/mefemma_openworld.t2dk`; an explicit
`--world-file` still wins. It carries no gameplay and no game content: the designer writes those.

    # a fresh build tree asks for a save folder first; --save-path answers it for one run
    ./build/mefemma/debug/games/mefemma/mefemma_game --save-path /tmp/mefemma-saves
    ./build/mefemma/debug/games/mefemma/mefemma_game --lang en --save-path /tmp/mefemma-saves
    ./build/mefemma/debug/games/mefemma/mefemma_game --scene playground --save-path /tmp/mefemma-saves
    ./build/mefemma/debug/games/mefemma/mefemma_game --scene openworld --save-path /tmp/mefemma-saves
    ./build/mefemma/debug/games/mefemma/mefemma_game --headless --frames 4 --size 1280x720 \
        --scene playground --save-path /tmp/mefemma-saves --pointer 900,420 \
        --screenshot out.png          # a scripted screenshot

![Mefemma's first-run prompt: the default save folder is prefilled, Enter confirms, Esc quits](games/mefemma/docs/images/first_run_zh_hans.png)

![Mefemma's start screen](games/mefemma/docs/images/start_zh_hans.png)

![Mefemma's internal settings menu: LANGUAGE shows the endonym, BACK returns](games/mefemma/docs/images/settings_zh_hans.png)

![A row that is not implemented yet](games/mefemma/docs/images/start_new_game_zh_hans.png)

![Mefemma's playground](games/mefemma/docs/images/playground.png)

Like the mine, it arrives as a code table behind a launcher (`mefemma.codetab`, entry
`mefemma_game_main`), and its table reports **0 symbols outside `engine.api`**. Its core has no graphics
dependency at all: the settings, the input state, the draw list, the scene stack, the save-path field,
`redirect.ecfg` and the save directory's `config.ecfg` are tested in milliseconds, and a test drives a scene
with a fake `GameServices` — no window and no GPU. The first-run prompt, the settings menu and the open-world
scene are the worked examples: `test_scenes` (22 cases / 177 checks) drives all of them, `test_first_run`
(13 cases / 150 checks) covers the redirect and config files and the path field, and
`test_open_world_scene` (10 cases / 130 checks) the streamed world against a real `ChunkStore`.

## Verification status

The rows marked **run in this checkout** were repeated after the build trees were split by game; the
others record the last run before the split. No result here is estimated.

| Preset | Result |
|---|---|
| `mine-debug` | 49/49 tests green (run in this checkout) |
| `mine-release` | 49/49 tests green (run in this checkout) |
| `mine-asan` (Address + UB sanitizers) | not re-run after the build trees were split |
| `mine-tsan` (ThreadSanitizer) | not re-run after the build trees were split |
| `no-renderer` | 14/14 tests green (run in this checkout) |
| `mefemma-debug` | 24/24 tests green (run in this checkout) |
| `mefemma-release` | 24/24 tests green (run in this checkout) |
| `mefemma-asan` (Address + UB sanitizers) | 24/24 tests green (run in this checkout) |
| `mefemma-tsan` (ThreadSanitizer) | 24/24 tests green (run in this checkout) |

The two packages are run, not assumed: `mine-0.1.0-Release.zip` and the debug build of the same package
both start from a directory that has nothing but what the zip carries — `tables: 1 module(s) ... 0 error(s)`,
the strings read from `assets/text/ui.ecfg` inside the package, the window, the swapchain, the content
pack — and the demo mod's table changes the game's own answer from `Mine, unmodified` to `Mine, modded`.
The second game's package (`build/mefemma/release/mefemma-0.1.0-Release.zip`) is run the same way: it starts
from an empty directory, finds its assets and the sign, and reports `1 module(s), 0 error(s)`.

Ore itself is a separate tree with its own suite (13/13 in `debug`, `release` and `asan`), which now includes
`test_debug_input`: the debug input server's command parser and a real socket round trip that ends in an
`InputState`.

Hardware: **Intel Arc Pro 130T/140T (Arrow Lake-P), Mesa 26.2.3, Wayland**. The windowed path is
verified by real screenshots, and the offscreen path is what the render test asserts on.

## License

Tile2D is **MIT** ([LICENSE](LICENSE)); codetab is **MIT** ([tools/codetab/LICENSE](tools/codetab/LICENSE)).
The two games' code is under the **Reciprocal MIT** license (MIT with a share-alike condition) and their
game assets are **CC BY-SA 4.0** - see each game's `LICENSE` and `LICENSE-ASSETS`, and the repository-wide
[LICENSING.md](../LICENSING.md).

# Runtime content model

Mine's plots are **data**. A plot's identity, footprint and layer are core fields; everything it can do
comes from **components** stored in one contiguous `ObjectData` block. The implementation lives in
function tables owned by the component **type**, never in the object. There is no `Warehouse`,
`Drill`, `SceneTile` or `EntityTile` class anymore, and no RTTI/concrete cast is needed to reach a
plot's abilities.

## Objects and types

```
Tile
  core fields: kind, id, layer, anchor, footprint, mirrored, definition
  runtime::ObjectData  ->  bytes of the components named by the tile type
  runtime::TileType*   ->  component id list + tile functions

ObjectData
  Archetype*           ->  component offsets, total size
  shared definitions   ->  one per content entry (capacity, image, ...)
  instance bytes       ->  one per plot
```

- **Shared definition**: content-level, read-only values: warehouse capacity, drill power, preview
  parts, building cost/time. One object per content entry; every plot of that content points at it.
- **Instance data**: per-plot state: container slots, click state, ticker phase, drill produced count,
  and a system building's sweep (the kind/id of the plot it will become, the elapsed time and the
  total).
- **Save-shared state**: per-save state shared by all plots of a content (building unlocks, research)
  remains in the save attributes (`UNLK`/`RSCH`), not in a plot.
- **Runtime-only data**: caches and transient values, not serialized.

See `include/mine/runtime/component.h`, `archetype.h`, `object_data.h`, `tile_type.h`.

## Function tables

Every component type carries opaque interface tables (`const void*`) keyed by a stable
`InterfaceId`. The built-in content defines C-compatible tables in
`include/mine/runtime/content/components.h`:

- `ContainerFunctions`: total/room/count/add/take/slots
- `ClickFunctions`: receive/open
- `DragFunctions`: accepts/receive (a parked drag is linked to its container by `link_drag`)
- `TickerFunctions`: advance/period
- `PreviewFunctions`: complete preview parts
- `SysBuildingFunctions`: progress/finished/advance over `SysBuildingData` (the kind and id of the
  target a plot is being built as, and its sweep: `elapsed` of `seconds`; `progress` is clamped to 0..1,
  a build that takes no time is finished from the start)
- `DrillFunctions`: tick/produced
- `TaskFunctions`: count/current/step/advance over `TaskShared` (the chain: up to `kMaxTaskSteps`
  steps, each `type`/`kind`/`id`/`count`, plus a **rate** step's `rate`/`window`/`hold`) and `TaskData`
  (`completed`, a reserved word, the live **held** seconds, and the **live** delivery window: up to
  `kMaxTaskWindowEntries` `TaskDelivery{at, amount}` entries). Two more functions carry that window:
  `window_progress(now)` (how many of the current step's item arrived within the window ending at `now`)
  and `record(kind, id, amount, now)` (a delivery arrived; only a matching rate step keeps one). A hold
  adds `held()` (how long the rate condition has been continuously true) and `tick(now, delta)` (a
  satisfied step's held time grows, an unsatisfied one resets to 0 at once). `advance` clears both the
  window and the held time, so the next step starts measuring from zero. `settle_tasks(ObjectData&,
  f32 now)` is the one place the table runs: deliver counts the container; a rate step with a hold asks
  `held() >= hold`, one without asks `window_progress(now) >= count`; both consume exactly what the step
  asks for (docs/GAME_DESIGN.md sections 1.52–1.55). `MineLayer::clock_seconds()` is the `now`:
  `tick(dt)` advances it (negative spans clamped) without counting as a plot's turn. The layer keeps a
  list of task plots and, every tick, hands each one `tick(dt)` and then settles it — again without
  counting them in what `tick()` returns, because a task block is scenery. The window and the held time
  travel in the TASK chunk (introduced in version 2; version 3 adds the current step's stable id) as
  **remaining seconds** + amount per delivery (docs/SAVE.md,
  docs/GAME_DESIGN.md section 1.55): the save is written at `layer.clock_seconds()`, but the load's clock
  starts at 0, so `remaining` keeps its exact life and no clock is stored. A load restores the container
  first, then the task counts and live state, then settles every task plot - a save taken with the hold
  just satisfied completes on load, consuming its items as it would have in play.

- `TutorialFunctions`: count/current/latched/judging/judge_elapsed/elapsed_of/tick/restore,
  variable_get/variable_set, dialog_page and dialog_advance over `TutorialProgram` / `TutorialData` (`current` u32, `latched` u32,
  `judging` u32, `reserved` u32, `judge_elapsed` f32, `elapsed[8]` f32, `variables[8]` of
  `TutorialValue{u32 kind, i32 x, i32 y}` - `kTutorialValueNone = 0` / `kTutorialValuePosition = 1` -
  and `container[8]` of `TutorialContainerSeen{i32 x, i32 y, u32 count, u32 valid}`, the per-leaf
  observation memory of `track:"add"` (transient, not saved: `restore` and `reset_state` clear it),
  and `dialog[8]` u32 per-leaf dialog pages (0-based; equal to the leaf's text count once every
  preset text has been shown; transient, not saved: `restore` and `reset_state` clear it;
  `dialog_page` clamps it to the text count and `dialog_advance` increments it while below it, 0
  for a non-dialog leaf);
  bounds `kMaxTutorialSteps = 16`, `kMaxTutorialLeaves = 8`, `kMaxTutorialDetectors = 16`,
  `kMaxTutorialDepth = 8`, `kMaxTutorialIdBytes = 128`, `kMaxTutorialVariables = 8`,
  `kMaxTutorialVariableNameBytes = 32`, `kMaxTutorialDialogTexts = 16`). `variable_get(program, data, index, out)` returns the value's
  kind (None for an out-of-range or unset slot and zeroes `out`); `variable_set` ignores an
  out-of-range slot and stores an unknown kind as None. Registered as `kTutorialComponent` with
  `kTutorialInterface`; the implementation is `src/tutorial.cpp`. Parsing/compiling and the read-only
  view live in `include/mine/types/tutorial.h` (`read_tutorial_rule`, `build_tutorial_program(rule,
  registry = nullptr)`, `tutorial_requirement_text`, `tutorial_variable_name_valid`, `Tutorial`); a
  container detector also accepts the optional `on_error` tutorial id (`TutorialDetector.on_error`,
  non-empty string; a non-string is `on_error must be a string` and an empty one `on_error must not
  be empty`; validated after every tutorial is parsed against the block's other ids: itself is
  `on_error '<id>' must name another tutorial`, an unknown id `on_error '<id>' does not name a
  tutorial`; any other operator written with the field fails as `field 'on_error' is not allowed in
  a '<op>' detector`). The compiler resolves it to the target tutorial's index in
  `TutorialLeaf.on_error` (`kNoTutorial` when absent, or for a hand-built rule that names nothing or
  itself), forwards or backwards; `on_error` never changes the requirement text. A research leaf
  (`op:"research"`, `TutorialOp::Research = 8`) accepts only `op`/`mode`/`content`/`kind` (`content`
  required non-empty: `a research detector needs content`, `content must be a string`, `content must
  not be empty`; `kind` optional known kind name: `kind must be a string`, `kind must not be empty`,
  `unknown kind '<v>'`, stored canonical lowercase; any other field `field '<f>' is not allowed in a
  'research' detector`; it shares the 8-leaf budget, adds no variable and has no `on_error`; the
  unknown op message lists `key, build, container, research, dialog, and, or, xor and not`). It
  compiles to `TutorialLeaf.op = Research` with `content`/`kind`. A dialog leaf (`op:"dialog"`,
  `TutorialOp::Dialog = 9`) accepts only `op`/`texts`: `texts` is a required array of 1..16
  non-empty strings (`a dialog detector needs texts`, `texts must be an array`, `texts needs at
  least one text`, `at most 16 dialog texts are allowed`, `a dialog text must be a string`, `a
  dialog text must not be empty`; any other field `field '<f>' is not allowed in a 'dialog'
  detector`); it has no `mode`, no variables and no `on_error`. A dialog leaf must be the whole
  detector of its own tutorial (`a dialog detector must be the whole detector of its tutorial`);
  such a tutorial may omit `description` (non-dialog tutorials still need it) and must not write
  `judge`/`retry`/`on_fail` (`judge is not allowed in a dialog tutorial` etc.). It shares the
  8-leaf budget and has no requirement text; it compiles to `TutorialLeaf.op = Dialog` with
  `texts`. And
  the frame's key state and build events are `include/mine/types/tutorial_input.h` (`TutorialKey`
  mirrors `ore::Key`'s GLFW codes; `TutorialInput{down,pressed,released}` is one byte per key, plus
  `builds`/`build_count` pointing at the tick's `TutorialBuildEvent{content, kind, x, y}` records,
  `containers` pointing at one `TutorialContainerProbe{void* context; bool (*count)(context, x, y,
  item, out_count);}` and `research` pointing at one `TutorialResearchProbe{void* context; bool
  (*researched)(context, string_view content, string_view kind);}` (null means nothing is researched);
  one `static_assert` per supported key in `src/app.cpp` checks the two enums agree). `tick` evaluates the detector expression (key leaves with press/hold/down/release, `Build`
  leaves matched against the tick's build events - content, optional kind, optional dump_position
  variable - `Container` leaves (`TutorialOp::Container = 7`, `TutorialTrack{Add = 1, Count = 2}`)
  resolved through the variable their `target` names: only a Position variable resolves, then the
  probe reports the stock of the leaf's item id (`item_id` resolved through the registry at compile
  time; 0 when unknown or compiled without one) at that cell; `Count` compares `stock >= count`,
  `Add` compares the stock with the leaf's observation memory and takes a fresh baseline on the first
  valid look / target change / reappearing container - a container leaf with a valid resolved
  `on_error` target (`leaf->on_error < steps.size()`) turns any read failure into `ReadError` and
  branches at once: an unresolved target (unset, non-Position, or out-of-range slot), a missing probe
  (`containers == nullptr` or a null `count`), or a probe `false` (no container covers the cell -
  absent, off-map, or gone); `found=true` is never an error even with `item_id = 0` or stock 0.
  The branch sets `current = leaf->on_error`, runs `reset_state` (clears latched, judging,
  judge_elapsed, elapsed and the container observations; the variables are kept) and returns
  `ReadError` immediately: the remaining nodes, the root, the judge and success/failure do not run
  this tick, and the target tutorial is evaluated from the next tick (still at most one advance or
  branch per call). A read error wins over the root, the judge and other and/or/xor/not children;
  with several on_error leaves the first failing leaf in evaluation order (post-order nodes, leaves
  left to right) branches. A persistent container leaf that already latched still resolves its
  target and calls the probe every tick when it has a valid `on_error` (so a vanished container is
  seen): a `true` read keeps it latched without comparing stock or updating the add memory, a read
  failure branches; without `on_error` a latched leaf still stops probing, and a read failure is
  just `false` with the add memory cleared (no `ReadError`). `Research` leaves (`TutorialOp::Research
  = 8`): a persistent leaf that already latched is true without asking the probe; otherwise the
  app's research probe decides (`researched(context, leaf->content, leaf->kind)`; a null input, null
  table or null callback reads as `false` - never a read error, never a branch, and the leaf has no
  `on_error`); the uniform latch rules make a persistent leaf latch on its first true read and a
  temporary leaf re-ask every tick, with judge/retry/on_fail and and/or/xor/not as for any leaf.
  `Dialog` leaves (`TutorialOp::Dialog = 9`): `computed = data->dialog[leaf] >= leaf.texts.size()`
  - true only once every preset text has been shown; the tick never advances the page (the app's
  NEXT click calls `dialog_advance`), and a dialog tutorial has no judge/retry/on_fail, so a true
  root advances at once and `reset_state` clears the page; no read error, no `on_error`, no `mode`.
  Dialog leaves have no latch; container and research leaves have persistent
  latches versus temporary per-frame nodes, multi-child and/or/xor - xor is
  exactly one - and not, nested), runs the judge delay (a true root starts `judging` without counting
  that frame's dt; once `judge_elapsed >= judge` a still-true root advances and a now-false one fails),
  and returns a `TutorialTick` (None/Advanced/Retried/Branched/Failed/ReadError; `TutorialTick::ReadError
  = 5`; `Tutorial::tick` maps any outcome up to `ReadError` and anything else to None); at most one
  advance or branch
  per call. `TutorialProgram` also carries `variables` (the dump_position names, first-seen order;
  a container leaf's `target` may name one a later tutorial declares), and the `Tutorial` view adds
  `variable_count/variable_name/variable/find_variable/set_variable/interpolate` (descriptions only),
  plus `dialog()/dialog_texts()/dialog_text(i)/dialog_page()/dialog_advance()` for the current
  dialog tutorial (false/0/empty for any other tutorial or an invalid view).
  The requirement text covers both container tracks (`tutorial.requirement.container.add` `ADD {} TO
  THE CONTAINER` and `tutorial.requirement.container.count` `HAVE {} {} IN THE CONTAINER` over the
  item display name `content.name.item.<item>` -> `content.name.<item>` -> the name as written);
  `on_error` adds no string and does not change the requirement. A research leaf reads
  `tutorial.requirement.research` (`RESEARCH {}` / `研究{}`) over the same content display name
  (`RESEARCH STONE WAREHOUSE` with `kind:"warehouse" content:"stone"`, `RESEARCH STONE` without a
  kind, or the raw name for unknown content). A dialog has no requirement text at all
  (`tutorial_requirement_text` is empty in every language and there is no requirement key); its
  panel shows its optional description, the current preset text and `tutorial.dialog.next`. The
  map syntax and the full semantics are docs/GAME_DESIGN.md sections 1.59, 1.60, 1.61, 1.62, 1.63
  and 1.64 and docs/MODS.md. The tests
  cover on_error parsing/compiling and refusals, every read-error source, the immediate branch
  (state cleared, variables kept, target next tick), priority and leaf order, latched + on_error
  probing and the no-on_error contrast; research parsing/refusals/leaf budget, content/kind
  pass-through, persistent latch without re-asking, temporary re-asking, and/or/xor/not combinations
  (`tests/test_tutorial.cpp`, 106 cases / 2864 checks; `test_text` 9/525; the `research_researched`
  helper in `tests/test_research.cpp`, 15 cases / 172 checks; dialog parsing/refusals, the
  standalone/optional-description/judge/retry/on_fail checks, the compile leaf and empty
  requirement, view page/advance, the one-advance tick chain, the TUTS v2 round trip with the page
  reset to the first text, and the layer click/restore tests); the
  `tests/data/container_error_tutorial_demo/` pack runs the first-frame read-error branch
  `await_crate` -> `build_crate` -> `hold_five` end to end (read-error log line, crate built, five
  stone dragged into it), and the `tests/data/research_tutorial_demo/` pack runs
  `study_storage` -> `press_c` (TECH, Enter research, Esc back, `study_storage` completes on that
  frame, C completes the chain), and the `tests/data/dialog_tutorial_demo/` pack runs `welcome` ->
  `press_c` (NEXT clicks at (50,147) show the next text, the third click completes `welcome` on
  the same frame, C completes the chain).

`mine/events.h` is the event table: named events (`kBuildCompletedEvent = "build.completed"`), four
trigger shapes - `void()`, `void(std::string_view info, GridPos position)`, and the same two with a
caller-owned context (`void(void*)`, `void(void*, std::string_view info, GridPos position)`) - `submit`,
`fire` (runs the triggers matching the event in submission order, whatever their shape, over a copy of
the list, so a trigger may submit for the next fire; returns how many ran), `trigger_count`, `clear`
and `remove_context(context)` (removes the triggers submitted with that context and returns how many;
triggers without one and a null context are never removed). The table is the **whole game's**:
`RuntimeContext` owns it by shared pointer (`events()` / `event_table()`, surviving content reloads),
every world and layer is handed it (`MineWorld::use_events`; a world built on its own makes its own
table), and the screen submits its trigger once after the first load (`install_event_triggers()` in
app.cpp). The mod host submits a module's C callbacks with its record as the context and removes them
with `remove_context()` before unloading the library (or after a refused `on_load()`). Triggers are
**code, not save state**: nothing about them is saved, and a loaded world plays on the same table the
screen and the mods already submitted to. Native modules reach the table through mod API version 3
(docs/MODS.md).

A plot going up is a built-in **system building** (`kSysBuildingTileType`, components
`{sys_building}`) standing on its target's cells: `MineLayer::place_sys_building(registry,
definitions, where, seconds, report)` builds the target (with its full definition, drill cadence and
container) beside the layer and puts the system building in its place, which `build_target(plot)`
reaches. `seconds == 0` puts the target on the map at once. Every `tick(dt)` advances each system
building's sweep without counting it in the returned turn count; when a sweep finishes the layer fires
`build.completed` with the target's name and the plot's anchor, then swaps the target onto the map
(its ticking and task halves join the layer's lists, its cells are rewritten as the target's kind/id)
and forgets the sweep. The system building has no click, drag, container, ticker or preview, so while
it goes up it can be neither clicked, dropped on nor run (docs/GAME_DESIGN.md section 1.57).

All component functions take `(const void* shared, void* data, ...)`: `data` is the instance bytes and
is the function's self. No function table crosses an ABI with STL types; the structures are
standard-layout and trivially copyable.

The game calls a component through the type's **active** table:

```cpp
const auto* fns = static_cast<const ContainerFunctions*>(
    object.interface(type.type_id, content::kContainerInterface));
if (fns != nullptr) fns->add(shared, data, item, count);
```

## regist and link timing

- **codetab merge/link happens before game code.** The launcher merges tables, resolves symbols and
  relocations, and only then calls `mine_game_main`. Function tables in data sections already point at
  the winning implementation.
- **regist** is the game's startup step: built-in components/tile types are registered in the shared
  `RuntimeContext`; mod `on_load` runs before content definitions are built, registers custom types or
  overrides active interface tables.
- **link_drag** is the per-object link: it points a drag component's data at its own container
  component. Call it after construction and again after an override that changed the container table.
- **load** is the save/content step: build archetypes from the registered types and the per-content
  shared values, allocate `ObjectData`, then restore instance state.

## Custom content and mods

`TileDefinition::tile_type` selects a registered tile type by name. Empty means the built-in mapping
from `ContentKind`. A tile type names its components; custom components are zero-initialized and then
constructed by their registered callback. A tile type may carry one shared pointer per component
(`TileTypeDesc::shared`), so a mod can register variants with different immutable parameters.

Native modules use the version-3 `MineModApi` (`include/mine/mod_api.h`) and the C descriptors in
`include/mine/runtime/mod_component_api.h`:

- `register_component` / `find_component`
- `register_tile_type` / `find_tile_type`
- `override_component_interface(type_id, interface_id, expected_version, replacement, previous)`

Overrides replace the **active table** only. The previous table is returned for chaining. They must
happen during `on_load` (regist); all existing and future objects see the active table because objects
never cache a function pointer. Reload restores the built-in tables, unloads the module, and lets the new
load re-register/override.

Custom component state is saved in the optional `CMPT` chunk: plot serial, component type id, schema
version, size and the component's own `save` bytes; `load` consumes the bytes after the plot is
restored. Old saves without `CMPT` load unchanged; missing/wrong-version/incompatible custom state is
refused instead of guessed.

## Built-in tiles

```
floor        Preview
ore          Preview
warehouse    Container + Click + Drag + Preview
drill        Ticker + Preview + Drill
task_block   Task + Tutorial + Container + Click + Drag + Preview
sys_building SysBuilding
structure    Preview
machine      Ticker + Preview
```

`sys_building` is the built-in intermediate plot a placement exists as while it is built: no content
entry names it and no content pack can. It is the only built-in that carries the sys_building
component, and it carries nothing else (docs/GAME_DESIGN.md section 1.57).

The task block's chain is content data (`tasks::`, docs/MODS.md): the runtime resolves each step's item
name to an id once, and `settle_tasks()` consumes a satisfied step's items out of the block's own
container and advances the chain. A **rate** step is settled the same way, once its window's measured
deliveries reach what the step needs; the runtime reports at build time a step whose count no container
of that content could ever hold, so it never silently passes (docs/GAME_DESIGN.md sections 1.52 and
1.53). Its click is what opens the task panel. A content entry (the game's own or a pack's) selects one
of these by name with `tile_type:"task_block"` (docs/MODS.md).

The built-in registration is **nine** component types (container, click, drag, ticker, preview, drill,
task, sys_building, tutorial) and **six** tile types (floor, ore, warehouse, drill, task_block,
sys_building); registering them a second time reports **15** errors (one per component and tile type
already there). A task block's `tutorial` sub-object is the beginner tutorial: its chain is map
data (`place_block:: subobject:: tutorial::`, docs/MODS.md), attached to a plot by
`MineLayer::place` / `place_sys_building` (a task block being built carries it on its target),
and advanced once per frame by `MineLayer::tick_tutorials(input, dt)` - which is not part of
`tick()` and does not count in its return value. Every `MineLayer` also submits one internal
`build.completed` listener (`ContextInfoTrigger`, context = the layer) on the event table it fires
on; it moves with `use_events` and is removed when the layer is destroyed. That listener collects
builds into the layer's tutorial inbox (`kind` resolved from the layer's own pending build targets,
empty for an event fired directly on the table), and `tick_tutorials` turns the inbox into that
call's `TutorialInput.builds` batch and clears it afterwards, consumed or not (docs/GAME_DESIGN.md
section 1.60). `tick_tutorials` also fills `TutorialInput.containers` with a local
`TutorialContainerProbe{this, &tutorial_container_count}`: that callback takes the topmost plot
with a container on any tile layer under `(x, y)` (plots without one do not hide one below) and
answers `container().count_of(ContentKind::Item, item)`, false when no container covers the cell
(docs/GAME_DESIGN.md section 1.61); container leaves never go through the event table, and the
layer adds no trigger for them. A `TutorialTick::ReadError` from that call counts as one of the
returned events and logs `world: tutorial '<from>' read error; branching to '<to>'` (`before_id`
then `tutorial.id()`, the target tutorial); it adds no listener and leaves the layer's trigger
count unchanged (section 1.62). `attach_tutorial` compiles a plot's tutorial program with the
current registry (`build_tutorial_program(rule, &registry)`, called from `place` and
`place_sys_building`), so container item ids are resolved both when placing and when a save is
rebuilt. `tick_tutorials` copies the caller's input and only overwrites `builds`/`build_count` and
`containers`, so a caller's `input.research` probe reaches the tutorial tick untouched (the layer
synthesizes no research probe). The app builds the keyboard half of the `TutorialInput` from
`ore::InputState` each frame (world screen only; its `containers` stays null), and on the world
screen fills `input.research` with a stack-local `TutorialResearchProbe{this,
&MineApp::tutorial_research_probe}` whose callback calls `research_researched(registry_, research_,
content, kind)` (`include/mine/research.h`, `src/research.cpp`: only the registry and the save's
`ResearchState` - it does not need the `ResearchTree` built, so a loaded save answers before the
technology screen was ever opened; empty kind means any kind with that content name; unknown
names/kinds or non-research content are false). The research screen, content list and save screens
pause the tutorial tick; a research finished in the technology screen is seen on the Esc frame
(`handle_research_input` switches to the world screen before the same update's `tick_tutorials`).
On the world screen the app owns the dialog page clicks: `MineApp::tutorial_panel_layout` (the
shared `TutorialPanelLine`/`TutorialPanelLayout` in app.h) lays out every panel once for both the
draw pass and the hit test - title `TUTORIAL n/m` (accent), an optional description (dim), the
current dialog preset text (text colour, `locale.text` + `interpolate`) and, while
`dialog_page() < dialog_texts()`, the blue `tutorial.dialog.next` line (`Palette.dialog_next =
make_rgba(110, 180, 255)`; every page, including the last). Non-dialog panels keep the old three
lines (title, requirement, description) and the old geometry. `dialog_next_clicked` walks the
running dialog panels topmost-first and matches `next_hit` (the line's measured box plus a
4*unit_ margin); `handle_world_input` checks it before the drag/click/placement/sidebar path and,
on a hit, calls `tutorial.dialog_advance()` and consumes the left press (no drag, selection,
placement or sidebar/map click; the rest of the frame still runs). The tick later in the same
`on_update` then either shows the new page (not the last) or advances the tutorial on the frame the
last text was clicked (`world: tutorial '<id>' completed`, panel switches immediately). The app
interpolates `{variable}` placeholders in a tutorial's localized description and dialog texts,
and draws one panel per running tutorial at the screen fraction `ui:: x,y` says
(docs/GAME_DESIGN.md sections 1.59, 1.60, 1.61, 1.62, 1.63 and 1.64).

The built-in tables are registered by `runtime::content::register_builtin_content`; the game's
`TileRuntimeLibrary` maps content definitions to shared records and archetypes. A custom tile can reuse
any built-in/custom component and add its own function table.

## Files

- `include/mine/runtime/`: component registry, archetypes, object data, tile types, runtime context.
- `include/mine/runtime/content/`: stable ids, built-in C data/function tables, registration.
- `include/mine/runtime/mod_component_api.h`: the C surface for native mods.
- `include/mine/events.h`, `src/events.cpp`: the game's event table (named events, triggers and
  their contexts).
- `src/types/tile_runtime.cpp`: content definition -> shared -> archetype/tile construction.
- `src/types/tile.cpp`: plot core data + object data (including the attached `TutorialProgram`).
- `include/mine/types/tutorial.h`, `src/tutorial.cpp`: the tutorial detector expression, program
  builder, requirement text, the `Tutorial` view and `kTutorialFunctions` (the tutorial component);
  `TutorialDetector.on_error`, `TutorialLeaf.on_error`, the `on_error` validation and the
  immediate `ReadError` branch in `tick`, the research leaf (`TutorialOp::Research = 8`,
  `content`/`kind`, the tick query and the `tutorial.requirement.research` text), and the dialog
  leaf (`TutorialOp::Dialog = 9`, `texts`, optional description, page state/tick/view) live here.
- `include/mine/types/tutorial_input.h`: `TutorialKey` / `TutorialInput`, `TutorialBuildEvent`,
  `TutorialContainerProbe` and `TutorialResearchProbe`, the per-frame key state, build events,
  container lookups and research query the tutorial system reads (dialog needs no new input: its
  page is advanced through `Tutorial::dialog_advance`).
- `include/mine/runtime/content/components.h`: `TutorialData` (including `dialog[8]` pages),
  `TutorialFunctions` (including `dialog_page`/`dialog_advance`) and the bounds
  (`kMaxTutorialDialogTexts = 16`).
- `include/mine/research.h`, `src/research.cpp`: the `ResearchTree` model and `research_researched`
  (whether the save's `ResearchState` has the named content researched; kind empty = any kind;
  registry + state only, no tree needed).
- `include/mine/app.h`, `src/app.cpp`: the app shell; its world-screen update fills the local
  `TutorialResearchProbe` (`MineApp::tutorial_research_probe`) for `tick_tutorials`, and the
  technology-screen input pauses the tutorial tick until Esc returns to the world. It also owns
  the dialog panels: `Palette.dialog_next`, the shared `tutorial_panel_layout`/
  `TutorialPanelLine`/`TutorialPanelLayout`, `dialog_next_clicked` (called from
  `handle_world_input` before the map/sidebar click path) and `draw_tutorial_panels`.
- `src/game_save.cpp`: PLOT/ENTT/BUIL/UNLK/RSCH + optional TASK (v3, with task ids)/TUTS (v2, with
  `dump_position` variables used by description interpolation and container `target`s; container
  observation memory is transient and not saved)/CMPT; the tutorial program is rebuilt from the layer
  rules on load, TUTS restores progress by tutorial id and the variables by name. A read-error
  branch is an ordinary change of the current tutorial (saved by id); research leaves read the
  save's `RSCH` state (not TUTS) and re-evaluate on the next world tick after a load unless TUTS
  restored their latch; dialog pages are transient too (not in TUTS: a load shows the first preset
  text again); TUTS stays version 2.
- `games/mine/tests/data/container_error_tutorial_demo/`: the container read-error demo pack (a
  buildable `warehouse::crate`, one story layer `container_error_showcase`: `await_crate` (container
  count 5, `on_error:"build_crate"`, forward-declared `crate_at`) -> `build_crate` (build crate,
  dumps `crate_at`) -> `hold_five` (container count 5)); its first frame branches on the read error.
- `games/mine/tests/data/research_tutorial_demo/`: the research detector demo pack (no new content
  definitions; one story layer `research_showcase`: `study_storage` (`op:"research" content:"stone"
  kind:"warehouse"`, forward state check against the save's `RSCH`) -> `press_c` (key C press);
  the stone warehouse bank starts with 50 stone so the 20-stone research can be paid).
- `games/mine/tests/data/dialog_tutorial_demo/`: the dialog detector demo pack (no new content
  definitions; one story layer `dialog_showcase`: `welcome` (no description; `op:"dialog"` three
  preset texts, no judge/retry/on_fail) -> `press_c` (key C press); the panel shows the blue NEXT
  line on every page and the real-input smoke clicks it at (50,147)).

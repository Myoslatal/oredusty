# Text: fonts, languages and the interface strings

Tile2D renders text with its own font engine — no FreeType, no stb_truetype, no new dependency — and
shows it through string tables so a language can be added without touching code.

## What the engine reads

| Layer | Files | What it does |
|---|---|---|
| Container | `t2d/text/sfnt.h`, `font.cpp` | sfnt table directory, `.ttc` collections (one file, several faces), `head`/`hhea`/`hmtx`/`maxp`/`post`/`name` |
| Character map | `font.cpp` | `cmap` formats 0, 4, 6 and 12 — format 12 is what carries CJK beyond the BMP |
| Outlines | `font.cpp` (glyf), `cff.cpp` (CFF) | TrueType quadratic contours including composites, and CFF Type 2 charstrings including CID keyed fonts, subroutines, hint masks and the flex operators |
| Rasterising | `raster.cpp` | analytic anti-aliasing: for every edge and pixel the exact covered area is integrated, so a horizontal stroke lands on its true fraction of a pixel instead of banding at a sampling grid |
| Caching | `render/glyph_atlas.cpp` | shelf packing into an RGBA8 page, keyed by (font, glyph, pixel size); one page holds thousands of glyphs |
| Layout (CPU) | `text/text_layout.cpp` | UTF-8, per character font selection, advances, wrapping, line breaking, and the line box |
| Drawing | `render/text_renderer.cpp` | placed glyphs → atlas slots → batched quads; nothing is measured here |
| Languages | `text/locale.h`, `text/utf8.h` | language tags, string tables, fallback, script classification |

**Why both outline formats**: the fonts a game actually needs are split that way. Latin text usually
ships as TrueType (`glyf`), and the CJK families — Noto Sans CJK and friends — ship as **CID keyed
CFF**. An engine that only reads `glyf` cannot draw Chinese at all on a normal Linux system.

## Where a line sits

The vertical contract is one sentence: **the pen is the top left corner of the first line box.**
`line_box(fonts, style)` is that box, and it comes from the fonts, never from the string:

| Field | Meaning |
|---|---|
| `ascent` | the tallest face's `hhea` ascent in pixels: the first baseline sits that far below the pen |
| `descent` | the same face's descent, below the baseline |
| `height` | `max(size_px * line_spacing, ascent + descent)` — the caller's line spacing is a **floor**, not a ceiling, because a box shorter than its own font would put one line's ink on top of the next line's |

Everything a line needs follows from it: `measure()` returns the box `draw()` fills, so a background
rectangle drawn as `[pen, pen + size]` always covers its text, and a label and the value beside it share
one baseline whatever scripts they are in. Before this was true the renderer put the first baseline *at*
the pen, so every line was drawn one ascent above the box its caller had reserved: a selected row's
highlight landed under its text and over the row below, and a panel's title hung over the panel's edge.

The layout is CPU work and lives in `t2d::text` (`text/text_layout.cpp`), so a dedicated server can
measure and place a string with no GPU; `TextRenderer` only turns placed glyphs into atlas lookups and
quads. `test_text` checks the box against glyphs rasterised at the same size (their ink has to land
inside `[0, height]`), and `test_render_offscreen` checks the pixels: text drawn at a pen is read back
below that pen and inside the box it measured.

## Fonts

    ./build/mine/debug/games/mine/mine_game --lang zh-Hans            # picks a CJK face automatically
    ./build/mine/debug/games/mine/mine_game --font /path/latin.ttf --cjk-font /path/cjk.ttc

The shell looks for a Latin font and a CJK font in the usual system locations, and picks the **face**
inside a collection by name: Noto Sans CJK carries ten faces, and Simplified (SC) and Traditional (TC)
Chinese really do draw some characters differently (矿/礦, 语/語, 戏/戲), so the language decides which
face is loaded. `Font::face_names()` reads only the table directories and the name tables, so
choosing a face does not cost ten outline parses.

## Languages

`assets/text/ui.ecfg` holds the shell's own strings, one table per language. The file is looked for
**beside the executable** first (`assets/text/ui.ecfg`), the way the content pack and the shaders are,
and only then in the source tree a build ran from — a release package carries it, so a package copied
to another machine still has text instead of ids:

    en::
        row.start:"START SINGLE PLAYER"
    zh-Hans::
        row.start:"开始单人游戏"
    zh-Hant::
        row.start:"開始單人遊戲"

* Lookups go through the **id**, never the text, so a string can be reworded or retranslated at any
  time. A missing translation falls back to English, and a string missing everywhere comes back as its
  own id — visible in the interface instead of blank.
* `test_text` asserts that **every language translates every id English has**: a half translated
  interface fails the suite instead of shipping.
* Simplified and Traditional Chinese are separate tables. They are separate translations, not a
  runtime conversion: converting between them properly needs a character mapping table (thousands of
  entries), which is data the designer can supply later. The engine supports both variants today,
  including their different glyph forms.
* Unknown tables in a string file are reported, so a typo like `zn-Hans::` does not silently
  become an untranslated language.

### Naming content

Content names are the designer's **ids** — `stone`, `chunk`, `entrance` — and an id is what a save
stores and what the data refers to, not a label. Where the interface shows a piece of content it shows a
**localized name** when the string table has one, and the id when it does not:

    en::
        content.name.stone:"STONE"                 # the plain one, any kind of thing called stone
        content.name.warehouse.stone:"STONE WAREHOUSE"   # the kind-specific one wins
    zh-Hans::
        content.name.stone:"石头"
        content.name.warehouse.stone:"石头仓库"

`mine/content_name.h` is the lookup (`content_label`): `content.name.<kind>.<name>` first, then
`content.name.<name>`, then the name the registry knows it by. A missing entry is told apart from an
empty one by the rule above — a table answers with the **id it was asked for** when it has no string —
so nothing has to be listed twice to say "no label here".

**Every place the interface shows a name goes through it.** One lookup, five callers, and the game's
only entry point is `MineApp::content_name(kind, id)` (`games/mine/include/mine/app.h`):

| Where | What it shows |
|---|---|
| the world view's HUD, second line | the plot the pointer is on, and the drop being dragged: `CELL 52,43   ore #1 STONE   1x1 AT 52,43` |
| the warehouse panel | the title and every row: `[picture] [name] xN` |
| the content list (`F6`) | every entry a source registered |
| the sandbox palette | the name on the left, `kind #id` on the right — the id stays, because a save and a log use it |
| the sandbox's cell readout and cell labels | `L0 floor #1 DIRT` in the status bar, and the label drawn on a cell when it is big enough to hold one (it falls back to `#id` when the name does not fit) |
| the HUD's stored message | `STORED drop #1 chunk` / `已入库 drop #1 chunk` |
| the selection panel (a double click on a plot that holds something) | the title and every row, at the top of the screen, centred — the same content the click panel shows, in the same shape |

**The kind's own word is not translated.** `ore`, `warehouse`, `floor`… are the engine's vocabulary
(`content_kind_name`): they are what the docs, the log and `engine.api` say, so `warehouse #1 石头仓库`
reads as "the engine's word, then the designer's name". A kind that should follow the language is one
line at the callers.

Content with no entry in the table keeps showing its id — that is why the fixtures (`chunk`, `scrap`,
`wall`) look the same in every language, and why a screenshot of them still matches the build.

![The world HUD names the plot under the pointer: ore #1 STONE](../games/mine/docs/images/world_story_zoom_en.png)
![A warehouse panel: the title and every row are named](../games/mine/docs/images/world_warehouse_panel_zh_hans.png)
![The content list in Simplified Chinese: floor #1 泥地, item #1 石头, layer #1 入口, ore #1 石头, warehouse #1 石头仓库](../games/mine/docs/images/content_names_zh_hans.png)

### Tutorial strings

A tutorial panel has three lines (docs/GAME_DESIGN.md section 1.59): `tutorial.title` with the
tutorial's 1-based position and the chain's total, the requirement the tutorial component generates
from the **current detector expression**, and the tutorial's `description` — a locale id (looked up
with `locale.text()`, so a table entry is translated and a literal string is shown as written). The
requirement templates:

| id | en | zh-Hans | zh-Hant | placeholders |
|---|---|---|---|---|
| `tutorial.title` | `TUTORIAL {}/{}` | `新手教程 {}/{}` | `新手教學 {}/{}` | current (1-based), total |
| `tutorial.requirement.press` | `PRESS {}` | `按下 {}` | `按下 {}` | key name |
| `tutorial.requirement.hold` | `HOLD {} FOR {}s` | `长按 {} {} 秒` | `長按 {} {} 秒` | key name, seconds (`std::format("{}", time)`) |
| `tutorial.requirement.down` | `HOLD {}` | `按住 {}` | `按住 {}` | key name |
| `tutorial.requirement.release` | `RELEASE {}` | `松开 {}` | `鬆開 {}` | key name |
| `tutorial.requirement.and` | `{} AND {}` | `{} 且 {}` | `{} 且 {}` | left child, right child (left fold for more) |
| `tutorial.requirement.or` | `{} OR {}` | `{} 或 {}` | `{} 或 {}` | left child, right child (left fold for more) |
| `tutorial.requirement.xor` | `ONLY ONE OF: {}` | `只完成其中一个：{}` | `只完成其中一個：{}` | every child joined with `" / "` |
| `tutorial.requirement.not` | `NOT {}` | `非 {}` | `非 {}` | child |
| `tutorial.requirement.build` | `BUILD {}` | `建造 {}` | `建造 {}` | content display name |
| `tutorial.requirement.container.add` | `ADD {} TO THE CONTAINER` | `把{}放进容器` | `把{}放進容器` | item display name |
| `tutorial.requirement.container.count` | `HAVE {} {} IN THE CONTAINER` | `容器中有 {} 个{}` | `容器中有 {} 個{}` | count (`std::format("{}", count)`), item display name |
| `tutorial.requirement.research` | `RESEARCH {}` | `研究{}` | `研究{}` | content display name |
| `tutorial.dialog.next` | `NEXT` | `下一段` | `下一段` | no argument: the dialog panel's blue clickable next-text line |

* Key names in the templates are the canonical key names (`A`..`Z`, `0`..`9`, `Space`, `Enter`,
  `LeftShift`, `Equal`, …; docs/MODS.md). A composite child is wrapped in parentheses `(…)` when it
  is not the root expression, so `and(W, or(A, B))` reads `PRESS W AND (PRESS A OR PRESS B)`; the root
  is never wrapped.
* **The interface never says "xor"/"XOR"/"异或"**: a detector that is true only for exactly one child
  is written as what the player has to do — `只完成其中一个：按下 A / 按下 D` / `ONLY ONE OF: PRESS A / PRESS
  D` (the designer's wording rule, docs/GAME_DESIGN.md section 1.59 d). `test_tutorial` generates every
  requirement text in all three languages and asserts none contains `XOR`, `xor`, `异或` or `異或`.
* A build detector names the built thing by its **content display name**: `content.name.<kind>.<content>`
  (only when the detector names a kind), then `content.name.<content>`, then the content name as
  written; `kind:"drill" content:"stone"` reads `BUILD STONE` / `建造 石头` (there is no
  `content.name.drill.stone`), `kind:"warehouse" content:"stone"` reads `BUILD STONE WAREHOUSE` /
  `建造 石头仓库`, and an unknown content reads `BUILD bench`. The requirement never shows a variable
  name or a `{placeholder}` (docs/GAME_DESIGN.md section 1.60 ①).
* A container detector names its **item** the same way: `content.name.item.<item>` (only for
  `item`), then `content.name.<item>`, then the item name as written — `stone` reads `STONE` /
  `石头` / `石頭`. `track:"add"` reads `ADD STONE TO THE CONTAINER` / `把石头放进容器` / `把石頭放進容器`
  (there is no `content.name.item.stone`); `track:"count"` with `count:5` reads `HAVE 5 STONE IN THE
  CONTAINER` / `容器中有 5 个石头` / `容器中有 5 個石頭`, with the count first and the item second; an
  unknown item reads `ADD bench TO THE CONTAINER`. A container requirement never shows the `target`
  variable name or a `{placeholder}` either (docs/GAME_DESIGN.md section 1.61 ①). `on_error` (a
  container leaf's read-error branch, section 1.62) adds no interface string and no requirement
  template: it only decides which tutorial runs (and the layer's `world: tutorial '<from>' read
  error; branching to '<to>'` log line), and it is never shown in the panel or the requirement.
* A research detector names the **content being researched** with the same display name rule as a
  build detector: `content.name.<kind>.<content>` (only when the detector names a kind), then
  `content.name.<content>`, then the content name as written — `kind:"warehouse" content:"stone"`
  reads `RESEARCH STONE WAREHOUSE` / `研究石头仓库` / `研究石頭倉庫`, `content:"stone"` alone reads
  `RESEARCH STONE` / `研究石头` / `研究石頭`, and an unknown `bench` reads `RESEARCH bench` /
  `研究bench` / `研究bench`. The requirement never shows the detector's `mode`, the research probe
  or an extra message, never interpolates, and adds no strings beyond `tutorial.requirement.research`
  (docs/GAME_DESIGN.md section 1.63).
* A dialog detector is not a task and has no requirement template: `tutorial_requirement_text` (and
  `Tutorial::requirement`) is empty for a dialog tutorial in every language, and no
  `tutorial.requirement.dialog` key exists. Its panel shows the title, the optional description
  (same localization and interpolation as any description), the current preset text and the blue
  `tutorial.dialog.next` line (`NEXT` / `下一段` / `下一段`; no argument, drawn in the palette's
  blue 110,180,255). Each preset text in `texts` is a literal or a string-table id: the app calls
  `locale.text` on it and then `Tutorial::interpolate`, exactly like a description (a text that
  names a known entry is translated; an unknown literal stays as written; `{var}` placeholders are
  replaced per the same rule). No other interface strings are added (docs/GAME_DESIGN.md section
  1.64).
* A dialog tutorial may omit `description` (then its panel has no description line); a non-dialog
  tutorial still requires one. A literal description is shown as written; an empty requirement or
  description takes no line, and a finished (or invalid) tutorial draws no panel at all.
* **Description interpolation**: the description is localized first (`locale.text(description)`) and
  then `Tutorial::interpolate` replaces every `{name}` whose variable is declared by the block
  (`dump_position`) and holds a position with `(x, y)` — `Drill built at {built_at}. Press C to centre
  the view.` becomes `Drill built at (9, 4). Press C to centre the view.`. A variable that is unset
  or no longer declared, an invalid name, and braces that are not a `{name}` stay as written; the
  replacement is plain ASCII `(x, y)` (negative numbers included), not a translated format. Only the
  description is interpolated; the title and the requirement never are (docs/GAME_DESIGN.md section
  1.60 ⑥). The variable the description interpolates may also be a container detector's `target`
  (section 1.61 ③): a panel can say `Drop a stone on the crate at (7, 4).` while the second tutorial
  watches the container in the cell the same variable names; the requirement line stays
  `ADD STONE TO THE CONTAINER` / `HAVE 5 STONE IN THE CONTAINER`.

The game's own tutorials (content/layers.ecfg) name these description ids:

| id | en | zh-Hans | zh-Hant |
|---|---|---|---|
| `tutorial.press_b.description` | `Press B to open the build menu.` | `按 B 打开建造菜单。` | `按 B 開啟建造選單。` |
| `tutorial.hold_w.description` | `Hold W for a second to pan the view.` | `长按 W 一秒移动视野。` | `長按 W 一秒移動視野。` |
| `tutorial.centre_zoom.description` | `Press C to centre the view, and = to zoom in.` | `按 C 居中视野，按 = 放大。` | `按 C 居中視野，按 = 放大。` |

## Adding a language

1. Add the tag to `Language` and the names to `kNames` in `text/locale.cpp` (and, if it needs a
   different script, to `is_cjk()` in `text/utf8.cpp`).
2. Add its table to `assets/text/ui.ecfg`.
3. If it needs another font, add it to `kCjkCandidates` in `games/mine/src/app.cpp`.

Nothing else: the interface reads ids, and the renderer asks the font set which font owns each
character.

## Screenshots

Same binary, three languages (`--lang`):

![English](../games/mine/docs/images/ui_en.png)
![Simplified Chinese](../games/mine/docs/images/ui_zh_hans.png)
![Traditional Chinese](../games/mine/docs/images/ui_zh_hant.png)

## Known limits

* Only horizontal layout; no vertical text, no bidi, no shaping (Arabic/Devanagari ligatures).
* Kerning is not applied yet: advances come from `hmtx` and the CFF charstrings.
* `seac` (the deprecated Type 2 accent composition) is unsupported; it appears in none of the CJK
  collections on a normal system, and the modern way to build accented glyphs is a composite.
* One glyph atlas page is used; a glyph that does not fit is counted (`dropped_glyphs()`) rather
  than silently dropped. More pages are a follow-up, not a redesign.
* `CffFont` keeps a copy of the CFF table (15–23 MB for the Noto CJK faces), so a font owns its
  bytes instead of borrowing the caller's buffer.

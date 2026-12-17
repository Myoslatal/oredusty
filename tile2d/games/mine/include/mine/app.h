// Mine - the application shell: the start screen, the session screen and the sandbox.
//
// The shell deliberately does not create a server or a client yet. Layer content is not authored
// (see docs/GAME_DESIGN.md), so the session screen reports the session it *would* run instead of
// pretending to run one - and the moment content data exists, begin_session() is where the world,
// the server thread and the client are created.
//
// The sandbox screen is the one screen that is not waiting for content: it renders a single layer of
// whatever the designer's data registers, so the data can be looked at while it is being written
// (sandbox.h). It still contains no content of its own.
//
// Every label goes through the locale: the interface has no hard coded prose, and the fonts are chosen
// per language (a CJK face for Chinese, the Latin face for everything else).
#pragma once

#include <mine/content_list.h>
#include <mine/content_name.h>
#include <mine/content_pack.h>
#include <mine/build_cost.h>
#include <mine/build_sidebar.h>
#include <mine/building_unlocks.h>
#include <mine/double_click.h>
#include <mine/menu.h>
#include <mine/mod_package.h>
#include <mine/pointer_drag.h>
#include <mine/registry.h>
#include <mine/research.h>
#include <mine/research_state.h>
#include <mine/sandbox.h>
#include <mine/save_list.h>
#include <mine/session.h>
#include <mine/text_input.h>
#include <mine/view_limits.h>
#include <mine/world.h>

#include <t2d/render/sprite_batch.h>
#include <t2d/render/text_renderer.h>
#include <t2d/text/font.h>
#include <t2d/text/locale.h>

#include <ore/app/application.h>

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mine {

using t2d::Scope;

struct MineOptions {
    /// Skip the start screen and go to the session screen directly (headless screenshots, tests).
    bool start_immediately = false;
    SessionConfig session{};
    /// Interface language; unset means English.
    std::optional<t2d::Language> language;
    /// Overrides for the font files, and for the interface strings.
    std::string font_path;
    std::string cjk_font_path;
    std::string ui_text_path;

    /// The designer's own content packs (repeated --content): pack directories loaded with the game's
    /// own content, before anything else - the same stage, so the game's ids still come first.
    std::vector<std::string> content_paths;
    u32 grid_width = SandboxModel::kDefaultWidth;
    u32 grid_height = SandboxModel::kDefaultHeight;
    /// How many tile layers the sandbox map has, and which one the brush writes into. What each layer
    /// means is the designer's business; the sandbox only numbers them.
    i32 tile_layers = 1;
    i32 start_layer = 0;
    std::string layout_path;
    /// Open the camera here instead of fitting the whole map: "x,y" or "x,y,zoom" in cell coordinates
    /// and pixels per cell (see SandboxModel::look_at). A map of hundreds of cells per side does not
    /// fit a window at a readable zoom, so a scripted run has to say where to look.
    bool has_view = false;
    t2d::Vec2 view_cell{};
    f32 view_zoom = 0.0f;   ///< 0 keeps the fitted zoom
    /// Written once at shutdown; for a scripted run that has no keyboard to press F2 on.
    std::string save_layout_path;
    /// "none", "bands" or "scatter" - a view of the palette, never content of its own.
    std::string fill;
    /// Which tile layers --fill writes into: "" (the active layer), "all", or a layer number.
    std::string fill_layer;
    /// What the game loads into its content registry, in this order: the game's own content pack and
    /// whatever --content added to it, then content packs (--packs directories, each a pack or a
    /// directory of packs), then mod packages (--mods, which may also carry native code).
    std::vector<std::string> pack_directories;
    std::vector<std::string> mod_directories;
    /// Write the layer as text to the log at shutdown (a scripted run has no keyboard for F4).
    bool dump_layer = false;
    /// Start in the playtest: the same layer, drawn as the game draws it (no panel, no grid lines, no
    /// labels, no dimming), driven by the game's input - the camera and the pointer, nothing else.
    bool playtest = false;
    /// Where the playtest's pointer starts, in cell coordinates. A scripted run has no mouse, and a
    /// playtest screenshot without the pointer would not show the half of it that is the pointer.
    bool has_pointer = false;
    t2d::Vec2 pointer_cell{};
    /// Open the list of loaded content packs and mods at startup: a scripted run has no keyboard to
    /// press the key that opens it on.
    bool content_list = false;

    /// The world view: which mine layer to enter, and whether to start there. A session enters the
    /// mine with Enter; a scripted run says so on the command line.
    i32 mine_layer = 0;
    bool world_view = false;
    /// What the world's generator puts in the layer while the layer rules do not exist yet: "none" (an
    /// empty layer, which is what a session enters until then), or "bands" / "scatter" - the debug
    /// generators of world.h, a view of the registry rather than content of its own.
    std::string layer_fill;
    /// Lay out one of every registered drop in the layer the world view enters (world.h): the same idea
    /// as --layer-fill, for the things that are not on a cell - so a designer can see a drop and drag it
    /// before the data that places drops exists (docs/GAME_DESIGN.md section 1.25).
    bool layer_drops = false;
    /// Where F7 writes the mine, and where F8 reads it: both go through t2d::save::with_extension, so a
    /// path without .t2dsave gets one. --load reads its file once at startup; --save only sets the path.
    std::string save_path;
    std::string load_path;
    /// How often a mine being played is written by itself, in seconds of world view time (default five
    /// minutes); 0 turns the automatic save off. --autosave-seconds
    /// (docs/GAME_DESIGN.md section 1.47).
    f32 autosave_seconds = 300.0f;
    /// Lay out one of every registered drill in the layer the world view enters, each on a cell that has
    /// ore under it (world.h) - so the mining rule can be watched producing before the data that places
    /// drills exists (docs/GAME_DESIGN.md section 1.26).
    bool layer_drills = false;
};

class MineApp final : public ore::Application {
public:
    explicit MineApp(MineOptions options) : options_(std::move(options)) {
        // The game's camera draws a cell between 40 and 100 pixels (view_limits.h): the camera clamps
        // every way of changing the zoom itself, so no call site has to remember the rule.
        world_camera_.set_zoom_limits(kMinViewZoom, kMaxViewZoom);
    }
    ~MineApp() override;

protected:
    void on_configure(ore::AppConfig& config) override;
    void on_start() override;
    void on_update(f32 delta_seconds) override;
    void on_render(ore::RenderFrame& frame) override;
    void on_resize(u32 width, u32 height) override;
    void on_shutdown() override;
    [[nodiscard]] ore::ConstSpan<ore::CliOption> cli_options() const override;

private:
    enum class Screen : u8 { Start, Session, Sandbox, Content, World, Research, SaveName, SaveList };

    /// Where Tab/Shift+Tab walk on the new game screen: the name field, Create, Back.
    enum class SaveNameFocus : u8 { Input, Create, Back };

    void handle_start_input();
    void handle_session_input();
    /// The new game screen: a save name is typed, edited and created (mine/text_input.h, save_library.h).
    void handle_save_name_input();
    void draw_save_name_screen();
    void open_save_name();
    /// Makes a slot from the typed name and opens it: the mine is built and written once, so the game
    /// the player is about to play has a save of its own (docs/GAME_DESIGN.md section 1.48).
    void create_game_from_name();
    /// The save list screen: the slots, their recent automatic saves and the selection (mine/save_list.h).
    void handle_save_list_input();
    void draw_save_list_screen();
    void open_save_list();
    /// Reads the newest automatic save in the library, if there is one.
    void open_latest_autosave();
    /// Reads the automatic save of the selected sub row. A slot's header has no file to read.
    void load_selected_save();
    /// The library under saves/ in the working directory: one directory per slot, one auto.t2dsave each.
    [[nodiscard]] SaveLibrary save_library() const;
    /// The technology tree over the world (docs/GAME_DESIGN.md section 1.50): built from the content data
    /// when the sidebar's TECH button opens it; Esc goes back to the world.
    void open_research();
    void handle_research_input(f32 delta_seconds);
    void draw_research_screen();
    /// Pays for the selected node out of the selected warehouse, marks it researched and unlocks the
    /// building it names (the stone warehouse is a node and a building at once).
    void research_selected();
    /// The research probe the tutorial tick reads for its research leaves (docs/GAME_DESIGN.md
    /// section 1.63): whether the save has researched the named content (empty kind = any kind).
    [[nodiscard]] static bool tutorial_research_probe(void* context, std::string_view content,
                                                      std::string_view kind);
    /// Where the research screen puts its parts for this window. The drawing pass and the hit tests both
    /// ask this one question, so a click lands on what is drawn.
    struct ResearchLayout {
        t2d::Aabb2 categories{};
        std::vector<t2d::Aabb2> category_rows;
        t2d::Aabb2 graph{};
        std::vector<t2d::Aabb2> nodes;
        /// The square each node's preview is drawn in, on the left of its box: the chrome draws the box
        /// and the words, the image pass draws the picture into this square (section 1.50).
        std::vector<t2d::Aabb2> icons;
        std::vector<usize> visible;   ///< the tree indices those node boxes stand for
        t2d::Aabb2 details{};
        t2d::Aabb2 button{};
    };
    [[nodiscard]] ResearchLayout research_layout() const;
    /// Keeps the panned graph inside what there is to see: a tree smaller than the window does not move.
    void clamp_research_pan();
    /// The selected node's box and the hovered node's tooltip, drawn after the icons so a picture cannot
    /// cover the words (the chrome pass after the image pass).
    void draw_research_tooltip();
    /// The content list: move, open a source, reload. Escape goes back to the screen it was opened
    /// from, because the list is a view of the game, not a place in it.
    void handle_content_input();
    /// Opens the list of everything the registry was filled from; Escape returns to \p from.
    void open_content_list(Screen from);
    /// Rebuilds the list from the last load. Called when the screen opens and after every reload, so
    /// what it shows is always the registry that is actually in force.
    void refresh_content_list();
    /// The playtest half of the sandbox screen: the camera and the pointer, and nothing that edits.
    void handle_playtest_input(f32 delta_seconds);
    void handle_sandbox_input(f32 delta_seconds);
    /// Switches between editing the layer and playtesting it. The camera keeps its place; only the
    /// viewport changes, because the playtest draws over the space the editor's chrome occupies.
    void set_playtest(bool on);
    void begin_session(const SessionConfig& session);
    void open_sandbox();
    /// Enters the mine: builds the world from the session and the options and steps into a layer. The
    /// session screen's Enter, and --world-view for a scripted run.
    void open_world();
    /// Gives the world in memory the generator its other layers are built from: the story's rules, a
    /// debug fill, or an empty layer. A world open_world() built and one a save brought back walk their
    /// layers the same way (mine/world.h).
    void configure_world_generator();
    /// Builds p index and makes it the layer being played. Only one layer is held, and the generator
    /// is deterministic, so walking layers and coming back gives the same mine (world.h).
    void enter_mine_layer(i32 index);
    /// The game's own input: the camera and the pointer, nothing else (docs/GAME_DESIGN.md section 3).
    void handle_world_input(f32 delta_seconds);
    /// The file F7 writes and F8 reads: --save, or save.t2dsave in the working directory, with the
    /// .t2dsave extension (t2d::save::with_extension).
    [[nodiscard]] std::string save_file_path() const;
    /// Writes the layer being played to save_file_path(). The status line says what happened either way
    /// (mine/game_save.h); returns whether the file was written.
    bool save_game();
    /// Reads \p path and makes it the mine being played - the whole mine or not at all: a save that cannot
    /// come back leaves the one being played alone (mine/game_save.h). Returns whether it loaded.
    bool load_game_file(const std::string& path);
    /// Whether an automatic save may be written at all: a window is a person playing, and their mine is
    /// kept; a headless run is a script or a screenshot, and only a path named on the command line says
    /// where writing is wanted (docs/GAME_DESIGN.md section 1.47).
    [[nodiscard]] bool save_allowed() const;
    /// Counts the time spent in the mine and writes a save when a period is up. Only the world view is
    /// counted; every other screen clears the clock, and a run that may not write never starts it.
    void maybe_autosave(f32 delta_seconds);
    /// Sizes the camera so the whole layer fits the window, then keeps the view inside the map.
    void fit_world_view();
    void clamp_world_view();
    /// Points the world's pointer at \p screen; off the map it points at nothing.
    void point_world_at(t2d::Vec2 screen);
    /// What the pointer is over: the topmost plot at the cell, with its footprint and its mirroring.
    [[nodiscard]] std::string world_cell_text(GridPos cell) const;
    /// The name a piece of content goes by in the interface (mine/content_name.h): the string table's
    /// entry for it - `content.name.<kind>.<name>`, then `content.name.<name>` - and the name the
    /// registry knows it by when the table has neither. Every place the interface shows a content name
    /// asks this, so a language names a thing once (docs/TEXT.md).
    [[nodiscard]] std::string content_name(ContentKind kind, ContentId id) const {
        return content_label(registry_, kind, id, [this](std::string_view id_text) { return locale_.text(id_text); });
    }
    /// The layer, what it holds, and what the two passes did last frame.
    [[nodiscard]] std::string world_summary_text() const;
    [[nodiscard]] std::string world_passes_text() const;
    [[nodiscard]] t2d::Aabb2 world_area() const;
    void apply_fill();
    /// Loads the game's content, its packs and its mods into registry_ through the pipeline.
    const ContentPipelineReport& load_content();
    /// The same, then re-points the sandbox's cells at the ids the registry now hands out.
    void reload_content();
    void save_layout();
    void load_layout();
    void dump_layer();
    /// Sizes the cells so the whole layer fits the grid area, then centres it.
    void fit_sandbox_view();
    void load_localisation();
    void load_fonts();
    /// Decodes every picture the content ships into **its own texture**, so the sandbox can draw what
    /// the content describes instead of a colour standing in for it. Every source is in here: the
    /// game's own files, the packs and the mods. There is no atlas on purpose (docs/MODS.md section 0):
    /// one picture per content entry, in whatever size it was drawn in.
    void load_content_images();
    /// The texture one content entry is drawn with, or nullptr when it has no picture.
    [[nodiscard]] ore::rhi::Texture* texture_of(ContentKind kind, std::string_view name) const;
    /// The cells of the sandbox map a frame has to draw, and how many cells one drawn quad covers.
    /// A map of hundreds of cells per side cannot be drawn cell by cell at every zoom: past a quad
    /// budget the frame draws a sampled overview instead, one quad per block of cells.
    struct SandboxDrawRange {
        i32 x0 = 0, y0 = 0, x1 = -1, y1 = -1;   ///< inclusive, clipped to the map
        i32 step = 1;                            ///< cells per drawn quad
        [[nodiscard]] bool empty() const { return x1 < x0 || y1 < y0; }
    };
    [[nodiscard]] SandboxDrawRange sandbox_draw_range() const;
    /// The palette rows the panel actually shows: shared by the panel pass and the picture pass.
    struct PaletteLayout {
        f32 left = 0.0f, right = 0.0f, first_y = 0.0f, row_height = 0.0f;
        /// The colour chip on the left of a row: a square, and the same rectangle in both passes, so
        /// the picture drawn over it lands on the colour instead of beside it.
        f32 swatch = 0.0f;
        f32 swatch_offset = 0.0f;   ///< the chip's top edge, measured down from the row's y
        usize first_visible = 0, visible = 0;
    };
    [[nodiscard]] PaletteLayout palette_layout() const;
    /// What the art pass cost: it issues its own batches (one per distinct picture on screen), so the
    /// frame's counters have to be told about them rather than reading the last batch.
    struct ImagePassCost {
        u32 draw_calls = 0;
        usize quads = 0;
        u32 dropped = 0;
    };
    /// The previews of the research nodes, each in its box's icon square: one batch per distinct picture,
    /// like the build sidebar's icons and the map itself (section 1.50).
    [[nodiscard]] ImagePassCost draw_research_images(ore::RenderFrame& frame,
                                                     const ore::Mat4& view_projection);
    /// Draws the pictures of the visible cells and of the palette. Each content entry has its own
    /// texture, and a batch binds one texture, so this is one batch per distinct picture on screen -
    /// the price of not packing the art into an atlas.
    [[nodiscard]] ImagePassCost draw_sandbox_images(ore::RenderFrame& frame, const ore::Mat4& view_projection);
    /// Draws everything \p layer holds that \p camera covers, bottom tile layer to top: the picture a
    /// plot has, or - when it has none - the colour its name derives, each over its whole footprint and
    /// mirrored when it is. A plot is drawn in its own tile layer's turn either way, so art from below
    /// never covers it; the pictures are grouped into one batch per distinct one on screen
    /// (docs/MODS.md section 0).
    [[nodiscard]] ImagePassCost draw_world_layer(ore::RenderFrame& frame, const ore::Mat4& view_projection,
                                                 const MineLayer& layer, const t2d::Camera2D& camera);
    void draw_start_screen();
    /// The status line both the start screen and its save screens share: a refused --load or a save
    /// that could not be made has to be readable where there is no world view yet.
    void draw_status_line();
    void draw_session_screen();
    void draw_sandbox_screen();
    /// Every source the registry was filled from, one line each, with the selected source's detail and
    /// the load's own messages under it.
    void draw_content_screen();
    /// The layer as the game draws it, plus the pointer and one line saying what it is over.
    void draw_playtest_screen();
    /// The mine, in three passes that have to land in this order: what is under the layer (the void and
    /// the map's bounds), the layer itself (draw_world_layer), and the chrome over it
    /// (draw_world_overlay).
    void draw_world_screen();
    /// The game's own chrome over the layer: the pointer, and the two lines that say what the layer is,
    /// what the pointer is over and what the passes did. Drawn after the layer, so a zoomed-in map
    /// cannot paint over the status bar (measured: it used to).
    void draw_world_overlay();
    /// Where a container's panel goes and what it says. **Two passes draw it** - the words in the
    /// overlay and the pictures in their own image pass (a picture binds its own texture, the chrome is
    /// drawn with the glyph atlas) - and both ask this, so they cannot disagree about where a row is
    /// (the same reason the sandbox has one PaletteLayout for its two passes). One panel serves both
    /// places a container shows: the click panel at a plot's corner (section 1.27) and the selection
    /// panel at the top of the screen (section 1.31).
    struct ContainerPanelLayout {
        t2d::Aabb2 panel{};
        t2d::Vec2 size{};     ///< what the content needs, before it is placed
        f32 title_y = 0.0f;
        f32 first_row_y = 0.0f;
        f32 row_height = 0.0f;
        f32 picture = 0.0f;   ///< the square each row's picture fills
        f32 text_x = 0.0f;    ///< where a row's name starts, after the picture
        std::string title;
        std::vector<std::string> labels;   ///< one per kind of thing inside, localized (content_name.h)
        bool empty = false;
    };
    /// What a plot's container panel says and how big it is, before it is placed: the rows are the
    /// container's, in the order things arrived, and \p title is the caller's (a panel opening on a
    /// click says something slightly different from one a selection opened).
    [[nodiscard]] ContainerPanelLayout container_panel(const types::Tile& plot, std::string title) const;
    /// Puts \p layout's top left corner at \p anchor, and derives the row origins from where it landed.
    void place_panel_at(ContainerPanelLayout& layout, t2d::Vec2 anchor) const;
    /// Puts \p layout at the **top of \p area, centred** - where a double click's selection shows
    /// (section 1.31). Centred on the area rather than on the window, so it is centred on the thing it is
    /// telling you about, in whichever view asked.
    void place_panel_top_centre(ContainerPanelLayout& layout, t2d::Aabb2 area) const;
    /// The panel's words: the title, then one line per kind of thing inside, each saying how many there
    /// are. The picture on each line is the image pass's (draw_panel_images).
    void draw_container_panel(const ContainerPanelLayout& layout, const types::Container& container);
    /// The pictures on those lines: one per row, in the square the layout gave it. Their own pass,
    /// because each one is a texture of its own and the chrome is drawn with the glyph atlas.
    [[nodiscard]] ImagePassCost draw_panel_images(ore::RenderFrame& frame, const ore::Mat4& view_projection);
    /// The panel a plot's container shows through a **click**, at the plot's bottom-right corner
    /// (types/warehouse.h, section 1.27), and the one a **selection** shows at the top of the screen
    /// (section 1.31). Both are the same content in the same shape; only where they land differs.
    [[nodiscard]] ContainerPanelLayout corner_panel(const types::Tile& plot) const;
    [[nodiscard]] ContainerPanelLayout selection_panel(const types::Tile& plot, t2d::Aabb2 area) const;
    /// The panel a **task block** shows through a click: how far its chain has got and what the current
    /// step still asks for (docs/GAME_DESIGN.md section 1.52). The words are laid out like a container
    /// panel's rows but carry **no pictures**: a step names one item, and the row is a sentence, not a
    /// slot list. task_panel() builds it, corner_task_panel() hangs it at the plot's bottom-right corner,
    /// draw_task_panel() draws the words.
    [[nodiscard]] ContainerPanelLayout task_panel(const types::Tile& plot) const;
    [[nodiscard]] ContainerPanelLayout corner_task_panel(const types::Tile& plot) const;
    void draw_task_panel(const ContainerPanelLayout& layout);
    /// One wrapped line of a tutorial panel: the text (already localized and interpolated), the
    /// palette colour, and the measurement the panel's width and height and the NEXT hit box come
    /// from - one layout, asked by the draw pass and by the click test.
    struct TutorialPanelLine {
        std::string text;
        u32 color = 0;
        t2d::TextMetrics metrics{};
    };
    /// Where a tutorial panel lands and what it holds: the panel rectangle, the wrapping room, the
    /// lines in draw order (title, requirement or description, dialog text, NEXT) and, for a dialog
    /// tutorial whose current text is showing, the clickable rectangle around the blue NEXT line.
    struct TutorialPanelLayout {
        t2d::Aabb2 panel{};
        f32 inner_max = 0.0f;
        std::vector<TutorialPanelLine> lines;
        bool has_next = false;
        t2d::Aabb2 next_hit{};
    };
    /// The tutorial panels: one for each plot whose tutorial chain is still running, at the screen
    /// fraction the tutorial sub-object's ui:: x/y names (0,0 is the top left), showing ``tutorial.title
    /// current/total``, what the current detector asks for, and the tutorial's description (or, for a
    /// dialog tutorial, its optional description, current preset text and blue NEXT) - docs/GAME_DESIGN.md
    /// sections 1.59 and 1.64. Drawn over the layer as the last thing in the overlay. The layout is
    /// shared with dialog_next_clicked().
    void draw_tutorial_panels();
    [[nodiscard]] TutorialPanelLayout tutorial_panel_layout(const types::Tutorial& tutorial) const;
    /// Consumes a left press at \p point when it lands on the NEXT line of a running dialog tutorial
    /// (the topmost panel wins): advances that dialog's page and returns true. The press then does
    /// nothing else - no drag, no selection, no placement and no sidebar or map click.
    [[nodiscard]] bool dialog_next_clicked(t2d::Vec2 point);
    /// The plot a double click selected, or nullptr when nothing is selected any more - the layer was
    /// rebuilt, the plot there is gone, or it no longer holds anything.
    [[nodiscard]] const types::Tile* selected_plot() const;
    /// The same plot, for the code that changes it - paying for a building out of the warehouse that is
    /// selected is what a container is for (docs/GAME_DESIGN.md section 1.37). Null when nothing is selected.
    [[nodiscard]] types::Tile* selected_plot_to_change();
    /// A double click at \p cell: selects the plot there when it holds a container
    /// (types/tile.h), and clears the selection when there is nothing to show.
    void select_at(GridPos cell);
    /// Forgets the selection: the pointer clicked away from it, or the view left the layer.
    void clear_selection();
    /// Says what letting go of a dragged drop did: a box with no room has to say so
    /// (pointer_drag.h, types/drag_into.h).
    void report_release(ReleaseResult result);

    /// Where the content screen puts things. The lines of the list, the room left for the selected
    /// source and the room the load's messages take all come from one place, so the pass that draws
    /// and the pass that decides how many lines fit cannot disagree about either.
    struct ContentLayout {
        t2d::Aabb2 panel{};
        f32 left = 0.0f, right = 0.0f;
        f32 badge_width = 0.0f;    ///< the widest of FILE / PACK / MOD, so the ids line up
        f32 status_width = 0.0f;   ///< the widest of OK / PARTIAL / FAILED, so the counts line up
        f32 detail_column = 0.0f;  ///< where a detail line's value starts
        f32 list_top = 0.0f, list_bottom = 0.0f;
        f32 detail_y = 0.0f;
        f32 issues_y = 0.0f;
        usize visible_rows = 0;
        usize issues_shown = 0;    ///< messages drawn; the rest are counted on one more line
        bool issues_more = false;
    };
    [[nodiscard]] ContentLayout content_layout() const;

    [[nodiscard]] t2d::Aabb2 sandbox_grid_area() const;
    [[nodiscard]] t2d::Aabb2 sandbox_panel_area() const;
    [[nodiscard]] t2d::Aabb2 sandbox_status_area() const;
    /// Replaces the status line; \p error picks the colour.
    void set_status(std::string_view text, bool error = false);

    /// What is at \p pos, topmost layer first ("L1 machine #3 name | L0 structure #1 name", or "EMPTY").
    /// The status bar and the playtest's HUD both report a cell through this, so the two never disagree.
    [[nodiscard]] std::string cell_text(GridPos pos) const;
    /// The view as the status bar reports it: pixels per cell, visible cells, and a warning when the
    /// last frame lost quads.
    [[nodiscard]] std::string view_text() const;

    /// One row of the interface at \p size_px: the font's own line box, never tighter than the
    /// 1.45 x size rhythm the panels are laid out with. A row, the background behind it and the text
    /// in it all come from this one number, which is what keeps a highlight on top of its text.
    [[nodiscard]] f32 line_for(u16 size_px) const;
    /// Draws one localized line and returns the y for the next one.
    f32 draw_line(f32 x, f32 y, u16 size_px, u32 color, std::string_view text, f32 max_width = 0.0f);
    /// Draws one line clipped to \p max_width with an ellipsis: a wrapped path in a status bar would
    /// land on the line below it.
    f32 draw_fitted(f32 x, f32 y, u16 size_px, u32 color, std::string_view text, f32 max_width);
    /// A localized label followed by a value at a fixed column. A non zero \p value_max_width clips
    /// the value instead of letting it run into the next column.
    f32 draw_pair(f32 x, f32 y, f32 value_column, u16 size_px, std::string_view label,
                  std::string_view value, u32 label_color, u32 value_color, f32 value_max_width = 0.0f);

    MineOptions options_{};
    Screen screen_ = Screen::Start;
    MenuModel menu_{};
    SessionConfig session_{};
    /// The new game screen's field and focus, and the locale id of its last refusal ("" when none).
    TextInput save_name_{};
    SaveNameFocus save_name_focus_ = SaveNameFocus::Input;
    const char* save_name_error_ = "";
    /// The name field's rectangle, in framebuffer pixels, from the last draw: where the IME's
    /// candidate window is anchored.
    t2d::Aabb2 save_name_field_{};
    /// What the window's platform text input (fcitx5 on Wayland) was last asked to be, so it is
    /// enabled and disabled on changes rather than every frame (docs/GAME_DESIGN.md section 1.49).
    bool text_input_enabled_ = false;
    /// What the save list screen shows: the slots, what is open under them, and the selected row.
    SaveListModel save_list_{};
    /// The slot this game belongs to: where F7/F8 and the automatic save write. Empty until a game is
    /// started from the start menu; --save and --load still outrank it (see save_file_path()).
    std::string active_save_path_;
    /// Filled from the designer's content data; a save stores the ids this hands out plus the table
    /// that maps them back to names (see registry.h).
    ContentRegistry registry_{};
    /// The single layer the sandbox screen paints on, and the message the last action left behind.
    SandboxModel sandbox_{};
    /// The mine the session is playing: its seed, its layer shape, the generator that describes its
    /// layers, and the one layer that is in memory. Built when the mine is entered.
    MineWorld world_{};
    /// The world view's camera. A god view like the sandbox's - there is no player character anywhere
    /// in this file (docs/GAME_DESIGN.md section 1.11) - but this one looks at the game's own layer.
    t2d::Camera2D world_camera_{};
    /// What the game's pointer is over, if anything. Not the sandbox's cursor: the two are different
    /// views with different pointers, and neither moves the other.
    std::optional<GridPos> world_pointer_{};
    /// What the game's pointer is **doing**: a drop it picked up, and where inside it the pointer took
    /// hold (pointer_drag.h). The first thing the pointer does to the mine - what else it may do to a
    /// cell is the action table the designer has not given yet (docs/GAME_DESIGN.md section 7.14).
    PointerDrag world_drag_{};
    /// Two presses on one cell inside a window are one gesture: a **double click** (double_click.h), which
    /// is what selects a plot that holds a container (docs/GAME_DESIGN.md section 1.31).
    DoubleClick double_click_{};
    /// The cell that double click selected, while its plot still holds a container: the top of the screen
    /// says what that container holds. A cell and not a plot pointer, because a reload rebuilds the layer
    /// and the plot at that cell may not be the one that was selected.
    GridPos selected_cell_{};
    bool has_selection_ = false;
    /// The plot the **playtest** selected. The sandbox keeps content references and not plots, so this one
    /// is built from the definition of the content in that cell and lives until the selection changes
    /// (types/tile_definition.h); it is what its panel asks for what it holds.
    /// The build sidebar: what the player may pick, and what is picked (docs/GAME_DESIGN.md section 1.36).
    /// It is filled from the registry when a layer is entered, drawn over the map by the world view, and
    /// answered clicks there - the model itself knows nothing about pixels (mine/build_sidebar.h).
    BuildSidebar sidebar_{};
    /// Which buildings this save has unlocked: what the sidebar offers and nothing else
    /// (docs/GAME_DESIGN.md sections 1.36, 1.44). A new save starts from the data's defaults; a reload
    /// carries the state across **by name** (mine/building_unlocks.h).
    BuildingUnlocks unlocked_{};
    /// Which research nodes this mine has studied (docs/GAME_DESIGN.md section 1.50): read by the tree
    /// screen, written into the save's RSCH chunk, carried across a reload by name.
    ResearchState research_{};
    /// The tree the research screen draws (rebuilt when it opens), which category and node are chosen,
    /// and far the graph is panned with WASD (docs/GAME_DESIGN.md section 1.50).
    ResearchTree research_tree_{};
    /// One plot preview per tree node, made when the screen opens: what the content's own get_preview()
    /// answers, drawn as the node's icon (section 1.50).
    std::vector<types::TilePreview> research_previews_;
    usize research_category_ = 0;
    std::optional<usize> research_selected_{};
    std::optional<usize> research_hovered_{};
    t2d::Vec2 research_pan_{};
    /// Draws it and answers a click on it. Returns true when the click was the sidebar's, so the map does
    /// not also act on it.
    /// Seconds of world time since the game started: what turns a drill's top (section 1.38).
    t2d::f32 world_seconds_ = 0.0f;
    /// Seconds spent in the world view since the last save: what maybe_autosave() counts towards
    /// options_.autosave_seconds. A save, a load and entering a mine all start it again (section 1.47).
    f32 autosave_elapsed_ = 0.0f;
    /// The rectangle a plot covers on the screen, from the camera the map is drawn with.
    [[nodiscard]] t2d::Aabb2 plot_box_on_screen(const types::Tile& plot) const;
    void draw_builds(ore::RenderFrame& frame, const ore::Mat4& view_projection);
    /// Submits the screen's own build-completed trigger to the whole game's event table
    /// (RuntimeContext::events, docs/GAME_DESIGN.md sections 1.57 and 1.58). Called once at startup, after
    /// the first load_content(); triggers are code, not save state, and every world the screen builds or
    /// loads later is handed the same table (MineWorld::use_events).
    void install_event_triggers();
    void draw_build_sidebar();
    void draw_sidebar_button(const BuildSidebar::Layout& layout);
    [[nodiscard]] bool sidebar_click(t2d::Vec2 point);
    std::unique_ptr<types::Tile> playtest_selected_{};
    /// A double click in the playtest selects a plot that holds a container, and its contents show at the
    /// top of the screen, exactly as in the world view (docs/GAME_DESIGN.md section 1.31).
    void select_playtest_at(GridPos cell);
    void clear_playtest_selection();
    /// The playtest's chrome that has to land **over** the map's pictures: the pointer, the box round the
    /// selection and the selection's panel. The art is its own pass after the chrome's, so anything drawn
    /// with the chrome would be painted over by it (docs/GAME_DESIGN.md section 1.31).
    void draw_playtest_over_art();
    /// What the two passes did in the frame that was last drawn: scenery brought up to date, and plots
    /// that took their turn. The HUD says so, because "the mine runs" has to be visible somewhere.
    usize world_refreshed_ = 0;
    usize world_ticked_ = 0;
    /// Everything the game's registry is filled from. Owns the loaded libraries, so it outlives every
    /// call into them.
    ContentPipeline content_{};
    std::string status_{};
    bool status_is_error_ = false;
    /// True while the sandbox is being playtested rather than edited. It is a mode of the sandbox
    /// screen, not a fourth screen: the layer, the camera and the content stay the same, only the
    /// chrome and the input change.
    bool playtest_ = false;
    /// True once a pointer has actually been seen. The playtest's pointer follows the mouse, but a
    /// scripted run has no mouse at all (--pointer puts the pointer somewhere on purpose, and the
    /// debug input server may move it later): until one exists, the scripted pointer is the pointer.
    bool mouse_seen_ = false;
    /// The content list, and the screen Escape goes back to. It is opened from the start screen and
    /// from the sandbox, and both expect to get where they came from.
    ContentListModel content_list_{};
    Screen return_screen_ = Screen::Start;

    t2d::Locale locale_{};
    Scope<t2d::Font> latin_font_;
    Scope<t2d::Font> cjk_font_;
    t2d::FontSet fonts_{};
    Scope<t2d::TextRenderer> text_;

    Scope<t2d::SpriteBatch> batch_;
    Scope<ore::rhi::Sampler> sampler_;
    /// Content art: one texture per content entry that ships a picture, keyed "kind:name".
    std::unordered_map<std::string, Scope<ore::rhi::Texture>> content_textures_;
    Scope<ore::rhi::Sampler> image_sampler_;
    std::vector<std::string> image_errors_;
    /// The game's own content pack, found once at startup: beside the executable, or in the source
    /// tree when the game is being run out of a build directory (vanilla_content_pack). It is loaded
    /// before anything a command line names.
    std::string shipped_content_;
    /// Quads the batch refused in the last frame (both passes): a frame that lost quads is a frame the
    /// screen must not pretend is complete.
    u32 dropped_quads_ = 0;
    f32 unit_ = 2.0f;      ///< layout unit derived from the window height
    u16 body_px_ = 16;     ///< text size the interface is drawn at
};

} // namespace mine

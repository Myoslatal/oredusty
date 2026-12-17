#include <mine/app.h>

#include <mine/content_name.h>
#include <mine/game_save.h>

#include <mine/content_search.h>

#include <mine/types/tile_definition.h>

#include <t2d/core/cli.h>
#include <t2d/core/executable.h>
#include <t2d/core/log.h>
#include <t2d/core/time.h>

#include <t2d/save/archive.h>

#include <ore/core/image.h>
#include <ore/platform/input.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

namespace mine {
namespace {

// The tutorial system indexes its input by GLFW's key codes (types/tutorial_input.h), and so does the
// engine's ore::Key: every key a tutorial can name has to agree between the two enums, checked here so
// the engine moving a code is a build failure and not a detector that silently stops matching.
#define MINE_TUTORIAL_KEY_AGREES(name)                                                                 \
    static_assert(static_cast<i32>(ore::Key::name) == static_cast<i32>(types::TutorialKey::name),      \
                  "TutorialKey::" #name " must equal ore::Key::" #name)
MINE_TUTORIAL_KEY_AGREES(Space);
MINE_TUTORIAL_KEY_AGREES(Apostrophe);
MINE_TUTORIAL_KEY_AGREES(Comma);
MINE_TUTORIAL_KEY_AGREES(Minus);
MINE_TUTORIAL_KEY_AGREES(Period);
MINE_TUTORIAL_KEY_AGREES(Slash);
MINE_TUTORIAL_KEY_AGREES(Num0);
MINE_TUTORIAL_KEY_AGREES(Num1);
MINE_TUTORIAL_KEY_AGREES(Num2);
MINE_TUTORIAL_KEY_AGREES(Num3);
MINE_TUTORIAL_KEY_AGREES(Num4);
MINE_TUTORIAL_KEY_AGREES(Num5);
MINE_TUTORIAL_KEY_AGREES(Num6);
MINE_TUTORIAL_KEY_AGREES(Num7);
MINE_TUTORIAL_KEY_AGREES(Num8);
MINE_TUTORIAL_KEY_AGREES(Num9);
MINE_TUTORIAL_KEY_AGREES(Semicolon);
MINE_TUTORIAL_KEY_AGREES(Equal);
MINE_TUTORIAL_KEY_AGREES(A);
MINE_TUTORIAL_KEY_AGREES(B);
MINE_TUTORIAL_KEY_AGREES(C);
MINE_TUTORIAL_KEY_AGREES(D);
MINE_TUTORIAL_KEY_AGREES(E);
MINE_TUTORIAL_KEY_AGREES(F);
MINE_TUTORIAL_KEY_AGREES(G);
MINE_TUTORIAL_KEY_AGREES(H);
MINE_TUTORIAL_KEY_AGREES(I);
MINE_TUTORIAL_KEY_AGREES(J);
MINE_TUTORIAL_KEY_AGREES(K);
MINE_TUTORIAL_KEY_AGREES(L);
MINE_TUTORIAL_KEY_AGREES(M);
MINE_TUTORIAL_KEY_AGREES(N);
MINE_TUTORIAL_KEY_AGREES(O);
MINE_TUTORIAL_KEY_AGREES(P);
MINE_TUTORIAL_KEY_AGREES(Q);
MINE_TUTORIAL_KEY_AGREES(R);
MINE_TUTORIAL_KEY_AGREES(S);
MINE_TUTORIAL_KEY_AGREES(T);
MINE_TUTORIAL_KEY_AGREES(U);
MINE_TUTORIAL_KEY_AGREES(V);
MINE_TUTORIAL_KEY_AGREES(W);
MINE_TUTORIAL_KEY_AGREES(X);
MINE_TUTORIAL_KEY_AGREES(Y);
MINE_TUTORIAL_KEY_AGREES(Z);
MINE_TUTORIAL_KEY_AGREES(LeftBracket);
MINE_TUTORIAL_KEY_AGREES(Backslash);
MINE_TUTORIAL_KEY_AGREES(RightBracket);
MINE_TUTORIAL_KEY_AGREES(GraveAccent);
MINE_TUTORIAL_KEY_AGREES(Escape);
MINE_TUTORIAL_KEY_AGREES(Enter);
MINE_TUTORIAL_KEY_AGREES(Tab);
MINE_TUTORIAL_KEY_AGREES(Backspace);
MINE_TUTORIAL_KEY_AGREES(Insert);
MINE_TUTORIAL_KEY_AGREES(Delete);
MINE_TUTORIAL_KEY_AGREES(Right);
MINE_TUTORIAL_KEY_AGREES(Left);
MINE_TUTORIAL_KEY_AGREES(Down);
MINE_TUTORIAL_KEY_AGREES(Up);
MINE_TUTORIAL_KEY_AGREES(PageUp);
MINE_TUTORIAL_KEY_AGREES(PageDown);
MINE_TUTORIAL_KEY_AGREES(Home);
MINE_TUTORIAL_KEY_AGREES(End);
MINE_TUTORIAL_KEY_AGREES(F1);
MINE_TUTORIAL_KEY_AGREES(F2);
MINE_TUTORIAL_KEY_AGREES(F3);
MINE_TUTORIAL_KEY_AGREES(F4);
MINE_TUTORIAL_KEY_AGREES(F5);
MINE_TUTORIAL_KEY_AGREES(F6);
MINE_TUTORIAL_KEY_AGREES(F7);
MINE_TUTORIAL_KEY_AGREES(F8);
MINE_TUTORIAL_KEY_AGREES(F9);
MINE_TUTORIAL_KEY_AGREES(F10);
MINE_TUTORIAL_KEY_AGREES(F11);
MINE_TUTORIAL_KEY_AGREES(F12);
MINE_TUTORIAL_KEY_AGREES(LeftShift);
MINE_TUTORIAL_KEY_AGREES(LeftControl);
MINE_TUTORIAL_KEY_AGREES(LeftAlt);
MINE_TUTORIAL_KEY_AGREES(RightShift);
MINE_TUTORIAL_KEY_AGREES(RightControl);
MINE_TUTORIAL_KEY_AGREES(RightAlt);
#undef MINE_TUTORIAL_KEY_AGREES

/// The frame's keyboard state in the shape the tutorial system reads: one byte per supported key code
/// for down, pressed and released. A detector can only name a key in TutorialKey, so only those codes
/// are copied; the loop is the array's size, not a table.
[[nodiscard]] types::TutorialInput tutorial_input_from(const ore::InputState& state) {
    types::TutorialInput input;
    for (i32 code = 0; code < types::kTutorialKeyCodeCount; ++code) {
        const ore::Key key = static_cast<ore::Key>(code);
        const usize index = static_cast<usize>(code);
        input.down[index] = state.key_down(key) ? 1u : 0u;
        input.pressed[index] = state.key_pressed(key) ? 1u : 0u;
        input.released[index] = state.key_released(key) ? 1u : 0u;
    }
    return input;
}

/// Colours are built with make_rgba: the packed layout is 0xAABBGGRR, so writing a hex literal as if it
/// were 0xRRGGBBAA silently swaps red and blue.
struct Palette {
    u32 background = ore::make_rgba(20, 16, 14);
    u32 panel_fill = ore::make_rgba(34, 26, 22, 240);
    u32 panel_edge = ore::make_rgba(58, 44, 36);
    u32 text = ore::make_rgba(232, 224, 216);
    u32 text_dim = ore::make_rgba(154, 140, 130);
    u32 accent = ore::make_rgba(246, 200, 70);
    u32 highlight = ore::make_rgba(246, 200, 70, 70);
    u32 warning = ore::make_rgba(111, 208, 246);
    /// The dialog tutorial's NEXT line: a clearly blue clickable text (docs/GAME_DESIGN.md 1.64).
    u32 dialog_next = ore::make_rgba(110, 180, 255);
    u32 error = ore::make_rgba(240, 120, 110);
    u32 grid_background = ore::make_rgba(14, 12, 11);
    u32 grid_line = ore::make_rgba(48, 40, 34);
    u32 grid_edge = ore::make_rgba(96, 78, 62);
    u32 missing = ore::make_rgba(168, 66, 60);
};
constexpr Palette kPalette{};

/// The research screen's node boxes and the space between columns and rows, in interface units. The
/// layout multiplies them by unit_, and a node's place in that grid comes from the model's column/row
/// (docs/GAME_DESIGN.md section 1.50).
constexpr f32 kResearchNodeWidth = 42.0f;
constexpr f32 kResearchNodeHeight = 42.0f;
constexpr f32 kResearchNodeGapX = 40.0f;
constexpr f32 kResearchNodeGapY = 22.0f;

/// Fonts are looked up in the usual system locations; the command line can override both.
constexpr const char* kLatinCandidates[] = {
    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
};
constexpr const char* kCjkCandidates[] = {
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/noto-cjk/NotoSerifCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSerifCJK-Regular.ttc",
};

/// Loads the first candidate that parses.
[[nodiscard]] Scope<t2d::Font> load_first_font(const char* const* candidates, usize count,
                                               const std::string& override_path) {
    const auto try_load = [](const std::string& path, u32 face) -> Scope<t2d::Font> {
        std::string error;
        std::optional<t2d::Font> font = t2d::Font::load(path, face, &error);
        if (!font.has_value()) {
            T2D_WARN("font '{}' face {}: {}", path, face, error);
            return nullptr;
        }
        T2D_INFO("font: '{} {}' ({} glyphs, {} outlines) from {}", font->family_name(), font->style_name(),
                 font->metrics().glyph_count, font->outline_kind(), path);
        return t2d::make_scope<t2d::Font>(std::move(*font));
    };
    if (!override_path.empty()) return try_load(override_path, 0);
    for (usize index = 0; index < count; ++index) {
        if (Scope<t2d::Font> font = try_load(candidates[index], 0); font != nullptr) return font;
    }
    return nullptr;
}

/// Picks the face of a CJK collection that matches the language: Simplified and Traditional Chinese
/// are different faces of the same file (Noto Sans CJK carries ten), and they really do draw some
/// characters differently.
[[nodiscard]] u32 pick_cjk_face(const std::string& path, t2d::Language language) {
    const std::vector<std::pair<std::string, std::string>> names = t2d::Font::face_names(path);
    if (names.size() <= 1) return 0;
    const char* wanted = language == t2d::Language::TraditionalChinese ? "TC" : "SC";
    for (usize index = 0; index < names.size(); ++index) {
        // "Noto Sans CJK SC" / "Noto Sans Mono CJK SC": the plain family is preferred over the mono one.
        if (names[index].first.find(wanted) == std::string::npos) continue;
        if (names[index].first.find("Mono") != std::string::npos) continue;
        return static_cast<u32>(index);
    }
    return 0;
}

/// A localized pattern is a runtime string, so vformat rather than format.
template <class... Args>
[[nodiscard]] std::string format_localized(std::string_view pattern, Args&&... args) {
    return std::vformat(pattern, std::make_format_args(args...));
}

/// The screen's own reaction to a build finishing: the log line a player's bug report carries. It is a
/// trigger on the whole game's event table - code, not save state - submitted once at startup by
/// install_event_triggers() and living as long as the content does, so every world and layer the screen
/// builds or loads fires it (docs/GAME_DESIGN.md sections 1.57 and 1.58).
void log_build_completed(std::string_view name, GridPos at) {
    T2D_INFO("world: built {} at {},{}", name, at.x, at.y);
}

/// The game's own content pack: the "content" directory beside the executable, which is where a game
/// that has been copied somewhere finds itself (content_search.h) - and a build tree has one too, put
/// there by the build, so that what runs is what was built. The source tree is the fallback for a run
/// that has neither (a bare executable): a designer who edits content rebuilds, and the copy beside
/// the game is what the run reads.
///
/// It is a pack like any other (content_pack.h); what makes it the game's own is that it registers
/// first (docs/MODS.md), so the ids it hands out are the ones that never move.
[[nodiscard]] std::string vanilla_content_pack() {
    std::error_code code;
    const std::string beside = content_beside(t2d::executable_path());
    if (!beside.empty() && std::filesystem::is_directory(beside, code)) return beside;
    const std::string source = std::string(T2D_SOURCE_DIR) + "/games/mine/content";
    if (std::filesystem::is_directory(source, code)) return source;
    T2D_WARN("content: the game's own content pack is missing (looked in '{}' and '{}')", beside, source);
    return {};
}

/// Writes a whole file; false when it cannot be written.
[[nodiscard]] bool write_binary_file(const std::string& path, t2d::ConstSpan<const u8> bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return file.good();
}

/// The longest prefix of \p value that fits \p max_width, with an ellipsis when something was
/// dropped. Characters are removed a UTF-8 character at a time, so a Chinese path is never cut in half.
[[nodiscard]] std::string fit_text(const t2d::TextRenderer& text, const t2d::FontSet& fonts,
                                   const t2d::TextStyle& style, std::string_view value, f32 max_width) {
    std::string fitted{value};
    if (max_width <= 0.0f || text.measure(fitted, fonts, style).width <= max_width) return fitted;
    constexpr std::string_view kEllipsis = "...";
    while (!fitted.empty() && text.measure(std::string(fitted) + std::string(kEllipsis), fonts, style).width > max_width) {
        usize cut = fitted.size() - 1;
        while (cut > 0 && (static_cast<u8>(fitted[cut]) & 0xC0u) == 0x80u) --cut;
        fitted.resize(cut);
    }
    return fitted.empty() ? fitted : fitted + std::string(kEllipsis);
}

/// Where a content entry's picture lives in the image atlas. Kind and name together, because two
/// kinds may use the same name.
[[nodiscard]] std::string image_key(ContentKind kind, std::string_view name, std::string_view part = {}) {
    // A content entry has one picture, and a drill has two: the base and the top that turns on it, which is
    // the part (docs/GAME_DESIGN.md section 1.38).
    return part.empty() ? std::format("{}:{}", content_kind_name(kind), name)
                        : std::format("{}:{}.{}", content_kind_name(kind), name, part);
}

/// A cell fill that reads as a colour instead of as a lamp: the palette colour pulled towards the
/// background, with the full strength colour kept for the label and the outline.
[[nodiscard]] u32 dim_color(u32 color, f32 factor) {
    const auto channel = [&](u32 shift) {
        return static_cast<u32>(std::clamp(static_cast<f32>((color >> shift) & 0xFFu) * factor, 0.0f, 255.0f));
    };
    return ore::make_rgba(channel(0), channel(8), channel(16));
}

} // namespace

MineApp::~MineApp() = default;

void MineApp::on_configure(ore::AppConfig& config) {
    config.name = "Mine";
    config.window.title = "Mine";
    config.window.width = 1280;
    config.window.height = 720;
    config.depth_format = VK_FORMAT_UNDEFINED; // the interface is pure 2D
    config.stats_interval = 0.0f;
    // A sandbox frame draws the map in two passes (colours, then pictures), each of which can hold up
    // to kMaxCellQuads quads of 20 bytes: 4 MiB of ring is what keeps a zoomed out map of hundreds of
    // cells per side inside one frame instead of being dropped.
    config.upload_segment_size = 4ull << 20;
    // Escape is handled per screen: on the start screen it quits; in the mine it saves the mine and
    // goes back to the start menu's save page (docs/GAME_DESIGN.md section 1.49).
    config.quit_on_escape = false;
    // The window platform is left at Auto: a Wayland session is the native one now that Ore carries
    // zwp_text_input_v3 itself (section 1.49). --platform x11 is still there as a fallback.
}

ore::ConstSpan<ore::CliOption> MineApp::cli_options() const {
    static const ore::CliOption kOptions[] = {
        {"world", "<story|endless|sandbox>", "which content pipeline produces the mine"},
        {"seed", "<n>", "seed for an endless world"},
        {"host", "<0|1>", "run as the host of the session"},
        {"connect", "<host:port>", "join a session instead of starting one"},
        {"start", "<0|1>", "skip the start screen and open the session screen directly"},
        {"lang", "<code>", "interface language: en, zh-Hans, zh-Hant"},
        {"font", "<path>", "Latin font file (default: the first system font found)"},
        {"cjk-font", "<path>", "CJK font file used for Chinese text"},
        {"ui-text", "<path>", "interface strings (.ecfg); defaults to assets/text/ui.ecfg"},
        {"content", "<dir>", "a content pack directory to load after the game's own; repeatable"},
        {"grid", "<WxH>", "sandbox map size (default 40x24)"},
        {"tile-layers", "<n>", "how many tile layers the sandbox map has (default 1)"},
        {"layer", "<n>", "which tile layer the sandbox starts on (default 0)"},
        {"fill", "<none|bands|scatter>", "sandbox debug fill: the palette laid out, never content"},
        {"fill-layer", "<n|all>", "which tile layers the fill writes into (default: the active one)"},
        {"packs", "<dir>", "a pack directory, or a directory of them; repeatable, defaults to ./packs"},
        {"mods", "<dir>", "directory of mod packages to load; repeatable"},
        {"view", "<x,y[,zoom]>", "sandbox: look at this cell instead of fitting the whole map"},
        {"layout", "<path>", "sandbox layout file: loaded at startup, written by F2"},
        {"save-layout", "<path>", "write the sandbox layout once at shutdown (scripted runs)"},
        {"dump-layer", "<0|1>", "write the sandbox layer as text to the log at shutdown"},
        {"playtest", "<0|1>", "start the sandbox in the playtest: the layer as the game draws it"},
        {"pointer", "<x,y>", "playtest: put the pointer on this cell (a scripted run has no mouse)"},
        {"content-list", "<0|1>", "open the list of loaded content packs and mods at startup"},
        {"world-view", "<0|1>", "open the world view at startup: into the mine, on --mine-layer"},
        {"mine-layer", "<n>", "which layer of the mine the world view opens on (default 0)"},
        {"layer-fill", "<none|bands|scatter>", "world view debug fill: the registry laid out in the layer"},
        {"layer-drops", "<0|1>", "world view debug fill: one of every registered drop, laid out in the layer"},
        {"layer-drills", "<0|1>", "world view debug fill: one of every registered drill, each on a cell that has ore"},
        {"save", "<path>", "where F7 writes and F8 reads the mine (default save.t2dsave)"},
        {"load", "<path>", "start in this save, straight into the world view; F7/F8 use --save"},
        {"autosave-seconds", "<n>",
         "save the mine by itself this often while it is played (0 off; default 300)"},
    };
    return ore::ConstSpan<ore::CliOption>(kOptions, std::size(kOptions));
}

void MineApp::load_localisation() {
    // The strings are packaged beside the executable, the way the content and the shaders are; a run
    // from the build tree finds the ones in the source tree instead, so the designer editing a string
    // and the game showing it are the same file (see vanilla_content_pack above).
    const std::string path = [&] {
        if (!options_.ui_text_path.empty()) return options_.ui_text_path;
        std::error_code code;
        const std::string beside = ui_text_beside(t2d::executable_path());
        if (!beside.empty() && std::filesystem::is_regular_file(beside, code)) return beside;
        return std::string(T2D_SOURCE_DIR) + "/assets/text/ui.ecfg";
    }();
    t2d::EcfgError error;
    std::vector<std::string> unknown;
    std::optional<t2d::EcfgDocument> document = t2d::EcfgDocument::load(path, &error);
    if (!document.has_value()) {
        // A string file that says __not_main is "skip" is not read, and that is not a failure to report.
        if (t2d::ecfg_skipped(error)) return;
        T2D_WARN("interface strings '{}': {}", path, error.describe(path));
        return;
    }
    locale_ = t2d::Locale::from_ecfg(*document, &unknown);
    locale_.set_language(options_.language.value_or(t2d::Language::English));
    menu_.set_language(locale_.language());
    T2D_INFO("locale: {} ({} strings, {} missing) from {}", t2d::language_code(locale_.language()),
             locale_.count(locale_.language()), locale_.missing_for_active_language().size(), path);
}

void MineApp::load_fonts() {
    latin_font_ = load_first_font(kLatinCandidates, std::size(kLatinCandidates), options_.font_path);
    const std::string cjk_path = [&] {
        if (!options_.cjk_font_path.empty()) return options_.cjk_font_path;
        for (const char* candidate : kCjkCandidates) {
            if (t2d::read_binary(candidate).has_value()) return std::string(candidate);
        }
        return std::string{};
    }();
    if (!cjk_path.empty()) {
        const u32 face = pick_cjk_face(cjk_path, locale_.language());
        std::string error;
        std::optional<t2d::Font> font = t2d::Font::load(cjk_path, face, &error);
        if (font.has_value()) {
            T2D_INFO("font: '{} {}' face {} ({} glyphs, {} outlines) from {}", font->family_name(),
                     font->style_name(), face, font->metrics().glyph_count, font->outline_kind(), cjk_path);
            cjk_font_ = t2d::make_scope<t2d::Font>(std::move(*font));
        } else {
            T2D_WARN("CJK font '{}' face {}: {}", cjk_path, face, error);
        }
    }
    fonts_.latin = latin_font_.get();
    fonts_.cjk = cjk_font_.get();
    if (fonts_.latin == nullptr) T2D_ERROR("no usable Latin font: text will not render");
}

void MineApp::on_start() {
    // The interface scale follows the window: 14 px text at 720p, 20 px at 1200p.
    const f32 height = static_cast<f32>(renderer().height());
    unit_ = std::max(1.0f, std::floor(height / 300.0f));
    body_px_ = static_cast<u16>(std::max(14.0f, 5.0f * unit_));

    load_localisation();
    shipped_content_ = vanilla_content_pack();
    // The game's content, its packs and its mods, loaded once at startup: a session reports what it
    // has before anything is created, and the sandbox reloads the same set with F5.
    (void)load_content();
    // The screen's own trigger goes onto the whole game's event table once, after the first load: it
    // lives as long as the content does, so a new world, a load and an F5 reload all keep it without
    // resubmitting anything (docs/GAME_DESIGN.md sections 1.57 and 1.58).
    install_event_triggers();
    menu_.set_mode(options_.session.mode);
    menu_.set_seed(options_.session.seed);
    session_ = options_.session;
    if (options_.start_immediately) {
        screen_ = options_.session.mode == Mode::Sandbox ? Screen::Sandbox : Screen::Session;
    }

    ore::rhi::GraphicsContext& context = this->context();
    t2d::SpriteBatch::Options batch_options;
    batch_options.color_format = renderer().color_format();
    batch_options.depth_format = renderer().depth_format();
    // The map pass alone can want 16k quads (sandbox_draw_range), plus grid lines, labels and the
    // panel, so the batch is sized for the frame rather than for a screen of text.
    batch_options.max_quads = 32768;
    batch_options.vertex_shader_path = shader_path("sprite.vert.spv");
    batch_options.fragment_shader_path = shader_path("sprite.frag.spv");
    batch_ = t2d::SpriteBatch::create(context, batch_options);
    if (batch_ == nullptr) T2D_FATAL("the sprite batch could not be created");

    load_fonts();
    t2d::GlyphAtlas::Options atlas_options;
    atlas_options.page_size = 2048;
    atlas_options.max_pages = 1;
    text_ = t2d::TextRenderer::create(context, atlas_options);
    if (text_ == nullptr) T2D_FATAL("the text renderer could not be created");
    // Rectangles come from the same texture as the text, so the batch samples the atlas's white texel.
    batch_->set_white_texel(text_->atlas().white_uv());

    ore::rhi::SamplerDesc sampler_desc;
    sampler_desc.min_filter = VK_FILTER_LINEAR; // glyphs are anti-aliased: linear keeps them smooth
    sampler_desc.mag_filter = VK_FILTER_LINEAR;
    sampler_desc.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_ = ore::rhi::Sampler::create(context.device(), sampler_desc);
    // Pack art gets its own sampler: nearest, so a picture drawn on a grid stays crisp and the atlas
    // cells cannot bleed into each other through a linear filter.
    ore::rhi::SamplerDesc image_sampler_desc;
    image_sampler_desc.min_filter = VK_FILTER_NEAREST;
    image_sampler_desc.mag_filter = VK_FILTER_NEAREST;
    image_sampler_desc.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    image_sampler_ = ore::rhi::Sampler::create(context.device(), image_sampler_desc);
    if (screen_ == Screen::Sandbox) open_sandbox();
    // The mine, when a scripted run asks to be taken straight into it: the session screen's Enter is
    // the same call. A save it names is the whole mine, so it is read instead of a new world being
    // built: loading one file twice has to give the same mine (docs/SAVE.md). A file that cannot be
    // read leaves the start screen, which is where the log and the status line say why.
    if (!options_.load_path.empty()) {
        if (!load_game_file(options_.load_path)) screen_ = Screen::Start;
    } else if (options_.world_view) {
        open_world();
    }
    // The list is opened last: it reports what the load above actually put in the registry, and a
    // scripted run has no keyboard to press the key that opens it on.
    if (options_.content_list) open_content_list(screen_ == Screen::Sandbox ? Screen::Sandbox : Screen::Start);
}

void MineApp::on_update(f32 delta_seconds) {
    // The world's own clock: what a drill's top is turned by (section 1.38). It runs on the frame's time and
    // not on the wall clock, so a paused or headless run turns at the speed the frames say.
    world_seconds_ += delta_seconds;
    switch (screen_) {
        case Screen::Start: handle_start_input(); break;
        case Screen::Session: handle_session_input(); break;
        case Screen::Sandbox: handle_sandbox_input(delta_seconds); break;
        case Screen::Content: handle_content_input(); break;
        case Screen::World: handle_world_input(delta_seconds); break;
        case Screen::Research: handle_research_input(delta_seconds); break;
        case Screen::SaveName: handle_save_name_input(); break;
        case Screen::SaveList: handle_save_list_input(); break;
    }
    // The tutorial's main system reads this frame's key edges, so it runs on the world screen only: the
    // research page or the content list pauses it (docs/GAME_DESIGN.md section 1.59). The layer takes
    // the input and the frame's seconds; its return value is the events, which tick_tutorials already
    // logged, so nothing here needs it.
    if (screen_ == Screen::World && world_.has_layer()) {
        types::TutorialInput tutorial_input = tutorial_input_from(input());
        types::TutorialResearchProbe research_probe{this, &MineApp::tutorial_research_probe};
        tutorial_input.research = &research_probe;
        (void)world_.layer().tick_tutorials(tutorial_input, delta_seconds);
    }
    // The platform text input (fcitx5 and the other IMEs on Wayland) is on only while the name field
    // has the focus: every other screen, and the buttons on this one, turn it off. On X11 this is a
    // no-op and GLFW's char callback keeps carrying the IME's committed text (section 1.49).
    const bool text_focused = screen_ == Screen::SaveName && save_name_focus_ == SaveNameFocus::Input;
    if (window() != nullptr) {
        if (text_focused != text_input_enabled_) {
            window()->set_text_input_enabled(text_focused);
            text_input_enabled_ = text_focused;
        }
        if (text_focused && save_name_field_.max.x > save_name_field_.min.x) {
            // The field is laid out in framebuffer pixels; the IME wants window content pixels, and
            // pixel_scale is the exact factor between the two.
            const ore::PixelScale scale = window()->pixel_scale();
            const f32 sx = scale.x > 0.0f ? scale.x : 1.0f;
            const f32 sy = scale.y > 0.0f ? scale.y : 1.0f;
            const f32 width = save_name_field_.max.x - save_name_field_.min.x;
            const f32 height = save_name_field_.max.y - save_name_field_.min.y;
            window()->set_text_input_cursor_rect(
                static_cast<i32>(save_name_field_.min.x / sx), static_cast<i32>(save_name_field_.min.y / sy),
                static_cast<i32>(width / sx), static_cast<i32>(height / sy));
        }
    }
    // The automatic save counts this frame after the world has taken its turn, so a period is a period of
    // the mine and not of the loop (docs/GAME_DESIGN.md section 1.47).
    maybe_autosave(delta_seconds);
    // Headless runs have no vsync: without pacing the loop would spin and a screenshot would be taken
    // before the interface settled.
    if (config().headless) {
        constexpr f32 kFrameSeconds = 1.0f / 60.0f;
        const f32 remaining = kFrameSeconds - delta_seconds;
        if (remaining > 0.0f) t2d::sleep_ms(static_cast<u32>(remaining * 1000.0f + 0.5f));
    }
}

void MineApp::handle_start_input() {
    // The input state comes from the application rather than from a window: a headless run has one
    // too, and the debug input server (ore/debug/input_server.h) feeds exactly this state, which is
    // what lets a scripted run drive the interface with no window and no keyboard.
    const ore::InputState& input = this->input();

    MenuAction action = MenuAction::None;
    const auto press = [&](ore::Key key, MenuKey mapped) {
        if (input.key_pressed(key)) action = menu_.handle(mapped);
    };
    press(ore::Key::Up, MenuKey::Up);
    press(ore::Key::W, MenuKey::Up);
    press(ore::Key::Down, MenuKey::Down);
    press(ore::Key::S, MenuKey::Down);
    press(ore::Key::Left, MenuKey::Left);
    press(ore::Key::A, MenuKey::Left);
    press(ore::Key::Right, MenuKey::Right);
    press(ore::Key::D, MenuKey::Right);
    press(ore::Key::R, MenuKey::Randomise);
    press(ore::Key::Enter, MenuKey::Confirm);
    press(ore::Key::Space, MenuKey::Confirm);
    press(ore::Key::Escape, MenuKey::Back);

    if (action == MenuAction::Quit) {
        quit();
        return;
    }
    if (menu_.language() != locale_.language()) {
        // Switching language may switch the CJK face too (Simplified and Traditional are different
        // faces), so the fonts are reloaded; the glyph cache keeps what it already rasterised.
        locale_.set_language(menu_.language());
        load_fonts();
    }
    if (action == MenuAction::OpenContent) {
        open_content_list(Screen::Start);
        return;
    }
    // Entering the submenu is the model's own doing (MenuAction::OpenStartMenu only reports it), so
    // there is nothing to run here: the next frame draws the page it walked to.
    if (action == MenuAction::NewGame) {
        open_save_name();
        return;
    }
    if (action == MenuAction::LoadAutosave) {
        open_latest_autosave();
        return;
    }
    if (action == MenuAction::OpenSaveList) {
        open_save_list();
        return;
    }
    if (action == MenuAction::StartSession) begin_session(menu_.session_config());
}

void MineApp::begin_session(const SessionConfig& session) {
    session_ = session;
    if (session_.mode == Mode::Sandbox) {
        // Not a session: one local layer, no server, no demands, no progression.
        screen_ = Screen::Sandbox;
        open_sandbox();
        return;
    }
    // Hosting and joining start a mine of their own: the save submenu's slot is not theirs, so a
    // stale path must not decide where their F7 writes (docs/GAME_DESIGN.md section 1.48).
    active_save_path_.clear();
    screen_ = Screen::Session;
    T2D_INFO("session: world {} role {} seed {} (content registry: {} entries)", mode_name(session_.mode),
             role_name(session_.role), session_.seed, registry_.total_count());
    // Layer content is not authored yet (docs/GAME_DESIGN.md section 7): this is where the content data
    // would be loaded into registry_, where the layer data would be loaded or generated, and where
    // ServerHost/LocalClient would be created. The save would then store registry_.table() alongside
    // the ids it references.
}

f32 MineApp::draw_line(f32 x, f32 y, u16 size_px, u32 color, std::string_view text, f32 max_width) {
    t2d::TextStyle style;
    style.size_px = size_px;
    style.color = color;
    return text_->draw(*batch_, text, fonts_, style, t2d::Vec2{x, y}, max_width);
}

f32 MineApp::draw_fitted(f32 x, f32 y, u16 size_px, u32 color, std::string_view text, f32 max_width) {
    t2d::TextStyle style;
    style.size_px = size_px;
    style.color = color;
    return draw_line(x, y, size_px, color, fit_text(*text_, fonts_, style, text, max_width));
}

f32 MineApp::draw_pair(f32 x, f32 y, f32 value_column, u16 size_px, std::string_view label,
                       std::string_view value, u32 label_color, u32 value_color, f32 value_max_width) {
    draw_line(x, y, size_px, label_color, label);
    if (value_max_width > 0.0f) draw_fitted(value_column, y, size_px, value_color, value, value_max_width);
    else draw_line(value_column, y, size_px, value_color, value);
    return y + line_for(size_px);
}

f32 MineApp::line_for(u16 size_px) const {
    t2d::TextStyle style;
    style.size_px = size_px;
    return std::max(static_cast<f32>(size_px) * 1.45f, t2d::line_box(fonts_, style).height);
}

void MineApp::draw_status_line() {
    if (status_.empty()) return;
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    // A failed --load or a refused save happens before there is a world to show a status line in: the
    // start screen family is where the reason has to be readable, not only in the log (docs/SAVE.md).
    const f32 status_top = height - padding - line_for(body_px_);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{0.0f, status_top - padding * 0.5f}, t2d::Vec2{width, height}},
                      kPalette.panel_fill);
    draw_fitted(padding, status_top, body_px_, status_is_error_ ? kPalette.error : kPalette.text_dim, status_,
                width - 2.0f * padding);
}

void MineApp::draw_start_screen() {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const u16 title_px = static_cast<u16>(body_px_ * 2);
    const f32 row_line = line_for(body_px_);
    const f32 title_line = line_for(title_px);

    // The panel is as tall as what goes in it. A fixed height was tuned against text that was drawn
    // one ascent above its pen, and the same numbers now put the title outside the panel.
    constexpr f32 kAfterTitle = 2.0f;
    constexpr f32 kAfterSubtitle = 6.0f;
    constexpr f32 kRule = 2.0f;
    constexpr f32 kAfterRule = 10.0f;
    constexpr f32 kBeforeSeed = 4.0f;
    constexpr f32 kBeforeHints = 6.0f;
    constexpr f32 kBetweenHints = 2.0f;
    const f32 rows_height = static_cast<f32>(menu_.row_count()) * row_line;
    const f32 seed_height = menu_.seed_visible() ? kBeforeSeed + row_line : 0.0f;
    const f32 content = title_line + kAfterTitle + row_line + kAfterSubtitle + kRule + kAfterRule + rows_height +
                        seed_height + kBeforeHints + row_line * 2.0f + kBetweenHints;

    const f32 panel_width = std::min(width - 4.0f * padding, 330.0f * unit_);
    const f32 panel_height = std::min(height - 4.0f * padding, content + 2.0f * padding);
    const t2d::Aabb2 panel = t2d::Aabb2::from_center(t2d::Vec2{width * 0.5f, height * 0.5f},
                                                     t2d::Vec2{panel_width * 0.5f, panel_height * 0.5f});
    const f32 left = panel.min.x + padding;
    const f32 right = panel.max.x - padding;

    batch_->draw_rect(panel, kPalette.panel_fill);
    batch_->draw_rect_outline(panel, 2.0f, kPalette.panel_edge);

    // The same panel serves the main menu and the start submenu: only the title, the subtitle's line
    // and the hint at the bottom change with the page (docs/GAME_DESIGN.md section 1.48).
    const bool submenu = menu_.page() == MenuPage::StartMenu;
    f32 y = panel.min.y + padding;
    y += draw_line(left, y, title_px, kPalette.accent,
                   locale_.text(submenu ? "menu.start.title" : "title")) + kAfterTitle;
    if (submenu) {
        y += row_line + kAfterSubtitle;   // no subtitle: the submenu's own hint is at the bottom
    } else {
        y += draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("subtitle")) + kAfterSubtitle;
    }
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{left, y}, t2d::Vec2{right, y + kRule}}, kPalette.panel_edge);
    y += kAfterRule;

    // The value column follows the widest label instead of a fixed offset: "WORLD" and "世界" are very
    // different widths, and a fixed column leaves one of them stranded.
    f32 label_width = 0.0f;
    t2d::TextStyle measure_style;
    measure_style.size_px = body_px_;
    for (usize index = 0; index < menu_.row_count(); ++index) {
        label_width = std::max(label_width, text_->measure(locale_.text(menu_.row(index).id), fonts_, measure_style).width);
    }
    const f32 value_column = left + label_width + 3.0f * unit_;
    for (usize index = 0; index < menu_.row_count(); ++index) {
        const MenuRow& row = menu_.row(index);
        const bool focused = index == menu_.selected();
        if (focused) {
            // The row's background is the row's own line box: the pen is its top left corner, so the
            // text drawn at the same y sits inside it instead of hanging above it.
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{left - 4.0f, y}, t2d::Vec2{right, y + row_line}},
                              kPalette.highlight);
        }
        const u32 color = focused ? kPalette.accent : kPalette.text;
        draw_line(left, y, body_px_, color, locale_.text(row.id));
        switch (row.kind) {
            case RowKind::World:
                draw_line(value_column, y, body_px_, color,
                          std::format("< {} >", locale_.text(mode_value_id(menu_.mode()))));
                break;
            case RowKind::Language:
                draw_line(value_column, y, body_px_, color,
                          std::format("< {} >", t2d::language_name(menu_.language())));
                break;
            case RowKind::Seed:
                draw_line(value_column, y, body_px_, color, std::format("< {:08} >", menu_.seed()));
                break;
            case RowKind::Content: {
                const std::string value = format_localized(locale_.text("row.content.value"),
                                                           content_.report().packs, content_.report().mods);
                draw_line(value_column, y, body_px_, color, value);
                // The row has no left/right, so the only thing to say about it is that it opens.
                if (focused) {
                    t2d::TextStyle value_style;
                    value_style.size_px = body_px_;
                    draw_line(value_column + text_->measure(value, fonts_, value_style).width + 3.0f * unit_, y,
                              body_px_, kPalette.text_dim, "< ENTER >");
                }
                break;
            }
            case RowKind::Action:
            case RowKind::Back:
                if (focused) draw_line(value_column, y, body_px_, kPalette.text_dim, "< ENTER >");
                break;
        }
        y += row_line;
    }

    if (menu_.seed_visible()) {
        y += kBeforeSeed;
        draw_line(left, y, body_px_, kPalette.text_dim,
                  format_localized(locale_.text("seed.hint"), menu_.seed()));
        y += row_line;
    }

    // The hints follow the rows instead of being pinned to the panel's bottom edge: the panel is
    // sized to its content, so there is nothing left to pin them to.
    y += kBeforeHints;
    if (submenu) {
        draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("menu.start.hint"));
    } else {
        y += draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("hint.rows")) + kBetweenHints;
        draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("hint.actions"));
    }
    draw_status_line();
}

void MineApp::draw_save_name_screen() {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const f32 row_line = line_for(body_px_);
    const u16 title_px = static_cast<u16>(body_px_ * 2);
    const f32 field_height = row_line + padding;

    // Title, the field, Create and Back, one line for a refusal, one for the hint.
    const f32 content = line_for(title_px) + 6.0f + field_height + padding + row_line * 2.0f + row_line +
                        6.0f * unit_ + row_line;
    const f32 panel_width = std::min(width - 4.0f * padding, 330.0f * unit_);
    const f32 panel_height = std::min(height - 4.0f * padding, content + 2.0f * padding);
    const t2d::Aabb2 panel = t2d::Aabb2::from_center(t2d::Vec2{width * 0.5f, height * 0.5f},
                                                     t2d::Vec2{panel_width * 0.5f, panel_height * 0.5f});
    const f32 left = panel.min.x + padding;
    const f32 right = panel.max.x - padding;
    batch_->draw_rect(panel, kPalette.panel_fill);
    batch_->draw_rect_outline(panel, 2.0f, kPalette.panel_edge);

    f32 y = panel.min.y + padding;
    y += draw_line(left, y, title_px, kPalette.accent, locale_.text("newgame.title")) + 6.0f;

    // The field: a box that shows which of the three places has the focus, the typed name, the IME's
    // pre-edit where it will be committed, and the caret as a bar whose x is the text before it plus
    // the pre-edit (docs/GAME_DESIGN.md sections 1.48, 1.49).
    const t2d::Aabb2 field{t2d::Vec2{left, y}, t2d::Vec2{right, y + field_height}};
    save_name_field_ = field;
    batch_->draw_rect(field, kPalette.grid_background);
    const u32 field_edge =
        save_name_focus_ == SaveNameFocus::Input ? kPalette.accent : kPalette.panel_edge;
    batch_->draw_rect_outline(field, 2.0f, field_edge);
    t2d::TextStyle style;
    style.size_px = body_px_;
    const f32 text_x = field.min.x + padding * 0.5f;
    const f32 text_y = field.min.y + (field_height - row_line) * 0.5f;
    const f32 text_width = field.max.x - text_x - padding * 0.5f;
    // A tab is a character the model keeps and the glyph atlas has no picture of: it is drawn as a gap,
    // and the caret is measured on the same expansion, so it stays where the next character goes
    // (docs/GAME_DESIGN.md section 1.49).
    const auto as_displayed = [](std::string_view text) {
        std::string out;
        out.reserve(text.size());
        for (const char byte : text) {
            if (byte == '	') out += "  ";
            else out.push_back(byte);
        }
        return out;
    };
    const std::string_view name = save_name_.text();
    const std::string before = as_displayed(name.substr(0, save_name_.caret()));
    const std::string after = as_displayed(name.substr(save_name_.caret()));
    const std::string preedit = as_displayed(input().preedit());
    const f32 before_width = text_->measure(before, fonts_, style).width;
    const f32 preedit_width = text_->measure(preedit, fonts_, style).width;
    const f32 after_width = text_->measure(after, fonts_, style).width;
    if (name.empty() && preedit.empty()) {
        draw_fitted(text_x, text_y, body_px_, kPalette.text_dim, locale_.text("newgame.placeholder"),
                    text_width);
    } else if (before_width + preedit_width + after_width <= text_width) {
        // The composing text is drawn in the accent colour and underlined: it is not in the name yet,
        // and it goes where the next commit will land.
        f32 x = text_x;
        x += draw_line(x, text_y, body_px_, kPalette.text, before);
        if (!preedit.empty()) {
            x += draw_line(x, text_y, body_px_, kPalette.accent, preedit);
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{x - preedit_width, text_y + row_line - 2.0f},
                                         t2d::Vec2{x, text_y + row_line}},
                              kPalette.accent);
        }
        draw_line(x, text_y, body_px_, kPalette.text, after);
    } else {
        // Wider than the box: the whole line is clipped as it was before the pre-edit existed.
        draw_fitted(text_x, text_y, body_px_, kPalette.text, before + preedit + after, text_width);
    }
    f32 prefix = before_width + preedit_width;
    if (prefix > text_width) prefix = text_width;
    const t2d::Aabb2 caret{t2d::Vec2{text_x + prefix, field.min.y + 3.0f * unit_},
                           t2d::Vec2{text_x + prefix + 2.0f, field.max.y - 3.0f * unit_}};
    batch_->draw_rect(caret, kPalette.accent);
    y = field.max.y + padding;

    // Create and Back: two rows, the focused one boxed the way the main menu boxes its rows.
    const auto draw_focus_row = [&](const char* id, SaveNameFocus focus) {
        const bool focused = save_name_focus_ == focus;
        if (focused) {
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{left - 4.0f, y}, t2d::Vec2{right, y + row_line}},
                              kPalette.highlight);
        }
        draw_line(left, y, body_px_, focused ? kPalette.accent : kPalette.text, locale_.text(id));
        if (focused) draw_line(right - 60.0f * unit_, y, body_px_, kPalette.text_dim, "< ENTER >");
        y += row_line;
    };
    draw_focus_row("newgame.create", SaveNameFocus::Create);
    draw_focus_row("row.back", SaveNameFocus::Back);

    // A refused name says why - the id comes from the library, which is the half that knows the rules.
    if (save_name_error_ != nullptr && *save_name_error_ != '\0') {
        draw_fitted(left, y, body_px_, kPalette.error, locale_.text(save_name_error_), right - left);
    }
    y += row_line + 6.0f * unit_;
    draw_fitted(left, y, body_px_, kPalette.text_dim, locale_.text("newgame.hint"), right - left);
    draw_status_line();
}

void MineApp::draw_save_list_screen() {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const f32 row_line = line_for(body_px_);
    const u16 title_px = static_cast<u16>(body_px_ * 2);
    const f32 panel_width = std::min(width - 4.0f * padding, 330.0f * unit_);
    const f32 panel_height = std::min(height - 4.0f * padding, std::max(220.0f * unit_, height * 0.72f));
    const t2d::Aabb2 panel = t2d::Aabb2::from_center(t2d::Vec2{width * 0.5f, height * 0.5f},
                                                     t2d::Vec2{panel_width * 0.5f, panel_height * 0.5f});
    const f32 left = panel.min.x + padding;
    const f32 right = panel.max.x - padding;
    batch_->draw_rect(panel, kPalette.panel_fill);
    batch_->draw_rect_outline(panel, 2.0f, kPalette.panel_edge);

    f32 y = panel.min.y + padding;
    y += draw_line(left, y, title_px, kPalette.accent, locale_.text(save_list_title_id())) + 6.0f * unit_;
    const f32 list_top = y;
    const f32 hint_y = panel.max.y - padding - row_line;
    // The window the list scrolls in is what fits between its title and its hint: the model keeps the
    // selection inside it (mine/save_list.h).
    const f32 list_room = std::max(0.0f, hint_y - 6.0f * unit_ - list_top);
    const usize visible = std::max<usize>(1u, static_cast<usize>(list_room / row_line));
    save_list_.set_visible_rows(visible);

    if (save_list_.row_count() == 0) {
        draw_line(left, list_top, body_px_, kPalette.text_dim, locale_.text(save_list_empty_id()));
    } else {
        t2d::TextStyle style;
        style.size_px = body_px_;
        const usize first = save_list_.first_visible();
        const usize last = std::min(save_list_.row_count(), first + visible);
        f32 row_y = list_top;
        for (usize index = first; index < last; ++index) {
            const SaveListRow& row = save_list_.row(index);
            const SaveSlot& slot = save_list_.slots()[row.slot];
            const bool focused = index == save_list_.selected();
            if (focused) {
                const t2d::Aabb2 row_box{t2d::Vec2{left - 4.0f, row_y}, t2d::Vec2{right, row_y + row_line}};
                batch_->draw_rect(row_box, kPalette.highlight);
            }
            if (row.is_autosave) {
                // Under its slot, indented: what a load would read, and the only file a slot keeps.
                const u32 sub_color = focused ? kPalette.accent : kPalette.text_dim;
                draw_line(left + 10.0f * unit_, row_y, body_px_, sub_color,
                          locale_.text(save_list_latest_id()));
            } else {
                draw_line(left, row_y, body_px_, focused ? kPalette.accent : kPalette.text, slot.name);
                if (!slot.has_autosave) {
                    const f32 name_width = text_->measure(slot.name, fonts_, style).width;
                    const f32 note_x = left + name_width + 3.0f * unit_;
                    draw_fitted(note_x, row_y, body_px_, kPalette.text_dim,
                                locale_.text(save_list_no_autosave_id()), right - note_x);
                }
            }
            row_y += row_line;
        }
    }
    draw_fitted(left, hint_y, body_px_, kPalette.text_dim, locale_.text(save_list_hint_id()), right - left);
    draw_status_line();
}

void MineApp::draw_session_screen() {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const u16 title_px = static_cast<u16>(body_px_ * 1.5f);
    const f32 row_line = line_for(body_px_);

    // The panel is as tall as its content, like the start screen's: five rows (six when the session
    // connects to a server), the rule under the title, the three lines that say what is still
    // missing, and the way back.
    constexpr f32 kRule = 2.0f;
    constexpr f32 kAfterTitle = 0.0f;
    constexpr f32 kAfterRule = 10.0f;
    constexpr f32 kBeforeRule = 6.0f;
    constexpr f32 kBetweenPending = 2.0f;
    constexpr f32 kBeforeBack = 6.0f;
    const f32 rows_height = (session_.role == Role::Join ? 6.0f : 5.0f) * row_line;
    const f32 content = line_for(title_px) + kAfterTitle + kRule + kAfterRule + rows_height + kBeforeRule + kRule +
                        kAfterRule + row_line * 3.0f + kBetweenPending + kBeforeBack + row_line * 2.0f;
    const f32 panel_width = std::min(width - 4.0f * padding, 330.0f * unit_);
    const f32 panel_height = std::min(height - 4.0f * padding, content + 2.0f * padding);
    const t2d::Aabb2 panel = t2d::Aabb2::from_center(t2d::Vec2{width * 0.5f, height * 0.5f},
                                                     t2d::Vec2{panel_width * 0.5f, panel_height * 0.5f});
    const f32 left = panel.min.x + padding;
    const f32 right = panel.max.x - padding;

    batch_->draw_rect(panel, kPalette.panel_fill);
    batch_->draw_rect_outline(panel, 2.0f, kPalette.panel_edge);

    f32 y = panel.min.y + padding;
    y += draw_line(left, y, title_px, kPalette.accent, locale_.text("session.title")) + kAfterTitle;
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{left, y}, t2d::Vec2{right, y + kRule}}, kPalette.panel_edge);
    y += kAfterRule;

    f32 label_width = 0.0f;
    t2d::TextStyle measure_style;
    measure_style.size_px = body_px_;
    for (const char* id : {"session.world", "session.content", "session.packs", "session.role", "session.seed",
                           "session.connect"}) {
        label_width = std::max(label_width, text_->measure(locale_.text(id), fonts_, measure_style).width);
    }
    const f32 value_column = left + label_width + 3.0f * unit_;
    y = draw_pair(left, y, value_column, body_px_, locale_.text("session.world"),
                  locale_.text(session_.mode == Mode::Endless ? "value.endless" : "value.story"), kPalette.text_dim,
                  kPalette.text);
    y = draw_pair(left, y, value_column, body_px_, locale_.text("session.content"),
                  format_localized(locale_.text("content.registered"), registry_.total_count()),
                  kPalette.text_dim, kPalette.text);
    y = draw_pair(left, y, value_column, body_px_, locale_.text("session.packs"),
                  format_localized(locale_.text("session.packs.value"), content_.report().packs,
                                   content_.report().pack_content),
                  kPalette.text_dim, content_.report().clean() ? kPalette.text : kPalette.error);
    y = draw_pair(left, y, value_column, body_px_, locale_.text("session.role"),
                  locale_.text(session_.role == Role::Host ? "role.host"
                                                           : (session_.role == Role::Join ? "role.join"
                                                                                          : "role.single")),
                  kPalette.text_dim, kPalette.text);
    y = draw_pair(left, y, value_column, body_px_, locale_.text("session.seed"),
                  std::format("{:08}", session_.seed), kPalette.text_dim, kPalette.text);
    if (session_.role == Role::Join) {
        y = draw_pair(left, y, value_column, body_px_, locale_.text("session.connect"), session_.connect_address,
                      kPalette.text_dim, kPalette.text);
    }

    y += kBeforeRule;
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{left, y}, t2d::Vec2{right, y + kRule}}, kPalette.panel_edge);
    y += kAfterRule;
    // What the story describes, or that it describes nothing: a session screen that said "not authored
    // yet" over a story that is authored would be a screen that lies about the data it just loaded
    // (docs/GAME_DESIGN.md 7.3, 7.8). The two lines under it are about what is still the designer's to
    // fill in - resources, structures and demands - and they are true either way.
    if (content_.report().layers.empty()) {
        y += draw_line(left, y, body_px_, kPalette.warning, locale_.text("session.pending")) + kBetweenPending;
    } else {
        y += draw_line(left, y, body_px_, kPalette.text,
                       format_localized(locale_.text("session.story"), content_.report().layers.size())) +
             kBetweenPending;
    }
    y += draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("session.pending.line1"));
    y += draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("session.pending.line2"));

    y += kBeforeBack;
    // Entering the mine is what a session is for: what is entered is the layer the world's generator
    // describes - the story's first layer (docs/GAME_DESIGN.md 7.3).
    y += draw_line(left, y, body_px_, kPalette.accent, locale_.text("session.enter"));
    draw_line(left, y, body_px_, kPalette.text_dim, locale_.text("session.back"));
}

// --- the content list --------------------------------------------------------------------------

void MineApp::refresh_content_list() {
    const ContentPipelineReport& loaded = content_.report();
    content_list_.set_sources(loaded.sources, loaded.errors, loaded.warnings);
}

void MineApp::open_content_list(Screen from) {
    return_screen_ = from;
    refresh_content_list();
    screen_ = Screen::Content;
    const ContentListTotals totals = content_list_.totals();
    T2D_INFO("content list: {} source(s), {} content, {} failed, {} message(s)", totals.sources, totals.entries,
             totals.failed, content_list_.issues().size());
}

MineApp::ContentLayout MineApp::content_layout() const {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const u16 title_px = static_cast<u16>(body_px_ * 1.3f);
    // More messages than this and the rest are counted on one more line: the log has all of them, and
    // a panel that grows until the list has no room left is worse than a count.
    constexpr usize kMaxIssueLines = 3;

    ContentLayout layout;
    const f32 panel_width = std::min(width - 4.0f * padding, 470.0f * unit_);
    layout.panel = t2d::Aabb2::from_center(t2d::Vec2{width * 0.5f, height * 0.5f},
                                           t2d::Vec2{panel_width * 0.5f, 0.5f});
    layout.left = layout.panel.min.x + padding;
    layout.right = layout.panel.max.x - padding;

    // Two columns are as wide as their widest label in the language in force: "REQUIRES" and "依赖"
    // are very different widths, and a fixed column leaves one of them stranded.
    t2d::TextStyle style;
    style.size_px = body_px_;
    for (const char* id : {"content.kind.file", "content.kind.pack", "content.kind.mod"}) {
        layout.badge_width = std::max(layout.badge_width, text_->measure(locale_.text(id), fonts_, style).width);
    }
    for (const char* id : {"content.status.ok", "content.status.partial", "content.status.failed"}) {
        layout.status_width = std::max(layout.status_width, text_->measure(locale_.text(id), fonts_, style).width);
    }
    f32 label_width = 0.0f;
    for (const char* id : {"content.path", "content.name", "content.requires", "content.error"}) {
        label_width = std::max(label_width, text_->measure(locale_.text(id), fonts_, style).width);
    }
    layout.detail_column = layout.left + label_width + 2.0f * unit_;

    // The header: the title, the summary line, and the rule under them. What sits under the list: the
    // selected source (two lines) and the load's messages.
    const f32 header_height = line_for(title_px) + 4.0f + line + 8.0f;
    const usize issue_count = content_list_.issues().size();
    layout.issues_shown = std::min(issue_count, kMaxIssueLines);
    layout.issues_more = issue_count > layout.issues_shown;
    const f32 issues_height =
        issue_count == 0 ? 0.0f
                         : (1.0f + static_cast<f32>(layout.issues_shown) + (layout.issues_more ? 1.0f : 0.0f)) * line +
                               6.0f;
    const f32 footer_height = 2.0f * line + issues_height + 6.0f;
    const f32 hint_height = line + 6.0f;

    // The panel is as tall as its content, like the start and session screens': three packs do not need
    // a window-tall panel. Past the cap it stops growing and the list scrolls instead, which is what
    // keeps a hundred mods readable on one screen.
    constexpr usize kMinListRows = 4;
    constexpr usize kMaxListRows = 18;
    const usize wanted_rows = std::clamp(content_list_.row_count(), kMinListRows, kMaxListRows);
    const f32 wanted_height = padding * 2.0f + header_height + static_cast<f32>(wanted_rows) * line +
                              footer_height + hint_height;
    const f32 panel_height = std::min(height - 4.0f * padding, wanted_height);
    layout.panel = t2d::Aabb2::from_center(t2d::Vec2{width * 0.5f, height * 0.5f},
                                           t2d::Vec2{panel_width * 0.5f, panel_height * 0.5f});
    layout.list_top = layout.panel.min.y + padding + header_height;
    layout.list_bottom = layout.panel.max.y - padding - hint_height - footer_height;
    layout.detail_y = layout.list_bottom + 6.0f;
    layout.issues_y = layout.detail_y + 2.0f * line + (issue_count == 0 ? 0.0f : 6.0f);
    // Half a pixel of slack: the panel is sized from a whole number of rows, and dividing that height
    // back by the line height must not lose the last row to a rounding error.
    const f32 list_height = std::max(0.0f, layout.list_bottom - layout.list_top);
    layout.visible_rows = static_cast<usize>((list_height + 0.5f) / line);
    return layout;
}

void MineApp::handle_content_input() {
    const ore::InputState& input = this->input();
    // How many lines fit is decided by the layout the drawing pass uses, and the model is told before
    // it is asked to move: otherwise a key could scroll past the bottom of the panel.
    content_list_.set_visible_rows(content_layout().visible_rows);

    if (input.key_pressed(ore::Key::F5)) {
        reload_content();
        return;
    }
    const i32 page = static_cast<i32>(std::max<usize>(1, content_list_.visible_rows()));
    if (input.key_pressed(ore::Key::Up) || input.key_pressed(ore::Key::W)) content_list_.move(-1);
    if (input.key_pressed(ore::Key::Down) || input.key_pressed(ore::Key::S)) content_list_.move(1);
    if (input.key_pressed(ore::Key::PageUp)) content_list_.move(-page);
    if (input.key_pressed(ore::Key::PageDown)) content_list_.move(page);
    if (input.key_pressed(ore::Key::Home)) content_list_.select_first();
    if (input.key_pressed(ore::Key::End)) content_list_.select_last();
    if (input.key_pressed(ore::Key::Enter) || input.key_pressed(ore::Key::Space) ||
        input.key_pressed(ore::Key::Right)) {
        content_list_.toggle();
    }
    if (input.key_pressed(ore::Key::Left)) content_list_.set_open(content_list_.selected_source(), false);
    if (input.key_pressed(ore::Key::Escape)) screen_ = return_screen_;
}

void MineApp::draw_content_screen() {
    const ContentLayout layout = content_layout();
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const f32 gap = 2.0f * unit_;
    const u16 title_px = static_cast<u16>(body_px_ * 1.3f);
    const ContentListTotals totals = content_list_.totals();
    const f32 full_width = layout.right - layout.left;

    batch_->draw_rect(layout.panel, kPalette.panel_fill);
    batch_->draw_rect_outline(layout.panel, 2.0f, kPalette.panel_edge);

    f32 y = layout.panel.min.y + padding;
    y += draw_line(layout.left, y, title_px, kPalette.accent, locale_.text("content.title")) + 4.0f;
    draw_line(layout.left, y, body_px_, totals.clean() ? kPalette.text_dim : kPalette.error,
              format_localized(locale_.text("content.summary"), totals.sources, totals.entries, totals.failed));
    y += line;
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{layout.left, y}, t2d::Vec2{layout.right, y + 2.0f}}, kPalette.panel_edge);

    t2d::TextStyle style;
    style.size_px = body_px_;
    const auto width_of = [&](std::string_view text) { return text_->measure(text, fonts_, style).width; };

    if (content_list_.row_count() == 0) {
        draw_fitted(layout.left, layout.list_top, body_px_, kPalette.warning, locale_.text("content.empty"),
                    full_width);
    }

    // --- the list ---
    const usize first = content_list_.first_visible();
    f32 row_y = layout.list_top;
    for (usize index = first; index < content_list_.row_count() && index < first + layout.visible_rows; ++index) {
        const ContentListRow& row = content_list_.row(index);
        const ContentSource& source = content_list_.source(row.source);
        const bool focused = index == content_list_.selected();
        if (focused) {
            // The row's background is the row's own line box, exactly like the start screen's rows.
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{layout.left - 4.0f, row_y}, t2d::Vec2{layout.right, row_y + line}},
                              kPalette.highlight);
        }
        if (row.is_entry()) {
            // One name this source registered: the kind and the id a save would store, then the name the
            // interface calls it - the localized one when the text table has it (content_name.h).
            const ContentEntry& entry = source.entries[static_cast<usize>(row.entry)];
            const f32 indent = 3.0f * unit_;
            draw_fitted(layout.left + indent, row_y, body_px_, focused ? kPalette.accent : kPalette.text,
                        std::format("{} #{} {}", content_kind_name(entry.kind), entry.id,
                                    content_name(entry.kind, entry.id)),
                        full_width - indent);
            row_y += line;
            continue;
        }

        draw_line(layout.left, row_y, body_px_, focused ? kPalette.accent : kPalette.text_dim,
                  locale_.text(source_kind_id(source.kind)));

        // The right hand side of a row is measured from the right edge inwards, so the status column
        // lines up whatever the language and whatever the counts are.
        const std::string status{locale_.text(source_status_id(source))};
        draw_line(layout.right - width_of(status), row_y, body_px_,
                  !source.ok ? kPalette.error : (source.error.empty() ? kPalette.text_dim : kPalette.warning), status);

        // The counts end where the widest status label begins, so the column lines up whatever each
        // row's own status is.
        std::string counts = format_localized(locale_.text("content.count"), source.entries.size());
        if (source.images > 0) counts += "  " + format_localized(locale_.text("content.art"), source.images);
        if (source.native) counts += "  " + std::string(locale_.text("content.native"));
        const f32 counts_x = layout.right - layout.status_width - gap * 2.0f - width_of(counts);
        draw_line(counts_x, row_y, body_px_, kPalette.text_dim, counts);

        f32 id_right = counts_x - gap;
        if (!source.version.empty()) {
            const f32 version_width = width_of(source.version);
            draw_line(id_right - version_width, row_y, body_px_, kPalette.text_dim, source.version);
            id_right -= version_width + gap;
        }
        const std::string& id = source.id.empty() ? source.path : source.id;
        const f32 id_x = layout.left + layout.badge_width + gap;
        draw_fitted(id_x, row_y, body_px_, focused ? kPalette.accent : kPalette.text, id,
                    std::max(16.0f, id_right - id_x));
        row_y += line;
    }

    // --- the selected source ---
    if (content_list_.row_count() > 0) {
        const ContentSource& selected = content_list_.source(content_list_.selected_source());
        const f32 value_width = std::max(16.0f, layout.right - layout.detail_column);
        f32 detail_y = draw_pair(layout.left, layout.detail_y, layout.detail_column, body_px_,
                                 locale_.text("content.path"), selected.path, kPalette.text_dim, kPalette.text,
                                 value_width);
        // One line for whatever else there is to say, and one thing only: what went wrong first, then
        // what the source needs, then the name it goes by.
        if (!selected.error.empty()) {
            draw_pair(layout.left, detail_y, layout.detail_column, body_px_, locale_.text("content.error"),
                      selected.error, kPalette.text_dim, kPalette.error, value_width);
        } else if (!selected.requirements.empty()) {
            std::string needs;
            for (const std::string& need : selected.requirements) {
                if (!needs.empty()) needs += ", ";
                needs += need;
            }
            draw_pair(layout.left, detail_y, layout.detail_column, body_px_, locale_.text("content.requires"),
                      needs, kPalette.text_dim, kPalette.text, value_width);
        } else if (!selected.name.empty() && selected.name != selected.id) {
            draw_pair(layout.left, detail_y, layout.detail_column, body_px_, locale_.text("content.name"),
                      selected.name, kPalette.text_dim, kPalette.text, value_width);
        }
    }

    // --- what the load itself reported ---
    const t2d::ConstSpan<ContentListIssue> issues = content_list_.issues();
    if (layout.issues_shown > 0) {
        f32 issue_y = layout.issues_y;
        draw_line(layout.left, issue_y, body_px_, kPalette.text_dim,
                  format_localized(locale_.text("content.messages"), issues.size()));
        issue_y += line;
        for (usize index = 0; index < layout.issues_shown; ++index) {
            const ContentListIssue& issue = issues[index];
            const std::string text = std::format("{} {}",
                                                 locale_.text(issue.error ? "content.issue.error" : "content.issue.warn"),
                                                 issue.text);
            draw_fitted(layout.left, issue_y, body_px_, issue.error ? kPalette.error : kPalette.warning, text,
                        full_width);
            issue_y += line;
        }
        if (layout.issues_more) {
            draw_line(layout.left, issue_y, body_px_, kPalette.text_dim,
                      format_localized(locale_.text("content.messages.more"), issues.size() - layout.issues_shown));
        }
    }

    draw_fitted(layout.left, layout.panel.max.y - padding - line, body_px_, kPalette.text_dim,
                locale_.text("content.hint.keys"), full_width);
}

// --- the sandbox -------------------------------------------------------------------------------

void MineApp::set_status(std::string_view text, bool error) {
    status_ = text;
    status_is_error_ = error;
    // The line the player sees has no prefix; the log line says which screen it came from, because the
    // same status line serves the sandbox and the world view (docs/GAME_DESIGN.md sections 1.36, 7.14).
    const char* where = screen_ == Screen::World ? "world" : "sandbox";
    if (error) T2D_WARN("{}: {}", where, status_);
    else T2D_INFO("{}: {}", where, status_);
}

std::string MineApp::cell_text(GridPos pos) const {
    // The cell is reported as the whole stack, topmost first: on a multi layer map "what is here" is a
    // list, not one tile.
    std::string text;
    for (i32 layer = sandbox_.layer_count() - 1; layer >= 0; --layer) {
        const CellView value = sandbox_.cell(layer, pos);
        if (value.empty()) continue;
        if (!text.empty()) text += " | ";
        // The name the interface uses, not the id the designer wrote (content_name.h); a cell whose
        // content is gone has no registry entry left to ask, so it keeps the name it was remembered by.
        text += std::format("L{} {} #{} {}", layer, content_kind_name(value.kind), value.shown_id(),
                            value.missing() ? std::string(value.name) : content_name(value.kind, value.id));
        if (value.missing()) text += std::string(" ") + std::string(locale_.text("sandbox.cell.missing"));
    }
    if (text.empty()) text = locale_.text("sandbox.cell.empty");
    return text;
}

std::string MineApp::view_text() const {
    const t2d::TileRect visible = sandbox_.visible_cells();
    std::string text = format_localized(locale_.text("sandbox.view.value"),
                                        static_cast<t2d::f64>(sandbox_.cell_px()), std::max(visible.width, 0),
                                        std::max(visible.height, 0));
    // A frame that lost quads is not a frame to read a map off, so it says so on the line that
    // describes the view. The count is the previous frame's: the panel is drawn before this frame's
    // batches are submitted.
    if (dropped_quads_ > 0) {
        text += std::format("   {}", format_localized(locale_.text("sandbox.dropped"), dropped_quads_));
    }
    return text;
}

t2d::Aabb2 MineApp::sandbox_status_area() const {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    // Five label rows, the message and two hint lines.
    const f32 status_height = std::min(height * 0.5f, padding * 2.0f + line * 9.0f);
    return t2d::Aabb2{t2d::Vec2{0.0f, height - status_height}, t2d::Vec2{width, height}};
}

t2d::Aabb2 MineApp::sandbox_panel_area() const {
    const f32 width = static_cast<f32>(renderer().width());
    const t2d::Aabb2 status = sandbox_status_area();
    const f32 panel_width = std::min(width * 0.36f, 300.0f * unit_);
    return t2d::Aabb2{t2d::Vec2{width - panel_width, 0.0f}, t2d::Vec2{width, status.min.y}};
}

t2d::Aabb2 MineApp::sandbox_grid_area() const {
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    // The playtest has no panel and no status bar, so the layer gets the whole window: this is the
    // viewport the camera is given, which is what makes the culling range cover the screen.
    if (playtest_) return t2d::Aabb2{t2d::Vec2{0.0f, 0.0f}, t2d::Vec2{std::max(1.0f, width), std::max(1.0f, height)}};
    const t2d::Aabb2 panel = sandbox_panel_area();
    const t2d::Aabb2 status = sandbox_status_area();
    // Anchored at the top left corner so the area's max is also the viewport size the camera expects.
    return t2d::Aabb2{t2d::Vec2{0.0f, 0.0f},
                      t2d::Vec2{std::max(1.0f, panel.min.x), std::max(1.0f, status.min.y)}};
}

void MineApp::set_playtest(bool on) {
    if (playtest_ == on) return;
    playtest_ = on;
    // Only the viewport changes: the camera keeps looking at the same cell, and the space the chrome
    // used to occupy now shows more of the map. A playtest that jumped somewhere else would be
    // useless for looking at the bit of the layer that was just being edited.
    const t2d::Aabb2 area = sandbox_grid_area();
    sandbox_.set_viewport(t2d::Vec2{area.max.x, area.max.y});
    sandbox_.clear_pointer();
    // The selection belongs to the mode it was made in: a playtest's plot is built from the content at a
    // cell, and editing is not about that plot any more (docs/GAME_DESIGN.md section 1.31).
    clear_playtest_selection();
    double_click_.reset();
    T2D_INFO("sandbox: playtest {}", on ? "on" : "off");
}

void MineApp::fit_sandbox_view() {
    const t2d::Aabb2 area = sandbox_grid_area();
    const f32 width = std::max(1.0f, area.max.x - area.min.x);
    const f32 height = std::max(1.0f, area.max.y - area.min.y);
    const f32 cell = std::min(width / static_cast<f32>(sandbox_.width()),
                              height / static_cast<f32>(sandbox_.height()));
    // Whole pixels while the cells are big enough to be seen one by one; below that the fraction is
    // what makes a 512 cell map fit at all, and rounding it down would clamp to the minimum zoom.
    sandbox_.set_cell_px(cell >= 1.0f ? std::floor(cell) : cell);
    sandbox_.center_view(t2d::Vec2{width, height});
    const t2d::Vec2 centered = sandbox_.origin();
    sandbox_.set_origin(t2d::Vec2{centered.x + area.min.x, centered.y + area.min.y});
}

void MineApp::open_sandbox() {
    // Coming back from the start screen keeps the layer that was painted: a reload re-points every
    // cell by name anyway, so there is nothing to lose by staying.
    if (sandbox_.width() != options_.grid_width || sandbox_.height() != options_.grid_height ||
        sandbox_.layer_count() != std::clamp(options_.tile_layers, 1, SandboxModel::kMaxLayers)) {
        sandbox_ = SandboxModel(options_.grid_width, options_.grid_height, options_.tile_layers);
    }
    sandbox_.set_active_layer(options_.start_layer);
    sandbox_.set_content_paths(options_.content_paths);
    if (shipped_content_.empty() && options_.content_paths.empty() && options_.pack_directories.empty() &&
        options_.mod_directories.empty()) {
        sandbox_.rebind(registry_);
        set_status(locale_.text("sandbox.no.content"), true);
    } else {
        reload_content();
    }
    // A debug fill first, then the layout file: a map the designer saved on purpose must not be
    // overwritten by a fill they asked for to see the palette.
    apply_fill();
    if (!options_.layout_path.empty()) load_layout();
    // The playtest draws over the whole window, so a run that starts in it enters it before the view is
    // fitted: the fit then frames the layer in the space the playtest actually has.
    if (options_.playtest) set_playtest(true);
    fit_sandbox_view();
    // Where to look is decided last: a run that names a cell wants that cell, whatever the fit did.
    if (options_.has_view) {
        sandbox_.look_at(GridPos{static_cast<i32>(options_.view_cell.x), static_cast<i32>(options_.view_cell.y)},
                         options_.view_zoom);
    }
    // The pointer is placed after the mode: entering the playtest forgets a stale pointer on purpose.
    if (options_.has_pointer) {
        sandbox_.point_at_cell(
            GridPos{static_cast<i32>(options_.pointer_cell.x), static_cast<i32>(options_.pointer_cell.y)});
    }
    T2D_INFO("sandbox: {}x{} map, {} tile layer(s), {} palette entries, {} cells filled", sandbox_.width(),
             sandbox_.height(), sandbox_.layer_count(), sandbox_.palette_count(), sandbox_.filled_cells());
}

void MineApp::apply_fill() {
    if (options_.fill.empty() || options_.fill == "none") return;
    if (options_.fill != "bands" && options_.fill != "scatter") {
        set_status(format_localized(locale_.text("sandbox.fill.unknown"), options_.fill), true);
        return;
    }
    // Which layers the fill writes into: the active one by default, all of them when a designer wants
    // to see how a whole stack composes. Every layer of an "all" scatter gets its own seed, so the
    // layers are distinguishable instead of three copies of the same picture.
    i32 first = sandbox_.active_layer();
    i32 last = first;
    if (options_.fill_layer == "all") {
        first = 0;
        last = sandbox_.layer_count() - 1;
    } else if (!options_.fill_layer.empty()) {
        const unsigned long parsed = std::strtoul(options_.fill_layer.c_str(), nullptr, 10);
        first = last = static_cast<i32>(parsed);
    }
    for (i32 layer = first; layer <= last; ++layer) {
        sandbox_.set_active_layer(layer);
        if (options_.fill == "bands") sandbox_.fill_bands();
        else sandbox_.fill_scatter(session_.seed + static_cast<u64>(layer));
    }
    sandbox_.set_active_layer(options_.start_layer);
}

// --- the mine ----------------------------------------------------------------------------------

t2d::Aabb2 MineApp::world_area() const {
    // The whole window: the game's view of a layer is the layer, and the HUD is drawn over the bottom
    // of it rather than beside it (docs/GAME_DESIGN.md section 3). Screen space and window pixels are
    // therefore the same thing, which is what lets the pointer be read straight off the input state.
    return t2d::Aabb2{t2d::Vec2{0.0f, 0.0f},
                      t2d::Vec2{static_cast<f32>(renderer().width()), static_cast<f32>(renderer().height())}};
}

void MineApp::open_world() {
    // A new mine starts the automatic save's clock again: the period counts from the last save, and
    // this is a fresh world (docs/GAME_DESIGN.md section 1.47).
    autosave_elapsed_ = 0.0f;
    // A new mine replaces the one that was in memory, **plots and all**; a build that was going up was a
    // system building on the old layer and goes with it.
    const LayerShape shape{options_.grid_width, options_.grid_height, options_.tile_layers};
    world_ = MineWorld(session_.seed, shape);
    // The world (and the layer it plays) hears the whole game's event table, so the screen's trigger -
    // and any mod's - is already on it: a new world never resubmits triggers (docs/GAME_DESIGN.md
    // sections 1.57 and 1.58).
    world_.use_events(content_.runtime()->event_table());
    configure_world_generator();
    screen_ = Screen::World;
    world_pointer_.reset();
    // A new mine is a **new save**: every building starts at the state its definition says, and whatever
    // an earlier session unlocked is not carried over (docs/GAME_DESIGN.md section 1.44).
    unlocked_.reset(registry_, content_.report().definitions);
    research_.reset(registry_, content_.report().definitions);
    enter_mine_layer(options_.mine_layer);
    if (options_.has_view) {
        world_camera_.look_at(
            t2d::Vec2{options_.view_cell.x + 0.5f, options_.view_cell.y + 0.5f});
        if (options_.view_zoom > 0.0f) world_camera_.set_zoom(options_.view_zoom);
        clamp_world_view();
    }
    // A scripted run has no mouse: the pointer it was given is the pointer, until a real one appears
    // (the debug input server can move one later).
    if (options_.has_pointer) {
        point_world_at(world_camera_.screen_of(
            t2d::Vec2{options_.pointer_cell.x + 0.5f, options_.pointer_cell.y + 0.5f}));
    }
}

void MineApp::configure_world_generator() {
    // Which content a layer holds is the designer's (docs/GAME_DESIGN.md sections 7.3, 7.4, 7.8, 7.9).
    // A story reads it from the designer's own data (layer_rules.h); endless mode would derive it from
    // (seed, index), which is not designed yet, so it enters an empty layer. The debug fills are there to
    // look at content before the rules exist, and they name no content of their own - they lay out
    // whatever the registry holds - so a run that asks for one gets one.
    //
    // The generator borrows the rules, so they have to outlive the world they are installed in: they live
    // in the pipeline report, which is a member of this app and outlives the world (world.h says the same
    // about the registry a debug generator reads).
    const LayerShape shape = world_.shape();
    const LayerRules& story = content_.report().layers;
    if (options_.layer_fill == "bands") {
        world_.set_generator(debug_band_generator(registry_, shape));
    } else if (options_.layer_fill == "scatter") {
        world_.set_generator(debug_scatter_generator(registry_, shape));
    } else if (session_.mode == Mode::Story && !story.empty()) {
        world_.set_generator(story_layer_generator(story, shape));
        T2D_INFO("world: the story describes {} layer(s)", story.size());
    } else {
        if (!options_.layer_fill.empty() && options_.layer_fill != "none") {
            set_status(format_localized(locale_.text("world.fill.unknown"), options_.layer_fill), true);
        }
        world_.set_generator(empty_layer_generator(shape));
    }
}

std::string MineApp::save_file_path() const {
    // The file this game belongs to, in order of who decided it (docs/GAME_DESIGN.md section 1.48):
    // --save (a scripted run says where), then the slot a game was started from (New Game, Load
    // Autosave, Save List), then --load (the run was opened from that file and keeps writing it), then
    // the default beside the working directory. F8 reads the same file F7 writes.
    if (!options_.save_path.empty()) return t2d::save::with_extension(options_.save_path);
    if (!active_save_path_.empty()) return t2d::save::with_extension(active_save_path_);
    if (!options_.load_path.empty()) return t2d::save::with_extension(options_.load_path);
    return t2d::save::with_extension("save.t2dsave");
}

bool MineApp::save_game() {
    if (!world_.has_layer()) {
        set_status(locale_.text("world.save.no_layer"), true);
        return false;
    }
    const t2d::save::File save =
        make_game_save(world_, session_, unlocked_, research_, world_seconds_, world_camera_.centre(),
                       world_camera_.zoom(), registry_);
    const std::string path = save_file_path();
    std::string error;
    if (!t2d::save::write_file(path, save, &error)) {
        set_status(format_localized(locale_.text("world.save.failed"), path, error), true);
        return false;
    }
    T2D_INFO("save: {} plot(s) and {} drop(s) to '{}'", world_.layer().plot_count(),
             world_.layer().entity_count(), path);
    set_status(format_localized(locale_.text("world.save.ok"), world_.layer().plot_count(),
                                world_.layer().entity_count(), path));
    autosave_elapsed_ = 0.0f;   // the next period counts from this write
    return true;
}

bool MineApp::save_allowed() const {
    // A headless run is a script or a screenshot, and it must not write over somebody's save behind their
    // back: only a path named on the command line says where an automatic save belongs. A window is a
    // person playing, and their mine is kept for them (docs/GAME_DESIGN.md section 1.47).
    if (!config().headless) return true;
    return !options_.save_path.empty() || !options_.load_path.empty();
}

void MineApp::maybe_autosave(f32 delta_seconds) {
    // Only time in the mine counts: the menus are not the game, and a visit starts a full period. A run
    // that may not write never starts the clock, and 0 turns the automatic save off.
    if (screen_ != Screen::World || !world_.has_layer() || !save_allowed() ||
        !(options_.autosave_seconds > 0.0f)) {
        autosave_elapsed_ = 0.0f;
        return;
    }
    autosave_elapsed_ += delta_seconds;
    if (autosave_elapsed_ < options_.autosave_seconds) return;
    // Cleared **before** the write, so a save that fails waits a full period instead of retrying every
    // frame; the status line already said what went wrong (docs/SAVE.md).
    autosave_elapsed_ = 0.0f;
    T2D_INFO("autosave: {} second(s) in the mine, writing the save", options_.autosave_seconds);
    save_game();
}

bool MineApp::load_game_file(const std::string& path) {
    const std::string file_path = t2d::save::with_extension(path);
    std::error_code code;
    if (!std::filesystem::is_regular_file(file_path, code)) {
        set_status(format_localized(locale_.text("world.load.no_file"), file_path), true);
        return false;
    }
    std::string error;
    const std::optional<t2d::save::File> save = t2d::save::read_file(file_path, &error);
    if (!save.has_value()) {
        set_status(format_localized(locale_.text("world.load.failed"), file_path, error), true);
        return false;
    }
    GameLoadReport report;
    std::optional<GameSaveData> loaded =
        load_game_save(*save, registry_, content_.report().definitions, &report, &content_.report().layers);
    if (!loaded.has_value()) {
        // A save that cannot come back as it was is refused as a whole, and the mine being played is
        // left alone: half a mine is worse than the one that was there (mine/game_save.h).
        set_status(format_localized(locale_.text("world.load.failed"), file_path, report.error), true);
        return false;
    }
    // A save is the whole mine: a drag in progress belongs to a drop in the layer that is about to be
    // destroyed, so it is let go first (mine/pointer_drag.h). Builds in progress came back as system
    // buildings with the layer itself.
    world_drag_ = PointerDrag{};
    world_ = std::move(*loaded->world);
    // The loaded world (and the layer the save brought) moves onto the whole game's event table: triggers
    // are code and are not saved, so the table - not the world - is where they kept living
    // (docs/GAME_DESIGN.md sections 1.57 and 1.58).
    world_.use_events(content_.runtime()->event_table());
    // The session is the save's, and the generator is chosen from it: a story save walks the story's
    // layers, an endless one the empty layer endless mode has until its rules are designed.
    session_ = loaded->session;
    // The one layer came back from the save; the generator is what the layers around it are built
    // from when the player walks to one (mine/world.h).
    configure_world_generator();
    unlocked_ = std::move(loaded->unlocks);
    research_ = std::move(loaded->research);
    world_seconds_ = loaded->world_seconds;
    // The camera comes back where it was, in the window that is drawing it: the save holds the view,
    // not the window, so the viewport is this frame's size (the first frame after a load is drawn at it).
    const t2d::Aabb2 view_area = world_area();
    world_camera_.set_viewport(
        t2d::Vec2{view_area.max.x - view_area.min.x, view_area.max.y - view_area.min.y});
    world_camera_.look_at(loaded->camera_center);
    if (loaded->camera_zoom > 0.0f) world_camera_.set_zoom(loaded->camera_zoom);
    clamp_world_view();
    sidebar_.rebuild(registry_, content_.report().definitions, unlocked_);
    // A selection and a press in progress are about the layer that was just replaced.
    clear_selection();
    double_click_.reset();
    world_pointer_.reset();
    screen_ = Screen::World;
    T2D_INFO("load: {} plot(s) and {} drop(s) from '{}'", loaded->plots, loaded->entities, file_path);
    set_status(format_localized(locale_.text("world.load.ok"), loaded->plots, loaded->entities, file_path));
    autosave_elapsed_ = 0.0f;   // a loaded mine starts a fresh period
    return true;
}

SaveLibrary MineApp::save_library() const {
    // The library lives with the game's working directory: a player who starts the game from a folder
    // finds their saves in that folder's saves/ (docs/GAME_DESIGN.md section 1.48).
    return SaveLibrary((std::filesystem::current_path() / "saves").string());
}

void MineApp::open_save_name() {
    save_name_.clear();
    save_name_focus_ = SaveNameFocus::Input;
    save_name_error_ = "";
    screen_ = Screen::SaveName;
}

void MineApp::create_game_from_name() {
    SaveLibrary library = save_library();
    const char* error = "";
    SaveSlot slot;
    if (!library.create(save_name_.text(), error, slot)) {
        save_name_error_ = error;
        set_status(locale_.text(error), true);
        return;
    }
    // The game this run plays is that slot: F7/F8 and the automatic save write its auto.t2dsave.
    active_save_path_ = slot.autosave_path;
    save_name_error_ = "";
    session_.mode = menu_.mode();
    session_.seed = menu_.seed();
    session_.role = Role::Single;
    T2D_INFO("new game: slot '{}' at '{}'", slot.name, active_save_path_);
    // The mine is built first and then written once: the player starts with a save of the world they are
    // looking at, and a slot made here is never empty (docs/GAME_DESIGN.md section 1.48).
    open_world();
    (void)save_game();
}

void MineApp::open_latest_autosave() {
    const SaveLibrary library = save_library();
    const std::optional<SaveSlot> latest = library.latest_autosave();
    if (!latest.has_value()) {
        set_status(locale_.text("save.load_autosave.none"), true);
        return;
    }
    active_save_path_ = latest->autosave_path;
    (void)load_game_file(latest->autosave_path);
}

void MineApp::open_save_list() {
    save_list_.set_slots(save_library().slots());
    screen_ = Screen::SaveList;
}

void MineApp::load_selected_save() {
    const std::string path = save_list_.selected_autosave_path();
    if (path.empty()) return;
    active_save_path_ = path;
    (void)load_game_file(path);
}

// --- the technology tree -----------------------------------------------------------------------

void MineApp::open_research() {
    std::vector<std::string> errors;
    research_tree_ = ResearchTree::build(registry_, content_.report().definitions, &errors);
    for (const std::string& error : errors) T2D_WARN("research: {}", error);
    research_category_ = 0;
    // The first visible node is selected on entry: the details and the research button are about it,
    // and an empty details panel on a screen that has exactly one node would be a screen that hides it.
    research_selected_.reset();
    if (!research_tree_.trees().empty()) {
        const std::string_view tree = research_tree_.trees().front();
        for (usize index = 0; index < research_tree_.node_count(); ++index) {
            if (research_tree_.node(index).tree != tree) continue;
            if (!research_tree_.visible(index, research_)) continue;
            research_selected_ = index;
            break;
        }
    }
    // Each node's icon is the plot's own complete render preview, made the way the map makes one:
    // types::make_tile -> get_preview(0), so the screen draws the content, not a picture it invented.
    research_previews_.assign(research_tree_.node_count(), types::TilePreview{});
    for (usize index = 0; index < research_tree_.node_count(); ++index) {
        const ResearchNode& node = research_tree_.node(index);
        const types::TileDefinition* definition =
            content_.report().definitions.find_tile(node.kind, node.name);
        if (definition == nullptr) continue;
        const std::unique_ptr<types::Tile> plot = types::make_tile(
            content_.report().definitions, *definition, registry_, node.id, 0, GridPos{0, 0});
        if (plot != nullptr) research_previews_[index] = plot->get_preview(0.0f);
    }
    research_hovered_.reset();
    research_pan_ = t2d::Vec2{};
    screen_ = Screen::Research;
}

MineApp::ResearchLayout MineApp::research_layout() const {
    ResearchLayout out;
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const f32 title_line = line_for(static_cast<u16>(body_px_ * 2));
    const f32 hint_y = height - padding - line;
    const f32 details_height = line * 4.5f;
    out.details = t2d::Aabb2{t2d::Vec2{padding, hint_y - details_height - padding},
                             t2d::Vec2{width - padding, hint_y - padding}};
    const f32 body_top = padding + title_line + padding;
    const f32 body_bottom = out.details.min.y - padding;
    const f32 category_width = 150.0f * unit_;
    out.categories = t2d::Aabb2{t2d::Vec2{padding, body_top},
                                t2d::Vec2{padding + category_width, body_bottom}};
    out.graph = t2d::Aabb2{t2d::Vec2{out.categories.max.x + padding, body_top},
                           t2d::Vec2{width - padding, body_bottom}};
    for (usize index = 0; index < research_tree_.trees().size(); ++index) {
        const f32 y = out.categories.min.y + static_cast<f32>(index) * line;
        out.category_rows.push_back(t2d::Aabb2{t2d::Vec2{out.categories.min.x, y},
                                               t2d::Vec2{out.categories.max.x, y + line}});
    }
    const f32 node_width = kResearchNodeWidth * unit_;
    const f32 node_height = kResearchNodeHeight * unit_;
    const f32 step_x = node_width + kResearchNodeGapX * unit_;
    const f32 step_y = node_height + kResearchNodeGapY * unit_;
    const std::string_view tree =
        research_category_ < research_tree_.trees().size() ? research_tree_.trees()[research_category_] : "";
    // The tree grows **up** (docs/GAME_DESIGN.md section 1.50): the root sits at the graph bottom centre,
    // depth is the vertical step and the visible nodes of one depth are centred above the graph's middle,
    // in the order the data declared them. The uncentred place the model reports is (place, depth); the
    // screen adds the centring and the direction.
    std::vector<usize> candidates;
    for (usize index = 0; index < research_tree_.node_count(); ++index) {
        const ResearchNode& node = research_tree_.node(index);
        if (node.tree == tree && research_tree_.visible(index, research_)) candidates.push_back(index);
    }
    std::vector<i32> level_counts;
    for (const usize index : candidates) {
        const usize level = static_cast<usize>(std::max(research_tree_.node(index).depth, 0));
        if (level >= level_counts.size()) level_counts.resize(level + 1, 0);
        ++level_counts[level];
    }
    std::vector<i32> level_seen(level_counts.size(), 0);
    const f32 centre_x = out.graph.min.x + out.graph.width() * 0.5f + research_pan_.x;
    for (const usize index : candidates) {
        const ResearchNode& node = research_tree_.node(index);
        const usize level = static_cast<usize>(std::max(node.depth, 0));
        const i32 count = level_counts[level];
        const f32 place = static_cast<f32>(level_seen[level]++);
        const f32 x = centre_x + (place - static_cast<f32>(count - 1) * 0.5f) * step_x - node_width * 0.5f;
        // The tree grows from the graph bottom: the root sits at the bottom centre and a deeper node
        // is drawn higher (docs/GAME_DESIGN.md section 1.50).
        const f32 y = out.graph.max.y - research_pan_.y - static_cast<f32>(level) * step_y - node_height;
        out.visible.push_back(index);
        out.nodes.push_back(t2d::Aabb2{t2d::Vec2{x, y}, t2d::Vec2{x + node_width, y + node_height}});
        const f32 icon_side = node_height - 8.0f * unit_;
        const t2d::Vec2 icon_at{x + 4.0f * unit_, y + 4.0f * unit_};
        out.icons.push_back(
            t2d::Aabb2{icon_at, t2d::Vec2{icon_at.x + icon_side, icon_at.y + icon_side}});
    }
    const f32 button_height = line + 6.0f * unit_;
    out.button = t2d::Aabb2{t2d::Vec2{out.details.max.x - 150.0f * unit_, out.details.max.y - button_height},
                            t2d::Vec2{out.details.max.x, out.details.max.y}};
    return out;
}

void MineApp::clamp_research_pan() {
    const ResearchLayout layout = research_layout();
    const f32 node_width = kResearchNodeWidth * unit_;
    const f32 node_height = kResearchNodeHeight * unit_;
    const f32 step_x = node_width + kResearchNodeGapX * unit_;
    const f32 step_y = node_height + kResearchNodeGapY * unit_;
    f32 content_width = 0.0f;
    f32 content_height = 0.0f;
    std::vector<i32> level_counts;
    i32 deepest = -1;
    for (const usize index : layout.visible) {
        const usize level = static_cast<usize>(std::max(research_tree_.node(index).depth, 0));
        deepest = std::max(deepest, static_cast<i32>(level));
        if (level >= level_counts.size()) level_counts.resize(level + 1, 0);
        ++level_counts[level];
    }
    for (const i32 count : level_counts) {
        content_width = std::max(content_width, static_cast<f32>(count) * step_x - kResearchNodeGapX * unit_);
    }
    if (deepest >= 0) {
        content_height = (static_cast<f32>(deepest) + 1.0f) * step_y - kResearchNodeGapY * unit_;
    }
    // A small margin makes WASD respond even when the tree is smaller than the viewport: the view is
    // a canvas, not a picture pinned to the corner. A level is centred, so the horizontal pan is
    // symmetric; the root sits at the graph bottom and a deeper level is higher, so a tall tree is
    // revealed by panning the view up (the content down).
    const f32 margin = 40.0f * unit_;
    const f32 slack_x = layout.graph.width() - content_width;
    const f32 slack_y = layout.graph.height() - content_height;
    const f32 limit_x = std::max(0.0f, slack_x * 0.5f) + margin;
    research_pan_.x = std::clamp(research_pan_.x, -limit_x, limit_x);
    if (slack_y >= 0.0f) {
        research_pan_.y = std::clamp(research_pan_.y, -margin, margin);
    } else {
        research_pan_.y = std::clamp(research_pan_.y, slack_y - margin, margin);
    }
}

void MineApp::handle_research_input(f32 delta_seconds) {
    const ore::InputState& input = this->input();
    // WASD pans the view; the arrow keys belong to the selection and the categories (section 1.50).
    const f32 speed = 420.0f * unit_ * delta_seconds;
    t2d::Vec2 moved{};
    if (input.key_down(ore::Key::A)) moved.x += speed;
    if (input.key_down(ore::Key::D)) moved.x -= speed;
    // The tree grows upwards, so W (look up) moves the content down and the pan value down.
    if (input.key_down(ore::Key::W)) moved.y -= speed;
    if (input.key_down(ore::Key::S)) moved.y += speed;
    if (moved.x != 0.0f || moved.y != 0.0f) {
        research_pan_ += moved;
        clamp_research_pan();
    }

    const usize tree_count = research_tree_.trees().size();
    if (tree_count > 0 && input.key_pressed(ore::Key::Left)) {
        research_category_ = (research_category_ + tree_count - 1) % tree_count;
        research_selected_.reset();
    }
    if (tree_count > 0 && input.key_pressed(ore::Key::Right)) {
        research_category_ = (research_category_ + 1) % tree_count;
        research_selected_.reset();
    }

    const ResearchLayout layout = research_layout();
    if (!layout.visible.empty()) {
        usize at = 0;
        if (research_selected_.has_value()) {
            const auto found = std::find(layout.visible.begin(), layout.visible.end(), *research_selected_);
            if (found != layout.visible.end()) at = static_cast<usize>(found - layout.visible.begin());
        }
        if (input.key_pressed(ore::Key::Up)) {
            at = at == 0 ? layout.visible.size() - 1 : at - 1;
            research_selected_ = layout.visible[at];
        }
        if (input.key_pressed(ore::Key::Down)) {
            at = (at + 1) % layout.visible.size();
            research_selected_ = layout.visible[at];
        }
    } else {
        research_selected_.reset();
    }

    // What the pointer is over, for the tooltip: the selected node is not the hovered one (a player may
    // read a node without choosing it), and the hover ends as soon as the pointer leaves the graph.
    const t2d::Vec2 mouse{input.mouse_x(), input.mouse_y()};
    research_hovered_.reset();
    if (layout.graph.contains(mouse)) {
        for (usize slot = 0; slot < layout.nodes.size(); ++slot) {
            if (!layout.nodes[slot].contains(mouse)) continue;
            research_hovered_ = layout.visible[slot];
            break;
        }
    }
    if (input.mouse_pressed(ore::MouseButton::Left)) {
        for (usize index = 0; index < layout.category_rows.size(); ++index) {
            if (!layout.category_rows[index].contains(mouse)) continue;
            research_category_ = index;
            research_selected_.reset();
            return;
        }
        if (layout.graph.contains(mouse)) {
            for (usize index = 0; index < layout.nodes.size(); ++index) {
                if (!layout.nodes[index].contains(mouse)) continue;
                research_selected_ = layout.visible[index];
                return;
            }
            return;
        }
        if (layout.button.contains(mouse)) {
            research_selected();
            return;
        }
    }
    if (input.key_pressed(ore::Key::Enter)) research_selected();
    if (input.key_pressed(ore::Key::Escape)) screen_ = Screen::World;
}

bool MineApp::tutorial_research_probe(void* context, std::string_view content, std::string_view kind) {
    const MineApp* app = static_cast<const MineApp*>(context);
    if (app == nullptr) return false;
    return research_researched(app->registry_, app->research_, content, kind);
}

void MineApp::research_selected() {
    if (!research_selected_.has_value()) return;
    const usize index = *research_selected_;
    if (!research_tree_.visible(index, research_)) return;
    const ResearchNode& node = research_tree_.node(index);
    const std::string name = content_name(node.kind, node.id);
    if (research_.researched(node.kind, node.id)) {
        set_status(format_localized(locale_.text("research.researched"), name));
        return;
    }
    if (!research_tree_.prereqs_met(index, research_)) {
        set_status(locale_.text("research.prereq"), true);
        return;
    }
    if (!layer_reaches(node.min_layer, world_.layer().index())) {
        set_status(format_localized(locale_.text("research.layer"), node.min_layer), true);
        return;
    }
    // The price comes out of the selected warehouse, the same box the building price comes out of
    // (docs/GAME_DESIGN.md section 1.37).
    types::Tile* holder = selected_plot_to_change();
    if (holder == nullptr || !holder->has_container()) {
        set_status(locale_.text("research.no_stock"), true);
        return;
    }
    types::Container stock = holder->container();
    std::string short_of;
    if (!can_afford(stock, registry_, node.cost, &short_of)) {
        set_status(format_localized(locale_.text("research.short"), short_of), true);
        return;
    }
    pay_for(stock, registry_, node.cost);
    research_.set_researched(node.kind, node.id, true);
    // The stone warehouse is a node and a building at once: studying it is what unlocks it (section 1.45).
    unlocked_.set_unlocked(node.kind, node.id, true);
    sidebar_.rebuild(registry_, content_.report().definitions, unlocked_);
    const bool saved = save_game();
    if (saved) set_status(format_localized(locale_.text("research.done"), name));
}

void MineApp::draw_research_screen() {
    const ResearchLayout layout = research_layout();
    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const u16 title_px = static_cast<u16>(body_px_ * 2);
    const auto category_label = [this](std::string_view tree) {
        const std::string id = std::format("research.category.{}", tree);
        const std::string_view text = locale_.text(id);
        return text == id ? std::string(tree) : std::string(text);
    };

    draw_line(padding, padding, title_px, kPalette.accent, locale_.text("research.title"));
    batch_->draw_rect(layout.categories, kPalette.panel_fill);
    batch_->draw_rect_outline(layout.categories, 2.0f, kPalette.panel_edge);
    for (usize index = 0; index < layout.category_rows.size(); ++index) {
        const bool picked = index == research_category_;
        if (picked) batch_->draw_rect(layout.category_rows[index], kPalette.highlight);
        draw_fitted(layout.category_rows[index].min.x + 6.0f * unit_, layout.category_rows[index].min.y,
                    body_px_, picked ? kPalette.accent : kPalette.text,
                    category_label(research_tree_.trees()[index]), layout.categories.width() - 12.0f * unit_);
    }

    batch_->draw_rect(layout.graph, kPalette.grid_background);
    batch_->draw_rect_outline(layout.graph, 2.0f, kPalette.panel_edge);
    const auto box_of = [&layout](usize tree_index) -> std::optional<usize> {
        for (usize slot = 0; slot < layout.visible.size(); ++slot) {
            if (layout.visible[slot] == tree_index) return slot;
        }
        return std::nullopt;
    };
    // The connections first, so a box covers the line that ends under it: only the edges whose two ends
    // are both visible are drawn (docs/GAME_DESIGN.md section 1.50).
    for (usize edge = 0; edge < research_tree_.edge_count(); ++edge) {
        const ResearchEdge& connection = research_tree_.edge(edge);
        const std::optional<usize> from = box_of(connection.parent);
        const std::optional<usize> to = box_of(connection.child);
        if (!from.has_value() || !to.has_value()) continue;
        const t2d::Aabb2& a = layout.nodes[*from];
        const t2d::Aabb2& b = layout.nodes[*to];
        // The parent is below its children, so the link leaves the parent top centre and arrives at
        // the child bottom centre.
        const t2d::Vec2 start{a.min.x + a.width() * 0.5f, a.min.y};
        const t2d::Vec2 end{b.min.x + b.width() * 0.5f, b.max.y};
        // An orthogonal branch: up from the parent, across at the halfway line, then up into the
        // child. Two axis-aligned rectangles draw with the atlas's white texel, so the branch is a
        // solid tree limb rather than a rotated texture sample.
        const f32 thickness = 2.0f * unit_;
        const f32 mid_y = (start.y + end.y) * 0.5f;
        const auto vertical = [&](f32 x, f32 from_y, f32 to_y) {
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{x - thickness * 0.5f, std::min(from_y, to_y)},
                                         t2d::Vec2{x + thickness * 0.5f, std::max(from_y, to_y)}},
                              kPalette.text_dim);
        };
        vertical(start.x, start.y, mid_y);
        batch_->draw_rect(t2d::Aabb2{t2d::Vec2{std::min(start.x, end.x), mid_y - thickness * 0.5f},
                                     t2d::Vec2{std::max(start.x, end.x), mid_y + thickness * 0.5f}},
                          kPalette.text_dim);
        vertical(end.x, mid_y, end.y);
    }
    for (usize slot = 0; slot < layout.nodes.size(); ++slot) {
        const usize index = layout.visible[slot];
        const ResearchNode& node = research_tree_.node(index);
        const bool studied = research_.researched(node.kind, node.id);
        const bool focused = research_selected_.has_value() && *research_selected_ == index;
        // The border is the node's state: gold once researched, grey while it is not. Selection only
        // makes it thicker, so a focused unstudied node is not mistaken for a studied one.
        const u32 border = studied ? kPalette.accent : kPalette.text_dim;
        batch_->draw_rect(layout.nodes[slot], kPalette.panel_fill);
        batch_->draw_rect_outline(layout.nodes[slot], focused ? 3.0f : 2.0f, border);
        // The node is its picture: the preview fills the square and the name, layer and cost live in
        // the hover tooltip and the selected node's details (docs/GAME_DESIGN.md section 1.50).
    }

    batch_->draw_rect(layout.details, kPalette.panel_fill);
    batch_->draw_rect_outline(layout.details, 2.0f, kPalette.panel_edge);
    f32 y = layout.details.min.y + 4.0f * unit_;
    if (research_selected_.has_value()) {
        const ResearchNode& node = research_tree_.node(*research_selected_);
        draw_fitted(layout.details.min.x + 6.0f * unit_, y, body_px_, kPalette.accent,
                    content_name(node.kind, node.id), layout.details.width() - 170.0f * unit_);
        y += line;
        std::string costs{locale_.text("research.cost")};
        for (const ContentStack& stack : node.cost) {
            const ContentId id = registry_.find(ContentKind::Item, stack.name);
            costs += std::format(" {} x{}", content_name(ContentKind::Item, id), stack.count);
        }
        draw_fitted(layout.details.min.x + 6.0f * unit_, y, body_px_, kPalette.text, costs,
                    layout.details.width() - 170.0f * unit_);
        y += line;
        if (node.parents.empty()) {
            draw_fitted(layout.details.min.x + 6.0f * unit_, y, body_px_, kPalette.text_dim,
                        locale_.text("research.root"), layout.details.width() - 170.0f * unit_);
        } else {
            std::string parents{locale_.text("research.parents")};
            for (const usize parent : node.parents) {
                parents += std::format(" {}", research_tree_.node(parent).name);
            }
            draw_fitted(layout.details.min.x + 6.0f * unit_, y, body_px_, kPalette.text_dim, parents,
                        layout.details.width() - 170.0f * unit_);
        }
    }

    const bool studied = research_selected_.has_value() &&
                         research_.researched(research_tree_.node(*research_selected_).kind,
                                              research_tree_.node(*research_selected_).id);
    const bool usable = research_selected_.has_value() && !studied &&
                        research_tree_.prereqs_met(*research_selected_, research_) &&
                        layer_reaches(research_tree_.node(*research_selected_).min_layer,
                                      world_.layer().index());
    batch_->draw_rect(layout.button, usable ? kPalette.grid_background : kPalette.panel_fill);
    batch_->draw_rect_outline(layout.button, 2.0f, usable ? kPalette.accent : kPalette.panel_edge);
    const f32 button_text_y = layout.button.min.y + (layout.button.height() - line) * 0.5f;
    const u32 button_text_color = usable ? kPalette.accent : kPalette.text_dim;
    const std::string_view button_label = locale_.text(studied ? "research.researched" : "research.research");
    t2d::TextStyle button_style;
    button_style.size_px = body_px_;
    button_style.color = button_text_color;
    const std::string fitted_label =
        fit_text(*text_, fonts_, button_style, button_label, layout.button.width() - 12.0f * unit_);
    const f32 label_width = text_->measure(fitted_label, fonts_, button_style).width;
    draw_line(layout.button.min.x + (layout.button.width() - label_width) * 0.5f, button_text_y, body_px_,
              button_text_color, fitted_label);

    const f32 hint_y = height - padding - line;
    draw_fitted(padding, hint_y, body_px_, kPalette.text_dim, locale_.text("research.hint"),
                width * 0.6f);
    draw_fitted(width - padding - 160.0f * unit_, hint_y, body_px_, kPalette.text_dim,
                locale_.text("research.close"), 160.0f * unit_ - padding);
    draw_status_line();
}

MineApp::ImagePassCost MineApp::draw_research_images(ore::RenderFrame& frame,
                                                    const ore::Mat4& view_projection) {
    ImagePassCost cost;
    const ResearchLayout layout = research_layout();
    const t2d::Aabb2 full_uv{t2d::Vec2{0.0f, 0.0f}, t2d::Vec2{1.0f, 1.0f}};
    const t2d::Aabb2 mirrored_uv{t2d::Vec2{1.0f, 0.0f}, t2d::Vec2{0.0f, 1.0f}};
    // One batch per picture, the same preview the map draws: a drill's icon is its base with the top
    // over it, and a picture whose texture is not there draws nothing (docs/GAME_DESIGN.md section 1.50).
    for (usize slot = 0; slot < layout.icons.size() && slot < layout.visible.size(); ++slot) {
        const usize index = layout.visible[slot];
        if (index >= research_previews_.size()) continue;
        const ResearchNode& node = research_tree_.node(index);
        for (const types::PreviewImage& image : research_previews_[index].images) {
            const auto texture = content_textures_.find(image_key(node.kind, node.name, image.part));
            if (texture == content_textures_.end()) {
                if (image.part.empty()) break;   // no base: the top alone would float
                continue;
            }
            batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
            batch_->draw_quad_rotated(layout.icons[slot], image.mirrored ? mirrored_uv : full_uv,
                                      image.pivot, image.radians, 0xFFFFFFFFu);
            batch_->end();
            cost.draw_calls += batch_->draw_calls();
            cost.quads += batch_->quads();
            cost.dropped += batch_->dropped_quads();
        }
    }
    return cost;
}

void MineApp::draw_research_tooltip() {
    const ResearchLayout layout = research_layout();
    // The icon border belongs over the picture: a picture fills its square, so the chrome pass before
    // the image pass cannot draw the border and keep it (the sidebar's selected box, section 1.36).
    for (usize slot = 0; slot < layout.icons.size() && slot < layout.visible.size(); ++slot) {
        const ResearchNode& node = research_tree_.node(layout.visible[slot]);
        const bool studied = research_.researched(node.kind, node.id);
        const u32 color = studied ? kPalette.accent : kPalette.text_dim;
        batch_->draw_rect_outline(layout.icons[slot], 1.0f, color);
    }
    if (!research_hovered_.has_value()) return;
    const ResearchNode& node = research_tree_.node(*research_hovered_);
    const bool studied = research_.researched(node.kind, node.id);
    const bool layer_ok = layer_reaches(node.min_layer, world_.layer().index());
    const bool prereq_ok = research_tree_.prereqs_met(*research_hovered_, research_);
    // A node the player is only looking at still says everything the details panel would: what it costs,
    // when it is allowed and what it needs (docs/GAME_DESIGN.md section 1.50).
    std::vector<std::string> lines;
    std::string head{content_name(node.kind, node.id)};
    if (node.is_root) head += std::format("  {}", locale_.text("research.root"));
    lines.push_back(std::move(head));
    std::string costs{locale_.text("research.cost")};
    for (const ContentStack& stack : node.cost) {
        const ContentId id = registry_.find(ContentKind::Item, stack.name);
        costs += std::format(" {} x{}", content_name(ContentKind::Item, id), stack.count);
    }
    lines.push_back(std::move(costs));
    lines.push_back(format_localized(locale_.text("research.min_layer"), node.min_layer));
    if (node.parents.empty()) {
        lines.push_back(std::string(locale_.text("research.root")));
    } else {
        std::string parents{locale_.text("research.parents")};
        for (const usize parent : node.parents) {
            parents += std::format(" {}", research_tree_.node(parent).name);
        }
        lines.push_back(std::move(parents));
    }
    if (studied) {
        lines.push_back(std::string(locale_.text("research.researched")));
    } else if (!prereq_ok) {
        lines.push_back(std::string(locale_.text("research.prereq")));
    } else if (!layer_ok) {
        lines.push_back(format_localized(locale_.text("research.layer"), node.min_layer));
    } else {
        lines.push_back(std::string(locale_.text("research.ready")));
    }

    const f32 width = static_cast<f32>(renderer().width());
    const f32 height = static_cast<f32>(renderer().height());
    const f32 padding = 8.0f * unit_;
    const u16 small_px = static_cast<u16>(body_px_ * 3 / 4);
    const f32 line = line_for(small_px);
    const f32 panel_width = std::clamp(layout.graph.width() * 0.45f, 240.0f * unit_, 420.0f * unit_);
    const f32 panel_height = static_cast<f32>(lines.size()) * line + 8.0f * unit_;
    const t2d::Vec2 mouse{input().mouse_x(), input().mouse_y()};
    f32 x = mouse.x + 16.0f * unit_;
    f32 y = mouse.y + 16.0f * unit_;
    if (x + panel_width > width - padding) x = mouse.x - panel_width - 16.0f * unit_;
    if (y + panel_height > height - padding) y = mouse.y - panel_height - 16.0f * unit_;
    x = std::clamp(x, padding, std::max(padding, width - padding - panel_width));
    y = std::clamp(y, padding, std::max(padding, height - padding - panel_height));
    const t2d::Aabb2 panel{t2d::Vec2{x, y}, t2d::Vec2{x + panel_width, y + panel_height}};
    batch_->draw_rect(panel, kPalette.panel_fill);
    batch_->draw_rect_outline(panel, 2.0f, kPalette.accent);
    for (usize index = 0; index < lines.size(); ++index) {
        const bool heading = index == 0;
        const bool last = index + 1 == lines.size();
        const u32 color = heading ? kPalette.accent : (last ? kPalette.text : kPalette.text_dim);
        draw_fitted(x + 6.0f * unit_, y + 4.0f * unit_ + static_cast<f32>(index) * line, small_px, color,
                    lines[index], panel_width - 12.0f * unit_);
    }
}

void MineApp::enter_mine_layer(i32 index) {
    // The event table is the world's and stays: triggers submitted on it hear what building in the new
    // layer finishes (docs/GAME_DESIGN.md section 1.57).
    sidebar_.rebuild(registry_, content_.report().definitions, unlocked_);
    // A new layer is another mine: whatever was selected belongs to the one being left, and the press
    // that is halfway through a double click does too (docs/GAME_DESIGN.md section 1.31).
    clear_selection();
    double_click_.reset();
    const i32 wanted = std::max(0, index);
    const MineLayer& layer = world_.enter(wanted, registry_, content_.report().definitions);
    const LayerBuildReport& report = world_.build_report();
    T2D_INFO("world: layer {} is {}x{} with {} tile layer(s): {} plot(s), {} ticking, {} mirrored, {} cell(s)",
             layer.index(), layer.width(), layer.height(), layer.layer_count(), layer.plot_count(),
             layer.ticking_count(), layer.mirrored_count(), layer.filled_cells());
    // Everything the generator asked for that could not be placed: a layer that quietly loses a
    // structure is a bug report nobody can act on (world.h). A rule that refuses once per cell is one
    // reason, not a thousand lines, so what is not listed is counted instead.
    for (const std::string& error : report.errors) T2D_WARN("world: {}", error);
    if (report.truncated()) {
        T2D_WARN("world: {} placement(s) refused in all, {} reason(s) listed above", report.refused,
                 report.errors.size());
    }
    // The debug fill for entities, when it was asked for: one of every registered drop, spread across the
    // layer, so a designer can see and drag them before the data that places drops exists (world.h).
    if (options_.layer_drops) {
        const usize placed = lay_out_drops(world_.layer(), registry_, content_.report().definitions);
        T2D_INFO("world: laid out {} drop(s) for the debug fill", placed);
    }
    if (options_.layer_drills) {
        const usize placed = lay_out_drills(world_.layer(), registry_, content_.report().definitions);
        T2D_INFO("world: laid out {} drill(s) for the debug fill", placed);
    }
    fit_world_view();
}

void MineApp::fit_world_view() {
    const t2d::Aabb2 area = world_area();
    const f32 width = std::max(1.0f, area.max.x - area.min.x);
    const f32 height = std::max(1.0f, area.max.y - area.min.y);
    world_camera_.set_viewport(t2d::Vec2{width, height});
    const MineLayer& layer = world_.layer();
    const f32 cells_x = static_cast<f32>(std::max(1u, layer.width()));
    const f32 cells_y = static_cast<f32>(std::max(1u, layer.height()));
    // The layer is framed with room for the HUD, and a zoom that lands on whole pixels while the cells
    // are big enough to be seen one by one: a fractional zoom is what makes a 512 cell layer fit at
    // all, and rounding it down would clamp to the minimum.
    const f32 usable = std::max(1.0f, height - line_for(body_px_) * 2.0f - 32.0f * unit_);
    const f32 cell = std::min(width / cells_x, usable / cells_y);
    world_camera_.set_zoom(cell >= 1.0f ? std::floor(cell) : cell);
    world_camera_.look_at(t2d::Vec2{cells_x * 0.5f, cells_y * 0.5f});
    clamp_world_view();
}

void MineApp::clamp_world_view() {
    const MineLayer& layer = world_.layer();
    world_camera_.clamp_to(t2d::Aabb2{t2d::Vec2{0.0f, 0.0f},
                                      t2d::Vec2{static_cast<f32>(layer.width()),
                                                static_cast<f32>(layer.height())}});
}

void MineApp::report_release(ReleaseResult result) {
    const DragRelease& release = world_drag_.last_release();
    if (result == ReleaseResult::Stored) {
        set_status(format_localized(locale_.text("world.stored"), content_kind_name(release.kind), release.id,
                                    content_name(release.kind, release.id)),
                   false);
    } else if (result == ReleaseResult::Refused) {
        // A box with no room says so, in the error colour: the drop stayed where it was let go.
        set_status(locale_.text("world.storage.full"), true);
    }
}

MineApp::ContainerPanelLayout MineApp::container_panel(const types::Tile& plot, std::string title) const {
    const TextLookup text = [this](std::string_view id) { return locale_.text(id); };
    ContainerPanelLayout layout;
    if (!plot.has_container()) return layout;   // nothing to show: the caller draws nothing
    const types::Container container = plot.container();
    const std::vector<types::ContainerSlot> slots = container.slots();

    layout.title = std::move(title);
    layout.labels.reserve(slots.size());
    for (const types::ContainerSlot& slot : slots) {
        layout.labels.push_back(content_label(registry_, slot.kind, slot.id, text));
    }
    layout.empty = slots.empty();

    const f32 padding = 8.0f * unit_;
    const f32 inset = 4.0f * unit_;
    layout.row_height = line_for(body_px_);
    layout.picture = layout.row_height - inset;   // the square a row's picture fills

    t2d::TextStyle style;
    style.size_px = body_px_;
    f32 width = text_->measure(layout.title, fonts_, style).width;
    for (const std::string& row : layout.labels) {
        width = std::max(width, text_->measure(row, fonts_, style).width + layout.picture + padding);
    }
    if (layout.empty) {
        width = std::max(width, text_->measure(locale_.text("world.warehouse.empty"), fonts_, style).width);
    }
    // The title and one line per kind of thing inside - an empty container still takes one line, because
    // saying "empty" is an answer and a panel with no room for it would look broken.
    const usize rows = layout.empty ? 1u : slots.size();
    layout.size = t2d::Vec2{width + padding * 2.0f,
                            layout.row_height * static_cast<f32>(rows + 1) + padding};
    return layout;
}

void MineApp::place_panel_at(ContainerPanelLayout& layout, t2d::Vec2 anchor) const {
    const f32 padding = 8.0f * unit_;
    layout.panel = t2d::Aabb2{anchor, t2d::Vec2{anchor.x + layout.size.x, anchor.y + layout.size.y}};
    layout.title_y = layout.panel.min.y + padding * 0.5f;
    layout.first_row_y = layout.title_y + layout.row_height;
    layout.text_x = layout.panel.min.x + padding + layout.picture + padding * 0.5f;
}

void MineApp::place_panel_top_centre(ContainerPanelLayout& layout, t2d::Aabb2 area) const {
    // The **top of the screen, centred**, over the view's own area: what a double click selects shows there
    // (docs/GAME_DESIGN.md section 1.31). Centred on that area rather than on the window, so it is centred
    // on the thing it is telling you about - and the two views that ask have different areas.
    const f32 margin = 8.0f * unit_;
    const f32 x = area.min.x + (area.max.x - area.min.x - layout.size.x) * 0.5f;
    place_panel_at(layout, t2d::Vec2{x, area.min.y + margin});
}

MineApp::ContainerPanelLayout MineApp::corner_panel(const types::Tile& plot) const {
    const TextLookup text = [this](std::string_view id) { return locale_.text(id); };
    // The title is the plot's **own localized name** when the text file has one, and the warehouse's own
    // kind word when it does not (content_name.h): "石头仓库   1 / 100" is what a player reads, and a
    // designer who has not written a label still gets a title rather than an id (section 1.28).
    bool named = false;
    const std::string label = content_label(registry_, plot.kind(), plot.id(), text, &named);
    const types::Container container = plot.container();
    const usize capacity = container.capacity();
    const usize total = container.total();
    ContainerPanelLayout layout = container_panel(
        plot, format_localized(locale_.text("world.warehouse.title"),
                               named ? label : std::string(locale_.text("world.warehouse.name")), total, capacity));
    if (!plot.has_container()) return layout;
    // The panel hangs off the plot's **bottom-right corner**, which is what the designer asked for
    // (docs/GAME_DESIGN.md section 1.27): the corner of the plot, in screen pixels.
    const t2d::Vec2 corner = world_camera_.screen_of(t2d::Vec2{
        static_cast<f32>(plot.anchor().x + plot.width()), static_cast<f32>(plot.anchor().y + plot.height())});
    const f32 inset = 4.0f * unit_;
    place_panel_at(layout, t2d::Vec2{corner.x + inset, corner.y + inset});
    return layout;
}

MineApp::ContainerPanelLayout MineApp::selection_panel(const types::Tile& plot, t2d::Aabb2 area) const {
    const types::Container container = plot.container();
    // The selection's title is the plot's localized name, and the name the registry knows it by when the
    // table has none (section 1.29): this panel belongs to **any** plot that holds a container, so there
    // is no single kind word to fall back to that would be right for all of them.
    ContainerPanelLayout layout = container_panel(
        plot, format_localized(locale_.text("world.warehouse.title"),
                               content_label(registry_, plot.kind(), plot.id(),
                                             [this](std::string_view id) { return locale_.text(id); }),
                               container.total(), container.capacity()));
    if (plot.has_container()) place_panel_top_centre(layout, area);
    return layout;
}

MineApp::ContainerPanelLayout MineApp::task_panel(const types::Tile& plot) const {
    const TextLookup text = [this](std::string_view id) { return locale_.text(id); };
    ContainerPanelLayout layout;
    if (!plot.has_task()) return layout;   // nothing to show: the caller draws nothing
    const types::Task task = plot.task();
    const usize total = task.count();
    const usize current = task.current();

    // The title is the block's own localized name, the same rule the container panel follows
    // (content_name.h, docs/GAME_DESIGN.md section 1.28).
    layout.title = content_label(registry_, plot.kind(), plot.id(), text);
    layout.picture = 0.0f;   // the rows are sentences: neither a slot nor a picture

    const f32 padding = 8.0f * unit_;
    layout.row_height = line_for(body_px_);
    t2d::TextStyle style;
    style.size_px = body_px_;
    f32 width = text_->measure(layout.title, fonts_, style).width;
    // Two lines, and what they say is the whole interface of a task: which task of how many, and - while
    // one is open - what it wants and how much of it is already in the block's container. No tasks is
    // one line, and a finished chain says so (docs/GAME_DESIGN.md section 1.52).
    if (total == 0) {
        layout.labels.push_back(std::string(locale_.text("world.task.none")));
    } else if (current >= total) {
        layout.labels.push_back(format_localized(locale_.text("world.task.progress"), total, total));
        layout.labels.push_back(std::string(locale_.text("world.task.done")));
    } else {
        layout.labels.push_back(format_localized(locale_.text("world.task.progress"), current + 1, total));
        const std::optional<types::TaskStepView> step = task.step(current);
        if (step.has_value()) {
            if (step->type == types::TaskType::Rate) {
                // A rate step is about speed, not stock: the panel shows what the window has measured so
                // far divided by the window (items per second) against the rate the data asks for
                // (docs/GAME_DESIGN.md section 1.53).
                const f32 now = world_.has_layer() ? world_.layer().clock_seconds() : 0.0f;
                const f32 window = step->window > 0.0f ? step->window : 1.0f;
                const f32 measured =
                    static_cast<f32>(task.window_progress(now)) / window;
                layout.labels.push_back(format_localized(locale_.text("world.task.rate"),
                                                         content_label(registry_, step->kind, step->id, text),
                                                         measured, step->rate));
                // A step with a hold is not satisfied by one good window: the panel says how long its
                // condition has kept holding against how long it has to (docs/GAME_DESIGN.md section
                // 1.54). No hold means no third line - older content keeps its two-line panel.
                if (step->hold > 0.0f) {
                    layout.labels.push_back(
                        format_localized(locale_.text("world.task.hold"), task.held(), step->hold));
                }
            } else {
                const types::Container container = plot.container();
                const usize have = std::min(container.count_of(step->kind, step->id), step->count);
                layout.labels.push_back(format_localized(locale_.text("world.task.deliver"),
                                                         content_label(registry_, step->kind, step->id, text),
                                                         have, step->count));
            }
        }
    }
    layout.empty = layout.labels.empty();
    for (const std::string& row : layout.labels) {
        width = std::max(width, text_->measure(row, fonts_, style).width);
    }
    const usize rows = layout.empty ? 1u : layout.labels.size();
    layout.size = t2d::Vec2{width + padding * 2.0f,
                            layout.row_height * static_cast<f32>(rows + 1) + padding};
    return layout;
}

MineApp::ContainerPanelLayout MineApp::corner_task_panel(const types::Tile& plot) const {
    ContainerPanelLayout layout = task_panel(plot);
    if (!plot.has_task()) return layout;
    // The same corner a container's click panel hangs off (docs/GAME_DESIGN.md section 1.27), so a plot
    // that shows either kind of panel shows it in the same place.
    const t2d::Vec2 corner = world_camera_.screen_of(t2d::Vec2{
        static_cast<f32>(plot.anchor().x + plot.width()), static_cast<f32>(plot.anchor().y + plot.height())});
    const f32 inset = 4.0f * unit_;
    place_panel_at(layout, t2d::Vec2{corner.x + inset, corner.y + inset});
    return layout;
}

void MineApp::draw_task_panel(const ContainerPanelLayout& layout) {
    batch_->draw_rect(layout.panel, kPalette.panel_fill);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{layout.panel.min.x, layout.panel.min.y},
                                 t2d::Vec2{layout.panel.max.x, layout.panel.min.y + 2.0f}},
                      kPalette.panel_edge);
    const f32 padding = 8.0f * unit_;
    draw_line(layout.panel.min.x + padding, layout.title_y, body_px_, kPalette.accent, layout.title);
    for (usize index = 0; index < layout.labels.size(); ++index) {
        draw_line(layout.panel.min.x + padding,
                  layout.first_row_y + static_cast<f32>(index) * layout.row_height, body_px_,
                  index == 0 ? kPalette.text : kPalette.text_dim, layout.labels[index]);
    }
}

const types::Tile* MineApp::selected_plot() const {
    if (!has_selection_ || !world_.has_layer()) return nullptr;
    if (!world_.layer().inside(selected_cell_)) return nullptr;
    const types::Tile* plot = world_.layer().top_plot_at(selected_cell_);
    // A plot that is still going up is not a selection: it is the system building until its sweep ends,
    // and that has no container at all, so it is not something the player has or can pay with
    // (docs/GAME_DESIGN.md section 1.57).
    return plot != nullptr && plot->has_container() ? plot : nullptr;
}

void MineApp::select_at(GridPos cell) {
    const types::Tile* plot = world_.layer().top_plot_at(cell);
    // A building that is still going up is the system building and has no container, so it is in the
    // same class as scenery that holds nothing: the double click is ignored and does not change what is
    // selected (docs/GAME_DESIGN.md sections 1.40, 1.57).
    if (plot == nullptr || !plot->has_container()) {
        // A double click on scenery, or on ground, selects nothing - and it does **not** put down what is
        // selected either: the designer asked for the selection to stay when the pointer looks elsewhere,
        // and the way to put a plot down is to double click **it** (docs/GAME_DESIGN.md section 1.31).
        // Clearing here would make a stray double click on the floor lose the warehouse the player is
        // building out of.
        return;
    }
    selected_cell_ = cell;
    has_selection_ = true;
    // One pointer, one thing shown (types/click.h): a double click asks for the contents at the top of
    // the screen, so the panels single clicks opened step aside - the player then reads one place
    // instead of two saying the same thing.
    for (const std::unique_ptr<types::Tile>& other : world_.layer().plots()) {
        if (other->has_click()) (void)other->click().receive(false);
    }
    T2D_INFO("world: selected {} #{} at {},{}", content_kind_name(plot->kind()), plot->id(), cell.x, cell.y);
    if (plot->has_container()) {
        const types::Container held = plot->container();
        const std::vector<types::ContainerSlot> slots = held.slots();
        // What the selection holds, said out loud: a report like "it says stone 0/10 and there is stone in
        // it" is answered by this line before anything else is looked at.
        T2D_INFO("world: it holds {} of {} ({} slot(s))", held.total(), held.capacity(), slots.size());
    }
}

types::Tile* MineApp::selected_plot_to_change() {
    // The selection holds the plot itself (select_at), so this is the same plot the const one answers with -
    // asked for by code that means to change it, not just to look at it.
    return has_selection_ ? const_cast<types::Tile*>(selected_plot()) : nullptr;
}

void MineApp::clear_selection() {
    if (!has_selection_) return;
    has_selection_ = false;
    T2D_INFO("world: selection cleared");
}

void MineApp::select_playtest_at(GridPos cell) {
    playtest_selected_.reset();
    if (!sandbox_.inside(cell)) return;   // off the map: nothing to select
    // Topmost first, the way the map is drawn: what a player points at is the plot on top
    // (docs/GAME_DESIGN.md section 1.31). The sandbox keeps content **references** and not plots, so the
    // plot is built from its definition for this question and kept until the selection changes
    // (types/tile_definition.h) - and it holds nothing, because the sandbox has no storage. The panel says
    // exactly that, which is the truth about a sandbox rather than a missing feature.
    for (i32 layer = sandbox_.layer_count() - 1; layer >= 0; --layer) {
        const CellView value = sandbox_.cell(layer, cell);
        if (value.empty() || value.missing()) continue;
        const types::TileDefinition* definition =
            content_.report().definitions.find_tile(value.kind, value.name);
        if (definition == nullptr) continue;
        std::unique_ptr<types::Tile> plot =
            types::make_tile(content_.report().definitions, *definition, registry_, value.id, layer, cell);
        if (plot == nullptr || !plot->has_container()) continue;
        playtest_selected_ = std::move(plot);
        T2D_INFO("sandbox: selected {} #{} at {},{}", content_kind_name(value.kind), value.id, cell.x, cell.y);
        return;
    }
}

void MineApp::clear_playtest_selection() {
    if (playtest_selected_ == nullptr) return;
    playtest_selected_.reset();
    T2D_INFO("sandbox: selection cleared");
}

void MineApp::draw_container_panel(const ContainerPanelLayout& layout, const types::Container& container) {
    batch_->draw_rect(layout.panel, kPalette.panel_fill);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{layout.panel.min.x, layout.panel.min.y},
                                 t2d::Vec2{layout.panel.max.x, layout.panel.min.y + 2.0f}},
                      kPalette.panel_edge);
    draw_line(layout.panel.min.x + 8.0f * unit_, layout.title_y, body_px_, kPalette.accent, layout.title);
    if (layout.empty) {
        draw_line(layout.text_x, layout.first_row_y, body_px_, kPalette.text_dim,
                  locale_.text("world.warehouse.empty"));
        return;
    }
    const std::vector<types::ContainerSlot>& slots = container.slots();
    for (usize index = 0; index < slots.size(); ++index) {
        // [picture][name][count]: the picture is the image pass's, so the words start after its square
        // (docs/GAME_DESIGN.md section 1.28).
        draw_line(layout.text_x, layout.first_row_y + static_cast<f32>(index) * layout.row_height, body_px_,
                  kPalette.text,
                  format_localized(locale_.text("world.warehouse.slot"), layout.labels[index], slots[index].count));
    }
}

MineApp::ImagePassCost MineApp::draw_panel_images(ore::RenderFrame& frame, const ore::Mat4& view_projection) {
    draw_builds(frame, view_projection);
    ImagePassCost cost;
    if (!world_.has_layer()) return cost;
    const t2d::Aabb2 full_uv{t2d::Vec2{0.0f, 0.0f}, t2d::Vec2{1.0f, 1.0f}};
    // One panel's pictures, at the rows the layout gave them. The words are the overlay's (draw_container_panel),
    // and both come out of the same layout, so a picture cannot land on another line's name.
    // The build sidebar's pictures, one batch per picture, in the cells the layout gave them: the same
    // textures the map draws that content with (docs/GAME_DESIGN.md sections 1.36 and 1.39).
    if (sidebar_.open()) {
        const BuildSidebar::Layout layout =
            sidebar_.layout(t2d::Vec2{static_cast<f32>(renderer().width()), static_cast<f32>(renderer().height())},
                            unit_);
        const t2d::Aabb2 mirrored_uv{t2d::Vec2{1.0f, 0.0f}, t2d::Vec2{0.0f, 1.0f}};
        // The pictures are the plot's own complete render preview (types/tile.h): in drawing order, first
        // one at the bottom, so a drill's icon is its base with the top over it (section 1.39). The layout
        // has a slot per cell of the page, and the page's first entry is where the page starts: slot 0 is
        // not entry 0 on the second page (section 1.36).
        const usize first = sidebar_.page() * BuildSidebar::kPageSize;
        for (usize slot = 0; slot < layout.entries.size(); ++slot) {
            const usize index = first + slot;
            if (index >= sidebar_.entries().size()) break;   // the last page has fewer entries than slots
            const BuildEntry& entry = sidebar_.entries()[index];
            for (const types::PreviewImage& image : entry.preview.images) {
                const auto texture = content_textures_.find(image_key(entry.kind, entry.name, image.part));
                if (texture == content_textures_.end()) {
                    // A picture whose texture is not there is drawn as the colour its name derives on the
                    // map; an icon has no such colour, so it draws nothing. A missing base is not fixed by
                    // drawing the top alone - the map draws the fallback colour there too.
                    if (image.part.empty()) break;
                    continue;
                }
                batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
                batch_->draw_quad_rotated(layout.entries[slot], image.mirrored ? mirrored_uv : full_uv,
                                          image.pivot, image.radians, 0xFFFFFFFFu);
                batch_->end();
                cost.draw_calls += batch_->draw_calls();
                cost.quads += batch_->quads();
                cost.dropped += batch_->dropped_quads();
            }
            // The picked building is boxed **after** its picture: a picture fills its whole cell, so the box
            // the chrome pass draws for it is covered by the icon - the selection would not read as one
            // (docs/GAME_DESIGN.md section 1.36). This is the pass that owns the textures, so the box goes
            // here, once per selected entry.
            if (sidebar_.selected() == &entry) {
                batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
                batch_->draw_rect_outline(layout.entries[slot], 3.0f, kPalette.accent);
                batch_->end();
                cost.draw_calls += batch_->draw_calls();
                cost.quads += batch_->quads();
                cost.dropped += batch_->dropped_quads();
            }
        }
    }

    const auto draw_panel = [&](const ContainerPanelLayout& layout, const types::Container& container) {
        if (layout.empty) return;
        const std::vector<types::ContainerSlot> slots = container.slots();
        for (usize index = 0; index < slots.size(); ++index) {
            const ContentEntry* entry = registry_.find(slots[index].kind, slots[index].id);
            if (entry == nullptr) continue;
            const auto texture = content_textures_.find(image_key(slots[index].kind, entry->name));
            if (texture == content_textures_.end()) continue;   // no picture: the name alone says it
            const f32 x = layout.panel.min.x + 8.0f * unit_;
            const f32 y = layout.first_row_y + static_cast<f32>(index) * layout.row_height +
                          (layout.row_height - layout.picture) * 0.5f;
            // One batch per picture, the way every other picture in the game is drawn: a content entry
            // has a texture of its own (docs/MODS.md section 0).
            batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
            batch_->draw_quad(t2d::Aabb2{t2d::Vec2{x, y}, t2d::Vec2{x + layout.picture, y + layout.picture}},
                              full_uv, 0xFFFFFFFFu);
            batch_->end();
            cost.draw_calls += batch_->draw_calls();
            cost.quads += batch_->quads();
            cost.dropped += batch_->dropped_quads();
        }
    };
    for (const std::unique_ptr<types::Tile>& plot : world_.layer().plots()) {
        if (!plot->has_click() || !plot->click().open()) continue;
        // The task panel has no picture rows: its lines are sentences, not slots (section 1.52).
        if (plot->has_task()) continue;
        if (!plot->has_container()) continue;
        draw_panel(corner_panel(*plot), plot->container());
    }
    // The selection shows the same rows at the top of the screen (docs/GAME_DESIGN.md section 1.31).
    if (const types::Tile* selected = selected_plot(); selected != nullptr) {
        const types::Container container = selected->container();
        draw_panel(selection_panel(*selected, world_area()), container);
    }
    return cost;
}

void MineApp::point_world_at(t2d::Vec2 screen) {
    const t2d::Vec2 world = world_camera_.world_of(screen);
    const GridPos cell{t2d::floor_to_i32(world.x), t2d::floor_to_i32(world.y)};
    // Off the map is not a cell: the pointer remembers nothing rather than clamping to the nearest
    // edge, which is what a pointer that selects what is under it means (docs/GAME_DESIGN.md 1.11).
    world_pointer_ = world_.layer().inside(cell) ? std::optional<GridPos>{cell} : std::nullopt;
}

std::string MineApp::world_cell_text(GridPos cell) const {
    // What the pointer is holding takes the line over what is under it: while something is being dragged,
    // that is what the pointer is doing (docs/GAME_DESIGN.md section 1.25). A drop is not a plot, so the
    // cell's own description would say nothing about it.
    if (const types::Entity* held = world_drag_.held(); held != nullptr) {
        return format_localized(locale_.text("world.dragging"), content_kind_name(held->kind()), held->id(),
                                content_name(held->kind(), held->id()));
    }
    const types::Tile* plot = world_.layer().top_plot_at(cell);
    if (plot == nullptr) return std::string{locale_.text("sandbox.cell.empty")};
    // A plot that is going up is the system building; what a viewer wants to read is what it will
    // become, its footprint and how far the sweep has got (docs/GAME_DESIGN.md section 1.57).
    if (plot->is_sys_building()) {
        if (const types::Tile* target = world_.layer().build_target(*plot); target != nullptr) {
            return format_localized(locale_.text("world.cell.building"), content_kind_name(target->kind()),
                                    target->id(), content_name(target->kind(), target->id()),
                                    target->width(), target->height(), target->anchor().x,
                                    target->anchor().y, plot->sys_building().progress() * 100.0f);
        }
    }
    std::string text = format_localized(locale_.text("world.cell.plot"), content_kind_name(plot->kind()),
                                        plot->id(), content_name(plot->kind(), plot->id()), plot->width(),
                                        plot->height(), plot->anchor().x, plot->anchor().y);
    // Whether the dice turned this one around is part of what it is: it is decided once, when the map
    // is built, and it is the only thing about a plot that a viewer cannot work out from the data.
    if (plot->mirrored()) text = format_localized(locale_.text("world.cell.mirrored"), text);
    return text;
}

std::string MineApp::world_summary_text() const {
    const MineLayer& layer = world_.layer();
    return format_localized(locale_.text("world.layer"), layer.index(), layer.width(), layer.height(),
                            layer.layer_count(), layer.plot_count(), layer.ticking_count(),
                            layer.mirrored_count());
}

std::string MineApp::world_passes_text() const {
    return format_localized(locale_.text("world.view"), world_camera_.zoom(),
                            static_cast<i32>(world_camera_.visible_cells().width),
                            static_cast<i32>(world_camera_.visible_cells().height), world_refreshed_,
                            world_ticked_);
}

void MineApp::handle_world_input(f32 delta_seconds) {
    const ore::InputState& input = this->input();
    const t2d::Aabb2 area = world_area();
    const t2d::Vec2 centre{area.max.x * 0.5f, area.max.y * 0.5f};
    const t2d::Vec2 mouse{input.mouse_x(), input.mouse_y()};

    // The game's input is the camera and the pointer (docs/GAME_DESIGN.md sections 1.11 and 3): there
    // is no character to move, and what a pointer can *do* to a cell is the action table the designer
    // has not given yet (section 7.14) - so this view flies over the mine and says what is under the
    // pointer, and nothing else.
    constexpr f32 kLookCellsPerSecond = 12.0f;
    const f32 step = kLookCellsPerSecond * world_camera_.zoom() * delta_seconds;
    t2d::Vec2 look{};
    if (input.key_down(ore::Key::Left) || input.key_down(ore::Key::A)) look.x -= 1.0f;
    if (input.key_down(ore::Key::Right) || input.key_down(ore::Key::D)) look.x += 1.0f;
    if (input.key_down(ore::Key::Up) || input.key_down(ore::Key::W)) look.y -= 1.0f;
    if (input.key_down(ore::Key::Down) || input.key_down(ore::Key::S)) look.y += 1.0f;
    if (look.x != 0.0f || look.y != 0.0f) {
        // pan() takes a drag: the map follows the pointer, so looking right drags the map left.
        world_camera_.pan(t2d::Vec2{-look.x * step, -look.y * step});
    }
    if (input.key_pressed(ore::Key::Equal) || input.key_pressed(ore::Key::KpAdd)) world_camera_.zoom_at(centre, 1.25f);
    if (input.key_pressed(ore::Key::Minus) || input.key_pressed(ore::Key::KpSubtract)) {
        world_camera_.zoom_at(centre, 0.8f);
    }
    if (input.mouse_down(ore::MouseButton::Middle)) {
        world_camera_.pan(t2d::Vec2{input.mouse_delta_x(), input.mouse_delta_y()});
    }
    // The wheel over the sidebar turns its page; anywhere else it zooms the map (docs/GAME_DESIGN.md 1.36).
    if (input.scroll_y() != 0.0f && sidebar_.open()) {
        const BuildSidebar::Layout layout =
            sidebar_.layout(t2d::Vec2{static_cast<f32>(renderer().width()), static_cast<f32>(renderer().height())},
                            unit_);
        if (layout.visible && layout.panel.contains(t2d::Vec2{input.mouse_x(), input.mouse_y()})) {
            sidebar_.turn_page(input.scroll_y() > 0.0f ? -1 : 1);
            return;
        }
    }
    if (input.scroll_y() != 0.0f) {
        world_camera_.zoom_at(mouse, input.scroll_y() > 0.0f ? 1.15f : 1.0f / 1.15f);
    }
    clamp_world_view();

    // Two presses on one cell inside a window are one gesture (double_click.h), and the window has to run
    // out even while nothing is pressed: a first press is forgotten by time, not by the next press.
    double_click_.advance(delta_seconds);

    // The selection is a cell, so it is asked again every frame rather than remembered as a plot: a
    // reload, or a layer change, can take the plot that was selected away (docs/GAME_DESIGN.md 1.31).
    if (has_selection_ && selected_plot() == nullptr) clear_selection();

    // What the pointer **does** to the mine: a drop lying in the layer is picked up by pressing on it and
    // put down by letting go (docs/GAME_DESIGN.md section 1.25); with nothing to pick up the press is a
    // click, and two of them in the same cell are a double click. The camera is settled by now, so the
    // press and every move after it are measured against the same view. What else a pointer may do to a
    // cell is still the action table the designer has not given (section 7.14).
    // A dialog tutorial's NEXT is a click target ahead of the map and the sidebar: a press on it
    // shows the next preset text (the tick later this frame advances the tutorial once the last
    // text has been shown) and does nothing else - no drag, no selection, no placement, no sidebar
    // or map click. Any other press is handled exactly as before.
    if (input.mouse_pressed(ore::MouseButton::Left) && dialog_next_clicked(mouse)) {
        // The click belonged to the tutorial panel's NEXT line; consume it here.
    } else if (world_.has_layer() && area.contains(mouse) && input.mouse_pressed(ore::MouseButton::Left)) {
        const t2d::Vec2 at = world_camera_.world_of(mouse);
        if (!world_drag_.begin(world_.layer(), at)) {
            const GridPos cell{t2d::floor_to_i32(at.x), t2d::floor_to_i32(at.y)};
            // The sidebar is over the map, so it is offered the click first: a click that landed on it is the
        // panel's, not the map's (docs/GAME_DESIGN.md section 1.36).
        if (sidebar_click(t2d::Vec2{input.mouse_x(), input.mouse_y()})) return;
        // **One gesture, one thing.** The double click is asked about **once**, here, and its answer is used
        // by both the placement below and the selection further down: the second press of a double click is
        // the **selection's**, never the placement's. Asking twice would make one press count as two, and a
        // player who wants to put the warehouse down would find every click trying to build instead - which
        // is exactly what "I cannot build another one and I cannot deselect the warehouse" was.
        const bool double_clicked = double_click_.press(cell);
        // A building picked in the sidebar and a **single** click on the map: the building goes on the first
        // free tile layer of that cell - above the floor, above the ore in the ground - when the layer says
        // it may stand there, and the reason it may not is logged either way (docs/GAME_DESIGN.md sections
        // 1.34, 1.36). The pointer does one thing at a time: this click is the placement, not the panel.
        if (const BuildEntry* picked = sidebar_.selected(); picked != nullptr && !double_clicked) {
            MineLayer& layer = world_.layer();
            PlacedContent where;
            where.kind = picked->kind;
            where.name = picked->name;
            where.layer = layer.first_free_layer(cell);
            where.anchor = cell;
            std::string why;
            if (!layer.can_place(content_.report().definitions, where, &why)) {
                T2D_INFO("world: {} cannot stand there: {}", picked->name, why);
                set_status(format_localized(locale_.text("world.build.refused"), picked->name, why), true);
            } else {
                // The price comes out of the **selected warehouse**: the player builds with what is in the box
                // they picked, and a plot with no warehouse picked (or not enough in it) is not built at all
                // (docs/GAME_DESIGN.md sections 1.31, 1.37).
                types::Tile* holder = selected_plot_to_change();
                std::string short_of;
                if (holder == nullptr || !holder->has_container()) {
                    T2D_INFO("world: {} costs {} and no warehouse is selected", picked->name, picked->materials.size());
                    set_status(format_localized(locale_.text("world.build.no_stock"), picked->name), true);
                } else {
                    types::Container stock = holder->container();
                    if (!can_afford(stock, registry_, picked->materials, &short_of)) {
                        T2D_INFO("world: {} cannot be paid for: {}", picked->name, short_of);
                        set_status(format_localized(locale_.text("world.build.short"), picked->name, short_of), true);
                    } else {
                        // The placement stands as a system building for the seconds its entry says, then
                        // fires the completed event and becomes the plot it was building
                        // (docs/GAME_DESIGN.md section 1.57). A zero-second build is already the target
                        // when place_sys_building returns.
                        LayerBuildReport build_report;
                        if (layer.place_sys_building(registry_, content_.report().definitions, where,
                                                     picked->seconds, &build_report) != nullptr) {
                            pay_for(stock, registry_, picked->materials);
                            T2D_INFO("world: building {} at {},{} ({}s)", picked->name, cell.x, cell.y,
                                     picked->seconds);
                            sidebar_.clear_selection();
                        } else {
                            for (const std::string& error : build_report.errors) T2D_WARN("world: {}", error);
                        }
                    }
                }
            }
            return;
        }
        if (double_clicked) {
                // The **second** press of a double click selects instead of clicking. One gesture then
                // does one of each: the first press was the click (the plot's panel at its corner,
                // types/click.h), and this one says "show me what it is holding", at the top of the
                // screen (section 1.31). A press that clicked again would close the panel the first one
                // opened, which is not what a player who asked to see something wants.
                // A double click on the plot that is already selected puts it back: the selection is toggled.
                if (has_selection_ && selected_plot() != nullptr && selected_plot()->covers(cell)) {
                    clear_selection();
                } else {
                    select_at(cell);
                }
            } else {
                // A click: everything that receives clicks is told about it, and the one it landed on is
                // what opens (or closes) its panel - the others close theirs, because there is one
                // pointer and therefore one thing selected (types/click.h).
                for (const std::unique_ptr<types::Tile>& plot : world_.layer().plots()) {
                    (void)plot->on_click(cell);
                }
                // A click elsewhere does **not** put the selection back: the player asked to see what one plot
                // is holding, and looking at something else is not the same as putting it down. The second
                // double click on it is what puts it down (docs/GAME_DESIGN.md section 1.31).
            }
        }
    }
    if (world_drag_.holding()) {
        if (input.mouse_down(ore::MouseButton::Left)) {
            world_drag_.move_to(world_camera_.world_of(mouse));
        } else {
            report_release(world_drag_.end());
        }
    }

    // The layers of the mine: entering one builds it, and only the one being played is held (world.h).
    if (input.key_pressed(ore::Key::LeftBracket) || input.key_pressed(ore::Key::PageDown)) {
        if (world_.layer_index() > 0) enter_mine_layer(world_.layer_index() - 1);
    }
    if (input.key_pressed(ore::Key::RightBracket) || input.key_pressed(ore::Key::PageUp)) {
        enter_mine_layer(world_.layer_index() + 1);
    }
    if (input.key_pressed(ore::Key::C)) fit_world_view();
    if (input.key_pressed(ore::Key::F5)) {
        // A reload changes the registry, so the layer is built again out of what is now registered:
        // content that disappeared is reported by the build rather than drawn as something it is not.
        reload_content();
        enter_mine_layer(world_.layer_index());
    }
    // The save is the whole mine (docs/SAVE.md): F7 writes it to the one file this run uses, F8 reads
    // it back. A load replaces the world, so the frame ends there and the next one starts from the save.
    if (input.key_pressed(ore::Key::F7)) save_game();
    if (input.key_pressed(ore::Key::F8)) {
        load_game_file(save_file_path());
        return;
    }
    // B opens and closes the build sidebar (docs/GAME_DESIGN.md section 1.36).
    if (input.key_pressed(ore::Key::B)) sidebar_.toggle();
    if (input.key_pressed(ore::Key::F6)) {
        open_content_list(Screen::World);
        return;
    }
    if (input.key_pressed(ore::Key::Escape)) {
        // Leaving the mine writes it first - the same file F7 writes - and then goes back to the start
        // menu's save page (docs/GAME_DESIGN.md section 1.49). A save that fails says so on the start
        // screen's status line and does not keep the player in the mine.
        (void)save_game();
        // The selection is about a plot of the layer being left: it does not come back with the menu.
        clear_selection();
        double_click_.reset();
        menu_.set_page(MenuPage::StartMenu);
        screen_ = Screen::Start;
        return;
    }

    // The two passes, once a frame: scenery is brought up to date only where something asked it to be,
    // and the plots that run take their turn on the cadence each one owns (types/tile.h). What
    // they did is on the HUD - "the mine runs" has to be visible somewhere.
    world_refreshed_ = world_.refresh();
    world_ticked_ = world_.tick(delta_seconds);

    // The pointer selects what is under it, and is asked again every frame because the camera can move
    // under a mouse that is standing still - but only once there is a mouse, so a scripted run keeps
    // the pointer it was given instead of snapping it to the top left corner of the screen.
    if (input.cursor_inside_window() || input.mouse_delta_x() != 0.0f || input.mouse_delta_y() != 0.0f) {
        mouse_seen_ = true;
    }
    if (mouse_seen_) point_world_at(mouse);
}

ore::rhi::Texture* MineApp::texture_of(ContentKind kind, std::string_view name) const {
    const auto found = content_textures_.find(image_key(kind, name));
    return found == content_textures_.end() ? nullptr : found->second.get();
}

void MineApp::load_content_images() {
    image_errors_.clear();
    // Every picture gets its own texture (docs/MODS.md section 0), and a reload replaces them. A
    // reload happens between two frames, and the frame before it may still be on the GPU reading the
    // texture that is about to be destroyed - destroying a texture in use loses the device. So the
    // GPU is brought to a stop first: a reload is a rare, deliberate act (F5), and a frame of latency
    // is a small price for not corrupting the device on the designer's main loop.
    if (!content_textures_.empty()) renderer().wait_idle();
    content_textures_.clear();
    // One picture per content entry, and its own texture: there is no atlas to pack into, so a picture
    // is drawn in whatever size it was drawn in (docs/MODS.md section 0) and no cell can be too small
    // for it. The price is a batch per distinct picture on screen, which is what a batch binds.
    usize loaded = 0;
    u32 largest = 0;
    for (const ResolvedImage& image : content_.report().images) {
        if (!image.ok) continue;   // the content loader already reported why
        const std::optional<ore::Image> pixels = ore::Image::load_png(image.resolved);
        if (!pixels.has_value()) {
            image_errors_.push_back(std::format("{}: cannot be decoded", image.resolved));
            continue;
        }
        const std::string key = image_key(image.kind, image.content, image.part);
        Scope<ore::rhi::Texture> texture =
            context().create_texture(*pixels, false, std::format("content.{}", key));
        if (texture == nullptr) {
            image_errors_.push_back(std::format("{}: the texture could not be created", image.resolved));
            continue;
        }
        largest = std::max(largest, std::max(pixels->width, pixels->height));
        content_textures_.emplace(key, std::move(texture));
        ++loaded;
    }
    if (loaded > 0) {
        T2D_INFO("images: {} loaded, one texture per content entry (largest {} px)", loaded, largest);
    }
    for (const std::string& error : image_errors_) T2D_WARN("images: {}", error);
}

const ContentPipelineReport& MineApp::load_content() {
    // One place decides what the registry holds: the game's own files, then packs, then mods. Loading
    // again is a reload - the pipeline unloads the mods (on_unload, then the library closes) and clears
    // the registry first, so ids come out the same every time.
    //
    // The game's own content is the game: what it ships is loaded first, and --content adds to it
    // rather than replacing it. Both are packs - directories of .ecfg files and art - and they are one
    // stage, so the ids the game ships never move (docs/MODS.md).
    std::vector<std::string> base_packs;
    if (!shipped_content_.empty()) base_packs.push_back(shipped_content_);
    base_packs.insert(base_packs.end(), options_.content_paths.begin(), options_.content_paths.end());
    content_.set_base_packs(std::move(base_packs));
    content_.set_pack_directories(options_.pack_directories);
    content_.set_mod_directories(options_.mod_directories);
    const ContentPipelineReport& report = content_.load(registry_);
    load_content_images();
    // A reload replaces the definitions a playtest plot was built from, so nothing that was selected
    // outlives it (docs/GAME_DESIGN.md section 1.31).
    clear_playtest_selection();
    return report;
}

void MineApp::reload_content() {
    // A reload registers the whole registry again, so ids may move: the unlocked state travels **by name**.
    // The table of the load before and a blob written from it are translated by ContentRemap once the new
    // content is in. Carrying the state by kind+id (BuildingUnlocks::refresh) would hand a building's
    // state to whichever building happens to have that number now (docs/GAME_DESIGN.md section 1.44).
    const ContentTable before = ContentTable::from_registry(registry_);
    const std::vector<u8> unlocked_before = unlocked_.serialize();
    const std::vector<u8> researched_before = research_.serialize();
    const ContentPipelineReport& loaded = load_content();
    // A new save first - content that appeared in this load starts at its definition's default - and then
    // the old state over it, by name: what is gone is skipped and what is new keeps its default. This is
    // the same path a save file will take when the save system lands; nothing is written to disk yet.
    const ContentRemap remap = ContentRemap::build(before, registry_);
    unlocked_.reset(registry_, loaded.definitions);
    if (!unlocked_.apply_saved(unlocked_before, remap)) {
        T2D_WARN("unlocks: the state written before the reload could not be read back; using defaults");
    }
    research_.reset(registry_, loaded.definitions);
    if (!research_.apply_saved(researched_before, remap)) {
        T2D_WARN("research: the state written before the reload could not be read back; using defaults");
    }
    // The list is a view of this load, so it is rebuilt with it: a reload that happened while the list
    // is open must not leave the list describing the load before it.
    refresh_content_list();
    // One rebind after the last source of names, so a single pass over the map sees the whole registry.
    const SandboxReloadReport remapped = sandbox_.rebind(registry_);
    std::string message = format_localized(locale_.text("sandbox.reloaded"), loaded.total_content,
                                           remapped.remapped_cells, remapped.lost_cells);
    if (loaded.packs > 0) {
        message += format_localized(locale_.text("sandbox.packs.loaded"), loaded.packs, loaded.pack_content);
    }
    if (loaded.mods > 0) {
        message += format_localized(locale_.text("sandbox.mods.loaded"), loaded.mods, loaded.native_mods,
                                    loaded.mod_content);
    }
    if (!loaded.clean()) {
        set_status(std::format("{}   {}", message, loaded.first_error()), true);
        return;
    }
    set_status(std::move(message));
}

void MineApp::save_layout() {
    if (options_.layout_path.empty()) {
        set_status(locale_.text("sandbox.no.path"), true);
        return;
    }
    const std::vector<u8> bytes = sandbox_.serialize();
    if (!write_binary_file(options_.layout_path, t2d::ConstSpan<const u8>(bytes.data(), bytes.size()))) {
        set_status(format_localized(locale_.text("sandbox.save.failed"), options_.layout_path), true);
        return;
    }
    set_status(format_localized(locale_.text("sandbox.saved"), bytes.size(), options_.layout_path));
}

void MineApp::load_layout() {
    if (options_.layout_path.empty()) {
        set_status(locale_.text("sandbox.no.path"), true);
        return;
    }
    const std::optional<std::vector<u8>> bytes = t2d::read_binary(options_.layout_path);
    if (!bytes.has_value()) {
        set_status(format_localized(locale_.text("sandbox.load.failed"), options_.layout_path), true);
        return;
    }
    const SandboxLoadReport report =
        sandbox_.deserialize(t2d::ConstSpan<const u8>(bytes->data(), bytes->size()), registry_);
    if (!report.ok) {
        set_status(format_localized(locale_.text("sandbox.load.failed"), report.error), true);
        return;
    }
    set_status(format_localized(locale_.text("sandbox.loaded"), report.translated, report.missing));
}

void MineApp::dump_layer() {
    T2D_INFO("sandbox dump:\n{}", sandbox_.dump_text());
    set_status(format_localized(locale_.text("sandbox.dumped"), sandbox_.filled_cells()));
}

void MineApp::handle_session_input() {
    const ore::InputState& input = this->input();
    if (input.key_pressed(ore::Key::Escape)) {
        screen_ = Screen::Start;
        return;
    }
    // Entering the mine is what a session is for. Layer content is still the designer's to give
    // (docs/GAME_DESIGN.md section 7), so what is entered is a layer built from whatever the registry
    // holds - empty until the layer rules arrive.
    if (input.key_pressed(ore::Key::Enter) || input.key_pressed(ore::Key::Space)) open_world();
}

void MineApp::handle_save_name_input() {
    const ore::InputState& input = this->input();
    // Up/down walk the three places in a ring, the way a menu's up/down does: Input -> Create -> Back.
    // Tab is **not** a focus key here: it is a character a name may hold (docs/GAME_DESIGN.md 1.49).
    constexpr i32 kFocusCount = 3;
    if (input.key_pressed(ore::Key::Up)) {
        const i32 focus = static_cast<i32>(save_name_focus_) + kFocusCount - 1;
        save_name_focus_ = static_cast<SaveNameFocus>(focus % kFocusCount);
        return;
    }
    if (input.key_pressed(ore::Key::Down)) {
        const i32 focus = static_cast<i32>(save_name_focus_) + 1;
        save_name_focus_ = static_cast<SaveNameFocus>(focus % kFocusCount);
        return;
    }
    // While the field has the focus the typed characters go into it. Tab is inserted as a character
    // (the model keeps a tab; the field draws it as a gap), the rest of the keys edit the caret.
    if (save_name_focus_ == SaveNameFocus::Input) {
        if (!input.text_input().empty()) {
            (void)save_name_.insert(input.text_input());
            save_name_error_ = "";
        }
        if (input.key_pressed(ore::Key::Tab)) {
            (void)save_name_.insert("	");
            save_name_error_ = "";
        }
        if (input.key_pressed(ore::Key::Backspace)) {
            save_name_.backspace();
            save_name_error_ = "";
        }
        if (input.key_pressed(ore::Key::Delete)) {
            save_name_.erase();
            save_name_error_ = "";
        }
        if (input.key_pressed(ore::Key::Left)) save_name_.move_left();
        if (input.key_pressed(ore::Key::Right)) save_name_.move_right();
        if (input.key_pressed(ore::Key::Home)) save_name_.home();
        if (input.key_pressed(ore::Key::End)) save_name_.end();
    }
    // Leaving the screen and going back are the same press: Esc from anywhere, Enter on the Back button.
    if (input.key_pressed(ore::Key::Escape) ||
        (input.key_pressed(ore::Key::Enter) && save_name_focus_ == SaveNameFocus::Back)) {
        menu_.set_page(MenuPage::StartMenu);
        screen_ = Screen::Start;
        return;
    }
    // Enter in the field or on Create both try to make the slot: creating is what the screen is for.
    if (input.key_pressed(ore::Key::Enter)) create_game_from_name();
}

void MineApp::handle_save_list_input() {
    const ore::InputState& input = this->input();
    if (input.key_pressed(ore::Key::Up) || input.key_pressed(ore::Key::W)) save_list_.move(-1);
    if (input.key_pressed(ore::Key::Down) || input.key_pressed(ore::Key::S)) save_list_.move(1);
    const std::optional<usize> slot = save_list_.selected_slot();
    const bool on_autosave = !save_list_.selected_autosave_path().empty();
    if (input.key_pressed(ore::Key::Right) || input.key_pressed(ore::Key::D)) {
        if (slot.has_value() && !on_autosave) {
            // Right and Enter do the same thing on a slot's header: open it, or close it again.
            if (save_list_.slots()[*slot].has_autosave) save_list_.toggle(*slot);
            else set_status(locale_.text("save.list.no_autosave"));
        }
    }
    if (input.key_pressed(ore::Key::Left) || input.key_pressed(ore::Key::A)) {
        if (slot.has_value() && save_list_.is_open(*slot)) save_list_.set_open(*slot, false);
    }
    if (input.key_pressed(ore::Key::Enter) || input.key_pressed(ore::Key::Space)) {
        // A sub row is a file, so Enter reads it; a slot's header opens or closes what is under it.
        if (on_autosave) {
            load_selected_save();
            return;
        }
        if (!slot.has_value()) return;
        if (!save_list_.slots()[*slot].has_autosave) {
            set_status(locale_.text("save.list.no_autosave"));
            return;
        }
        save_list_.toggle(*slot);
        return;
    }
    if (input.key_pressed(ore::Key::Escape)) {
        menu_.set_page(MenuPage::StartMenu);
        screen_ = Screen::Start;
    }
}

void MineApp::handle_playtest_input(f32 delta_seconds) {
    const ore::InputState& input = this->input();
    const t2d::Aabb2 area = sandbox_grid_area();
    const t2d::Vec2 centre{area.max.x * 0.5f, area.max.y * 0.5f};
    const t2d::Vec2 mouse{input.mouse_x(), input.mouse_y()};

    // What the game's input is (docs/GAME_DESIGN.md section 1.11): the camera and the pointer. There
    // is no character to move and nothing here paints - the brush belongs to the editor, and the
    // action table belongs to content the designer has not given yet (section 7.14).
    //
    // Held keys move the view continuously rather than one cell per press: a playtest is looked at,
    // and stepping a cell at a time is how the editor's cursor moves, not how a view does.
    constexpr f32 kLookCellsPerSecond = 12.0f;
    const f32 step = kLookCellsPerSecond * sandbox_.cell_px() * delta_seconds;
    t2d::Vec2 look{};   // in cells: where the view is asked to go
    if (input.key_down(ore::Key::Left) || input.key_down(ore::Key::A)) look.x -= 1.0f;
    if (input.key_down(ore::Key::Right) || input.key_down(ore::Key::D)) look.x += 1.0f;
    if (input.key_down(ore::Key::Up) || input.key_down(ore::Key::W)) look.y -= 1.0f;
    if (input.key_down(ore::Key::Down) || input.key_down(ore::Key::S)) look.y += 1.0f;
    if (look.x != 0.0f || look.y != 0.0f) {
        // pan() takes a drag: the map follows the pointer, so looking right drags the map left.
        sandbox_.pan(t2d::Vec2{-look.x * step, -look.y * step});
    }
    if (input.key_pressed(ore::Key::Equal) || input.key_pressed(ore::Key::KpAdd)) sandbox_.zoom_at(centre, 1.25f);
    if (input.key_pressed(ore::Key::Minus) || input.key_pressed(ore::Key::KpSubtract)) {
        sandbox_.zoom_at(centre, 0.8f);
    }
    if (input.mouse_down(ore::MouseButton::Middle)) {
        sandbox_.pan(t2d::Vec2{input.mouse_delta_x(), input.mouse_delta_y()});
    }
    if (input.scroll_y() != 0.0f) {
        sandbox_.zoom_at(mouse, input.scroll_y() > 0.0f ? 1.15f : 1.0f / 1.15f);
    }

    // The pointer selects what is under it, and is asked again every frame because the camera can move
    // under a mouse that is standing still - but only once there is a mouse. A run with none (headless,
    // --pointer) keeps the pointer it was given instead of snapping it to wherever "no mouse" is, which
    // is the top left corner of the screen and, on a centred map, off the map.
    if (input.cursor_inside_window() || input.mouse_delta_x() != 0.0f || input.mouse_delta_y() != 0.0f) {
        mouse_seen_ = true;
    }
    if (mouse_seen_) sandbox_.point_at(mouse);

    // Two presses on one cell are one gesture here too (double_click.h): the playtest is where a player
    // looks at the layer, so it selects the way the world view does and shows the same panel
    // (docs/GAME_DESIGN.md section 1.31).
    double_click_.advance(delta_seconds);
    if (area.contains(mouse) && input.mouse_pressed(ore::MouseButton::Left)) {
        const GridPos cell = sandbox_.cell_at_screen(mouse);
        if (double_click_.press(cell)) {
            select_playtest_at(cell);
        } else {
            // Nothing else answers a click in a playtest, so a click asks for nothing: the selection steps
            // aside (the world view's rule: one pointer, one thing shown).
            clear_playtest_selection();
        }
    }
}

void MineApp::handle_sandbox_input(f32 delta_seconds) {
    const ore::InputState& input = this->input();
    const t2d::Aabb2 area = sandbox_grid_area();
    const t2d::Vec2 viewport{area.max.x, area.max.y};
    const t2d::Vec2 centre{area.max.x * 0.5f, area.max.y * 0.5f};
    const t2d::Vec2 mouse{input.mouse_x(), input.mouse_y()};
    const bool over_grid = mouse.x >= area.min.x && mouse.x < area.max.x && mouse.y >= area.min.y &&
                           mouse.y < area.max.y;

    // Editing and playtesting share the keys that are about the layer and its files rather than about
    // the brush: reloading the content files while playtesting is the whole point of playtesting them.
    if (input.key_pressed(ore::Key::P)) set_playtest(!playtest_);
    if (input.key_pressed(ore::Key::F5)) reload_content();
    // The list is available while editing and while playtesting: it is the answer to "what did that
    // reload actually load", which is a question both modes ask.
    if (input.key_pressed(ore::Key::F6)) {
        open_content_list(Screen::Sandbox);
        return;
    }
    if (input.key_pressed(ore::Key::F2)) save_layout();
    if (input.key_pressed(ore::Key::F3)) load_layout();
    if (input.key_pressed(ore::Key::F4)) dump_layer();
    if (input.key_pressed(ore::Key::C)) fit_sandbox_view();
    if (input.key_pressed(ore::Key::Escape)) {
        // Escape leaves the playtest first, the sandbox second: inside a playtest it is the way back
        // to the editor, and only the editor's Escape is "back to the start screen".
        if (playtest_) set_playtest(false);
        else screen_ = Screen::Start;
        return;
    }
    if (playtest_) {
        handle_playtest_input(delta_seconds);
        return;
    }

    const auto step = [&](ore::Key key, i32 dx, i32 dy) {
        if (!input.key_pressed(key)) return;
        sandbox_.move_cursor(dx, dy);
        sandbox_.scroll_to_show(sandbox_.cursor(), viewport);
    };
    step(ore::Key::Left, -1, 0);
    step(ore::Key::A, -1, 0);
    step(ore::Key::Right, 1, 0);
    step(ore::Key::D, 1, 0);
    step(ore::Key::Up, 0, -1);
    step(ore::Key::W, 0, -1);
    step(ore::Key::Down, 0, 1);
    step(ore::Key::S, 0, 1);
    if (input.key_pressed(ore::Key::Space) || input.key_pressed(ore::Key::Enter)) sandbox_.paint();
    if (input.key_pressed(ore::Key::X) || input.key_pressed(ore::Key::Backspace) ||
        input.key_pressed(ore::Key::Delete)) {
        sandbox_.erase();
    }
    if (input.key_pressed(ore::Key::Tab)) sandbox_.cycle_palette(input.shift_down() ? -1 : 1);
    // Which tile layer the brush writes into: the stack is walked with [ ] or PageUp/PageDown.
    if (input.key_pressed(ore::Key::LeftBracket) || input.key_pressed(ore::Key::PageDown)) sandbox_.cycle_layer(-1);
    if (input.key_pressed(ore::Key::RightBracket) || input.key_pressed(ore::Key::PageUp)) sandbox_.cycle_layer(1);
    if (input.key_pressed(ore::Key::Equal) || input.key_pressed(ore::Key::KpAdd)) sandbox_.zoom_at(centre, 1.25f);
    if (input.key_pressed(ore::Key::Minus) || input.key_pressed(ore::Key::KpSubtract)) {
        sandbox_.zoom_at(centre, 0.8f);
    }

    // The mouse inspects and paints. It only takes the cursor over when it actually moved, so a mouse
    // resting over the layer does not fight the arrow keys.
    const bool moved = input.mouse_delta_x() != 0.0f || input.mouse_delta_y() != 0.0f;
    const bool painting = input.mouse_down(ore::MouseButton::Left);
    const bool erasing = input.mouse_down(ore::MouseButton::Right);
    if (over_grid && (moved || painting || erasing)) {
        const GridPos under = sandbox_.cell_at_screen(mouse);
        if (sandbox_.inside(under)) {
            sandbox_.set_cursor(under);
            if (painting) sandbox_.paint();
            if (erasing) sandbox_.erase();
        }
    }
    if (input.mouse_down(ore::MouseButton::Middle)) {
        sandbox_.pan(t2d::Vec2{input.mouse_delta_x(), input.mouse_delta_y()});
    }
    if (input.scroll_y() != 0.0f) {
        sandbox_.zoom_at(mouse, input.scroll_y() > 0.0f ? 1.15f : 1.0f / 1.15f);
    }
}

MineApp::SandboxDrawRange MineApp::sandbox_draw_range() const {
    SandboxDrawRange range;
    // The camera already answers "which cells does the viewport touch" (t2d/core/camera2d.h): the
    // sandbox never walks the map, only the part of it that is on screen.
    const t2d::TileRect visible = sandbox_.visible_cells();
    if (visible.empty()) return range;
    range.x0 = std::max(visible.x, 0);
    range.y0 = std::max(visible.y, 0);
    range.x1 = std::min(visible.right() - 1, static_cast<i32>(sandbox_.width()) - 1);
    range.y1 = std::min(visible.bottom() - 1, static_cast<i32>(sandbox_.height()) - 1);
    if (range.x1 < range.x0 || range.y1 < range.y0) return range;
    // One quad per cell while that stays inside the budget; past it, one quad per block of cells,
    // sampled at the block's centre. Every layer draws the same range, so the budget is spent by the
    // whole stack: eight layers of a zoomed out map are eight times the quads.
    constexpr usize kMaxCellQuads = 16384;
    const usize cells =
        static_cast<usize>(range.x1 - range.x0 + 1) * static_cast<usize>(range.y1 - range.y0 + 1);
    range.step = draw_step_for(cells, sandbox_.layer_count(), kMaxCellQuads);
    return range;
}

MineApp::PaletteLayout MineApp::palette_layout() const {
    const t2d::Aabb2 panel = sandbox_panel_area();
    const f32 padding = 8.0f * unit_;
    const u16 title_px = static_cast<u16>(body_px_ * 1.15f);
    const f32 line = line_for(body_px_);
    PaletteLayout layout;
    layout.left = panel.min.x + padding;
    layout.right = panel.max.x - padding;
    layout.row_height = line;
    layout.swatch = std::min(10.0f, line - 6.0f);
    layout.swatch_offset = (line - layout.swatch) * 0.5f;
    // The panel title, its rule and the gap under them, exactly as the panel pass draws them: the
    // title's own line box, not a multiple of the size that happens to be close.
    t2d::TextStyle title_style;
    title_style.size_px = title_px;
    layout.first_y =
        panel.min.y + padding + text_->measure(locale_.text("sandbox.palette"), fonts_, title_style).height + 4.0f + 8.0f;
    const usize rows =
        static_cast<usize>(std::max(0.0f, (panel.max.y - padding - layout.first_y) / line));
    layout.visible = rows;
    layout.first_visible = sandbox_.palette_window_start(rows);
    return layout;
}

void MineApp::draw_sandbox_screen() {
    const t2d::Aabb2 area = sandbox_grid_area();
    const t2d::Aabb2 panel = sandbox_panel_area();
    const t2d::Aabb2 status = sandbox_status_area();
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const f32 cell = sandbox_.cell_px();

    // --- the layer ---
    batch_->draw_rect(area, kPalette.grid_background);
    const SandboxDrawRange range = sandbox_draw_range();
    const i32 step = range.step;
    const f32 span = cell * static_cast<f32>(step);
    const i32 sample = step / 2;   // the cell in the middle of a block names the block

    // A label budget: a layer full of content would otherwise spend every quad the batch has on text.
    constexpr usize kMaxLabels = 320;
    usize labels = 0;
    // Bottom to top, so a higher tile layer covers a lower one. The layer the brush writes into is
    // drawn at full strength with its labels, the others dimmed: that is what makes the stack read as
    // a stack instead of a pile of unrelated colours.
    for (i32 layer = 0; layer < sandbox_.layer_count(); ++layer) {
        const bool active = layer == sandbox_.active_layer();
        for (i32 y = range.y0; y <= range.y1; y += step) {
            for (i32 x = range.x0; x <= range.x1; x += step) {
                const GridPos pos{std::min(x + sample, range.x1), std::min(y + sample, range.y1)};
                const CellView value = sandbox_.cell(layer, pos);
                if (value.empty()) continue;
                const t2d::Vec2 at = sandbox_.screen_of_cell(GridPos{x, y});
                const t2d::Aabb2 rect{t2d::Vec2{at.x, at.y}, t2d::Vec2{at.x + span, at.y + span}};
                const u32 colour = debug_color_for(value.name);
                batch_->draw_rect(rect, dim_color(colour, active ? 0.45f : 0.20f));
                if (value.missing()) batch_->draw_rect_outline(rect, 2.0f, kPalette.missing);
                if (!active || step > 1 || cell < 12.0f || labels >= kMaxLabels) continue;
                t2d::TextStyle style;
                style.size_px = static_cast<u16>(std::clamp(cell * 0.5f, 9.0f, 16.0f));
                style.color = value.missing() ? kPalette.missing : colour;
                // The name when it fits, otherwise the id: on a small cell the number a save would
                // store is the more useful label anyway.
                std::string label =
                    value.missing() ? std::string(value.name) : content_name(value.kind, value.id);
                t2d::TextMetrics box = text_->measure(label, fonts_, style);
                if (box.width > cell - 4.0f) {
                    label = std::format("#{}", value.id);
                    box = text_->measure(label, fonts_, style);
                    if (box.width > cell - 4.0f) continue;
                }
                // Centred by the box the renderer actually fills, not by a guessed height.
                (void)text_->draw(*batch_, label, fonts_, style,
                                  t2d::Vec2{at.x + 2.0f, at.y + (cell - box.height) * 0.5f});
                ++labels;
            }
        }
    }

    // Grid lines span the whole area: one rect per column and per row instead of four per cell. Below
    // four pixels per cell they would be denser than the screen, so a zoomed out map is drawn without
    // them and reads as the picture it is.
    if (step == 1 && cell >= 4.0f) {
        for (i32 x = range.x0; x <= range.x1 + 1; ++x) {
            const f32 sx = sandbox_.screen_of_cell(GridPos{x, 0}).x;
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{sx, area.min.y}, t2d::Vec2{sx + 1.0f, area.max.y}},
                              kPalette.grid_line);
        }
        for (i32 y = range.y0; y <= range.y1 + 1; ++y) {
            const f32 sy = sandbox_.screen_of_cell(GridPos{0, y}).y;
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{area.min.x, sy}, t2d::Vec2{area.max.x, sy + 1.0f}},
                              kPalette.grid_line);
        }
    }
    const t2d::Vec2 layer_at = sandbox_.screen_of_cell(GridPos{0, 0});
    batch_->draw_rect_outline(t2d::Aabb2{t2d::Vec2{layer_at.x, layer_at.y},
                                         t2d::Vec2{layer_at.x + static_cast<f32>(sandbox_.width()) * cell,
                                                   layer_at.y + static_cast<f32>(sandbox_.height()) * cell}},
                              2.0f, kPalette.grid_edge);

    const t2d::Vec2 cursor_at = sandbox_.screen_of_cell(sandbox_.cursor());
    batch_->draw_rect_outline(t2d::Aabb2{t2d::Vec2{cursor_at.x, cursor_at.y},
                                         t2d::Vec2{cursor_at.x + cell, cursor_at.y + cell}},
                              2.0f, kPalette.accent);

    // --- the palette: the designer's registered content, with the ids a save would store ---
    batch_->draw_rect(panel, kPalette.panel_fill);
    batch_->draw_rect_outline(panel, 2.0f, kPalette.panel_edge);
    const f32 panel_left = panel.min.x + padding;
    const f32 panel_right = panel.max.x - padding;
    f32 y = panel.min.y + padding;
    y += draw_line(panel_left, y, static_cast<u16>(body_px_ * 1.15f), kPalette.accent,
                   locale_.text("sandbox.palette")) + 4.0f;
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{panel_left, y}, t2d::Vec2{panel_right, y + 2.0f}},
                      kPalette.panel_edge);
    y += 8.0f;

    t2d::TextStyle measure_style;
    measure_style.size_px = body_px_;
    if (sandbox_.palette_count() == 0) {
        draw_line(panel_left, y, body_px_, kPalette.warning, locale_.text("sandbox.palette.empty"));
        draw_line(panel_left, y + line, body_px_, kPalette.text_dim, locale_.text("sandbox.palette.hint"));
    } else {
        const PaletteLayout layout = palette_layout();
        const usize start = layout.first_visible;
        const usize rows = layout.visible;
        y = layout.first_y;
        for (usize index = start; index < sandbox_.palette_count() && index < start + rows; ++index) {
            const PaletteEntry& entry = sandbox_.palette(index);
            const bool focused = index == sandbox_.selected_palette();
            if (focused) {
                // The row's background is the row's own line box, exactly like the start screen's.
                batch_->draw_rect(t2d::Aabb2{t2d::Vec2{panel_left - 4.0f, y}, t2d::Vec2{panel_right, y + line}},
                                  kPalette.highlight);
            }
            batch_->draw_rect(t2d::Aabb2{t2d::Vec2{panel_left, y + layout.swatch_offset},
                                         t2d::Vec2{panel_left + layout.swatch,
                                                   y + layout.swatch_offset + layout.swatch}},
                              debug_color_for(entry.name));
            const std::string kind = std::format("{} #{}", content_kind_name(entry.kind), entry.id);
            const f32 kind_width = text_->measure(kind, fonts_, measure_style).width;
            const f32 name_x = panel_left + 16.0f;
            // The palette shows the name the interface uses, so a designer reads "石头" rather than the id
            // they wrote (content_name.h) - the id is still there, on the right, where a save looks.
            draw_fitted(name_x, y, body_px_, focused ? kPalette.accent : kPalette.text,
                        content_name(entry.kind, entry.id),
                        std::max(8.0f, panel_right - kind_width - 8.0f - name_x));
            draw_line(panel_right - kind_width, y, body_px_, kPalette.text_dim, kind);
            y += line;
        }
    }

    // --- the status bar ---
    batch_->draw_rect(status, kPalette.panel_fill);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{status.min.x, status.min.y}, t2d::Vec2{status.max.x, status.min.y + 2.0f}},
                      kPalette.panel_edge);

    f32 label_width = 0.0f;
    for (const char* id : {"sandbox.cursor", "sandbox.cell", "sandbox.grid", "sandbox.filled", "sandbox.content",
                           "sandbox.layout", "sandbox.layer", "sandbox.layer.filled", "sandbox.mods",
                           "sandbox.packs", "sandbox.view", "sandbox.cells"}) {
        label_width = std::max(label_width, text_->measure(locale_.text(id), fonts_, measure_style).width);
    }
    const f32 left = status.min.x + padding;
    const f32 middle = status.min.x + (status.max.x - status.min.x) * 0.5f;
    const f32 value_column = left + label_width + 2.0f * unit_;
    const f32 middle_column = middle + label_width + 2.0f * unit_;

    const CellView under = sandbox_.cell(sandbox_.cursor());
    const std::string cell_text_value = cell_text(sandbox_.cursor());
    std::string content_text{locale_.text("sandbox.content.none")};
    if (!sandbox_.content_paths().empty()) {
        content_text.clear();
        for (const std::string& path : sandbox_.content_paths()) {
            if (!content_text.empty()) content_text += ", ";
            content_text += path;
        }
    }
    const std::string layout_text =
        options_.layout_path.empty() ? std::string(locale_.text("sandbox.layout.none")) : options_.layout_path;
    const ContentPipelineReport& loaded = content_.report();
    const std::string packs_text =
        loaded.packs == 0 ? std::string(locale_.text("sandbox.packs.none"))
                          : format_localized(locale_.text("sandbox.packs.value"), loaded.packs,
                                             loaded.pack_content);
    const std::string mods_text =
        loaded.mods == 0 ? std::string(locale_.text("sandbox.mods.none"))
                         : format_localized(locale_.text("sandbox.mods.value"), loaded.mods, loaded.native_mods,
                                            loaded.mod_content);

    // A long path or a long content name is clipped at the column boundary: wrapping it would land
    // on the line below and make the status bar unreadable exactly when something went wrong.
    const f32 left_width = std::max(16.0f, middle - value_column - 8.0f);
    const f32 right_width = std::max(16.0f, status.max.x - padding - middle_column);
    const f32 full_width = status.max.x - 2.0f * padding;

    y = status.min.y + padding;
    draw_pair(left, y, value_column, body_px_, locale_.text("sandbox.cursor"),
              std::format("{},{}", sandbox_.cursor().x, sandbox_.cursor().y), kPalette.text_dim, kPalette.text,
              left_width);
    draw_pair(middle, y, middle_column, body_px_, locale_.text("sandbox.cell"), cell_text_value, kPalette.text_dim,
              under.missing() ? kPalette.missing : kPalette.text, right_width);
    y += line;
    draw_pair(left, y, value_column, body_px_, locale_.text("sandbox.grid"),
              std::format("{}x{}", sandbox_.width(), sandbox_.height()), kPalette.text_dim, kPalette.text,
              left_width);
    draw_pair(middle, y, middle_column, body_px_, locale_.text("sandbox.filled"),
              std::format("{} / {}", sandbox_.filled_cells(),
                          static_cast<usize>(sandbox_.width()) * sandbox_.height() *
                              static_cast<usize>(sandbox_.layer_count())),
              kPalette.text_dim, kPalette.text, right_width);
    y += line;
    draw_pair(left, y, value_column, body_px_, locale_.text("sandbox.layer"),
              std::format("{} / {}", sandbox_.active_layer() + 1, sandbox_.layer_count()), kPalette.text_dim,
              kPalette.accent, left_width);
    draw_pair(middle, y, middle_column, body_px_, locale_.text("sandbox.layer.filled"),
              std::format("{} / {}", sandbox_.filled_cells(sandbox_.active_layer()),
                          static_cast<usize>(sandbox_.width()) * sandbox_.height()),
              kPalette.text_dim, kPalette.text, right_width);
    y += line;
    draw_pair(left, y, value_column, body_px_, locale_.text("sandbox.content"), content_text, kPalette.text_dim,
              kPalette.text, left_width);
    draw_pair(middle, y, middle_column, body_px_, locale_.text("sandbox.layout"), layout_text, kPalette.text_dim,
              kPalette.text, right_width);
    y += line;
    // Packs and mods get a row of their own: they are the sources a designer is working on, and they
    // need to see at a glance whether what they are editing actually loaded.
    draw_pair(left, y, value_column, body_px_, locale_.text("sandbox.packs"), packs_text, kPalette.text_dim,
              loaded.clean() ? kPalette.text : kPalette.error, left_width);
    draw_pair(middle, y, middle_column, body_px_, locale_.text("sandbox.mods"), mods_text, kPalette.text_dim,
              loaded.clean() ? kPalette.text : kPalette.error, right_width);
    y += line;
    // What the view costs and what the map costs: the two numbers that say whether a map of this
    // size is actually being handled - the zoom the camera is at, how many cells are on screen, and
    // how many bytes the cells occupy (a layer nobody painted on occupies none).
    const std::string view_line = view_text();
    // Rounded up: a map that occupies 3840 bytes costs 4 KiB, not "0 KiB".
    const std::string storage_text =
        format_localized(locale_.text("sandbox.cells.value"), (sandbox_.cell_bytes() + 1023) / 1024);
    draw_pair(left, y, value_column, body_px_, locale_.text("sandbox.view"), view_line, kPalette.text_dim,
              kPalette.text, left_width);
    draw_pair(middle, y, middle_column, body_px_, locale_.text("sandbox.cells"), storage_text,
              kPalette.text_dim, kPalette.text, right_width);
    y += line + 4.0f;
    if (!status_.empty()) {
        draw_fitted(left, y, body_px_, status_is_error_ ? kPalette.error : kPalette.warning, status_, full_width);
    }
    y += line;
    draw_fitted(left, y, body_px_, kPalette.text_dim, locale_.text("sandbox.hint.keys"), full_width);
    draw_fitted(left, y + line, body_px_, kPalette.text_dim, locale_.text("sandbox.hint.keys2"), full_width);
}

void MineApp::draw_playtest_screen() {
    const t2d::Aabb2 area = sandbox_grid_area();
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const f32 cell = sandbox_.cell_px();
    const SandboxDrawRange range = sandbox_draw_range();
    const i32 step = range.step;
    const f32 span = cell * static_cast<f32>(step);
    const i32 sample = step / 2;   // the cell in the middle of a block names the block

    batch_->draw_rect(area, kPalette.grid_background);
    // Every layer bottom to top at full strength, and no grid lines, no labels and no dimming: those
    // are what the layer is edited against, and a playtest is for seeing what a player would.
    for (i32 layer = 0; layer < sandbox_.layer_count(); ++layer) {
        for (i32 y = range.y0; y <= range.y1; y += step) {
            for (i32 x = range.x0; x <= range.x1; x += step) {
                const GridPos pos{std::min(x + sample, range.x1), std::min(y + sample, range.y1)};
                const CellView value = sandbox_.cell(layer, pos);
                if (value.empty()) continue;
                const t2d::Vec2 at = sandbox_.screen_of_cell(GridPos{x, y});
                const t2d::Aabb2 rect{t2d::Vec2{at.x, at.y}, t2d::Vec2{at.x + span, at.y + span}};
                // Content without a picture gets the sandbox's name colour: the game would draw its
                // art there, and a playtest of a content set that has none has to show something.
                batch_->draw_rect(rect, debug_color_for(value.name));
                // The one editor marking the playtest keeps: content that went missing is a data
                // error, and playtesting is exactly when it would be noticed.
                if (value.missing()) batch_->draw_rect_outline(rect, 2.0f, kPalette.missing);
            }
        }
    }

    // The pointer and the selection are drawn **after** the map's pictures, not here: a playtest draws its
    // cells at full size with no inset, so a picture would cover anything the chrome put down first
    // (draw_playtest_over_art, docs/GAME_DESIGN.md section 1.31).

    // One line of HUD: what the pointer is over, what the view costs, and the way back to editing. The
    // game's own HUD is not designed yet (docs/GAME_DESIGN.md section 7), so this says only what the
    // sandbox already knows and nothing about a game state that does not exist.
    const f32 inset = 4.0f * unit_;
    const t2d::Aabb2 bar{t2d::Vec2{area.min.x, area.max.y - line - inset * 2.0f},
                         t2d::Vec2{area.max.x, area.max.y}};
    batch_->draw_rect(bar, kPalette.panel_fill);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{bar.min.x, bar.min.y}, t2d::Vec2{bar.max.x, bar.min.y + 2.0f}},
                      kPalette.panel_edge);

    t2d::TextStyle style;
    style.size_px = body_px_;
    const std::string hint{locale_.text("playtest.hint")};
    const f32 gap = 6.0f * unit_;
    const f32 hint_x = bar.max.x - padding - text_->measure(hint, fonts_, style).width;
    // The middle slot: what the view costs, or - when something went wrong - the message. A reload that
    // failed while playtesting must not be invisible, and a message about a reload that worked is not
    // shown: what it describes is on the screen.
    const bool failed = status_is_error_ && !status_.empty();
    const std::string middle = failed ? status_ : view_text();
    const f32 middle_width =
        std::min(text_->measure(middle, fonts_, style).width, std::max(16.0f, (hint_x - bar.min.x) * 0.5f));
    const f32 middle_x = hint_x - gap - middle_width;
    const f32 cell_x = bar.min.x + padding;
    const f32 cell_width = std::max(16.0f, middle_x - cell_x - gap);
    const f32 text_y = bar.min.y + inset;
    if (const std::optional<GridPos> hovered = sandbox_.hovered(); hovered.has_value()) {
        draw_fitted(cell_x, text_y, body_px_, kPalette.text,
                    format_localized(locale_.text("playtest.cell"), hovered->x, hovered->y, cell_text(*hovered)),
                    cell_width);
    } else {
        draw_fitted(cell_x, text_y, body_px_, kPalette.text_dim, locale_.text("playtest.off"), cell_width);
    }
    draw_fitted(middle_x, text_y, body_px_, failed ? kPalette.error : kPalette.text_dim, middle, middle_width);
    draw_line(hint_x, text_y, body_px_, kPalette.accent, hint);

}

void MineApp::draw_playtest_over_art() {
    const f32 cell = sandbox_.cell_px();
    // The pointer marks the cell the game's actions would apply to (docs/GAME_DESIGN.md section 3).
    if (const std::optional<GridPos> hovered = sandbox_.hovered(); hovered.has_value()) {
        const t2d::Vec2 at = sandbox_.screen_of_cell(*hovered);
        batch_->draw_rect_outline(t2d::Aabb2{t2d::Vec2{at.x, at.y}, t2d::Vec2{at.x + cell, at.y + cell}}, 2.0f,
                                  kPalette.accent);
    }
    if (playtest_selected_ == nullptr) return;
    // The selection is marked the way the world view marks it (docs/GAME_DESIGN.md section 1.31): a box
    // round the plot's whole footprint with the accent at a quarter alpha inside it.
    const t2d::Vec2 at = sandbox_.screen_of_cell(playtest_selected_->anchor());
    const t2d::Aabb2 box{at, t2d::Vec2{at.x + cell * static_cast<f32>(playtest_selected_->width()),
                                      at.y + cell * static_cast<f32>(playtest_selected_->height())}};
    batch_->draw_rect(box, kPalette.highlight);
    batch_->draw_rect_outline(box, 3.0f, kPalette.accent);
    // And what it holds, at the top of the screen, centred - the same panel the world view draws. The
    // sandbox has no storage, so the container is empty and the panel says so rather than hiding it.
    if (playtest_selected_->has_container()) {
        const types::Container container = playtest_selected_->container();
        draw_container_panel(selection_panel(*playtest_selected_, sandbox_grid_area()), container);
    }
}

void MineApp::draw_world_screen() {
    if (!world_.has_layer()) return;
    const t2d::Aabb2 area = world_area();
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const MineLayer& layer = world_.layer();
    const f32 cell = world_camera_.zoom();

    // What is *under* the layer: the void around the mine, and the map's own bounds marked out from it -
    // a mine is a bounded place, and an empty layer has to read as "a map with nothing on it" rather
    // than as a broken screen. The layer itself is draw_world_layer and the chrome over it is
    // draw_world_overlay; the three are separate passes because that is the order they have to land in.
    batch_->draw_rect(area, kPalette.background);
    const t2d::Vec2 corner = world_camera_.screen_of(t2d::Vec2{0.0f, 0.0f});
    const t2d::Aabb2 bounds{corner, t2d::Vec2{corner.x + static_cast<f32>(layer.width()) * cell,
                                              corner.y + static_cast<f32>(layer.height()) * cell}};
    batch_->draw_rect(bounds, kPalette.grid_background);
    batch_->draw_rect_outline(bounds, 2.0f, kPalette.grid_edge);
    // An empty layer says so, and says why: content is the designer's, and a screen that shows nothing
    // has to explain itself (the rule the sandbox's empty palette follows too). The reason is one of
    // three, in the order that answers the question the screen raises: what the build refused (the data
    // names content that is not there), then the story (it describes no such layer), then how to look at
    // content before the rules exist.
    if (layer.plot_count() == 0) {
        t2d::TextStyle style;
        style.size_px = body_px_;
        const std::string text{locale_.text("world.empty")};
        std::string hint{locale_.text("world.empty.hint")};
        if (!world_.build_report().clean()) {
            hint = world_.build_report().errors.front();
        } else if (session_.mode == Mode::Story &&
                   content_.report().layers.at(static_cast<usize>(layer.index())) == nullptr) {
            hint = format_localized(locale_.text("world.story.none"), layer.index());
        }
        const f32 max_width = std::max(16.0f, area.max.x - area.min.x - padding * 2.0f);
        const f32 text_width = std::min(text_->measure(text, fonts_, style).width, max_width);
        const f32 hint_width = std::min(text_->measure(hint, fonts_, style).width, max_width);
        const f32 centre_y = area.max.y * 0.5f;
        draw_fitted(area.max.x * 0.5f - text_width * 0.5f, centre_y - line, body_px_, kPalette.warning, text,
                    text_width);
        draw_fitted(area.max.x * 0.5f - hint_width * 0.5f, centre_y, body_px_, kPalette.text_dim, hint, hint_width);
    }
}

bool MineApp::sidebar_click(t2d::Vec2 point) {
    const BuildSidebar::Layout layout = sidebar_.layout(
        t2d::Vec2{static_cast<f32>(renderer().width()), static_cast<f32>(renderer().height())}, unit_);
    // The button is the sidebar's whether it is open or closed: it is what opens it (section 1.36).
    if (layout.toggle.contains(point)) {
        sidebar_.toggle();
        return true;
    }
    // The technology tree button is on the sidebar, so it is the sidebar's click as well (section 1.50).
    if (sidebar_.tech_at(layout, point)) {
        open_research();
        return true;
    }
    if (!layout.visible || !layout.panel.contains(point)) return false;
    if (const std::optional<types::BuildingCategory> category = sidebar_.category_at(layout, point);
        category.has_value()) {
        sidebar_.select_category(*category);
        return true;
    }
    if (const usize index = sidebar_.entry_at(layout, point); index != BuildSidebar::kNone) {
        sidebar_.select(index);
        return true;
    }
    return true;   // inside the panel: the map does not get this click either
}

/// The open/close button: a small box with an arrow pointing the way the sidebar would go (section 1.36).
void MineApp::draw_sidebar_button(const BuildSidebar::Layout& layout) {
    batch_->draw_rect(layout.toggle, kPalette.panel_fill);
    batch_->draw_rect_outline(layout.toggle, 2.0f, kPalette.panel_edge);
    draw_fitted(layout.toggle.min.x + 6.0f * unit_, layout.toggle.min.y + 3.0f * unit_, body_px_, kPalette.accent,
                sidebar_.open() ? std::string(">") : std::string("<"), layout.toggle.width() - 8.0f * unit_);
}

t2d::Aabb2 MineApp::plot_box_on_screen(const types::Tile& plot) const {
    // The cell on the screen, from the camera the map is drawn with - not from a second guess at it.
    const GridPos at = plot.anchor();
    const t2d::Vec2 top_left =
        world_camera_.screen_of(t2d::Vec2{static_cast<f32>(at.x), static_cast<f32>(at.y)});
    const t2d::Vec2 bottom_right = world_camera_.screen_of(
        t2d::Vec2{static_cast<f32>(at.x + plot.width()), static_cast<f32>(at.y + plot.height())});
    return t2d::Aabb2{top_left, bottom_right};
}

void MineApp::install_event_triggers() {
    // Submitted once, to the whole game's event table (RuntimeContext::events): it lives as long as the
    // content does, so a new world, a load and an F5 reload all keep it. A mod's triggers are the mod
    // host's to submit while it loads and remove before it unloads (docs/GAME_DESIGN.md sections 1.57
    // and 1.58).
    content_.runtime()->events().submit(kBuildCompletedEvent, &log_build_completed);
}

void MineApp::draw_builds(ore::RenderFrame& frame, const ore::Mat4& view_projection) {
    // What is going up is a system building standing in for the target it will become: the sweep is cut
    // out of the **target's** complete preview, over the whole footprint (docs/GAME_DESIGN.md sections
    // 1.37, 1.57).
    const MineLayer& layer = world_.layer();
    for (const std::unique_ptr<types::Tile>& plot : layer.plots()) {
        if (!plot->is_sys_building()) continue;
        const types::Tile* target = layer.build_target(*plot);
        if (target == nullptr) continue;
        const t2d::Aabb2 cell = plot_box_on_screen(*plot);
        const f32 done = plot->sys_building().progress();
        // The scan line comes up from the bottom: what is **below** it has been scanned, so that is the part
        // of the picture that is shown - the target's own **complete preview**, cut where the line is, so a
        // drill's sweep shows its base **and** the top over it rather than the base alone (sections 1.37,
        // 1.39). The preview is asked for at zero seconds: a machine that is not built yet does not turn
        // (section 1.40).
        const f32 line = cell.max.y - cell.height() * done;
        const t2d::Aabb2 shown{t2d::Vec2{cell.min.x, line}, cell.max};
        const ContentEntry* entry = registry_.find(target->kind(), target->id());
        if (entry == nullptr) continue;
        const types::TilePreview preview = target->get_preview(0.0f);
        bool drew_a_picture = false;
        for (const types::PreviewImage& image : preview.images) {
            const auto texture = content_textures_.find(image_key(target->kind(), entry->name, image.part));
            // No picture: nothing to cut - the sweep line alone says it is going up.
            if (texture == content_textures_.end()) continue;
            // The same cut as the single-picture case, and the same mirroring the map draws it with: the uv
            // rectangle keeps the bottom "done" of the picture and the rectangle is the part of the cell
            // below the line.
            const t2d::Aabb2 uv = image.mirrored
                                      ? t2d::Aabb2{t2d::Vec2{1.0f, 1.0f - done}, t2d::Vec2{0.0f, 1.0f}}
                                      : t2d::Aabb2{t2d::Vec2{0.0f, 1.0f - done}, t2d::Vec2{1.0f, 1.0f}};
            batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
            batch_->draw_quad_rotated(shown, uv, image.pivot, image.radians, 0xFFFFFFFFu);
            batch_->end();
            drew_a_picture = true;
        }
        if (!drew_a_picture) {
            // Content with no picture at all still has something going up: the colour its name derives,
            // cut the same way (the layer skips the system building).
            batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
            batch_->draw_rect(shown, dim_color(debug_color_for(entry->name), 0.45f));
            batch_->end();
        }
    }
}

void MineApp::draw_build_sidebar() {
    if (!world_.has_layer()) return;
    const BuildSidebar::Layout layout = sidebar_.layout(
        t2d::Vec2{static_cast<f32>(renderer().width()), static_cast<f32>(renderer().height())}, unit_);
    if (!layout.visible) {
        draw_sidebar_button(layout);
        return;
    }
    batch_->draw_rect(layout.panel, kPalette.panel_fill);
    batch_->draw_rect_outline(layout.panel, 2.0f, kPalette.panel_edge);
    // The categories down the left, the picked one in the accent colour; the buildings of the picked one to
    // their right, the picked one boxed (docs/GAME_DESIGN.md section 1.36).
    for (usize index = 0; index < layout.categories.size(); ++index) {
        const types::BuildingCategory category = sidebar_.categories()[index];
        const bool picked = category == sidebar_.category();
        if (picked) batch_->draw_rect(layout.categories[index], kPalette.highlight);
        draw_fitted(layout.categories[index].min.x + 4.0f * unit_, layout.categories[index].min.y + 4.0f * unit_,
                    body_px_, picked ? kPalette.text : kPalette.text_dim,
                    std::string(locale_.text(std::format("build.category.{}", types::building_category_name(category)))),
                    layout.categories[index].width() - 8.0f * unit_);
    }
    // The layout has a slot per cell of the page, and the page's first entry is where the page starts: the
    // second page's slot 0 is not entry 0, or the names would be the first page's (section 1.36).
    const usize first = sidebar_.page() * BuildSidebar::kPageSize;
    for (usize slot = 0; slot < layout.entries.size(); ++slot) {
        const usize index = first + slot;
        if (index >= sidebar_.entries().size()) break;   // the last page has fewer entries than slots
        const BuildEntry& entry = sidebar_.entries()[index];
        const bool picked = sidebar_.selected() == &entry;
        batch_->draw_rect(layout.entries[slot], kPalette.grid_background);
        // The picture itself is drawn by the art pass, which owns the textures: the name is under it, and
        // the box around the picked one is drawn there too - after the picture, so it stays visible
        // (draw_panel_images).
        draw_fitted(layout.entries[slot].min.x + 2.0f * unit_, layout.entries[slot].max.y - 14.0f * unit_,
                    static_cast<u16>(body_px_ * 3 / 4), picked ? kPalette.text : kPalette.text_dim, entry.name,
                    layout.entries[slot].width() - 4.0f * unit_);
    }
    // The page label and the button are the panel's own furniture: they are there whether a building is
    // picked or not - the button is what closes the sidebar. They are drawn **before** the details below,
    // because the details branch returns early when nothing is picked; it used to take the button (and the
    // page label) with it, so the button appeared only while a building was selected.
    if (sidebar_.page_count() > 1) {
        draw_fitted(layout.page_label.min.x, layout.page_label.min.y, body_px_, kPalette.text_dim,
                    std::format("{} / {}", sidebar_.page() + 1, sidebar_.page_count()),
                    layout.page_label.width());
    }
    draw_sidebar_button(layout);
    // The research screen's button, right of the close button on the same line (section 1.50).
    if (layout.visible) {
        batch_->draw_rect(layout.tech, kPalette.panel_fill);
        batch_->draw_rect_outline(layout.tech, 2.0f, kPalette.panel_edge);
        draw_fitted(layout.tech.min.x + 4.0f * unit_, layout.tech.min.y + 3.0f * unit_, body_px_,
                    kPalette.accent, std::string(locale_.text("build.tech")),
                    layout.tech.width() - 8.0f * unit_);
    }
    // What the picked one is called and what it costs, under the grid.
    const BuildEntry* picked = sidebar_.selected();
    if (picked == nullptr) {
        draw_fitted(layout.details.min.x, layout.details.min.y, body_px_, kPalette.text_dim,
                    std::string(locale_.text("build.none")), layout.details.width());
        return;
    }
    draw_fitted(layout.details.min.x, layout.details.min.y, body_px_, kPalette.text, content_name(picked->kind, picked->id),
                layout.details.width());
    std::string materials{locale_.text("build.materials")};
    for (const ContentStack& stack : picked->materials) {
        const ContentId id = registry_.find(ContentKind::Item, stack.name);
        materials += std::format(" {}", content_name(ContentKind::Item, id));
        materials += std::format(" x{}", stack.count);
    }
    if (picked->seconds > 0.0f) materials += std::format("   {}s", picked->seconds);
    draw_fitted(layout.details.min.x, layout.details.min.y + line_for(body_px_), body_px_, kPalette.text_dim,
                materials, layout.details.width());
}

MineApp::TutorialPanelLayout MineApp::tutorial_panel_layout(const types::Tutorial& tutorial) const {
    TutorialPanelLayout out;
    const f32 screen_w = static_cast<f32>(renderer().width());
    const f32 screen_h = static_cast<f32>(renderer().height());
    if (screen_w <= 0.0f || screen_h <= 0.0f) return out;
    const f32 padding = 6.0f * unit_;
    const f32 gap = 3.0f * unit_;
    t2d::TextStyle style;
    style.size_px = body_px_;
    // The lines: the tutorial's place in the chain (accent), what the current detector asks for
    // (text), the tutorial's description (dim) and - for a dialog tutorial - its optional
    // description, the current preset text (text) and the blue NEXT line. Empty lines take no room.
    std::string title = format_localized(locale_.text("tutorial.title"), tutorial.current() + 1,
                                         tutorial.count());
    std::string requirement = tutorial.requirement(locale_);
    std::string description(locale_.text(tutorial.description()));
    // A description may name a dump_position variable as {name}: localized first, then interpolated
    // with the position the tutorial's build detector wrote (docs/GAME_DESIGN.md section 1.60).
    description = tutorial.interpolate(description);
    const bool dialog = tutorial.dialog();
    std::vector<TutorialPanelLine> lines;
    lines.push_back(TutorialPanelLine{std::move(title), kPalette.accent, {}});
    if (!requirement.empty()) lines.push_back(TutorialPanelLine{std::move(requirement), kPalette.text, {}});
    if (!description.empty()) {
        lines.push_back(TutorialPanelLine{std::move(description), kPalette.text_dim, {}});
    }
    bool has_next = false;
    if (dialog) {
        const u32 page = tutorial.dialog_page();
        const usize count = tutorial.dialog_texts();
        // A preset text is localized and interpolated exactly like a description (the app owns the
        // string table and the task block's variables); the core keeps the raw literal or key.
        const auto text_of = [&](usize index) {
            std::string text(locale_.text(tutorial.dialog_text(index)));
            return tutorial.interpolate(text);
        };
        if (page < count) {
            std::string body = text_of(page);
            if (!body.empty()) {
                lines.push_back(TutorialPanelLine{std::move(body), kPalette.text, {}});
            }
            // The blue NEXT line is the click target: every page shows it, including the last one.
            std::string next(locale_.text("tutorial.dialog.next"));
            if (!next.empty()) {
                lines.push_back(TutorialPanelLine{std::move(next), kPalette.dialog_next, {}});
                has_next = true;
            }
        } else if (count > 0) {
            // Defensive (the same frame's tick normally advances the tutorial once every text has
            // been shown): the last preset text stays on screen and no NEXT is drawn or clickable.
            std::string body = text_of(count - 1);
            if (!body.empty()) {
                lines.push_back(TutorialPanelLine{std::move(body), kPalette.text, {}});
            }
        }
    }
    // The panel starts where the tutorial data puts it, and the text wraps to the room right of
    // that: asked for by screen fraction, then the panel is kept on the screen below.
    f32 x = std::clamp(tutorial.ui_x(), 0.0f, 1.0f) * screen_w;
    f32 y = std::clamp(tutorial.ui_y(), 0.0f, 1.0f) * screen_h;
    const f32 inner_max = std::max(32.0f, screen_w - x - 2.0f * padding);
    f32 inner_w = 0.0f;
    f32 content_h = 0.0f;
    for (TutorialPanelLine& line : lines) {
        line.metrics = text_->measure(line.text, fonts_, style, inner_max);
        inner_w = std::max(inner_w, line.metrics.width);
        content_h += line.metrics.height;
    }
    if (!lines.empty()) content_h += gap * static_cast<f32>(lines.size() - 1u);
    const f32 panel_w = std::min(screen_w, inner_w + 2.0f * padding);
    const f32 panel_h = std::min(screen_h, content_h + 2.0f * padding);
    // Kept on the screen: a panel that would run off the right or bottom edge moves back in rather
    // than being cut.
    x = std::clamp(x, 0.0f, std::max(0.0f, screen_w - panel_w));
    y = std::clamp(y, 0.0f, std::max(0.0f, screen_h - panel_h));
    out.panel = t2d::Aabb2{t2d::Vec2{x, y}, t2d::Vec2{x + panel_w, y + panel_h}};
    out.inner_max = inner_max;
    if (has_next && !lines.empty()) {
        // The NEXT line is the last one; its top is where the lines above it leave the wrapping cursor,
        // measured from the same panel origin the draw pass starts from, plus a small margin so the
        // text is not a one-pixel target.
        f32 line_top = out.panel.min.y + padding;
        for (usize index = 0; index + 1 < lines.size(); ++index) {
            line_top += lines[index].metrics.height + gap;
        }
        const TutorialPanelLine& next_line = lines.back();
        const f32 margin = 4.0f * unit_;
        const f32 left = out.panel.min.x + padding;
        out.next_hit = t2d::Aabb2{
            t2d::Vec2{left - margin, line_top - margin},
            t2d::Vec2{left + next_line.metrics.width + margin, line_top + next_line.metrics.height + margin}};
        out.has_next = true;
    }
    out.lines = std::move(lines);
    return out;
}

bool MineApp::dialog_next_clicked(t2d::Vec2 point) {
    if (!world_.has_layer()) return false;
    if (renderer().width() <= 0 || renderer().height() <= 0) return false;
    // Panels are drawn in plots() order, so a later plot sits on top: the hit test walks backwards so
    // an overlap resolves to the one the player sees.
    const std::vector<std::unique_ptr<types::Tile>>& plots = world_.layer().plots();
    for (usize index = plots.size(); index > 0; --index) {
        const std::unique_ptr<types::Tile>& plot = plots[index - 1];
        if (!plot->has_tutorial_program()) continue;
        const types::Tutorial tutorial = plot->tutorial();
        if (!tutorial.valid() || tutorial.count() == 0 || tutorial.complete()) continue;
        if (!tutorial.dialog()) continue;
        const TutorialPanelLayout layout = tutorial_panel_layout(tutorial);
        if (!layout.has_next || !layout.next_hit.contains(point)) continue;
        (void)tutorial.dialog_advance();
        return true;
    }
    return false;
}

void MineApp::draw_tutorial_panels() {
    if (!world_.has_layer()) return;
    const f32 padding = 6.0f * unit_;
    const f32 gap = 3.0f * unit_;
    // Every tutorial block still running shows its own panel, at the screen fraction its tutorial
    // sub-object's ui:: x/y names: 0,0 is the top left of the window, so the default 0.02/0.10 sits
    // just under the layer badge (docs/GAME_DESIGN.md sections 1.59 and 1.64).
    for (const std::unique_ptr<types::Tile>& plot : world_.layer().plots()) {
        if (!plot->has_tutorial_program()) continue;
        const types::Tutorial tutorial = plot->tutorial();
        if (!tutorial.valid() || tutorial.count() == 0 || tutorial.complete()) continue;
        const TutorialPanelLayout layout = tutorial_panel_layout(tutorial);
        batch_->draw_rect(layout.panel, kPalette.panel_fill);
        batch_->draw_rect_outline(layout.panel, 2.0f, kPalette.panel_edge);
        f32 cursor_y = layout.panel.min.y + padding;
        for (const TutorialPanelLine& line : layout.lines) {
            cursor_y += draw_line(layout.panel.min.x + padding, cursor_y, body_px_, line.color, line.text,
                                  layout.inner_max);
            cursor_y += gap;
        }
    }
}

void MineApp::draw_world_overlay() {
    if (!world_.has_layer()) return;
    const t2d::Aabb2 area = world_area();
    const f32 padding = 8.0f * unit_;
    const f32 line = line_for(body_px_);
    const f32 inset = 4.0f * unit_;
    const f32 cell = world_camera_.zoom();

    // How deep the player is, in the top left corner: the one piece of game state this interface has so
    // far, and the only thing on it a player reads (the rest of the game's own interface is the
    // designer's, docs/GAME_DESIGN.md section 7). **Counted from one**, the way a player counts, and with
    // the story's own layer count when it has one - an endless mine has no end to count to, so it shows
    // the layer alone (layer_rules.h). It sits on its own panel, over the layer, because a map must not
    // be able to paint the player's own state out.
    //
    // The line at the bottom is the engine's: it names the layer the way the code and --mine-layer do
    // (from zero), which is what a bug report needs. Two numberings on purpose, one per reader.
    const LayerDepth depth =
        layer_depth_for(session_.mode, content_.report().layers, world_.layer_index());
    const std::string where =
        depth.total > 0 ? format_localized(locale_.text("world.depth"), depth.number, depth.total)
                        : format_localized(locale_.text("world.depth.endless"), depth.number);
    t2d::TextStyle depth_style;
    depth_style.size_px = body_px_;
    const f32 where_width = text_->measure(where, fonts_, depth_style).width;
    const t2d::Aabb2 badge{t2d::Vec2{area.min.x + padding, area.min.y + padding},
                           t2d::Vec2{area.min.x + padding + where_width + padding * 2.0f,
                                     area.min.y + padding + line + inset}};
    batch_->draw_rect(badge, kPalette.panel_fill);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{badge.min.x, badge.min.y}, t2d::Vec2{badge.max.x, badge.min.y + 2.0f}},
                      kPalette.panel_edge);
    draw_line(badge.min.x + padding, badge.min.y + inset, body_px_, kPalette.accent, where);

    // The pointer marks what is **under it**: the whole plot its cell belongs to, so hovering a 2x1 task
    // block frames both cells the way a selection does, a 1x1 floor is still one cell, and a cell with
    // nothing on it keeps the bare cell box (docs/GAME_DESIGN.md section 1.56).
    if (world_pointer_.has_value()) {
        if (const types::Tile* plot = world_.layer().top_plot_at(*world_pointer_); plot != nullptr) {
            batch_->draw_rect_outline(plot_box_on_screen(*plot), 2.0f, kPalette.accent);
        } else {
            const t2d::Vec2 at = world_camera_.screen_of(t2d::Vec2{static_cast<f32>(world_pointer_->x),
                                                                   static_cast<f32>(world_pointer_->y)});
            batch_->draw_rect_outline(t2d::Aabb2{at, t2d::Vec2{at.x + cell, at.y + cell}}, 2.0f,
                                      kPalette.accent);
        }
    }

    // What a double click selected is marked **where it is**, not only at the top of the screen: a box round
    // the plot's whole footprint (so a 2x2 warehouse reads as one thing) with the accent at a quarter alpha
    // inside it, which marks the plot without hiding its art (docs/GAME_DESIGN.md section 1.31).
    if (const types::Tile* selected = selected_plot(); selected != nullptr) {
        const t2d::Vec2 at = world_camera_.screen_of(t2d::Vec2{static_cast<f32>(selected->anchor().x),
                                                               static_cast<f32>(selected->anchor().y)});
        const t2d::Aabb2 box{at, t2d::Vec2{at.x + cell * static_cast<f32>(selected->width()),
                                          at.y + cell * static_cast<f32>(selected->height())}};
        batch_->draw_rect(box, kPalette.highlight);
        batch_->draw_rect_outline(box, 3.0f, kPalette.accent);
    }

    // Two lines at the bottom: what the layer is and what the two passes did, then what the pointer is
    // over and how to move. The game's own HUD is not designed yet (section 7), so this says only what
    // the world already knows and nothing about a game state that does not exist.
    const f32 bar_height = line * 2.0f + inset * 2.0f;
    const t2d::Aabb2 bar{t2d::Vec2{area.min.x, area.max.y - bar_height}, t2d::Vec2{area.max.x, area.max.y}};
    batch_->draw_rect(bar, kPalette.panel_fill);
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{bar.min.x, bar.min.y}, t2d::Vec2{bar.max.x, bar.min.y + 2.0f}},
                      kPalette.panel_edge);

    t2d::TextStyle style;
    style.size_px = body_px_;
    const f32 left = bar.min.x + padding;
    const f32 right = bar.max.x - padding;
    const f32 top_y = bar.min.y + inset;
    const f32 bottom_y = top_y + line;

    const std::string hint{locale_.text("world.hint")};
    const f32 hint_width = text_->measure(hint, fonts_, style).width;
    const f32 hint_x = right - hint_width;
    const std::string summary = world_summary_text();
    const f32 summary_width =
        std::min(text_->measure(summary, fonts_, style).width, std::max(16.0f, hint_x - left - padding));
    draw_fitted(left, top_y, body_px_, kPalette.text, summary, summary_width);
    draw_line(hint_x, top_y, body_px_, kPalette.accent, hint);

    // The second line: what the pointer is over, and - on the right - what the frame cost. A reload
    // that failed has to be visible here too, so an error message takes the right hand slot.
    // A message from the last thing that happened takes the right hand slot: an error in the error colour,
    // anything else in the warning colour. What the frame cost can wait a moment - "the drop went in" is
    // what the player just did.
    const bool failed = status_is_error_ && !status_.empty();
    const bool said = !status_.empty();
    const std::string passes = said ? status_ : world_passes_text();
    const f32 passes_width =
        std::min(text_->measure(passes, fonts_, style).width, std::max(16.0f, (right - left) * 0.5f));
    if (world_pointer_.has_value()) {
        draw_fitted(left, bottom_y, body_px_, kPalette.text,
                    format_localized(locale_.text("world.cell"), world_pointer_->x, world_pointer_->y,
                                     world_cell_text(*world_pointer_)),
                    std::max(16.0f, right - passes_width - left - padding));
    } else {
        draw_fitted(left, bottom_y, body_px_, kPalette.text_dim, locale_.text("world.off"),
                    std::max(16.0f, right - passes_width - left - padding));
    }
    draw_fitted(right - passes_width, bottom_y, body_px_,
                failed ? kPalette.error : (said ? kPalette.warning : kPalette.text_dim), passes, passes_width);

    // And last, over everything: what a container is holding, for the plots a click opened (at their own
    // bottom-right corner) and for the plot a double click selected. It is drawn after the two lines
    // because a panel that the status bar painted over would not be an answer to anything
    // (docs/GAME_DESIGN.md section 1.27).
    for (const std::unique_ptr<types::Tile>& plot : world_.layer().plots()) {
        if (!plot->has_click() || !plot->click().open()) continue;
        // A task block opens the task panel; every other clickable plot opens what it holds
        // (docs/GAME_DESIGN.md section 1.52).
        if (plot->has_task()) {
            draw_task_panel(corner_task_panel(*plot));
            continue;
        }
        if (plot->has_container()) draw_container_panel(corner_panel(*plot), plot->container());
    }
    // The selection last of all: it sits at the top of the screen, which is where the player who just
    // double clicked a plot is looking (section 1.31).
    if (const types::Tile* selected = selected_plot(); selected != nullptr) {
        const types::Container container = selected->container();
        draw_container_panel(selection_panel(*selected, area), container);
    }
    // The scan line over every plot that is going up: every system building, at its own progress
    // (docs/GAME_DESIGN.md sections 1.37, 1.57).
    for (const std::unique_ptr<types::Tile>& plot : world_.layer().plots()) {
        if (!plot->is_sys_building()) continue;
        const t2d::Aabb2 box = plot_box_on_screen(*plot);
        const f32 scan_line = box.max.y - box.height() * plot->sys_building().progress();
        batch_->draw_rect(
            t2d::Aabb2{t2d::Vec2{box.min.x, scan_line - 2.0f}, t2d::Vec2{box.max.x, scan_line}},
            kPalette.accent);
    }
    draw_build_sidebar();
    // The tutorial panels last of all: they are the one thing on this overlay the player is meant to
    // act on, so nothing the interface draws may cover them (docs/GAME_DESIGN.md section 1.59).
    draw_tutorial_panels();
}

MineApp::ImagePassCost MineApp::draw_sandbox_images(ore::RenderFrame& frame,
                                                    const ore::Mat4& view_projection) {
    ImagePassCost cost;
    if (content_textures_.empty()) return cost;
    const f32 cell = sandbox_.cell_px();
    const SandboxDrawRange range = sandbox_draw_range();
    const i32 step = range.step;
    const f32 span = cell * static_cast<f32>(step);
    const i32 sample = step / 2;

    // One quad of art, and which content entry it belongs to. They are collected first and drawn
    // grouped, because a batch binds one texture and every content entry has its own: the frame issues
    // one batch per distinct picture rather than one per frame.
    struct Quad {
        std::string key;
        t2d::Aabb2 rect{};
        u32 color = 0xFFFFFFFFu;
    };
    // Collected per picture, in the order the pictures first appear: one batch per distinct content on
    // screen rather than one per run of cells (a checkerboard of two floors must not be two thousand
    // batches). Within a picture the quads keep the order they were collected in, and since the cells
    // are walked layer by layer, a picture first seen on a higher layer is drawn after the ones below
    // it - which is what keeps a machine's art on top of the floor it stands on.
    std::vector<std::pair<std::string, std::vector<Quad>>> groups;
    std::unordered_map<std::string, usize> group_of;
    const auto add_quad = [&](Quad quad) {
        const auto found = group_of.find(quad.key);
        if (found == group_of.end()) {
            group_of.emplace(quad.key, groups.size());
            groups.emplace_back(quad.key, std::vector<Quad>{});
            groups.back().second.push_back(std::move(quad));
            return;
        }
        groups[found->second].second.push_back(std::move(quad));
    };

    // Bottom to top, like the panel pass, so a higher layer's art covers a lower one's. A layer the
    // brush is not on is dimmed here too, or the art would undo the dimming the colours got.
    for (i32 layer = 0; layer < sandbox_.layer_count(); ++layer) {
        const bool active = layer == sandbox_.active_layer();
        for (i32 y = range.y0; y <= range.y1; y += step) {
            for (i32 x = range.x0; x <= range.x1; x += step) {
                const GridPos pos{std::min(x + sample, range.x1), std::min(y + sample, range.y1)};
                const CellView value = sandbox_.cell(layer, pos);
                if (value.empty()) continue;
                if (texture_of(value.kind, value.name) == nullptr) continue;
                const t2d::Vec2 at = sandbox_.screen_of_cell(GridPos{x, y});
                // The editor insets a picture so the cell under it stays readable; the playtest draws
                // it edge to edge, which is how a tilemap draws a tile, and dims nothing.
                const f32 inset = playtest_ ? 0.0f : span * 0.08f;
                add_quad(Quad{image_key(value.kind, value.name),
                              t2d::Aabb2{t2d::Vec2{at.x + inset, at.y + inset},
                                         t2d::Vec2{at.x + span - inset, at.y + span - inset}},
                              (playtest_ || active) ? 0xFFFFFFFFu : 0x80FFFFFFu});
            }
        }
    }

    // The palette's swatches: the same picture the cell would get, so a designer can tell two entries
    // apart by looking at them. The playtest has no palette, so it draws none.
    if (!playtest_ && sandbox_.palette_count() > 0) {
        const PaletteLayout layout = palette_layout();
        for (usize index = layout.first_visible; index < sandbox_.palette_count() &&
                                                  index < layout.first_visible + layout.visible; ++index) {
            const PaletteEntry& entry = sandbox_.palette(index);
            if (texture_of(entry.kind, entry.name) == nullptr) continue;
            const f32 y = layout.first_y + static_cast<f32>(index - layout.first_visible) * layout.row_height;
            add_quad(Quad{image_key(entry.kind, entry.name),
                          t2d::Aabb2{t2d::Vec2{layout.left, y + layout.swatch_offset},
                                     t2d::Vec2{layout.left + layout.swatch,
                                               y + layout.swatch_offset + layout.swatch}},
                          0xFFFFFFFFu});
        }
    }
    // Each picture fills its whole texture: there is no atlas, so the uv rectangle is the texture.
    const t2d::Aabb2 full_uv{t2d::Vec2{0.0f, 0.0f}, t2d::Vec2{1.0f, 1.0f}};
    for (const std::pair<std::string, std::vector<Quad>>& group : groups) {
        const auto texture = content_textures_.find(group.first);
        if (texture == content_textures_.end()) continue;
        batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
        for (const Quad& quad : group.second) batch_->draw_quad(quad.rect, full_uv, quad.color);
        batch_->end();
        cost.draw_calls += batch_->draw_calls();
        cost.quads += batch_->quads();
        cost.dropped += batch_->dropped_quads();
    }
    return cost;
}

MineApp::ImagePassCost MineApp::draw_world_layer(ore::RenderFrame& frame, const ore::Mat4& view_projection,
                                                 const MineLayer& layer, const t2d::Camera2D& camera) {
    ImagePassCost cost;
    // A layer with nothing in it draws nothing - and "nothing" includes what is not on a cell, so a layer
    // whose only content is a drop still has something to draw (types/drop.h).
    if (layer.plot_count() == 0 && layer.entity_count() == 0) return cost;
    const t2d::TileRect visible = camera.visible_cells();
    if (visible.empty()) return cost;
    const f32 cell = camera.zoom();

    // One quad of art, and which picture it belongs to. They are collected first and drawn grouped: a
    // batch binds one texture and every content entry has its own, so the frame issues one batch per
    // distinct picture rather than one per plot (docs/MODS.md section 0).
    struct Quad {
        std::string key;
        t2d::Aabb2 rect{};
        t2d::Aabb2 uv{};
        f32 radians = 0.0f;   ///< 0 for everything but a drill's turning top (section 1.38)
        t2d::Vec2 pivot{0.5f, 0.5f};   ///< what it turns about, in the picture's own coordinates
    };
    /// Everything one tile layer draws, in the order it draws it: the plots that have no picture, then
    /// the pictures, grouped.
    struct LayerWork {
        std::vector<std::pair<t2d::Aabb2, u32>> colours;
        std::vector<std::pair<std::string, std::vector<Quad>>> groups;
        std::unordered_map<std::string, usize> group_of;
    };
    std::vector<LayerWork> work(static_cast<usize>(std::max(1, layer.layer_count())));

    // Each picture fills its whole texture: there is no atlas, so the uv rectangle is the texture - and
    // a mirrored plot is that same rectangle with its u axis reversed. Which way a plot faces was
    // decided when the map was built, and it is about drawing only (docs/GAME_DESIGN.md section 1.14).
    const t2d::Aabb2 full_uv{t2d::Vec2{0.0f, 0.0f}, t2d::Vec2{1.0f, 1.0f}};
    const t2d::Aabb2 mirrored_uv{t2d::Vec2{1.0f, 0.0f}, t2d::Vec2{0.0f, 1.0f}};

    // Bottom tile layer to top, so a machine's art lands on the floor it stands on. The walk is the
    // layer's own spatial index over the cells the viewport covers: the frame costs what is on screen,
    // not what the layer holds.
    for (i32 tile_layer = 0; tile_layer < layer.layer_count(); ++tile_layer) {
        LayerWork& here = work[static_cast<usize>(tile_layer)];
        const auto add_quad = [&](Quad quad) {
            const auto found = here.group_of.find(quad.key);
            if (found == here.group_of.end()) {
                here.group_of.emplace(quad.key, here.groups.size());
                here.groups.emplace_back(quad.key, std::vector<Quad>{});
                here.groups.back().second.push_back(std::move(quad));
                return;
            }
            here.groups[found->second].second.push_back(std::move(quad));
        };
        layer.for_each_plot_in(visible, [&](const types::Tile& plot) {
            if (plot.layer() != tile_layer) return;
            // A plot that is still going up is the system building, which has no picture of its own and
            // is not drawn here: only the part the sweep has reached exists yet, and draw_builds draws
            // that part from the target's complete preview - the rest shows what is underneath it,
            // which is what an unfinished building looks like (docs/GAME_DESIGN.md sections 1.37, 1.40,
            // 1.57).
            if (plot.is_sys_building()) return;
            const ContentEntry* entry = registry_.find(plot.kind(), plot.id());
            if (entry == nullptr) return;   // the content is gone: there is nothing to draw it with
            const t2d::Vec2 at = camera.screen_of(
                t2d::Vec2{static_cast<f32>(plot.anchor().x), static_cast<f32>(plot.anchor().y)});
            // A plot is drawn over its whole footprint: a 3x3 structure is one picture stretched over
            // nine cells, which is what having a footprint rather than nine cells is for.
            const t2d::Aabb2 rect{at, t2d::Vec2{at.x + static_cast<f32>(plot.width()) * cell,
                                                at.y + static_cast<f32>(plot.height()) * cell}};
            const std::string key = image_key(plot.kind(), entry->name);
            if (content_textures_.find(key) == content_textures_.end()) {
                // Content with no picture gets the colour its name derives, the same way the sandbox
                // shows it: the world view is still a developer's view until the game's own interface
                // is designed (docs/GAME_DESIGN.md section 7). It is drawn in its own layer's turn and
                // not before every picture in the frame: ore on the layer above a floor must not
                // disappear under the floor's art (measured - it did).
                here.colours.emplace_back(rect, dim_color(debug_color_for(entry->name), 0.45f));
                return;
            }
            // A drill is **two** pictures (docs/GAME_DESIGN.md section 1.38): the base it stands on, drawn
            // where it is, and the top that turns on it - drawn over the base, at the angle the world's
            // clock says. Everything else on the map is one picture.
            if (plot.is_drill() &&
                content_textures_.find(image_key(plot.kind(), entry->name, "top")) != content_textures_.end()) {
                const t2d::Aabb2 art = plot.mirrored() ? mirrored_uv : full_uv;
                // A machine that is still going up is not drawn here at all (it is the system building,
                // drawn by draw_builds from the target's preview at zero seconds): what reaches this
                // line turns by the world's clock (docs/GAME_DESIGN.md sections 1.40, 1.57).
                const f32 turn = plot.spin_angle(world_seconds_);
                add_quad(Quad{key, rect, art, 0.0f});
                add_quad(Quad{image_key(plot.kind(), entry->name, "top"), rect, art, turn,
                               plot.spin_origin()});
                return;
            }
            add_quad(Quad{key, rect, plot.mirrored() ? mirrored_uv : full_uv});
        });
    }

    // One batch per picture, and one per tile layer for the plots that have none: a plain rectangle
    // samples the white texel of the glyph atlas, which is the texture the chrome is drawn with.
    for (LayerWork& here : work) {
        if (!here.colours.empty()) {
            batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
            for (const std::pair<t2d::Aabb2, u32>& colour : here.colours) {
                batch_->draw_rect(colour.first, colour.second);
            }
            batch_->end();
            cost.draw_calls += batch_->draw_calls();
            cost.quads += batch_->quads();
            cost.dropped += batch_->dropped_quads();
        }
        for (const std::pair<std::string, std::vector<Quad>>& group : here.groups) {
            const auto texture = content_textures_.find(group.first);
            if (texture == content_textures_.end()) continue;
            batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
            for (const Quad& quad : group.second) {
                batch_->draw_quad_rotated(quad.rect, quad.uv, quad.pivot, quad.radians, 0xFFFFFFFFu);
            }
            batch_->end();
            cost.draw_calls += batch_->draw_calls();
            cost.quads += batch_->quads();
            cost.dropped += batch_->dropped_quads();
        }
    }

    // What is in the layer without being on a cell, drawn **after** the plots of every tile layer: that
    // is where a thing lying on the ground is (types/entity.h). Each one is one cell wide, **centred on
    // its position** - so a drop lying between four cells straddles them, which is what a position that
    // is not a cell looks like (docs/GAME_DESIGN.md section 1.24). What is off screen is skipped, and
    // entities are few, so this is a walk over the layer's entities rather than a query.
    {
        const t2d::Aabb2 area{t2d::Vec2{static_cast<f32>(visible.x), static_cast<f32>(visible.y)},
                              t2d::Vec2{static_cast<f32>(visible.right()), static_cast<f32>(visible.bottom())}};
        std::vector<std::pair<std::string, std::vector<Quad>>> groups;
        std::unordered_map<std::string, usize> group_of;
        std::vector<std::pair<t2d::Aabb2, u32>> colours;
        for (const std::unique_ptr<types::Entity>& entity : layer.entities()) {
            if (!entity->alive() || !area.contains(entity->position())) continue;
            const ContentEntry* entry = registry_.find(entity->kind(), entity->id());
            if (entry == nullptr) continue;   // the content is gone: there is nothing to draw it with
            const t2d::Vec2 centre = camera.screen_of(entity->position());
            // A third of a cell across, still **centred on its position**: a drop is a small thing lying on
            // the ground, not a tile - a tile-sized picture would hide the cell it is lying in.
            const t2d::Aabb2 rect{t2d::Vec2{centre.x - cell / 6.0f, centre.y - cell / 6.0f},
                                  t2d::Vec2{centre.x + cell / 6.0f, centre.y + cell / 6.0f}};
            const std::string key = image_key(entity->kind(), entry->name);
            if (content_textures_.find(key) == content_textures_.end()) {
                // Content with no picture gets the colour its name derives, the way a plot without one
                // does: the world view is a developer's view until the game's own interface is designed.
                colours.emplace_back(rect, debug_color_for(entry->name));
                continue;
            }
            const auto found = group_of.find(key);
            if (found == group_of.end()) {
                group_of.emplace(key, groups.size());
                groups.emplace_back(key, std::vector<Quad>{});
                groups.back().second.push_back(Quad{key, rect, full_uv});
                continue;
            }
            groups[found->second].second.push_back(Quad{key, rect, full_uv});
        }
        if (!colours.empty()) {
            batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
            for (const std::pair<t2d::Aabb2, u32>& colour : colours) {
                batch_->draw_rect(colour.first, colour.second);
            }
            batch_->end();
            cost.draw_calls += batch_->draw_calls();
            cost.quads += batch_->quads();
            cost.dropped += batch_->dropped_quads();
        }
        for (const std::pair<std::string, std::vector<Quad>>& group : groups) {
            const auto texture = content_textures_.find(group.first);
            if (texture == content_textures_.end()) continue;
            batch_->begin(frame, view_projection, *texture->second, image_sampler_->handle());
            for (const Quad& quad : group.second) batch_->draw_quad(quad.rect, quad.uv, 0xFFFFFFFFu);
            batch_->end();
            cost.draw_calls += batch_->draw_calls();
            cost.quads += batch_->quads();
            cost.dropped += batch_->dropped_quads();
        }
    }
    return cost;
}

void MineApp::on_resize(u32 width, u32 height) {
    (void)width;
    (void)height;
    // A resize is a refit in both modes, and the first one is not optional: a scaled display reports the
    // window at its logical size before the compositor hands over the real framebuffer, so the fit that
    // ran at startup was made against the wrong viewport. Switching modes is the case that keeps the
    // view (set_playtest), not resizing.
    if (screen_ == Screen::Sandbox && batch_ != nullptr) fit_sandbox_view();
    if (screen_ == Screen::World && batch_ != nullptr && world_.has_layer()) fit_world_view();
}

void MineApp::on_render(ore::RenderFrame& frame) {
    VkClearValue clear{};
    clear.color = {{0.078f, 0.063f, 0.055f, 1.0f}};
    renderer().begin_pass(clear, 1.0f);

    const t2d::Vec2 view{static_cast<f32>(renderer().width()), static_cast<f32>(renderer().height())};
    const ore::Mat4 view_projection =
        t2d::sprite_view_projection(t2d::Vec2{view.x * 0.5f, view.y * 0.5f}, view);
    // One pass, one texture: the glyph atlas holds both the text and the white texel rectangles use.
    batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
    batch_->draw_rect(t2d::Aabb2{t2d::Vec2{0.0f, 0.0f}, view}, kPalette.background);
    switch (screen_) {
        case Screen::Start: draw_start_screen(); break;
        case Screen::Session: draw_session_screen(); break;
        case Screen::Sandbox: playtest_ ? draw_playtest_screen() : draw_sandbox_screen(); break;
        case Screen::Content: draw_content_screen(); break;
        case Screen::World: draw_world_screen(); break;
        case Screen::Research: draw_research_screen(); break;
        case Screen::SaveName: draw_save_name_screen(); break;
        case Screen::SaveList: draw_save_list_screen(); break;
    }
    batch_->end();
    dropped_quads_ = batch_->dropped_quads();
    // The frame's counters are the frame's: the chrome batch is what has just ended, and the art pass
    // below adds the batches of its own.
    u32 draw_calls = batch_->draw_calls();
    usize quads = batch_->quads();

    // Content art comes after the colours and in its own batches: a content entry that ships a picture
    // is drawn with it, which is what makes the sandbox a view of the real thing.
    if (screen_ == Screen::Sandbox) {
        const ImagePassCost cost = draw_sandbox_images(frame, view_projection);
        draw_calls += cost.draw_calls;
        quads += cost.quads;
        dropped_quads_ += cost.dropped;
        if (playtest_) {
            // The playtest's chrome that the map's pictures would otherwise cover: the pointer, the box
            // round the selection and the panel that says what it holds (docs/GAME_DESIGN.md 1.31).
            batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
            draw_playtest_over_art();
            batch_->end();
            draw_calls += batch_->draw_calls();
            quads += batch_->quads();
            dropped_quads_ += batch_->dropped_quads();
        }
    } else if (screen_ == Screen::World) {
        const ImagePassCost cost = draw_world_layer(frame, view_projection, world_.layer(), world_camera_);
        draw_calls += cost.draw_calls;
        quads += cost.quads;
        dropped_quads_ += cost.dropped;
        // The chrome last: the pointer and the status bar are what the player reads, and the layer is
        // what they are read against (the order the three passes have to land in - app.h).
        batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
        draw_world_overlay();
        batch_->end();
        draw_calls += batch_->draw_calls();
        quads += batch_->quads();
        dropped_quads_ += batch_->dropped_quads();
        // And the pictures on a warehouse's panel, after the panel itself: each one is a texture of its
        // own, so it cannot ride in the pass that draws the chrome with the glyph atlas.
        const ImagePassCost panels = draw_panel_images(frame, view_projection);
        draw_calls += panels.draw_calls;
        quads += panels.quads;
        dropped_quads_ += panels.dropped;
    } else if (screen_ == Screen::Research) {
        // Each node's icon is the content's own picture, in its own batch, like the sidebar's icons.
        const ImagePassCost icons = draw_research_images(frame, view_projection);
        draw_calls += icons.draw_calls;
        quads += icons.quads;
        dropped_quads_ += icons.dropped;
        // The borders and the hovered tooltip go over the pictures: a picture fills the icon square
        // (docs/GAME_DESIGN.md section 1.50).
        batch_->begin(frame, view_projection, *text_->texture(), sampler_->handle());
        draw_research_tooltip();
        batch_->end();
        draw_calls += batch_->draw_calls();
        quads += batch_->quads();
        dropped_quads_ += batch_->dropped_quads();
    }

    frame.counters.draw_calls = draw_calls;
    frame.counters.triangles = static_cast<u32>(quads) * 2;
    renderer().end_pass();
}

void MineApp::on_shutdown() {
    // A scripted run has no keyboard to press F2 or F4 on, so both can happen on the way out.
    if (options_.dump_layer && options_.session.mode == Mode::Sandbox) {
        T2D_INFO("sandbox dump:\n{}", sandbox_.dump_text());
    }
    if (!options_.save_layout_path.empty() && options_.session.mode == Mode::Sandbox) {
        const std::vector<u8> bytes = sandbox_.serialize();
        if (write_binary_file(options_.save_layout_path, t2d::ConstSpan<const u8>(bytes.data(), bytes.size()))) {
            T2D_INFO("sandbox: wrote {} bytes to '{}'", bytes.size(), options_.save_layout_path);
        } else {
            T2D_WARN("sandbox: could not write '{}'", options_.save_layout_path);
        }
    }
    // The window's cross and quit() both end here, and the mine in memory is the player's: it is written
    // once on the way out, before the GPU resources it was drawn with are released (docs/GAME_DESIGN.md
    // section 1.47). The start screen has no layer, so a run that never entered a mine has nothing to
    // keep; a failed save only warns - the player asked to leave, not to be kept on screen.
    if (world_.has_layer() && save_allowed()) {
        if (save_game()) T2D_INFO("autosave: the mine was saved on exit");
    }
    batch_.reset();
    text_.reset();
    cjk_font_.reset();
    latin_font_.reset();
    sampler_.reset();
}

} // namespace mine

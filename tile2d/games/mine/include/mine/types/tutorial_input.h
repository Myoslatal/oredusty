// Mine - the keys a tutorial detector watches, and the input snapshot the tutorial system reads.
//
// A tutorial detector's leaf is a key: "press W", "hold Space for 1.5 s", "down Shift", "release Enter".
// The key enum mirrors the engine's key codes (the numbers GLFW hands out, the same ones ore::Key uses),
// so a screen fills a TutorialInput by indexing its arrays with a key code directly. Only this header
// is the tutorial's input surface: no renderer, no window, just arrays of bytes.
#pragma once

#include <t2d/core/types.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace mine::types {

/// The keys a tutorial detector can name. Values are the engine's key codes (GLFW's numbers), so the
/// screen can index with them without a table.
enum class TutorialKey : t2d::i32 {
    Space = 32,
    Apostrophe = 39,
    Comma = 44,
    Minus = 45,
    Period = 46,
    Slash = 47,
    Num0 = 48,
    Num1 = 49,
    Num2 = 50,
    Num3 = 51,
    Num4 = 52,
    Num5 = 53,
    Num6 = 54,
    Num7 = 55,
    Num8 = 56,
    Num9 = 57,
    Semicolon = 59,
    Equal = 61,
    A = 65,
    B = 66,
    C = 67,
    D = 68,
    E = 69,
    F = 70,
    G = 71,
    H = 72,
    I = 73,
    J = 74,
    K = 75,
    L = 76,
    M = 77,
    N = 78,
    O = 79,
    P = 80,
    Q = 81,
    R = 82,
    S = 83,
    T = 84,
    U = 85,
    V = 86,
    W = 87,
    X = 88,
    Y = 89,
    Z = 90,
    LeftBracket = 91,
    Backslash = 92,
    RightBracket = 93,
    GraveAccent = 96,
    Escape = 256,
    Enter = 257,
    Tab = 258,
    Backspace = 259,
    Insert = 260,
    Delete = 261,
    Right = 262,
    Left = 263,
    Down = 264,
    Up = 265,
    PageUp = 266,
    PageDown = 267,
    Home = 268,
    End = 269,
    F1 = 290,
    F2 = 291,
    F3 = 292,
    F4 = 293,
    F5 = 294,
    F6 = 295,
    F7 = 296,
    F8 = 297,
    F9 = 298,
    F10 = 299,
    F11 = 300,
    F12 = 301,
    LeftShift = 340,
    LeftControl = 341,
    LeftAlt = 342,
    RightShift = 344,
    RightControl = 345,
    RightAlt = 346,
    Count = 349,
};

/// One past the largest key code: the size of the arrays in TutorialInput.
inline constexpr t2d::i32 kTutorialKeyCodeCount = static_cast<t2d::i32>(TutorialKey::Count);

/// One build.completed event delivered to the tutorial system for this tick (docs/GAME_DESIGN.md
/// 1.60): what was built (content name and kind name; kind empty when the event did not come from a
/// build this layer can name) and the anchor cell. Views valid for the tick call.
struct TutorialBuildEvent {
    std::string_view content;
    std::string_view kind;
    t2d::i32 x = 0;
    t2d::i32 y = 0;
};

/// A container probe the layer hands to the tutorial tick: how many of item content id \p item the
/// container block at cell (x, y) holds. Returns false (and writes 0) when no such container exists.
struct TutorialContainerProbe {
    void* context = nullptr;
    bool (*count)(void* context, t2d::i32 x, t2d::i32 y, t2d::u32 item, t2d::u32* out_count) = nullptr;
};

/// A research probe the app hands to the tutorial tick: whether the research node named \p content
/// (of content kind \p kind when non-empty; any kind with that content name when empty) has been
/// researched in this save. Supplied by the app; the layer passes it through to the tutorial tick.
struct TutorialResearchProbe {
    void* context = nullptr;
    bool (*researched)(void* context, std::string_view content, std::string_view kind) = nullptr;
};

/// One frame of keyboard state, indexed by key code: down = held now, pressed = went down this frame,
/// released = came up this frame - plus the build completion events collected since the previous
/// tutorial tick, the layer's container lookups and the app's research query. The tutorial system
/// reads nothing else.
struct TutorialInput {
    std::array<t2d::u8, kTutorialKeyCodeCount> down{};
    std::array<t2d::u8, kTutorialKeyCodeCount> pressed{};
    std::array<t2d::u8, kTutorialKeyCodeCount> released{};
    /// Builds completed since the last tutorial tick: the app's keyboard snapshot keeps this null/0,
    /// the layer fills it in tick_tutorials. The pointer and the views are only valid for that call.
    const TutorialBuildEvent* builds = nullptr;
    t2d::u32 build_count = 0;
    /// Container lookups for this tick: the app's keyboard snapshot keeps this null, the layer fills
    /// it in tick_tutorials. Only valid for that call.
    const TutorialContainerProbe* containers = nullptr;
    /// Research query for this tick: the app fills it in its world-view update, the layer passes it
    /// through untouched (null means no research node reads as researched). Only valid for that call.
    const TutorialResearchProbe* research = nullptr;
};

namespace tutorial_key_detail {

struct KeyName {
    TutorialKey key;
    std::string_view name;
};

/// The canonical name of every key, in enum order. The names are what ui.ecfg's tutorial text prints
/// (engine key names, not translated) and what content files write under "key".
inline constexpr KeyName kKeyNames[] = {
    {TutorialKey::Space, "Space"},         {TutorialKey::Apostrophe, "Apostrophe"},
    {TutorialKey::Comma, "Comma"},         {TutorialKey::Minus, "Minus"},
    {TutorialKey::Period, "Period"},       {TutorialKey::Slash, "Slash"},
    {TutorialKey::Num0, "0"},              {TutorialKey::Num1, "1"},
    {TutorialKey::Num2, "2"},              {TutorialKey::Num3, "3"},
    {TutorialKey::Num4, "4"},              {TutorialKey::Num5, "5"},
    {TutorialKey::Num6, "6"},              {TutorialKey::Num7, "7"},
    {TutorialKey::Num8, "8"},              {TutorialKey::Num9, "9"},
    {TutorialKey::Semicolon, "Semicolon"}, {TutorialKey::Equal, "Equal"},
    {TutorialKey::A, "A"},                 {TutorialKey::B, "B"},
    {TutorialKey::C, "C"},                 {TutorialKey::D, "D"},
    {TutorialKey::E, "E"},                 {TutorialKey::F, "F"},
    {TutorialKey::G, "G"},                 {TutorialKey::H, "H"},
    {TutorialKey::I, "I"},                 {TutorialKey::J, "J"},
    {TutorialKey::K, "K"},                 {TutorialKey::L, "L"},
    {TutorialKey::M, "M"},                 {TutorialKey::N, "N"},
    {TutorialKey::O, "O"},                 {TutorialKey::P, "P"},
    {TutorialKey::Q, "Q"},                 {TutorialKey::R, "R"},
    {TutorialKey::S, "S"},                 {TutorialKey::T, "T"},
    {TutorialKey::U, "U"},                 {TutorialKey::V, "V"},
    {TutorialKey::W, "W"},                 {TutorialKey::X, "X"},
    {TutorialKey::Y, "Y"},                 {TutorialKey::Z, "Z"},
    {TutorialKey::LeftBracket, "LeftBracket"},   {TutorialKey::Backslash, "Backslash"},
    {TutorialKey::RightBracket, "RightBracket"}, {TutorialKey::GraveAccent, "GraveAccent"},
    {TutorialKey::Escape, "Escape"},       {TutorialKey::Enter, "Enter"},
    {TutorialKey::Tab, "Tab"},             {TutorialKey::Backspace, "Backspace"},
    {TutorialKey::Insert, "Insert"},       {TutorialKey::Delete, "Delete"},
    {TutorialKey::Right, "Right"},         {TutorialKey::Left, "Left"},
    {TutorialKey::Down, "Down"},           {TutorialKey::Up, "Up"},
    {TutorialKey::PageUp, "PageUp"},       {TutorialKey::PageDown, "PageDown"},
    {TutorialKey::Home, "Home"},           {TutorialKey::End, "End"},
    {TutorialKey::F1, "F1"},               {TutorialKey::F2, "F2"},
    {TutorialKey::F3, "F3"},               {TutorialKey::F4, "F4"},
    {TutorialKey::F5, "F5"},               {TutorialKey::F6, "F6"},
    {TutorialKey::F7, "F7"},               {TutorialKey::F8, "F8"},
    {TutorialKey::F9, "F9"},               {TutorialKey::F10, "F10"},
    {TutorialKey::F11, "F11"},             {TutorialKey::F12, "F12"},
    {TutorialKey::LeftShift, "LeftShift"},     {TutorialKey::LeftControl, "LeftControl"},
    {TutorialKey::LeftAlt, "LeftAlt"},         {TutorialKey::RightShift, "RightShift"},
    {TutorialKey::RightControl, "RightControl"}, {TutorialKey::RightAlt, "RightAlt"},
};

/// Uppercased with blanks, underscores and hyphens dropped, so "left_shift", "LeftShift" and
/// "LEFT SHIFT" are one spelling.
[[nodiscard]] inline std::string normalize_key_name(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char character : text) {
        if (character == ' ' || character == '\t' || character == '\n' || character == '\r' ||
            character == '_' || character == '-') {
            continue;
        }
        out.push_back(character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character);
    }
    return out;
}

} // namespace tutorial_key_detail

/// The canonical name of \p key ("W", "Space", "LeftShift", "1" ...); "" for a value that is not
/// one of the keys.
[[nodiscard]] inline std::string_view tutorial_key_name(TutorialKey key) {
    for (const tutorial_key_detail::KeyName& entry : tutorial_key_detail::kKeyNames) {
        if (entry.key == key) return entry.name;
    }
    return {};
}

/// The key a content file's name stands for, or nothing when it names no key. Matching ignores case,
/// blanks, underscores and hyphens, and knows the usual aliases: RETURN, ESC, DEL, LEFTCTRL,
/// RIGHTCTRL and NUM0..NUM9.
[[nodiscard]] inline std::optional<TutorialKey> tutorial_key_from_name(std::string_view text) {
    const std::string wanted = tutorial_key_detail::normalize_key_name(text);
    if (wanted.empty()) return std::nullopt;
    if (wanted == "RETURN") return TutorialKey::Enter;
    if (wanted == "ESC") return TutorialKey::Escape;
    if (wanted == "DEL") return TutorialKey::Delete;
    if (wanted == "LEFTCTRL") return TutorialKey::LeftControl;
    if (wanted == "RIGHTCTRL") return TutorialKey::RightControl;
    if (wanted.size() == 4 && wanted.starts_with("NUM") && wanted[3] >= '0' && wanted[3] <= '9') {
        return static_cast<TutorialKey>(48 + (wanted[3] - '0'));
    }
    for (const tutorial_key_detail::KeyName& entry : tutorial_key_detail::kKeyNames) {
        if (tutorial_key_detail::normalize_key_name(entry.name) == wanted) return entry.key;
    }
    return std::nullopt;
}

} // namespace mine::types

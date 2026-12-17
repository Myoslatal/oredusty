// Mine - the tutorial: what the designer wrote under "tutorial::", the program it parses into, and the
// view a task block's tutorial subobject answers with (docs/GAME_DESIGN.md section 1.59, docs/MODS.md).
//
// Three halves, as everywhere in the runtime: the definition (TutorialRule, read from the content file),
// the shared program (TutorialProgram: the tutorials in order, each a detector expression in post-order
// with its judge/retry/on_fail rules), and the plot's own state (TutorialData: the current tutorial,
// latched nodes, the judge countdown and the hold seconds). This header is the C++ view over the last
// two; it owns nothing and keeps no pointer past the call that made it.
//
// The detector expression: leaves are keys (press/hold/down/release), build events (a built content
// name, an optional kind and an optional dump_position variable) or containers (the cell a variable
// names, an item and a track: stock added since the last look, or stock reaching a count), operators
// are and/or/xor/not with at least two children (not: exactly one) and arbitrary nesting. Every node has a **mode**: persistent
// (once the node's result becomes true it latches as done for the rest of the tutorial) or temporary
// (the node is recomputed from its children every tick). Defaults: key and build leaves persistent,
// operators temporary. XOR means "exactly one of them" - not parity - and the UI text says "only one
// of", never "xor".
#pragma once

#include <mine/runtime/content/components.h>
#include <mine/types/tutorial_input.h>

#include <t2d/core/ecfg.h>
#include <t2d/core/types.h>
#include <t2d/text/locale.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mine {
class ContentRegistry;
}

namespace mine::types {

using t2d::f32;
using t2d::u32;
using t2d::usize;
using runtime::content::TutorialValue;

/// What a detector node is: a key leaf, a build leaf, a container leaf, a research leaf, a dialog
/// leaf or one of the four operators.
enum class TutorialOp : t2d::u8 {
    Key = 1,
    And = 2,
    Or = 3,
    Xor = 4,
    Not = 5,
    Build = 6,
    Container = 7,
    Research = 8,
    Dialog = 9
};
/// What a container leaf tracks: stock added since the last look (Add) or stock reaching a count
/// (Count) - docs/GAME_DESIGN.md section 1.61.
enum class TutorialTrack : t2d::u8 { Add = 1, Count = 2 };
/// What a key leaf watches: a press this frame, held for a time, held now, released this frame.
enum class TutorialTrigger : t2d::u8 { Press = 1, Hold = 2, Down = 3, Release = 4 };
/// How a node's result is remembered: latched once true (persistent) or recomputed every frame
/// (temporary).
enum class TutorialPersistence : t2d::u8 { Persistent = 1, Temporary = 2 };
/// What one tick of the tutorial system did (the tutorial component's tick returns one of these).
enum class TutorialTick : t2d::u8 {
    None = 0,
    Advanced = 1,
    Retried = 2,
    Branched = 3,
    Failed = 4,
    ReadError = 5
};

inline constexpr f32 kTutorialUiDefaultX = 0.02f;
inline constexpr f32 kTutorialUiDefaultY = 0.10f;
/// "No tutorial": an on_fail that names nothing, or a step index out of range.
inline constexpr u32 kNoTutorial = 0xFFFFFFFFu;
/// "No variable": a build leaf with no dump_position, or one that could not get a slot.
inline constexpr u32 kNoTutorialVariable = 0xFFFFFFFFu;

/// True when \p name is a usable dump_position variable name: 1..kMaxTutorialVariableNameBytes ASCII
/// bytes, the first a letter or '_', the rest letters, digits or '_'.
[[nodiscard]] bool tutorial_variable_name_valid(std::string_view name);

/// One node of the detector expression as the designer wrote it (parse tree; bounds are the kMaxTutorial*
/// constants in runtime/content/components.h).
struct TutorialDetector {
    TutorialOp op = TutorialOp::Key;
    TutorialPersistence persistence = TutorialPersistence::Persistent;
    TutorialTrigger trigger = TutorialTrigger::Press;
    TutorialKey key = TutorialKey::A;
    f32 time = 0.0f;
    /// A build leaf uses these three: the content name it watches, its optional kind name and its
    /// optional dump_position variable name. A research leaf uses content (the research node's name)
    /// and its optional kind name; it has no dump_position.
    std::string content;
    std::string kind;
    std::string dump_position;
    /// Only a container leaf uses these: the variable naming the container's cell, the track
    /// ("add" or "count"), the item content name, the count track's required stock (0 for add), and
    /// the tutorial id to branch to when its target cannot be read (empty: no error branch).
    std::string target;
    std::string track;
    std::string item;
    u32 count = 0;
    std::string on_error;
    /// Only a dialog leaf uses this: its preset texts, in display order (1..kMaxTutorialDialogTexts
    /// entries; each is literal text or a string-table id, localized by the app when shown).
    std::vector<std::string> texts;
    std::vector<TutorialDetector> children;
};

/// One tutorial as the designer wrote it (a "tutorials::" entry). The bundle's entry name is kept in
/// name for reports; the stable identity is id.
struct TutorialSpec {
    std::string name;
    std::string id;
    /// Required (non-empty) for every tutorial except a dialog tutorial, whose panel is its preset
    /// texts: a dialog tutorial may leave this empty.
    std::string description;
    TutorialDetector detector;
    f32 judge = 0.0f; ///< seconds to wait after the root turns true before judging; 0 = judge at once
    bool retry = false; ///< on failure, reset the current tutorial and try again
    std::string on_fail; ///< on failure, the tutorial id to jump to (mutually exclusive with retry)
};

/// The whole "tutorial::" subobject as the designer wrote it.
struct TutorialRule {
    f32 ui_x = kTutorialUiDefaultX;
    f32 ui_y = kTutorialUiDefaultY;
    std::vector<TutorialSpec> tutorials;
};

/// Parses the value of a "tutorial::" table (the table itself). Errors start with "tutorial: " and are
/// written to \p error when it is not null; returns nothing on any refusal. Field names, defaults and
/// bounds are those of docs/GAME_DESIGN.md section 1.59 and docs/MODS.md.
[[nodiscard]] std::optional<TutorialRule> read_tutorial_rule(const t2d::EcfgValue& entry,
                                                            std::string* error = nullptr);

/// One leaf as the runtime holds it: a key (press/hold/down/release, its elapsed seconds indexed by the
/// leaf's position), a build event (content, optional kind, optional variable slot), a container
/// lookup (target variable slot, track, item name and resolved item id, count for track count), a
/// research query (content name, optional kind) or a dialog page source (its preset texts, in order).
struct TutorialLeaf {
    TutorialOp op = TutorialOp::Key;
    TutorialKey key = TutorialKey::A;
    TutorialTrigger trigger = TutorialTrigger::Press;
    f32 time = 0.0f;
    std::string content;
    std::string kind;
    u32 dump_position = kNoTutorialVariable;
    u32 target = kNoTutorialVariable;
    TutorialTrack track = TutorialTrack::Add;
    std::string item;
    /// The item's ContentId (0 when the program was compiled without a registry or the item is unknown).
    u32 item_id = 0;
    u32 count = 0;
    /// The tutorial this leaf branches to when its target cannot be read (kNoTutorial: no branch).
    u32 on_error = kNoTutorial;
    /// A dialog leaf's preset texts, in display order (empty for any other leaf).
    std::vector<std::string> texts;
};

/// One node of a compiled expression: post-order (children before their parent), children as indices.
struct TutorialNode {
    TutorialOp op = TutorialOp::Key;
    TutorialPersistence persistence = TutorialPersistence::Persistent;
    TutorialKey key = TutorialKey::A;
    TutorialTrigger trigger = TutorialTrigger::Press;
    f32 time = 0.0f;
    u32 leaf = 0;
    std::vector<u32> children;
};

/// One compiled tutorial: its stable id, its description, its rules and its expression.
struct TutorialStep {
    std::string id;
    std::string description;
    f32 judge = 0.0f;
    bool retry = false;
    u32 on_fail = kNoTutorial;
    std::vector<TutorialLeaf> leaves;
    std::vector<TutorialNode> nodes;
    u32 root = 0;
};

/// The parsed definition a task block's tutorial subobject carries as its shared record.
struct TutorialProgram {
    f32 ui_x = 0.0f;
    f32 ui_y = 0.0f;
    std::vector<TutorialStep> steps;
    /// The dump_position variables of all steps, in first-seen order: slot i is TutorialData::variables[i].
    std::vector<std::string> variables;
};

/// Compiles a parsed rule into the program the tutorial component runs: leaves numbered left to right,
/// nodes in post-order (root last), on_fail resolved to a step index. \p registry resolves container
/// items to their ContentId (a null registry leaves item_id 0: the leaf never matches).
[[nodiscard]] std::shared_ptr<const TutorialProgram> build_tutorial_program(const TutorialRule& rule,
                                                                           const ContentRegistry* registry = nullptr);

/// The requirement text of \p step in \p locale: keys as "PRESS W" / "HOLD SPACE FOR 1.5s", operators
/// as and/or/only-one-of/not with nested composite children in parentheses. XOR never prints as "xor".
/// Empty for a step with no expression.
[[nodiscard]] std::string tutorial_requirement_text(const TutorialStep& step, const t2d::Locale& locale);

/// A view over a plot's tutorial state. program is the block's parsed definition (the same pointer the
/// tutorial component was built with), functions the tutorial component's active table.
class Tutorial {
public:
    Tutorial(void* data, const TutorialProgram* program,
             const runtime::content::TutorialFunctions* functions)
        : data_(data), program_(program), functions_(functions) {}

    /// False for a plot with no tutorial component (or a missing program/table): every question is
    /// answered as an empty tutorial.
    [[nodiscard]] bool valid() const {
        return data_ != nullptr && program_ != nullptr && functions_ != nullptr;
    }
    [[nodiscard]] usize count() const;
    [[nodiscard]] usize current() const;
    [[nodiscard]] bool complete() const { return current() >= count(); }
    /// The current tutorial's stable id and description; empty once all tutorials are done.
    [[nodiscard]] std::string_view id() const;
    [[nodiscard]] std::string_view description() const;
    [[nodiscard]] const TutorialProgram* program() const { return program_; }
    [[nodiscard]] u32 latched() const;
    [[nodiscard]] bool judging() const;
    [[nodiscard]] f32 judge_elapsed() const;
    /// Seconds the \p leaf's hold detector has been held (0 for a leaf that is not a hold).
    [[nodiscard]] f32 elapsed(usize leaf) const;
    /// Advances the system one frame. At most one advance/jump per call.
    [[nodiscard]] TutorialTick tick(const TutorialInput& input, f32 delta_seconds) const;
    /// Restores saved progress: current (clamped), latched (masked), judging, judge_elapsed and the
    /// hold seconds per leaf. Every variable is cleared to None as well (the TUTS reader sets the ones
    /// the save carries afterwards, by name), and the container observations are cleared (they are not
    /// saved: a track:add leaf takes a new baseline on its next look).
    void restore(usize current, u32 latched, bool judging, f32 judge_elapsed,
                 const std::vector<f32>& elapsed) const;
    /// The block's dump_position variables (same order as TutorialProgram::variables) and their values.
    [[nodiscard]] usize variable_count() const;
    [[nodiscard]] std::string_view variable_name(usize index) const;
    [[nodiscard]] TutorialValue variable(usize index) const;
    [[nodiscard]] std::optional<usize> find_variable(std::string_view name) const;
    void set_variable(usize index, TutorialValue value) const;
    /// Replaces every {name} whose variable is declared and holds a position with "(x, y)"; any other
    /// braces text is kept as written (the app calls this on the localized description).
    [[nodiscard]] std::string interpolate(std::string_view text) const;
    /// True when the current tutorial is a standalone dialog tutorial (its whole detector is one
    /// dialog leaf); false for every other tutorial and for an invalid view.
    [[nodiscard]] bool dialog() const;
    /// How many preset texts the current dialog tutorial has (0 when not a dialog).
    [[nodiscard]] usize dialog_texts() const;
    /// The \p index preset text as written (literal text or a string-table id; empty out of range or
    /// when not a dialog). The app localizes it and calls interpolate, like a description.
    [[nodiscard]] std::string_view dialog_text(usize index) const;
    /// The 0-based page the current dialog leaf is showing; equals dialog_texts() once every preset
    /// text has been shown (0 when not a dialog or invalid).
    [[nodiscard]] u32 dialog_page() const;
    /// Shows the next preset text: true when the page moved forward, false at the last page, for a
    /// non-dialog or an invalid view. A dialog leaf reads as satisfied only once every text has been
    /// shown, so the tick advances the tutorial on the frame that clicks the last page.
    [[nodiscard]] bool dialog_advance() const;
    /// Where the tutorial panel goes on screen: fractions of the screen, 0..1 (top left is 0,0).
    [[nodiscard]] f32 ui_x() const;
    [[nodiscard]] f32 ui_y() const;
    /// The current tutorial's requirement text in \p locale; empty when complete or invalid.
    [[nodiscard]] std::string requirement(const t2d::Locale& locale) const;

private:
    [[nodiscard]] const TutorialStep* step() const;
    /// The current step's dialog leaf when its whole detector is one dialog leaf, otherwise null.
    [[nodiscard]] const TutorialLeaf* dialog_leaf() const;

    void* data_ = nullptr;
    const TutorialProgram* program_ = nullptr;
    const runtime::content::TutorialFunctions* functions_ = nullptr;
};

} // namespace mine::types

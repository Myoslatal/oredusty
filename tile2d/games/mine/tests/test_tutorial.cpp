// The tutorial core: the detector expression (press/hold/down/release key leaves, and/or/xor/not
// operators, persistent versus temporary nodes), the judge delay with retry and on_fail, the
// requirement text, and the tutorial component's function table (docs/GAME_DESIGN.md section 1.59).
#include <mine/game_save.h>
#include <mine/layer_rules.h>
#include <mine/registry.h>
#include <mine/runtime/content/builtin.h>
#include <mine/runtime/content/components.h>
#include <mine/types/tile.h>
#include <mine/types/tile_definition.h>
#include <mine/types/tutorial.h>
#include <mine/types/tutorial_input.h>
#include <mine/world.h>

#include <support/test_support.h>

#include <t2d/core/ecfg.h>
#include <t2d/save/archive.h>
#include <t2d/text/locale.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace mine;
using namespace mine::types;

namespace {

using runtime::content::kMaxTutorialDepth;
using runtime::content::kMaxTutorialDetectors;
using runtime::content::TutorialData;
using runtime::content::kMaxTutorialIdBytes;
using runtime::content::kMaxTutorialLeaves;
using runtime::content::kMaxTutorialSteps;
using runtime::content::kMaxTutorialVariableNameBytes;
using runtime::content::kMaxTutorialVariables;
using runtime::content::kTutorialValueNone;
using runtime::content::kTutorialValuePosition;
using runtime::content::TutorialValue;

constexpr u32 kNone = static_cast<u32>(TutorialTick::None);
constexpr u32 kAdvanced = static_cast<u32>(TutorialTick::Advanced);
constexpr u32 kRetried = static_cast<u32>(TutorialTick::Retried);
constexpr u32 kBranched = static_cast<u32>(TutorialTick::Branched);
constexpr u32 kFailed = static_cast<u32>(TutorialTick::Failed);
constexpr u32 kReadError = static_cast<u32>(TutorialTick::ReadError);

/// Parses a document whose top level holds one "tutorial::" table and reads the rule out of it.
[[nodiscard]] std::optional<TutorialRule> read_rule(std::string_view text, std::string* error = nullptr) {
    t2d::EcfgError parse_error;
    const std::optional<t2d::EcfgDocument> document = t2d::EcfgDocument::parse(text, &parse_error);
    if (!document.has_value()) {
        if (error != nullptr) *error = parse_error.describe();
        return std::nullopt;
    }
    const t2d::EcfgValue* value = document->find("tutorial");
    if (value == nullptr) {
        if (error != nullptr) *error = "the document has no tutorial table";
        return std::nullopt;
    }
    return read_tutorial_rule(*value, error);
}

[[nodiscard]] std::shared_ptr<const TutorialProgram> compile(std::string_view text) {
    const std::optional<TutorialRule> rule = read_rule(text);
    if (!rule.has_value()) return nullptr;
    return build_tutorial_program(*rule);
}

/// One plot's tutorial state plus its compiled program: what the tests tick.
struct Session {
    std::shared_ptr<const TutorialProgram> program;
    // The Tutorial view is a handle that writes this state through the component table, so a const
    // session may still tick it (the same way a const Tile answers a mutating call through its table).
    mutable TutorialData data{};

    [[nodiscard]] Tutorial view() const {
        return Tutorial(&data, program.get(), &runtime::content::kTutorialFunctions);
    }
    [[nodiscard]] u32 tick(const TutorialInput& input, f32 delta_seconds) const {
        return static_cast<u32>(view().tick(input, delta_seconds));
    }
};

[[nodiscard]] std::optional<Session> session_of(std::string_view text) {
    std::shared_ptr<const TutorialProgram> program = compile(text);
    if (program == nullptr) return std::nullopt;
    Session session;
    session.program = std::move(program);
    return session;
}

[[nodiscard]] usize key_index(TutorialKey key) { return static_cast<usize>(static_cast<t2d::i32>(key)); }

/// One frame of keyboard state. Each frame the test makes a fresh Keys and sets what happens this frame:
/// pressing a key means it went down now (pressed and down), holding means down only, releasing means
/// released (and not down).
struct Keys {
    TutorialInput input{};

    void press(TutorialKey key) {
        const usize at = key_index(key);
        input.pressed[at] = 1;
        input.down[at] = 1;
    }
    void hold(TutorialKey key) { input.down[key_index(key)] = 1; }
    void release(TutorialKey key) { input.released[key_index(key)] = 1; }
};

[[nodiscard]] t2d::i32 key_code_from(std::string_view name) {
    const std::optional<TutorialKey> key = tutorial_key_from_name(name);
    return key.has_value() ? static_cast<t2d::i32>(*key) : -1;
}

/// What building a layer for a tutorial test needs: content entries and their definitions.
struct LayerFixture {
    ContentRegistry registry;
    ContentDefinitions definitions;

    void add_floor(std::string_view name) {
        (void)registry.register_content(ContentKind::Floor, name);
        TileDefinition definition;
        definition.kind = ContentKind::Floor;
        definition.name = std::string(name);
        definitions.add(std::move(definition));
    }
    ContentId add_warehouse(std::string_view name, usize capacity) {
        const ContentId id = registry.register_content(ContentKind::Warehouse, name);
        TileDefinition definition;
        definition.kind = ContentKind::Warehouse;
        definition.name = std::string(name);
        definition.capacity = capacity;
        definitions.add(std::move(definition));
        return id;
    }
    ContentId add_task_block(std::string_view name) {
        const ContentId id = registry.register_content(ContentKind::Structure, name);
        TileDefinition definition;
        definition.kind = ContentKind::Structure;
        definition.name = std::string(name);
        definition.tile_type = "task_block";
        definition.capacity = 100;
        definition.width = 2;
        definition.height = 1;
        definitions.add(std::move(definition));
        return id;
    }
    /// An item (a content name a container holds; the probe and the tutorial leaf only need the id).
    ContentId add_item(std::string_view name) { return registry.register_content(ContentKind::Item, name); }
    /// A plain structure: the same content name as a warehouse ("stone") can be one of these to give
    /// build events two kinds with one content name.
    ContentId add_structure(std::string_view name, i32 width = 1, i32 height = 1) {
        const ContentId id = registry.register_content(ContentKind::Structure, name);
        TileDefinition definition;
        definition.kind = ContentKind::Structure;
        definition.name = std::string(name);
        definition.width = width;
        definition.height = height;
        definitions.add(std::move(definition));
        return id;
    }
};

[[nodiscard]] PlacedContent block_at(ContentKind kind, std::string name, i32 tile_layer, i32 x, i32 y) {
    PlacedContent where;
    where.kind = kind;
    where.name = std::move(name);
    where.layer = tile_layer;
    where.anchor = GridPos{x, y};
    return where;
}

/// \p text with the first \p from replaced by \p to (unchanged when \p from is not there).
[[nodiscard]] std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const usize at = text.find(from);
    if (at == std::string::npos) return text;
    text.replace(at, from.size(), to);
    return text;
}

/// The tutorial chain the game's own map data puts on its task block (content/layers.ecfg): press B,
/// hold W for a second, then press C and = together.
const char* const kMapTutorial = R"ecfg(tutorial::
    ui::
        x:0.02
        y:0.10
    tutorials::
        press_b::
            id:"press_b"
            description:"tutorial.press_b.description"
            detector::
                op:"key"
                key:"B"
                trigger:"press"
        hold_w::
            id:"hold_w"
            description:"tutorial.hold_w.description"
            detector::
                op:"key"
                key:"W"
                trigger:"hold"
                time:1.0
        centre_and_zoom::
            id:"centre_and_zoom"
            description:"tutorial.centre_zoom.description"
            detector::
                op:"and"
                detectors::
                    centre::
                        op:"key"
                        key:"C"
                        trigger:"press"
                    zoom::
                        op:"key"
                        key:"Equal"
                        trigger:"press"
)ecfg";

/// A minimal valid single-tutorial document: the base the refusal cases mutate.
const char* const kBaseTutorial = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"key"
                key:"W"
)ecfg";

// --- key names -----------------------------------------------------------------------------------

T2D_TEST(tutorial_key_names_accept_the_usual_spellings_and_the_aliases) {
    T2D_CHECK_EQ(key_code_from("W"), static_cast<t2d::i32>(TutorialKey::W));
    T2D_CHECK_EQ(key_code_from("w"), static_cast<t2d::i32>(TutorialKey::W));
    T2D_CHECK_EQ(key_code_from("Space"), static_cast<t2d::i32>(TutorialKey::Space));
    T2D_CHECK_EQ(key_code_from("space"), static_cast<t2d::i32>(TutorialKey::Space));
    T2D_CHECK_EQ(key_code_from("LeftShift"), static_cast<t2d::i32>(TutorialKey::LeftShift));
    T2D_CHECK_EQ(key_code_from("left_shift"), static_cast<t2d::i32>(TutorialKey::LeftShift));
    T2D_CHECK_EQ(key_code_from("LEFT SHIFT"), static_cast<t2d::i32>(TutorialKey::LeftShift));
    T2D_CHECK_EQ(key_code_from("Equal"), static_cast<t2d::i32>(TutorialKey::Equal));
    T2D_CHECK_EQ(key_code_from("0"), static_cast<t2d::i32>(TutorialKey::Num0));
    T2D_CHECK_EQ(key_code_from("Num0"), static_cast<t2d::i32>(TutorialKey::Num0));
    T2D_CHECK_EQ(key_code_from("num9"), static_cast<t2d::i32>(TutorialKey::Num9));
    T2D_CHECK_EQ(key_code_from("F1"), static_cast<t2d::i32>(TutorialKey::F1));
    T2D_CHECK_EQ(key_code_from("f12"), static_cast<t2d::i32>(TutorialKey::F12));
    // The aliases the content reader knows: RETURN, ESC, DEL, LEFTCTRL, RIGHTCTRL.
    T2D_CHECK_EQ(key_code_from("return"), static_cast<t2d::i32>(TutorialKey::Enter));
    T2D_CHECK_EQ(key_code_from("esc"), static_cast<t2d::i32>(TutorialKey::Escape));
    T2D_CHECK_EQ(key_code_from("del"), static_cast<t2d::i32>(TutorialKey::Delete));
    T2D_CHECK_EQ(key_code_from("leftctrl"), static_cast<t2d::i32>(TutorialKey::LeftControl));
    T2D_CHECK_EQ(key_code_from("right-ctrl"), static_cast<t2d::i32>(TutorialKey::RightControl));
    // Names nothing knows: empty and made up are both nothing, not a fallback key.
    T2D_CHECK_EQ(key_code_from(""), -1);
    T2D_CHECK_EQ(key_code_from("NotAKey"), -1);
    T2D_CHECK_EQ(key_code_from("num"), -1);
}

T2D_TEST(tutorial_key_names_round_trip_and_match_the_engine_codes) {
    // The canonical names are the engine's key names; a name parsed back is the same key.
    for (const TutorialKey key : {TutorialKey::Space, TutorialKey::W, TutorialKey::Num0, TutorialKey::Num7,
                                  TutorialKey::LeftShift, TutorialKey::LeftControl, TutorialKey::Enter,
                                  TutorialKey::Escape, TutorialKey::Delete, TutorialKey::F1, TutorialKey::F12,
                                  TutorialKey::Equal, TutorialKey::LeftBracket, TutorialKey::Apostrophe,
                                  TutorialKey::GraveAccent, TutorialKey::RightAlt}) {
        const std::string_view name = tutorial_key_name(key);
        T2D_CHECK_MSG(!name.empty(), "key {} has no name", static_cast<t2d::i32>(key));
        const std::optional<TutorialKey> parsed = tutorial_key_from_name(name);
        T2D_REQUIRE(parsed.has_value());
        T2D_CHECK_EQ(static_cast<t2d::i32>(*parsed), static_cast<t2d::i32>(key));
    }
    T2D_CHECK_EQ(tutorial_key_name(TutorialKey::W), std::string_view("W"));
    T2D_CHECK_EQ(tutorial_key_name(TutorialKey::Space), std::string_view("Space"));
    T2D_CHECK_EQ(tutorial_key_name(TutorialKey::Num0), std::string_view("0"));
    T2D_CHECK_EQ(tutorial_key_name(TutorialKey::Num9), std::string_view("9"));
    T2D_CHECK_EQ(tutorial_key_name(TutorialKey::LeftShift), std::string_view("LeftShift"));
    T2D_CHECK_EQ(tutorial_key_name(TutorialKey::RightControl), std::string_view("RightControl"));
    T2D_CHECK_EQ(tutorial_key_name(static_cast<TutorialKey>(7)), std::string_view{});
    // The values mirror the engine's key codes: the input arrays are indexed by them directly.
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::Space), 32);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::A), 65);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::Z), 90);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::Escape), 256);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::Enter), 257);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::F1), 290);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::F12), 301);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::LeftShift), 340);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::RightAlt), 346);
    T2D_CHECK_EQ(static_cast<t2d::i32>(TutorialKey::Count), 349);
    T2D_CHECK_EQ(kTutorialKeyCodeCount, 349);
    T2D_CHECK_EQ(static_cast<usize>(kTutorialKeyCodeCount), sizeof(TutorialInput::down));
}

// --- the parser ----------------------------------------------------------------------------------

T2D_TEST(a_minimal_tutorial_rule_gets_the_defaults) {
    std::string error;
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        first::
            id:"one"
            description:"press W"
            detector::
                op:"key"
                key:"W"
)ecfg", &error);
    T2D_CHECK_MSG(rule.has_value(), "{}", error);
    T2D_REQUIRE(rule.has_value());
    T2D_CHECK_NEAR(rule->ui_x, 0.02f, 1e-6f);
    T2D_CHECK_NEAR(rule->ui_y, 0.10f, 1e-6f);
    T2D_REQUIRE(rule->tutorials.size() == 1u);
    const TutorialSpec& spec = rule->tutorials[0];
    T2D_CHECK_EQ(spec.name, std::string("first"));
    T2D_CHECK_EQ(spec.id, std::string("one"));
    T2D_CHECK_EQ(spec.description, std::string("press W"));
    T2D_CHECK_EQ(spec.judge, 0.0f);
    T2D_CHECK_FALSE(spec.retry);
    T2D_CHECK(spec.on_fail.empty());
    // A key leaf defaults to persistent and to trigger press; an operator defaults to temporary.
    T2D_CHECK(spec.detector.op == TutorialOp::Key);
    T2D_CHECK(spec.detector.persistence == TutorialPersistence::Persistent);
    T2D_CHECK(spec.detector.trigger == TutorialTrigger::Press);
    T2D_CHECK(spec.detector.key == TutorialKey::W);
    T2D_CHECK_EQ(spec.detector.time, 0.0f);
    T2D_CHECK(spec.detector.children.empty());

    // A detector with no mode under an operator: temporary unless the file says persistent.
    const std::optional<TutorialRule> and_rule = read_rule(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"or"
                        detectors::
                            x::
                                op:"key"
                                key:"B"
                            y::
                                op:"key"
                                key:"C"
)ecfg");
    T2D_REQUIRE(and_rule.has_value());
    const TutorialDetector& root = and_rule->tutorials[0].detector;
    T2D_CHECK(root.op == TutorialOp::And);
    T2D_CHECK(root.persistence == TutorialPersistence::Temporary);
    T2D_CHECK(root.children[0].op == TutorialOp::Key);
    T2D_CHECK(root.children[0].persistence == TutorialPersistence::Persistent);
    T2D_CHECK(root.children[1].op == TutorialOp::Or);
    T2D_CHECK(root.children[1].persistence == TutorialPersistence::Temporary);
    T2D_CHECK(root.children[1].children[0].persistence == TutorialPersistence::Persistent);
}

T2D_TEST(a_full_tutorial_rule_keeps_ui_nesting_modes_and_rules) {
    std::string error;
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    ui::
        x:0.25
        y:0.5
    tutorials::
        warmup::
            id:"warmup"
            description:"press W"
            judge:1.5
            retry:true
            detector::
                op:"and"
                detectors::
                    a::
                        op:"key"
                        key:"W"
                    b::
                        op:"key"
                        mode:"temporary"
                        key:"Space"
                        trigger:"hold"
                        time:2.5
        branch::
            id:"branch"
            description:"not A or release B"
            on_fail:"warmup"
            detector::
                op:"or"
                mode:"persistent"
                detectors::
                    a::
                        op:"not"
                        detectors::
                            x::
                                op:"key"
                                key:"A"
                                trigger:"down"
                    b::
                        op:"xor"
                        detectors::
                            left::
                                op:"key"
                                key:"B"
                                mode:"temporary"
                                trigger:"release"
                            right::
                                op:"key"
                                key:"C"
)ecfg", &error);
    T2D_CHECK_MSG(rule.has_value(), "{}", error);
    T2D_REQUIRE(rule.has_value());
    T2D_CHECK_NEAR(rule->ui_x, 0.25f, 1e-6f);
    T2D_CHECK_NEAR(rule->ui_y, 0.5f, 1e-6f);
    T2D_REQUIRE(rule->tutorials.size() == 2u);

    const TutorialSpec& warmup = rule->tutorials[0];
    T2D_CHECK_EQ(warmup.name, std::string("warmup"));
    T2D_CHECK_EQ(warmup.id, std::string("warmup"));
    T2D_CHECK_EQ(warmup.description, std::string("press W"));
    T2D_CHECK_EQ(warmup.judge, 1.5f);
    T2D_CHECK(warmup.retry);
    T2D_CHECK(warmup.on_fail.empty());
    T2D_CHECK(warmup.detector.op == TutorialOp::And);
    T2D_CHECK(warmup.detector.persistence == TutorialPersistence::Temporary);
    T2D_REQUIRE(warmup.detector.children.size() == 2u);
    const TutorialDetector& first = warmup.detector.children[0];
    T2D_CHECK(first.op == TutorialOp::Key);
    T2D_CHECK(first.persistence == TutorialPersistence::Persistent);
    T2D_CHECK(first.trigger == TutorialTrigger::Press);
    T2D_CHECK(first.key == TutorialKey::W);
    const TutorialDetector& second = warmup.detector.children[1];
    T2D_CHECK(second.op == TutorialOp::Key);
    T2D_CHECK(second.persistence == TutorialPersistence::Temporary);
    T2D_CHECK(second.trigger == TutorialTrigger::Hold);
    T2D_CHECK(second.key == TutorialKey::Space);
    T2D_CHECK_EQ(second.time, 2.5f);

    const TutorialSpec& branch = rule->tutorials[1];
    T2D_CHECK_EQ(branch.name, std::string("branch"));
    T2D_CHECK_EQ(branch.id, std::string("branch"));
    T2D_CHECK_EQ(branch.description, std::string("not A or release B"));
    T2D_CHECK_EQ(branch.judge, 0.0f);
    T2D_CHECK_FALSE(branch.retry);
    T2D_CHECK_EQ(branch.on_fail, std::string("warmup"));
    T2D_CHECK(branch.detector.op == TutorialOp::Or);
    T2D_CHECK(branch.detector.persistence == TutorialPersistence::Persistent);
    T2D_REQUIRE(branch.detector.children.size() == 2u);
    const TutorialDetector& negated = branch.detector.children[0];
    T2D_CHECK(negated.op == TutorialOp::Not);
    T2D_CHECK(negated.persistence == TutorialPersistence::Temporary);
    T2D_REQUIRE(negated.children.size() == 1u);
    T2D_CHECK(negated.children[0].op == TutorialOp::Key);
    T2D_CHECK(negated.children[0].key == TutorialKey::A);
    T2D_CHECK(negated.children[0].trigger == TutorialTrigger::Down);
    T2D_CHECK(negated.children[0].persistence == TutorialPersistence::Persistent);
    const TutorialDetector& only_one = branch.detector.children[1];
    T2D_CHECK(only_one.op == TutorialOp::Xor);
    T2D_CHECK(only_one.persistence == TutorialPersistence::Temporary);
    T2D_REQUIRE(only_one.children.size() == 2u);
    T2D_CHECK(only_one.children[0].key == TutorialKey::B);
    T2D_CHECK(only_one.children[0].persistence == TutorialPersistence::Temporary);
    T2D_CHECK(only_one.children[0].trigger == TutorialTrigger::Release);
    T2D_CHECK(only_one.children[1].key == TutorialKey::C);
    T2D_CHECK(only_one.children[1].persistence == TutorialPersistence::Persistent);
}

/// One refusal case: a name for the message, the document text and the substring the error must carry.
struct RefusalCase {
    const char* name;
    std::string text;
    const char* needle;
};

T2D_TEST(the_tutorial_rule_refuses_every_bad_field_with_a_reason) {
    const std::string base = kBaseTutorial;
    // Two tutorials: one retry branch and one on_fail branch.
    const std::string two = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"key"
                key:"W"
        two::
            id:"two"
            description:"d2"
            detector::
                op:"key"
                key:"E"
)ecfg";
    const RefusalCase cases[] = {
        // The block itself, and ui.
        {"nontable", "tutorial:\"junk\"", "must be a table"},
        {"topunknown", replaced(base, "    tutorials::", "    extra:1\n    tutorials::"), "unknown field 'extra'"},
        {"uinontable", replaced(base, "    tutorials::", "    ui:\"x\"\n    tutorials::"), "ui must be a table"},
        {"uiunknown", replaced(base, "    tutorials::", "    ui::\n        z:0.1\n    tutorials::"), "unknown field 'z' in ui"},
        {"uixlo", replaced(base, "    tutorials::", "    ui::\n        x:-0.1\n    tutorials::"), "ui x must be between 0 and 1"},
        {"uixhi", replaced(base, "    tutorials::", "    ui::\n        x:1.5\n    tutorials::"), "ui x must be between 0 and 1"},
        {"uixstring", replaced(base, "    tutorials::", "    ui::\n        x:\"left\"\n    tutorials::"), "ui x must be a number"},
        {"uiyhi", replaced(base, "    tutorials::", "    ui::\n        y:2\n    tutorials::"), "ui y must be between 0 and 1"},
        // tutorials: missing, empty, not a table, and the entry itself.
        {"tutorialsmissing", "tutorial::\n    ui::\n        x:0.1\n", "tutorials is required"},
        {"tutorialsempty", "tutorial::\n    tutorials::\n", "needs at least one tutorial"},
        {"tutorialsnotable", "tutorial::\n    tutorials:\"x\"\n", "tutorials must be a table"},
        {"entrynotable", replaced(base, "        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"key\"\n                key:\"W\"", "        one:\"junk\""), "tutorial 'one' must be a table"},
        // id, description, detector.
        {"missingid", replaced(base, "            id:\"one\"\n", ""), "tutorial 'one' needs id"},
        {"emptyid", replaced(base, "id:\"one\"", "id:\"\""), "has an empty id"},
        {"duplicateid", replaced(two, "id:\"two\"", "id:\"one\""), "id 'one' is used twice"},
        {"missingdescription", replaced(base, "            description:\"d\"\n", ""), "tutorial 'one' needs description"},
        {"emptydescription", replaced(base, "description:\"d\"", "description:\"\""), "description must not be empty"},
        {"descriptionnotstring", replaced(base, "description:\"d\"", "description:3"), "description must be a string"},
        {"missingdetector", replaced(base, "\n            detector::\n                op:\"key\"\n                key:\"W\"", ""), "tutorial 'one' needs a detector"},
        {"detectornontable", replaced(base, "            detector::\n                op:\"key\"\n                key:\"W\"", "            detector:\"x\""), "detector must be a table"},
        {"unknownentryfield", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            foo:1\n"), "unknown field 'foo' in tutorial 'one'"},
        // The detector syntax: op, mode, trigger.
        {"missingop", replaced(base, "                op:\"key\"\n                key:\"W\"", "                key:\"W\""), "a detector needs op"},
        {"opnotstring", replaced(base, "                op:\"key\"", "                op:3"), "op must be a string"},
        {"unknownop", replaced(base, "op:\"key\"", "op:\"nand\""), "unknown op 'nand'"},
        {"unknownmode", replaced(base, "                op:\"key\"", "                op:\"key\"\n                mode:\"sticky\""), "unknown mode 'sticky'"},
        {"modenotstring", replaced(base, "                op:\"key\"", "                op:\"key\"\n                mode:1"), "mode must be a string"},
        {"unknowntrigger", replaced(base, "                key:\"W\"", "                key:\"W\"\n                trigger:\"tap\""), "unknown trigger 'tap'"},
        // key leaves: key, trigger, time.
        {"keymissing", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"key\""), "a key detector needs key"},
        {"keynotstring", replaced(base, "key:\"W\"", "key:5"), "key must be a string"},
        {"unknownkey", replaced(base, "key:\"W\"", "key:\"NotAKey\""), "unknown key 'NotAKey'"},
        {"holdmissingtime", replaced(base, "                key:\"W\"", "                key:\"W\"\n                trigger:\"hold\""), "a hold detector needs time"},
        {"holdzerotime", replaced(base, "                key:\"W\"", "                key:\"W\"\n                trigger:\"hold\"\n                time:0"), "time must be greater than zero"},
        {"holdnegativetime", replaced(base, "                key:\"W\"", "                key:\"W\"\n                trigger:\"hold\"\n                time:-1"), "time must be greater than zero"},
        {"timeonpress", replaced(base, "                key:\"W\"", "                key:\"W\"\n                time:1"), "time is only allowed with trigger hold"},
        {"keywithdetectors", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"key\"\n                key:\"W\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\""), "field 'detectors' is not allowed in a 'key' detector"},
        // operators: detectors, child counts, allowed fields, child tables.
        {"andwithoutdetectors", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"and\""), "a 'and' detector needs detectors"},
        {"detectorsnontable", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"and\"\n                detectors:\"x\""), "detectors must be a table"},
        {"andnotenough", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"and\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\""), "'and' needs at least two detectors"},
        {"ornotenough", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"or\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\""), "'or' needs at least two detectors"},
        {"xornotenough", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"xor\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\""), "'xor' needs at least two detectors"},
        {"notnotone", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"not\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n                    b::\n                        op:\"key\"\n                        key:\"B\""), "'not' needs exactly one detector"},
        {"notempty", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"not\"\n                detectors::"), "'not' needs exactly one detector"},
        {"andwithkey", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"and\"\n                key:\"W\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n                    b::\n                        op:\"key\"\n                        key:\"B\""), "field 'key' is not allowed in a 'and' detector"},
        {"childnotable", replaced(base, "                op:\"key\"\n                key:\"W\"", "                op:\"and\"\n                detectors::\n                    a:\"junk\"\n                    b::\n                        op:\"key\"\n                        key:\"B\""), "a detector must be a table"},
        // judge, retry, on_fail.
        {"judgenotnumber", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            judge:\"x\"\n"), "judge must be a number"},
        {"judgenegative", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            judge:-0.5\n"), "judge must not be negative"},
        {"retrynotbool", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            retry:1\n"), "retry must be true or false"},
        {"onfailnotstring", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            on_fail:3\n"), "on_fail must be a string"},
        {"onfailempty", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            on_fail:\"\"\n"), "on_fail must not be empty"},
        {"retryandonfail", replaced(two, "            description:\"d\"\n", "            description:\"d\"\n            retry:true\n            on_fail:\"two\"\n"), "retry and on_fail cannot both be set"},
        {"onfailmissing", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            on_fail:\"ghost\"\n"), "does not name a tutorial"},
        {"onfailself", replaced(base, "            description:\"d\"\n", "            description:\"d\"\n            on_fail:\"one\"\n"), "must name another tutorial"},
    };
    for (const RefusalCase& test_case : cases) {
        std::string error;
        T2D_CHECK_MSG(!read_rule(test_case.text, &error).has_value(), "{}. was accepted", test_case.name);
        T2D_CHECK_MSG(error.find(test_case.needle) != std::string::npos, "{}: expected '{}' in '{}'",
                      test_case.name, test_case.needle, error);
        T2D_CHECK_MSG(error.rfind("tutorial: ", 0) == 0, "{}: error has no prefix: '{}'", test_case.name,
                      error);
    }
}

T2D_TEST(the_tutorial_rule_refuses_bad_ids_and_the_size_limits) {
    // A long id: over kMaxTutorialIdBytes bytes is refused, the limit is named.
    {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"";
        text += std::string(kMaxTutorialIdBytes + 1u, 'x');
        text += "\"\n            description:\"d\"\n            detector::\n                op:\"key\"\n                key:\"W\"\n";
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("128") != std::string::npos, "{}", error);
    }
    // Too many tutorials: the 17th is one over kMaxTutorialSteps.
    {
        std::string text = "tutorial::\n    tutorials::\n";
        for (u32 index = 0; index < kMaxTutorialSteps + 1u; ++index) {
            text += std::format("        t{}::\n            id:\"t{}\"\n            description:\"d\"\n            detector::\n                op:\"key\"\n                key:\"W\"\n",
                                index, index);
        }
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("at most 16 tutorials") != std::string::npos, "{}", error);
    }
    // More nodes than the expression may hold: eight 'not' children over eight leaves is 17 nodes.
    {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"and\"\n                detectors::\n";
        for (u32 index = 0; index < kMaxTutorialLeaves; ++index) {
            text += std::format("                    c{}::\n                        op:\"not\"\n                        detectors::\n                            leaf{}::\n                                op:\"key\"\n                                key:\"W\"\n",
                                index, index);
        }
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("at most 16 nodes") != std::string::npos, "{}", error);
    }
    // More leaves than the expression may hold: nine key children of one 'and'.
    {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"and\"\n                detectors::\n";
        for (u32 index = 0; index < kMaxTutorialLeaves + 1u; ++index) {
            text += std::format("                    c{}::\n                        op:\"key\"\n                        key:\"W\"\n",
                                index);
        }
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("at most 8 leaves") != std::string::npos, "{}", error);
    }
    // Nesting past the depth limit: eight 'not' nodes over a leaf is nine levels.
    {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n";
        std::string pad = "                ";
        for (u32 level = 0; level < kMaxTutorialDepth; ++level) {
            text += pad + "op:\"not\"\n";
            text += pad + "detectors::\n";
            text += pad + "    a::\n";
            pad += "        ";
        }
        text += pad + "op:\"key\"\n";
        text += pad + "key:\"W\"\n";
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("nest deeper than 8 levels") != std::string::npos, "{}", error);
    }
}

T2D_TEST(non_finite_numbers_never_reach_the_rule_reader) {
    // The .ecfg reader refuses nan/inf itself, so a content file cannot even spell a non-finite ui
    // coordinate, judge delay or hold time (docs/GAME_DESIGN.md section 1.59).
    const char* const nan_cases[] = {
        R"ecfg(tutorial::
    ui::
        x:nan
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"key"
                key:"W"
)ecfg",
        R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:nan
            detector::
                op:"key"
                key:"W"
)ecfg",
        R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"key"
                key:"W"
                trigger:"hold"
                time:nan
)ecfg",
    };
    for (const char* text : nan_cases) {
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("not a number") != std::string::npos, "{}", error);
    }
}

// --- the running system --------------------------------------------------------------------------

T2D_TEST(a_press_detector_advances_once_and_the_completed_tutorial_ignores_later_ticks) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press W"
            detector::
                op:"key"
                key:"W"
)ecfg");
    T2D_REQUIRE(session.has_value());
    Keys keys;
    keys.press(TutorialKey::W);
    T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
    const Tutorial view = session->view();
    T2D_CHECK(view.valid());
    T2D_CHECK(view.complete());
    T2D_CHECK_EQ(view.count(), 1u);
    T2D_CHECK_EQ(view.current(), 1u);
    T2D_CHECK(view.id().empty());
    T2D_CHECK(view.description().empty());
    T2D_CHECK_EQ(view.latched(), 0u);
    T2D_CHECK_FALSE(view.judging());
    T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
    T2D_CHECK_EQ(view.elapsed(0), 0.0f);
    // The completed tutorial does not run again, however many frames come.
    T2D_CHECK_EQ(session->tick(keys.input, 1.0f), kNone);
    T2D_CHECK_EQ(view.current(), 1u);
    T2D_CHECK(view.complete());
    // A view with no data or no program answers the empty tutorial rather than crashing.
    Tutorial missing(nullptr, session->program.get(), &runtime::content::kTutorialFunctions);
    T2D_CHECK_FALSE(missing.valid());
    T2D_CHECK_EQ(missing.count(), 0u);
    T2D_CHECK_EQ(missing.current(), 0u);
    T2D_CHECK(missing.complete());
    T2D_CHECK_EQ(static_cast<u32>(missing.tick(keys.input, 1.0f)), kNone);
    T2D_CHECK_EQ(Tutorial(&session->data, nullptr, &runtime::content::kTutorialFunctions).count(), 0u);
}

T2D_TEST(persistent_and_waits_for_every_leaf_and_temporary_and_needs_them_at_once) {
    // Persistent leaves: pressing A in one frame latches it; B later still completes the AND.
    const std::optional<Session> persistent = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"both"
            detector::
                op:"and"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(persistent.has_value());
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(persistent->tick(keys.input, 0.016f), kNone);
        const Tutorial view = persistent->view();
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_EQ(view.latched(), 1u); // leaf A is node 0: latched, B is not
    }
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(persistent->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(persistent->view().complete());
    }

    // Temporary leaves: each frame only sees this frame's keys; both pressed in one frame completes.
    const std::optional<Session> temporary = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"both now"
            detector::
                op:"and"
                detectors::
                    a::
                        op:"key"
                        mode:"temporary"
                        key:"A"
                    b::
                        op:"key"
                        mode:"temporary"
                        key:"B"
)ecfg");
    T2D_REQUIRE(temporary.has_value());
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(temporary->tick(keys.input, 0.016f), kNone);
    }
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(temporary->tick(keys.input, 0.016f), kNone);
    }
    {
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(temporary->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(temporary->view().complete());
        T2D_CHECK_EQ(temporary->view().latched(), 0u); // nothing persistent latched
    }
}

T2D_TEST(a_hold_detector_counts_down_time_and_releasing_resets_it) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"hold Space"
            detector::
                op:"key"
                key:"Space"
                trigger:"hold"
                time:1.0
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    {
        Keys keys;
        keys.hold(TutorialKey::Space);
        T2D_CHECK_EQ(session->tick(keys.input, 0.4f), kNone);
        T2D_CHECK_NEAR(view.elapsed(0), 0.4f, 1e-5f);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::Space);
        T2D_CHECK_EQ(session->tick(keys.input, 0.4f), kNone);
        T2D_CHECK_NEAR(view.elapsed(0), 0.8f, 1e-5f);
    }
    // Letting go resets the hold: a later hold has to last the whole time again.
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 0.5f), kNone);
        T2D_CHECK_EQ(view.elapsed(0), 0.0f);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::Space);
        T2D_CHECK_EQ(session->tick(keys.input, 0.4f), kNone);
        T2D_CHECK_NEAR(view.elapsed(0), 0.4f, 1e-5f);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::Space);
        T2D_CHECK_EQ(session->tick(keys.input, 0.4f), kNone);
        T2D_CHECK_NEAR(view.elapsed(0), 0.8f, 1e-5f);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::Space);
        T2D_CHECK_EQ(session->tick(keys.input, 0.3f), kAdvanced);
        T2D_CHECK(view.complete());
        T2D_CHECK_EQ(view.elapsed(0), 0.0f);
    }
}

T2D_TEST(down_and_release_detectors_watch_the_frame_they_occur_in) {
    const std::optional<Session> down = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"hold A"
            detector::
                op:"key"
                key:"A"
                trigger:"down"
)ecfg");
    T2D_REQUIRE(down.has_value());
    {
        Keys keys;
        T2D_CHECK_EQ(down->tick(keys.input, 0.016f), kNone);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::A);
        T2D_CHECK_EQ(down->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(down->view().complete());
    }

    const std::optional<Session> release = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"let go of Enter"
            detector::
                op:"key"
                key:"Enter"
                trigger:"release"
)ecfg");
    T2D_REQUIRE(release.has_value());
    {
        Keys keys;
        keys.press(TutorialKey::Enter);
        T2D_CHECK_EQ(release->tick(keys.input, 0.016f), kNone); // pressing is not releasing
    }
    {
        Keys keys;
        keys.release(TutorialKey::Enter);
        T2D_CHECK_EQ(release->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(release->view().complete());
    }
}

T2D_TEST(or_and_xor_take_any_and_exactly_one_of_their_children) {
    // OR: any one child is enough.
    const char* const or_text = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"one of two"
            detector::
                op:"or"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg";
    {
        const std::optional<Session> session = session_of(or_text);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
    }
    {
        const std::optional<Session> session = session_of(or_text);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
    }

    // XOR with two children: exactly one key true. A alone succeeds at once.
    const char* const xor_two = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"only one"
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg";
    {
        const std::optional<Session> session = session_of(xor_two);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(session->view().complete());
    }
    {
        const std::optional<Session> session = session_of(xor_two);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B); // both in one frame: two of them are true, so NOT only one
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kNone);
        T2D_CHECK_EQ(session->view().current(), 0u);
        T2D_CHECK_EQ(session->view().latched(), 3u); // both leaves latched, neither succeeds
    }

    // XOR with three children: exactly one, not parity. One true succeeds; two or three do not.
    const char* const xor_three = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"only one of three"
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
                    c::
                        op:"key"
                        key:"C"
)ecfg";
    {
        const std::optional<Session> session = session_of(xor_three);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
    }
    {
        const std::optional<Session> session = session_of(xor_three);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kNone); // two true: not only one
        Keys third;
        third.press(TutorialKey::C);
        T2D_CHECK_EQ(session->tick(third.input, 0.016f), kNone); // three true: still not only one
        T2D_CHECK_EQ(session->view().current(), 0u);
        T2D_CHECK_EQ(session->view().latched(), 7u);
    }
}

T2D_TEST(not_and_nested_expressions_follow_their_children) {
    // AND(NOT A, B): B pressed while A has never been pressed succeeds; pressing A first spoils it.
    const char* const not_text = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"not A while B"
            detector::
                op:"and"
                detectors::
                    a::
                        op:"not"
                        detectors::
                            x::
                                op:"key"
                                key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg";
    {
        const std::optional<Session> session = session_of(not_text);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(session->view().complete());
    }
    {
        const std::optional<Session> session = session_of(not_text);
        T2D_REQUIRE(session.has_value());
        Keys first;
        first.press(TutorialKey::A);
        T2D_CHECK_EQ(session->tick(first.input, 0.016f), kNone);
        Keys second;
        second.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(second.input, 0.016f), kNone); // A latched: NOT A is false
        T2D_CHECK_EQ(session->view().current(), 0u);
    }
    {
        const std::optional<Session> session = session_of(not_text);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kNone);
    }

    // AND(W, OR(A, B)): the nested OR is recomputed from its latched children every frame.
    const char* const nested_text = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"W and one of A or B"
            detector::
                op:"and"
                detectors::
                    w::
                        op:"key"
                        key:"W"
                    rest::
                        op:"or"
                        detectors::
                            a::
                                op:"key"
                                key:"A"
                            b::
                                op:"key"
                                key:"B"
)ecfg";
    {
        const std::optional<Session> session = session_of(nested_text);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::W);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kNone); // W alone: the OR is false
        Keys second;
        second.press(TutorialKey::A);
        T2D_CHECK_EQ(session->tick(second.input, 0.016f), kAdvanced);
        T2D_CHECK(session->view().complete());
    }
    {
        const std::optional<Session> session = session_of(nested_text);
        T2D_REQUIRE(session.has_value());
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kNone); // OR true, AND waits for W
        Keys second;
        second.press(TutorialKey::W);
        T2D_CHECK_EQ(session->tick(second.input, 0.016f), kAdvanced);
    }
}

T2D_TEST(temporary_leaves_under_a_persistent_operator_latch_after_one_true_frame) {
    // The 'and' operator is persistent, its leaves are temporary: both pressed in one frame latches
    // the operator, and it stays true after the keys come up. The judge delay is what shows it -
    // without the latch the root would go false before the delay expires and the tutorial would fail.
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"both at once"
            judge:0.5
            detector::
                op:"and"
                mode:"persistent"
                detectors::
                    a::
                        op:"key"
                        mode:"temporary"
                        key:"A"
                    b::
                        op:"key"
                        mode:"temporary"
                        key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    const auto both = [] {
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B);
        return keys;
    };
    {
        const Keys keys = both();
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone); // root true: the judge starts
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f); // the frame the root turned true does not count
        T2D_CHECK_EQ(view.latched(), 4u); // node 2, the 'and', latched
    }
    {
        Keys keys; // the keys are up now; the temporary leaves are false
        T2D_CHECK_EQ(session->tick(keys.input, 0.3f), kNone);
        T2D_CHECK_NEAR(view.judge_elapsed(), 0.3f, 1e-6f);
        T2D_CHECK_EQ(view.latched(), 4u);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 0.3f), kAdvanced);
        T2D_CHECK(view.complete());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(view.latched(), 0u);
    }
}

T2D_TEST(judge_waits_after_the_root_turns_true_and_can_confirm_or_fail) {
    // A persistent leaf: the root stays true while the judge counts down, so the delay confirms it.
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press W"
            judge:0.5
            detector::
                op:"key"
                key:"W"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    {
        Keys keys;
        keys.press(TutorialKey::W);
        T2D_CHECK_EQ(session->tick(keys.input, 0.2f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(view.current(), 0u);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 0.4f), kNone);
        T2D_CHECK_NEAR(view.judge_elapsed(), 0.4f, 1e-6f);
        T2D_CHECK_EQ(view.current(), 0u);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 0.11f), kAdvanced);
        T2D_CHECK(view.complete());
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
    }

    // A temporary leaf: releasing W before the delay ends makes the root false at the judge time, so
    // the tutorial fails (nothing says retry or where to go).
    const std::optional<Session> temporary = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press W now"
            judge:0.5
            detector::
                op:"key"
                mode:"temporary"
                key:"W"
)ecfg");
    T2D_REQUIRE(temporary.has_value());
    const Tutorial temporary_view = temporary->view();
    {
        Keys keys;
        keys.press(TutorialKey::W);
        T2D_CHECK_EQ(temporary->tick(keys.input, 0.1f), kNone);
        T2D_CHECK(temporary_view.judging());
    }
    {
        Keys keys; // W is up: the temporary root is false again
        T2D_CHECK_EQ(temporary->tick(keys.input, 0.2f), kNone);
        T2D_CHECK_NEAR(temporary_view.judge_elapsed(), 0.2f, 1e-6f);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(temporary->tick(keys.input, 0.4f), kFailed);
        T2D_CHECK_FALSE(temporary_view.judging());
        T2D_CHECK_EQ(temporary_view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(temporary_view.current(), 0u);
        T2D_CHECK_EQ(temporary_view.latched(), 0u);
    }
    {
        Keys keys; // no retry and no on_fail: the state is kept and the tutorial does not advance
        T2D_CHECK_EQ(temporary->tick(keys.input, 1.0f), kNone);
        T2D_CHECK_EQ(temporary_view.current(), 0u);
    }
}

T2D_TEST(a_failure_without_retry_or_on_fail_clears_judging_keeps_latches_and_sticks) {
    // XOR of two persistent leaves: press A, press B inside the delay, root true -> false at the
    // judge time. With neither retry nor on_fail the tutorial returns Failed and stays where it is.
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"only one"
            judge:0.5
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(view.latched(), 1u);
    }
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.2f), kNone);
        T2D_CHECK_NEAR(view.judge_elapsed(), 0.2f, 1e-6f);
        T2D_CHECK_EQ(view.latched(), 3u);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 0.3f), kFailed);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_EQ(view.latched(), 3u); // kept: the designer chose no retry and no branch
    }
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 1.0f), kNone);
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_EQ(view.latched(), 3u);
        T2D_CHECK_FALSE(view.complete());
    }
}

T2D_TEST(retry_resets_the_current_tutorial_and_on_fail_branches_to_another) {
    // retry: the same tutorial starts over with nothing latched.
    const std::optional<Session> retried = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"only one"
            judge:0.5
            retry:true
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(retried.has_value());
    const Tutorial retried_view = retried->view();
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(retried->tick(keys.input, 0.1f), kNone);
    }
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(retried->tick(keys.input, 0.2f), kNone);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(retried->tick(keys.input, 0.4f), kRetried);
        T2D_CHECK_EQ(retried_view.current(), 0u);
        T2D_CHECK_EQ(retried_view.latched(), 0u);
        T2D_CHECK_FALSE(retried_view.judging());
        T2D_CHECK_EQ(retried_view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(retried_view.elapsed(0), 0.0f);
    }
    {
        Keys keys; // one key again, alone this time: it can succeed from zero
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(retried->tick(keys.input, 0.1f), kNone);
        T2D_CHECK(retried_view.judging());
    }
    {
        Keys keys;
        T2D_CHECK_EQ(retried->tick(keys.input, 0.6f), kAdvanced);
        T2D_CHECK(retried_view.complete());
    }

    // on_fail: the failure jumps to another tutorial, whose state starts clean and can be finished.
    const std::optional<Session> branched = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"only one"
            judge:0.5
            on_fail:"two"
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
        two::
            id:"two"
            description:"press C"
            detector::
                op:"key"
                key:"C"
)ecfg");
    T2D_REQUIRE(branched.has_value());
    const Tutorial branched_view = branched->view();
    T2D_CHECK_EQ(branched_view.id(), std::string_view("one"));
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(branched->tick(keys.input, 0.1f), kNone);
    }
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(branched->tick(keys.input, 0.2f), kNone);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(branched->tick(keys.input, 0.4f), kBranched);
        T2D_CHECK_EQ(branched_view.current(), 1u);
        T2D_CHECK_EQ(branched_view.id(), std::string_view("two"));
        T2D_CHECK_EQ(branched_view.latched(), 0u);
        T2D_CHECK_FALSE(branched_view.judging());
        T2D_CHECK_EQ(branched_view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(branched_view.elapsed(0), 0.0f);
        T2D_CHECK_FALSE(branched_view.complete());
    }
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(branched->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(branched_view.complete());
    }
}

T2D_TEST(a_tutorial_advance_resets_the_state_and_the_next_one_starts_next_tick) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press A"
            detector::
                op:"key"
                key:"A"
        two::
            id:"two"
            description:"press B"
            detector::
                op:"key"
                key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    {
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B); // also pressed now: the second tutorial must NOT see it this tick
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_EQ(view.id(), std::string_view("two"));
        T2D_CHECK_FALSE(view.complete());
        T2D_CHECK_EQ(view.latched(), 0u);
        T2D_CHECK_EQ(view.elapsed(0), 0.0f);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
    }
    {
        Keys keys; // B pressed again, in its own frame: now the second tutorial advances
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
        T2D_CHECK(view.complete());
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK(view.id().empty());
    }
    {
        Keys keys;
        T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kNone);
    }
}

T2D_TEST(restore_clamps_saved_progress_to_the_current_tutorial) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press A"
            detector::
                op:"key"
                key:"A"
        two::
            id:"two"
            description:"press B"
            detector::
                op:"key"
                key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    view.restore(1, 0xFFu, true, 3.0f, {0.5f, -2.0f, 9.0f});
    T2D_CHECK_EQ(view.current(), 1u);
    T2D_CHECK_EQ(view.latched(), 1u); // masked to the one node the second tutorial has
    T2D_CHECK(view.judging());
    T2D_CHECK_NEAR(view.judge_elapsed(), 3.0f, 1e-6f);
    T2D_CHECK_NEAR(view.elapsed(0), 0.5f, 1e-6f);
    T2D_CHECK_EQ(view.elapsed(1), 0.0f);
    T2D_CHECK_EQ(view.elapsed(7), 0.0f);
    // current past the last tutorial clamps to count; nothing of the old state leaks.
    view.restore(9, 0xFFu, true, -1.0f, {0.5f});
    T2D_CHECK_EQ(view.current(), 2u);
    T2D_CHECK(view.complete());
    T2D_CHECK_EQ(view.latched(), 0u);
    T2D_CHECK_FALSE(view.judging());
    T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
    T2D_CHECK_EQ(view.elapsed(0), 0.0f);
}

// --- the requirement text ------------------------------------------------------------------------

[[nodiscard]] std::optional<t2d::Locale> load_ui_locale() {
    const std::string path = std::string(T2D_SOURCE_DIR) + "/assets/text/ui.ecfg";
    t2d::EcfgError error;
    const std::optional<t2d::EcfgDocument> document = t2d::EcfgDocument::load(path, &error);
    if (!document.has_value()) return std::nullopt;
    return t2d::Locale::from_ecfg(*document);
}

T2D_TEST(the_requirement_text_says_what_the_detector_asks_for_in_every_language) {
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        press::
            id:"press"
            description:"d"
            detector::
                op:"key"
                key:"W"
        hold::
            id:"hold"
            description:"d"
            detector::
                op:"key"
                key:"Space"
                trigger:"hold"
                time:1.5
        down::
            id:"down"
            description:"d"
            detector::
                op:"key"
                key:"LeftShift"
                trigger:"down"
        release::
            id:"release"
            description:"d"
            detector::
                op:"key"
                key:"Enter"
                trigger:"release"
        digit::
            id:"digit"
            description:"d"
            detector::
                op:"key"
                key:"Num0"
        or_two::
            id:"or_two"
            description:"d"
            detector::
                op:"or"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
        and_three::
            id:"and_three"
            description:"d"
            detector::
                op:"and"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
                    c::
                        op:"key"
                        key:"C"
        none::
            id:"none"
            description:"d"
            detector::
                op:"not"
                detectors::
                    a::
                        op:"key"
                        key:"A"
        only_two::
            id:"only_two"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
        only_three::
            id:"only_three"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
                    c::
                        op:"key"
                        key:"C"
        nested::
            id:"nested"
            description:"d"
            detector::
                op:"and"
                detectors::
                    w::
                        op:"key"
                        key:"W"
                    rest::
                        op:"or"
                        detectors::
                            a::
                                op:"key"
                                key:"A"
                            b::
                                op:"key"
                                key:"B"
        nested_only::
            id:"nested_only"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    both::
                        op:"and"
                        detectors::
                            a::
                                op:"key"
                                key:"A"
                            b::
                                op:"key"
                                key:"B"
                    c::
                        op:"key"
                        key:"C"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialProgram& program = *session->program;
    T2D_REQUIRE(program.steps.size() == 12u);

    // No language may ever print a detector as "xor": the requirement says what to do.
    for (const t2d::Language language :
         {t2d::Language::English, t2d::Language::SimplifiedChinese, t2d::Language::TraditionalChinese}) {
        locale.set_language(language);
        for (const TutorialStep& step : program.steps) {
            const std::string text = tutorial_requirement_text(step, locale);
            T2D_CHECK_MSG(!text.empty(), "{} has no requirement text", step.id);
            T2D_CHECK_MSG(text.find("XOR") == std::string::npos && text.find("xor") == std::string::npos &&
                              text.find("异或") == std::string::npos && text.find("異或") == std::string::npos,
                          "{} says xor: '{}'", step.id, text);
        }
    }

    const auto text_of = [&](usize index) { return tutorial_requirement_text(program.steps[index], locale); };
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(text_of(0), std::string("PRESS W"));
    T2D_CHECK_EQ(text_of(1), std::string("HOLD Space FOR 1.5s"));
    T2D_CHECK_EQ(text_of(2), std::string("HOLD LeftShift"));
    T2D_CHECK_EQ(text_of(3), std::string("RELEASE Enter"));
    T2D_CHECK_EQ(text_of(4), std::string("PRESS 0"));
    T2D_CHECK_EQ(text_of(5), std::string("PRESS A OR PRESS B"));
    T2D_CHECK_EQ(text_of(6), std::string("PRESS A AND PRESS B AND PRESS C"));
    T2D_CHECK_EQ(text_of(7), std::string("NOT PRESS A"));
    T2D_CHECK_EQ(text_of(8), std::string("ONLY ONE OF: PRESS A / PRESS B"));
    T2D_CHECK_EQ(text_of(9), std::string("ONLY ONE OF: PRESS A / PRESS B / PRESS C"));
    T2D_CHECK_EQ(text_of(10), std::string("PRESS W AND (PRESS A OR PRESS B)"));
    T2D_CHECK_EQ(text_of(11), std::string("ONLY ONE OF: (PRESS A AND PRESS B) / PRESS C"));

    locale.set_language(t2d::Language::SimplifiedChinese);
    T2D_CHECK_EQ(text_of(0), std::string("按下 W"));
    T2D_CHECK_EQ(text_of(1), std::string("长按 Space 1.5 秒"));
    T2D_CHECK_EQ(text_of(2), std::string("按住 LeftShift"));
    T2D_CHECK_EQ(text_of(3), std::string("松开 Enter"));
    T2D_CHECK_EQ(text_of(4), std::string("按下 0"));
    T2D_CHECK_EQ(text_of(5), std::string("按下 A 或 按下 B"));
    T2D_CHECK_EQ(text_of(6), std::string("按下 A 且 按下 B 且 按下 C"));
    T2D_CHECK_EQ(text_of(7), std::string("非 按下 A"));
    T2D_CHECK_EQ(text_of(8), std::string("只完成其中一个：按下 A / 按下 B"));
    T2D_CHECK_EQ(text_of(9), std::string("只完成其中一个：按下 A / 按下 B / 按下 C"));
    T2D_CHECK_EQ(text_of(10), std::string("按下 W 且 (按下 A 或 按下 B)"));
    T2D_CHECK_EQ(text_of(11), std::string("只完成其中一个：(按下 A 且 按下 B) / 按下 C"));

    locale.set_language(t2d::Language::TraditionalChinese);
    T2D_CHECK_EQ(text_of(1), std::string("長按 Space 1.5 秒"));
    T2D_CHECK_EQ(text_of(3), std::string("鬆開 Enter"));
    T2D_CHECK_EQ(text_of(6), std::string("按下 A 且 按下 B 且 按下 C"));
    T2D_CHECK_EQ(text_of(8), std::string("只完成其中一個：按下 A / 按下 B"));
    T2D_CHECK_EQ(text_of(10), std::string("按下 W 且 (按下 A 或 按下 B)"));
}

T2D_TEST(the_requirement_of_a_finished_or_empty_tutorial_is_empty) {
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    const t2d::Locale locale = *loaded;
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press W"
            detector::
                op:"key"
                key:"W"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    T2D_CHECK_EQ(view.requirement(locale), std::string("PRESS W"));
    Keys keys;
    keys.press(TutorialKey::W);
    T2D_CHECK_EQ(session->tick(keys.input, 0.016f), kAdvanced);
    T2D_CHECK(view.requirement(locale).empty());
    // A view with no program has no requirement, and a step with no expression has no text either.
    T2D_CHECK(Tutorial(nullptr, session->program.get(), &runtime::content::kTutorialFunctions)
                  .requirement(locale)
                  .empty());
    T2D_CHECK(tutorial_requirement_text(TutorialStep{}, locale).empty());
}

// --- the map data side: a tutorial chain on a task block -----------------------------------------

T2D_TEST(a_task_block_gets_its_tutorial_chain_and_starts_at_the_first_tutorial) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId block_id = content.add_task_block("task_block");
    T2D_REQUIRE(block_id != kNoContent);
    const std::optional<TutorialRule> rule = read_rule(kMapTutorial);
    T2D_REQUIRE(rule.has_value());

    MineLayer layer(0, LayerShape{8, 6, 2}, 3);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 1, 2, 2);
    where.tutorial = *rule;
    Tile* plot = layer.place(content.registry, content.definitions, where, &report);
    T2D_REQUIRE(plot != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK(plot->has_tutorial());
    T2D_CHECK(plot->has_tutorial_program());
    T2D_CHECK(plot->tutorial_program() != nullptr);
    const Tutorial tutorial = plot->tutorial();
    T2D_CHECK(tutorial.valid());
    T2D_CHECK_EQ(tutorial.count(), 3u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("press_b"));
    T2D_CHECK_EQ(tutorial.description(), std::string_view("tutorial.press_b.description"));
    T2D_CHECK_NEAR(tutorial.ui_x(), 0.02f, 1e-6f);
    T2D_CHECK_NEAR(tutorial.ui_y(), 0.10f, 1e-6f);
    T2D_CHECK_EQ(tutorial.latched(), 0u);
    T2D_CHECK_FALSE(tutorial.judging());
    // The requirement text is the detector's, in the UI's language.
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(tutorial.requirement(locale), std::string("PRESS B"));

    // A task block the map data gave no tutorial to still has the tutorial component, but no chain: no
    // program, and an invalid view - the plot shows no tutorial.
    Tile* plain = layer.place(content.registry, content.definitions,
                              block_at(ContentKind::Structure, "task_block", 1, 5, 2), &report);
    T2D_REQUIRE(plain != nullptr);
    T2D_CHECK(plain->has_tutorial());
    T2D_CHECK_FALSE(plain->has_tutorial_program());
    T2D_CHECK(plain->tutorial_program() == nullptr);
    T2D_CHECK_FALSE(plain->tutorial().valid());
    T2D_CHECK_EQ(plain->tutorial().count(), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(Keys{}.input, 0.1f), 0u);
}

T2D_TEST(tick_tutorials_advances_one_step_per_frame_on_keys_and_ignores_blocks_without_a_chain) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kMapTutorial);
    T2D_REQUIRE(rule.has_value());

    MineLayer layer(0, LayerShape{10, 6, 2}, 5);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 1, 2, 2);
    where.tutorial = *rule;
    Tile* plot = layer.place(content.registry, content.definitions, where, &report);
    Tile* plain = layer.place(content.registry, content.definitions,
                              block_at(ContentKind::Structure, "task_block", 1, 7, 2), &report);
    T2D_REQUIRE(plot != nullptr);
    T2D_REQUIRE(plain != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    const Tutorial tutorial = plot->tutorial();
    T2D_REQUIRE(tutorial.valid());

    // Frame 1: B is pressed (and W is already held). Only press_b is evaluated this frame: the next
    // tutorial starts on the next frame, never inside the same call.
    {
        Keys keys;
        keys.press(TutorialKey::B);
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.6f), 1u);
        T2D_CHECK_EQ(tutorial.current(), 1u);
        T2D_CHECK_EQ(tutorial.id(), std::string_view("hold_w"));
        T2D_CHECK_EQ(tutorial.elapsed(0), 0.0f); // hold_w was not evaluated in the advancing frame
    }
    // A frame with no keys: nothing happens and the return is 0.
    {
        Keys keys;
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.5f), 0u);
        T2D_CHECK_EQ(tutorial.current(), 1u);
    }
    // Holding W: 0.4 + 0.4 + 0.3 = 1.1 seconds; the hold clamps at 1.0 and completes on the third frame.
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 0u);
        T2D_CHECK_NEAR(tutorial.elapsed(0), 0.4f, 1e-5f);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 0u);
        T2D_CHECK_NEAR(tutorial.elapsed(0), 0.8f, 1e-5f);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.3f), 1u);
        T2D_CHECK_EQ(tutorial.current(), 2u);
        T2D_CHECK_EQ(tutorial.id(), std::string_view("centre_and_zoom"));
    }
    // C alone is not enough; with C latched, = completes the AND.
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 0u);
        T2D_CHECK_EQ(tutorial.current(), 2u);
    }
    {
        Keys keys;
        keys.press(TutorialKey::Equal);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(tutorial.complete());
        T2D_CHECK_EQ(tutorial.current(), 3u);
        T2D_CHECK(tutorial.id().empty());
    }
    // Done with every tutorial: later frames count no event at all.
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 0u);
        T2D_CHECK_EQ(tutorial.current(), 3u);
    }
    // The block with no chain was ignored all along, and a layer with only such blocks counts none.
    T2D_CHECK_FALSE(plain->has_tutorial_program());
    MineLayer bare(0, LayerShape{8, 6, 2}, 9);
    LayerBuildReport bare_report;
    T2D_REQUIRE(bare.place(content.registry, content.definitions,
                            block_at(ContentKind::Structure, "task_block", 1, 2, 2), &bare_report) != nullptr);
    T2D_CHECK_EQ(bare.tick_tutorials(Keys{}.input, 0.1f), 0u);
}

T2D_TEST(tick_tutorials_counts_a_retry_and_a_failure_as_events) {
    // A tutorial that fails with retry:true is one event (Retried) on the frame the judge decides; frames
    // before and after it count 0. The tutorial state starts over (docs/GAME_DESIGN.md section 1.59).
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"only one"
            judge:0.5
            retry:true
            detector::
                op:"xor"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{8, 6, 2}, 5);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 1, 2, 2);
    where.tutorial = *rule;
    Tile* plot = layer.place(content.registry, content.definitions, where, &report);
    T2D_REQUIRE(plot != nullptr);
    T2D_CHECK(report.clean());
    const Tutorial tutorial = plot->tutorial();
    T2D_REQUIRE(tutorial.valid());
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 0u); // the judge starts: not an event yet
        T2D_CHECK(tutorial.judging());
    }
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.2f), 0u);
    }
    {
        Keys keys;
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 1u); // retried
        T2D_CHECK_EQ(tutorial.current(), 0u);
        T2D_CHECK_EQ(tutorial.latched(), 0u);
        T2D_CHECK_FALSE(tutorial.judging());
    }
    {
        Keys keys;
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.5f), 0u);
    }
}

T2D_TEST(a_tutorial_given_to_a_plot_without_the_component_is_reported_and_dropped) {
    // A warehouse is not a task block: it has no tutorial sub-object, so the chain cannot be attached.
    // The plot still stands (place() keeps it), and the report says why the tutorial was not taken.
    LayerFixture content;
    content.add_floor("dirt");
    content.add_warehouse("bin", 10);
    const std::optional<TutorialRule> rule = read_rule(kMapTutorial);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{8, 6, 2}, 3);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Warehouse, "bin", 1, 2, 2);
    where.tutorial = *rule;
    Tile* plot = layer.place(content.registry, content.definitions, where, &report);
    T2D_REQUIRE(plot != nullptr);
    T2D_CHECK_EQ(layer.plot_count(), 1u);
    T2D_CHECK_EQ(layer.plot_at(1, GridPos{2, 2}), plot);
    T2D_CHECK_EQ(report.placed, 1u);
    T2D_CHECK_EQ(report.refused, 1u);
    T2D_REQUIRE(report.errors.size() == 1u);
    T2D_CHECK_MSG(report.errors[0].find("was given a tutorial, and it has no tutorial sub-object") !=
                      std::string::npos,
                  "{}", report.errors[0]);
    T2D_CHECK(report.errors[0].find("layer 0: warehouse 'bin' at 2,2 1x1 on tile layer 1") != std::string::npos);
    T2D_CHECK_FALSE(plot->has_tutorial());
    T2D_CHECK_FALSE(plot->has_tutorial_program());
    T2D_CHECK_FALSE(plot->tutorial().valid());
    T2D_CHECK_EQ(layer.tick_tutorials(Keys{}.input, 0.1f), 0u);
}

T2D_TEST(two_task_blocks_keep_their_own_tutorial_progress) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> one = read_rule(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"press B"
            detector::
                op:"key"
                key:"B"
)ecfg");
    const std::optional<TutorialRule> two = read_rule(R"ecfg(tutorial::
    tutorials::
        two::
            id:"two"
            description:"press C"
            detector::
                op:"key"
                key:"C"
)ecfg");
    T2D_REQUIRE(one.has_value());
    T2D_REQUIRE(two.has_value());
    MineLayer layer(0, LayerShape{10, 6, 2}, 5);
    LayerBuildReport report;
    PlacedContent first_where = block_at(ContentKind::Structure, "task_block", 1, 1, 1);
    first_where.tutorial = *one;
    PlacedContent second_where = block_at(ContentKind::Structure, "task_block", 1, 6, 1);
    second_where.tutorial = *two;
    Tile* first = layer.place(content.registry, content.definitions, first_where, &report);
    Tile* second = layer.place(content.registry, content.definitions, second_where, &report);
    T2D_REQUIRE(first != nullptr);
    T2D_REQUIRE(second != nullptr);
    T2D_CHECK(report.clean());
    T2D_CHECK(first->tutorial_program() != second->tutorial_program()); // each block has its own chain
    const Tutorial first_view = first->tutorial();
    const Tutorial second_view = second->tutorial();
    T2D_REQUIRE(first_view.valid());
    T2D_REQUIRE(second_view.valid());
    T2D_CHECK_EQ(first_view.id(), std::string_view("one"));
    T2D_CHECK_EQ(second_view.id(), std::string_view("two"));
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(first_view.complete());
        T2D_CHECK_EQ(second_view.current(), 0u); // the other block did not move
        T2D_CHECK_EQ(second_view.id(), std::string_view("two"));
    }
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(second_view.complete());
        T2D_CHECK_EQ(first_view.current(), 1u);
    }
    T2D_CHECK_EQ(layer.tick_tutorials(Keys{}.input, 0.016f), 0u);
}

T2D_TEST(a_task_block_being_built_gets_its_tutorial_on_the_target_when_the_sweep_ends) {
    // A task block placed as a system building carries its tutorial chain on the target waiting beside
    // the layer: the system building itself has no tutorial component, and the chain starts listening
    // once the target is on the map (docs/GAME_DESIGN.md sections 1.57 and 1.59).
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kMapTutorial);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 6, 2}, 5);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 1, 2, 2);
    where.tutorial = *rule;
    Tile* building = layer.place_sys_building(content.registry, content.definitions, where, 1.0f, &report);
    T2D_REQUIRE(building != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK(building->is_sys_building());
    T2D_CHECK_FALSE(building->has_tutorial());
    T2D_CHECK_FALSE(building->has_tutorial_program());
    T2D_CHECK_FALSE(building->tutorial().valid());
    const Tile* target = layer.build_target(*building);
    T2D_REQUIRE(target != nullptr);
    T2D_CHECK(target->has_tutorial());
    T2D_CHECK(target->has_tutorial_program());
    T2D_CHECK_EQ(target->tutorial().id(), std::string_view("press_b"));
    // While the sweep runs nothing listens to the keys.
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 0u);
    }
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    Tile* finished = layer.plot_at(1, GridPos{2, 2});
    T2D_REQUIRE(finished != nullptr);
    T2D_CHECK_FALSE(finished->is_sys_building());
    T2D_CHECK(finished->has_tutorial_program());
    T2D_CHECK_EQ(finished->tutorial().id(), std::string_view("press_b"));
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK_EQ(finished->tutorial().id(), std::string_view("hold_w"));
    }
}

// --- the save side: TUTS, layer rules and tutorial ids -------------------------------------------------

/// \p text with every non-empty line indented by \p spaces, and one trailing newline.
[[nodiscard]] std::string indent_lines(std::string_view text, usize spaces) {
    std::string out;
    const std::string prefix(spaces, ' ');
    bool at_line_start = true;
    for (const char c : text) {
        if (at_line_start && c != '\n') {
            out += prefix;
            at_line_start = false;
        }
        out.push_back(c);
        if (c == '\n') at_line_start = true;
    }
    if (!out.empty() && out.back() != '\n') out.push_back('\n');
    return out;
}

/// The layer text of a save test: an 8x8x3 layer with a task block at (2,2) on tile layer 2 and the
/// tutorial sub-object \p tutorial_body (written at column 0, indented here). An empty body declares no
/// tutorial.
[[nodiscard]] std::string save_layer_text(std::string_view tutorial_body) {
    std::string text =
        "layer::\n"
        "    tutorial_layer::\n"
        "        size::\n"
        "            width:8\n"
        "            height:8\n"
        "            tile_layers:3\n"
        "        place_block::\n"
        "            reader::\n"
        "                kind:\"structure\"\n"
        "                content:\"task_block\"\n"
        "                layer:2\n"
        "                x:2\n"
        "                y:2\n";
    if (!tutorial_body.empty()) {
        text += "                subobject::\n";
        text += indent_lines(tutorial_body, 20);
    }
    return text;
}

/// The same layer with two task blocks - left at (2,2) and right at (5,2) - each with its own tutorial
/// body (empty: none).
[[nodiscard]] std::string save_two_block_layer_text(std::string_view left_tutorial,
                                                   std::string_view right_tutorial) {
    std::string text =
        "layer::\n"
        "    tutorial_layer::\n"
        "        size::\n"
        "            width:8\n"
        "            height:8\n"
        "            tile_layers:3\n"
        "        place_block::\n"
        "            left::\n"
        "                kind:\"structure\"\n"
        "                content:\"task_block\"\n"
        "                layer:2\n"
        "                x:2\n"
        "                y:2\n";
    if (!left_tutorial.empty()) {
        text += "                subobject::\n";
        text += indent_lines(left_tutorial, 20);
    }
    text +=
        "            right::\n"
        "                kind:\"structure\"\n"
        "                content:\"task_block\"\n"
        "                layer:2\n"
        "                x:5\n"
        "                y:2\n";
    if (!right_tutorial.empty()) {
        text += "                subobject::\n";
        text += indent_lines(right_tutorial, 20);
    }
    return text;
}

/// The one layer the rules text declares, or nothing when it does not parse.
[[nodiscard]] std::optional<LayerRules> layer_rules_of(std::string_view text) {
    const std::optional<t2d::EcfgDocument> document = t2d::EcfgDocument::parse(text);
    if (!document.has_value()) return std::nullopt;
    std::vector<std::string> errors;
    const std::vector<LayerRule> parsed = layer_rules(*document, &errors);
    if (!errors.empty() || parsed.size() != 1u) return std::nullopt;
    LayerRules rules;
    rules.add(parsed.front());
    return rules;
}

/// A world with the layer the rules describe entered at index 0, or null when the layer would not build.
[[nodiscard]] std::unique_ptr<MineWorld> enter_tutorial_world(const LayerFixture& content,
                                                             const LayerRules& rules) {
    auto world = std::make_unique<MineWorld>(7, LayerShape{8, 8, 3});
    world->set_generator(story_layer_generator(rules, world->shape()));
    (void)world->enter(0, content.registry, content.definitions);
    if (!world->build_report().clean()) return nullptr;
    return world;
}

/// The save a tutorial test writes down: the layer as it stands, an empty unlock and research state, and
/// a fixed session.
[[nodiscard]] t2d::save::File save_tutorial_world(const LayerFixture& content, const MineWorld& world) {
    SessionConfig session;
    session.mode = Mode::Endless;
    session.role = Role::Host;
    session.seed = 7;
    session.port = 7001;
    session.connect_address = "127.0.0.1:7001";
    BuildingUnlocks unlocks;
    unlocks.reset(content.registry, content.definitions);
    ResearchState research;
    research.reset(content.registry, content.definitions);
    return make_game_save(world, session, unlocks, research, 0.0f, t2d::Vec2{0.0f, 0.0f}, 1.0f,
                          content.registry);
}

/// Replace the TUTS payload (and version) of \p file: what the malformed-record tests write.
[[nodiscard]] t2d::save::File with_tutorials(t2d::save::File file, const std::vector<t2d::u8>& payload,
                                             t2d::u32 version = kTutorialsChunkVersion) {
    for (t2d::save::Chunk& chunk : file.chunks) {
        if (chunk.id != game_save_chunk::kTutorials) continue;
        chunk.payload = payload;
        chunk.version = version;
    }
    return file;
}

/// One TUTS version 2 variable: the name and the cell it holds (the only kind written today is a
/// position, kTutorialValuePosition = 1).
struct TutorialVariableRecord {
    std::string name;
    t2d::i32 x = 0;
    t2d::i32 y = 0;
};

/// One TUTS record: plot, current tutorial index, its id, latched bits, judging, judge time, one
/// elapsed time per leaf and (version 2) the set variables (count, then name / kind / x / y each).
void write_tutorial_record(t2d::save::Writer& writer, t2d::u32 plot, t2d::u32 current, std::string_view id,
                           t2d::u32 latched, t2d::u8 judging, t2d::f32 judge_elapsed,
                           const std::vector<t2d::f32>& elapsed,
                           const std::vector<TutorialVariableRecord>& variables = {}) {
    writer.write_u32(plot);
    writer.write_u32(current);
    writer.write_string(id);
    writer.write_u32(latched);
    writer.write_u8(judging);
    writer.write_f32(judge_elapsed);
    writer.write_u32(static_cast<t2d::u32>(elapsed.size()));
    for (const t2d::f32 seconds : elapsed) writer.write_f32(seconds);
    writer.write_u32(static_cast<t2d::u32>(variables.size()));
    for (const TutorialVariableRecord& variable : variables) {
        writer.write_string(variable.name);
        writer.write_u8(static_cast<t2d::u8>(runtime::content::kTutorialValuePosition));
        writer.write_i32(variable.x);
        writer.write_i32(variable.y);
    }
}

/// The tutorial body the two-block save test uses on its left block: hold W, then press B.
const char* const kSaveLeft = R"ecfg(tutorial::
    ui::
        x:0.03
        y:0.11
    tutorials::
        left_hold::
            id:"left_hold"
            description:"d"
            detector::
                op:"key"
                key:"W"
                trigger:"hold"
                time:2.0
        left_press::
            id:"left_press"
            description:"d"
            detector::
                op:"key"
                key:"B"
                trigger:"press"
)ecfg";

/// The right block's body: A and B together, judged after a second, then press C.
const char* const kSaveRight = R"ecfg(tutorial::
    tutorials::
        right_judge::
            id:"right_judge"
            description:"d"
            judge:1.0
            detector::
                op:"and"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                        trigger:"press"
                    b::
                        op:"key"
                        key:"B"
                        trigger:"press"
        right_press::
            id:"right_press"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg";

/// Three tutorials for the reorder tests: A (Q), B (hold W for a second), C (E).
const char* const kOrderBase = R"ecfg(tutorial::
    tutorials::
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
        b::
            id:"b"
            description:"d"
            detector::
                op:"key"
                key:"W"
                trigger:"hold"
                time:1.0
        c::
            id:"c"
            description:"d"
            detector::
                op:"key"
                key:"E"
)ecfg";

/// A two-tutorial chain (Q then E): the base the content-change and malformed-record tests vary.
const char* const kSimpleBase = R"ecfg(tutorial::
    tutorials::
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
        b::
            id:"b"
            description:"d"
            detector::
                op:"key"
                key:"E"
)ecfg";
T2D_TEST(a_layer_without_a_tutorial_writes_no_tuts_chunk_and_loads_with_one_from_the_rules) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> plain_rules = layer_rules_of(save_layer_text(""));
    T2D_REQUIRE(plain_rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *plain_rules);
    T2D_REQUIRE(world != nullptr);
    const t2d::save::File file = save_tutorial_world(content, *world);
    // No tutorial chain on the plot: no TUTS chunk. The task block still writes its TASK record.
    T2D_CHECK(file.find(game_save_chunk::kTutorials) == nullptr);
    T2D_CHECK(file.find(game_save_chunk::kTasks) != nullptr);

    GameLoadReport report;
    const std::optional<GameSaveData> loaded =
        load_game_save(file, content.registry, content.definitions, &report, &*plain_rules);
    T2D_REQUIRE(loaded.has_value());
    T2D_CHECK(report.ok);
    T2D_CHECK(report.warnings.empty());
    const Tile* plot = loaded->world->layer().plots()[0].get();
    T2D_REQUIRE(plot != nullptr);
    T2D_CHECK(plot->has_tutorial());
    T2D_CHECK_FALSE(plot->has_tutorial_program());
    T2D_CHECK_EQ(plot->tutorial().count(), 0u);

    // The same save (no TUTS, as an old save would be) loaded against rules that DO define a tutorial:
    // the chain is matched from the layer rules and starts at its first tutorial (docs/SAVE.md).
    const std::optional<LayerRules> tutorial_rules = layer_rules_of(save_layer_text(kSaveLeft));
    T2D_REQUIRE(tutorial_rules.has_value());
    GameLoadReport fresh_report;
    const std::optional<GameSaveData> fresh =
        load_game_save(file, content.registry, content.definitions, &fresh_report, &*tutorial_rules);
    T2D_REQUIRE(fresh.has_value());
    T2D_CHECK(fresh_report.ok);
    T2D_CHECK(fresh_report.warnings.empty());
    const Tile* tutorial_plot = fresh->world->layer().plots()[0].get();
    T2D_REQUIRE(tutorial_plot != nullptr);
    T2D_CHECK(tutorial_plot->has_tutorial_program());
    const Tutorial tutorial = tutorial_plot->tutorial();
    T2D_CHECK(tutorial.valid());
    T2D_CHECK_EQ(tutorial.count(), 2u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("left_hold"));
    T2D_CHECK_EQ(tutorial.latched(), 0u);
    T2D_CHECK_NEAR(tutorial.ui_x(), 0.03f, 1e-6f);
    T2D_CHECK_NEAR(tutorial.ui_y(), 0.11f, 1e-6f);
}

T2D_TEST(tuts_writes_the_progress_by_plot_and_a_round_trip_continues_it) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> rules = layer_rules_of(save_two_block_layer_text(kSaveLeft, kSaveRight));
    T2D_REQUIRE(rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    T2D_REQUIRE(layer.plots().size() == 2u);
    const Tutorial left = layer.plots()[0]->tutorial();
    const Tutorial right = layer.plots()[1]->tutorial();
    T2D_REQUIRE(left.valid() && right.valid());
    T2D_CHECK_EQ(left.id(), std::string_view("left_hold"));
    T2D_CHECK_EQ(right.id(), std::string_view("right_judge"));
    // Frame 1: W held for 0.7 s while A and B are pressed. The left hold counts 0.7 s; the right
    // tutorial's root turns true and its one-second judge starts (the starting frame does not count).
    {
        Keys keys;
        keys.press(TutorialKey::A);
        keys.press(TutorialKey::B);
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.7f), 0u);
    }
    T2D_CHECK_NEAR(left.elapsed(0), 0.7f, 1e-5f);
    T2D_CHECK(right.judging());
    T2D_CHECK_EQ(right.latched(), 3u);
    // Frame 2: W keeps being held for 0.4 s: the hold is at 1.1 s, the judge is 0.4 s in.
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 0u);
    }
    T2D_CHECK_NEAR(left.elapsed(0), 1.1f, 1e-5f);
    T2D_CHECK_NEAR(right.judge_elapsed(), 0.4f, 1e-5f);

    const t2d::save::File file = save_tutorial_world(content, *world);
    const t2d::save::Chunk* chunk = file.find(game_save_chunk::kTutorials);
    T2D_REQUIRE(chunk != nullptr);
    T2D_CHECK_EQ(chunk->version, kTutorialsChunkVersion);
    {
        t2d::save::Reader reader(chunk->payload);
        t2d::u32 count = 0;
        T2D_REQUIRE(reader.read_u32(count));
        T2D_CHECK_EQ(count, 2u);
        t2d::u32 plot = 9;
        t2d::u32 current = 9;
        std::string id;
        t2d::u32 latched = 9;
        t2d::u8 judging = 9;
        t2d::f32 judge_elapsed = -1.0f;
        t2d::u32 elapsed_count = 9;
        T2D_REQUIRE(reader.read_u32(plot));
        T2D_REQUIRE(reader.read_u32(current));
        T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
        T2D_REQUIRE(reader.read_u32(latched));
        T2D_REQUIRE(reader.read_u8(judging));
        T2D_REQUIRE(reader.read_f32(judge_elapsed));
        T2D_REQUIRE(reader.read_u32(elapsed_count));
        T2D_CHECK_EQ(plot, 0u);
        T2D_CHECK_EQ(current, 0u);
        T2D_CHECK_EQ(id, std::string("left_hold"));
        T2D_CHECK_EQ(latched, 0u);
        T2D_CHECK_EQ(static_cast<unsigned>(judging), 0u);
        T2D_CHECK_EQ(judge_elapsed, 0.0f);
        T2D_REQUIRE(elapsed_count == 1u);
        t2d::f32 elapsed = 0.0f;
        T2D_REQUIRE(reader.read_f32(elapsed));
        T2D_CHECK_NEAR(elapsed, 1.1f, 1e-5f);
        t2d::u32 variables = 9;
        T2D_REQUIRE(reader.read_u32(variables));
        T2D_CHECK_EQ(variables, 0u); // no dump_position variable was set
        // Record 2: the right block, A and B latched (nodes 0 and 1), judging 0.4 s into 1.0 s, two
        // leaves with no hold time.
        T2D_REQUIRE(reader.read_u32(plot));
        T2D_REQUIRE(reader.read_u32(current));
        T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
        T2D_REQUIRE(reader.read_u32(latched));
        T2D_REQUIRE(reader.read_u8(judging));
        T2D_REQUIRE(reader.read_f32(judge_elapsed));
        T2D_REQUIRE(reader.read_u32(elapsed_count));
        T2D_CHECK_EQ(plot, 1u);
        T2D_CHECK_EQ(current, 0u);
        T2D_CHECK_EQ(id, std::string("right_judge"));
        T2D_CHECK_EQ(latched, 3u);
        T2D_CHECK_EQ(static_cast<unsigned>(judging), 1u);
        T2D_CHECK_NEAR(judge_elapsed, 0.4f, 1e-5f);
        T2D_REQUIRE(elapsed_count == 2u);
        for (int leaf = 0; leaf < 2; ++leaf) {
            t2d::f32 seconds = -1.0f;
            T2D_REQUIRE(reader.read_f32(seconds));
            T2D_CHECK_EQ(seconds, 0.0f);
        }
        T2D_REQUIRE(reader.read_u32(variables));
        T2D_CHECK_EQ(variables, 0u);
        T2D_CHECK(reader.empty());
    }

    GameLoadReport report;
    const std::optional<GameSaveData> loaded =
        load_game_save(file, content.registry, content.definitions, &report, &*rules);
    T2D_REQUIRE(loaded.has_value());
    T2D_CHECK(report.ok);
    T2D_CHECK(report.warnings.empty());
    MineLayer& restored = loaded->world->layer();
    T2D_REQUIRE(restored.plots().size() == 2u);
    const Tutorial rleft = restored.plots()[0]->tutorial();
    const Tutorial rright = restored.plots()[1]->tutorial();
    T2D_REQUIRE(rleft.valid() && rright.valid());
    T2D_CHECK_EQ(rleft.id(), std::string_view("left_hold"));
    T2D_CHECK_NEAR(rleft.elapsed(0), 1.1f, 1e-5f);
    T2D_CHECK_EQ(rleft.latched(), 0u);
    T2D_CHECK_FALSE(rleft.judging());
    T2D_CHECK_EQ(rright.id(), std::string_view("right_judge"));
    T2D_CHECK_EQ(rright.latched(), 3u);
    T2D_CHECK(rright.judging());
    T2D_CHECK_NEAR(rright.judge_elapsed(), 0.4f, 1e-5f);
    // The hold continues where it stopped and the judge confirms: 0.6 s with W down completes the
    // right tutorial's judge and carries the left hold to 1.7 s.
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(restored.tick_tutorials(keys.input, 0.6f), 1u);
    }
    T2D_CHECK_EQ(rright.current(), 1u);
    T2D_CHECK_EQ(rright.id(), std::string_view("right_press"));
    T2D_CHECK_EQ(rleft.current(), 0u);
    T2D_CHECK_NEAR(rleft.elapsed(0), 1.7f, 1e-5f);
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(restored.tick_tutorials(keys.input, 0.4f), 1u); // the hold reaches 2.0 s
    }
    T2D_CHECK_EQ(rleft.current(), 1u);
    T2D_CHECK_EQ(rleft.id(), std::string_view("left_press"));
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(restored.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(rleft.complete());
    }
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(restored.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(rright.complete());
    }
    T2D_CHECK_EQ(restored.tick_tutorials(Keys{}.input, 0.016f), 0u);
}
T2D_TEST(a_saved_tutorial_is_found_by_id_after_the_content_reorders_or_grows_before_it) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> base_rules = layer_rules_of(save_layer_text(kOrderBase));
    T2D_REQUIRE(base_rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *base_rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    const Tutorial tutorial = layer.plots()[0]->tutorial();
    T2D_REQUIRE(tutorial.valid());
    // Complete a (Q) and hold W for 0.4 s into b (a one-second hold): the save is on tutorial b.
    {
        Keys keys;
        keys.press(TutorialKey::Q);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
    }
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("b"));
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 0u);
    }
    T2D_CHECK_NEAR(tutorial.elapsed(0), 0.4f, 1e-5f);
    const t2d::save::File file = save_tutorial_world(content, *world);

    // Reordered content: b now comes first. The saved id finds it at index 0, with its 0.4 s of hold.
    {
        const std::optional<LayerRules> alt = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        b::
            id:"b"
            description:"d"
            detector::
                op:"key"
                key:"W"
                trigger:"hold"
                time:1.0
        x::
            id:"x"
            description:"d"
            detector::
                op:"key"
                key:"Z"
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
)ecfg"));
        T2D_REQUIRE(alt.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*alt);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.current(), 0u);
        T2D_CHECK_EQ(restored.id(), std::string_view("b"));
        T2D_CHECK_NEAR(restored.elapsed(0), 0.4f, 1e-5f);
        T2D_CHECK_EQ(restored.latched(), 0u);
        // 0.6 more seconds of W complete b at its new index and move on to the content's next tutorial.
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(loaded->world->layer().tick_tutorials(keys.input, 0.6f), 1u);
        T2D_CHECK_EQ(restored.current(), 1u);
        T2D_CHECK_EQ(restored.id(), std::string_view("x"));
    }
    // New tutorials inserted before b: it is index 2 now and still gets its 0.4 s of hold.
    {
        const std::optional<LayerRules> alt = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        x::
            id:"x"
            description:"d"
            detector::
                op:"key"
                key:"Z"
        y::
            id:"y"
            description:"d"
            detector::
                op:"key"
                key:"T"
        b::
            id:"b"
            description:"d"
            detector::
                op:"key"
                key:"W"
                trigger:"hold"
                time:1.0
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
)ecfg"));
        T2D_REQUIRE(alt.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*alt);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.current(), 2u);
        T2D_CHECK_EQ(restored.id(), std::string_view("b"));
        T2D_CHECK_NEAR(restored.elapsed(0), 0.4f, 1e-5f);
    }
}

T2D_TEST(a_tutorial_id_the_content_removed_falls_back_to_the_saved_index_with_a_warning) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> base_rules = layer_rules_of(save_layer_text(kOrderBase));
    T2D_REQUIRE(base_rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *base_rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    const Tutorial tutorial = layer.plots()[0]->tutorial();
    T2D_REQUIRE(tutorial.valid());
    {
        Keys keys;
        keys.press(TutorialKey::Q);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 0u);
    }
    T2D_CHECK_EQ(tutorial.id(), std::string_view("b"));
    const t2d::save::File at_b = save_tutorial_world(content, *world);

    // b is gone but there are still two tutorials: the load resumes at the saved index (1) - the
    // renamed step - with clean state and a warning that names the id it could not find.
    {
        const std::optional<LayerRules> alt = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
        renamed_b::
            id:"renamed_b"
            description:"d"
            detector::
                op:"key"
                key:"T"
)ecfg"));
        T2D_REQUIRE(alt.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(at_b, content.registry, content.definitions, &report, &*alt);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_REQUIRE(report.warnings.size() == 1u);
        T2D_CHECK_MSG(report.warnings[0].find("'b'") != std::string::npos &&
                          report.warnings[0].find("resuming at step 1") != std::string::npos,
                      "warning: {}", report.warnings[0]);
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.current(), 1u);
        T2D_CHECK_EQ(restored.id(), std::string_view("renamed_b"));
        T2D_CHECK_EQ(restored.latched(), 0u);
        T2D_CHECK_EQ(restored.elapsed(0), 0.0f);
        T2D_CHECK_FALSE(restored.judging());
    }

    // Finish b and save on c (index 2), then load against content that has only one tutorial: the
    // saved count is clamped to the shorter chain (1 = complete) and both warnings are given.
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.6f), 1u);
    }
    T2D_CHECK_EQ(tutorial.current(), 2u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("c"));
    const t2d::save::File at_c = save_tutorial_world(content, *world);
    {
        const std::optional<LayerRules> alt = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
)ecfg"));
        T2D_REQUIRE(alt.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(at_c, content.registry, content.definitions, &report, &*alt);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_REQUIRE(report.warnings.size() == 2u);
        const std::string& first = report.warnings[0];
        const std::string& second = report.warnings[1];
        T2D_CHECK_MSG(first.find("'c'") != std::string::npos && first.find("resuming at step 1") != std::string::npos,
                      "warning: {}", first);
        T2D_CHECK_MSG(second.find("clamped") != std::string::npos, "warning: {}", second);
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.current(), 1u);
        T2D_CHECK(restored.complete());
        T2D_CHECK_EQ(restored.latched(), 0u);
    }
}

T2D_TEST(a_layer_whose_tutorial_sub_object_is_gone_skips_the_record_with_a_warning) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> base_rules = layer_rules_of(save_layer_text(kSimpleBase));
    T2D_REQUIRE(base_rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *base_rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    {
        Keys keys;
        keys.press(TutorialKey::Q);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK_EQ(layer.plots()[0]->tutorial().current(), 1u);
    }
    const t2d::save::File file = save_tutorial_world(content, *world);

    // The map's tutorial sub-object is gone: the TUTS record cannot be restored, so it is skipped with a
    // warning; the plot itself (task and container) is still there.
    const std::optional<LayerRules> plain_rules = layer_rules_of(save_layer_text(""));
    T2D_REQUIRE(plain_rules.has_value());
    GameLoadReport report;
    const std::optional<GameSaveData> loaded =
        load_game_save(file, content.registry, content.definitions, &report, &*plain_rules);
    T2D_REQUIRE(loaded.has_value());
    T2D_CHECK(report.ok);
    T2D_REQUIRE(report.warnings.size() == 1u);
    T2D_CHECK_MSG(report.warnings[0].find("no longer carries a tutorial") != std::string::npos,
                  "warning: {}", report.warnings[0]);
    const Tile* plot = loaded->world->layer().plots()[0].get();
    T2D_REQUIRE(plot != nullptr);
    T2D_CHECK(plot->has_tutorial());
    T2D_CHECK_FALSE(plot->has_tutorial_program());
    T2D_CHECK_FALSE(plot->tutorial().valid());
    T2D_CHECK_EQ(plot->tutorial().count(), 0u);
    T2D_CHECK(plot->has_task());
    T2D_CHECK(plot->has_container());
    // And without any layer rules at all the same record is skipped the same way.
    GameLoadReport no_layers_report;
    const std::optional<GameSaveData> without =
        load_game_save(file, content.registry, content.definitions, &no_layers_report);
    T2D_REQUIRE(without.has_value());
    T2D_CHECK_EQ(no_layers_report.warnings.size(), 1u);
    T2D_CHECK(without->world->layer().plots()[0]->has_tutorial_program() == false);
}

T2D_TEST(a_completed_tutorial_chain_resumes_at_the_new_tutorial_when_the_content_grows) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> base_rules = layer_rules_of(save_layer_text(kSimpleBase));
    T2D_REQUIRE(base_rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *base_rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    const Tutorial tutorial = layer.plots()[0]->tutorial();
    T2D_REQUIRE(tutorial.valid());
    {
        Keys keys;
        keys.press(TutorialKey::Q);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
    }
    {
        Keys keys;
        keys.press(TutorialKey::E);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
    }
    T2D_CHECK(tutorial.complete());
    T2D_CHECK_EQ(tutorial.current(), 2u);
    const t2d::save::File file = save_tutorial_world(content, *world);
    {
        const t2d::save::Chunk* chunk = file.find(game_save_chunk::kTutorials);
        T2D_REQUIRE(chunk != nullptr);
        t2d::save::Reader reader(chunk->payload);
        t2d::u32 count = 0;
        t2d::u32 plot = 9;
        t2d::u32 current = 0;
        std::string id = "x";
        t2d::u32 latched = 9;
        t2d::u8 judging = 9;
        t2d::f32 judge_elapsed = -1.0f;
        t2d::u32 elapsed_count = 9;
        T2D_REQUIRE(reader.read_u32(count));
        T2D_REQUIRE(reader.read_u32(plot));
        T2D_REQUIRE(reader.read_u32(current));
        T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
        T2D_REQUIRE(reader.read_u32(latched));
        T2D_REQUIRE(reader.read_u8(judging));
        T2D_REQUIRE(reader.read_f32(judge_elapsed));
        T2D_REQUIRE(reader.read_u32(elapsed_count));
        T2D_CHECK_EQ(count, 1u);
        T2D_CHECK_EQ(plot, 0u);
        T2D_CHECK_EQ(current, 2u);
        T2D_CHECK(id.empty()); // complete: there is no current tutorial to name
        T2D_CHECK_EQ(latched, 0u);
        T2D_CHECK_EQ(static_cast<unsigned>(judging), 0u);
        T2D_CHECK_EQ(judge_elapsed, 0.0f);
        T2D_CHECK_EQ(elapsed_count, 0u);
        t2d::u32 variables = 9;
        T2D_REQUIRE(reader.read_u32(variables));
        T2D_CHECK_EQ(variables, 0u);
        T2D_CHECK(reader.empty());
    }
    // Same content again: still complete, with no warning.
    {
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*base_rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK(restored.complete());
        T2D_CHECK_EQ(restored.current(), 2u);
    }
    // The content append one tutorial: the chain resumes at the new third tutorial with clean state.
    {
        const std::optional<LayerRules> alt = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
        b::
            id:"b"
            description:"d"
            detector::
                op:"key"
                key:"E"
        c::
            id:"c"
            description:"d"
            detector::
                op:"key"
                key:"T"
)ecfg"));
        T2D_REQUIRE(alt.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*alt);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.count(), 3u);
        T2D_CHECK_EQ(restored.current(), 2u);
        T2D_CHECK_EQ(restored.id(), std::string_view("c"));
        T2D_CHECK_EQ(restored.latched(), 0u);
        T2D_CHECK_FALSE(restored.judging());
        T2D_CHECK_FALSE(restored.complete());
        Keys keys;
        keys.press(TutorialKey::T);
        T2D_CHECK_EQ(loaded->world->layer().tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(restored.complete());
    }
}

T2D_TEST(a_tutorial_whose_detector_changed_shape_restarts_with_a_warning) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> base_rules = layer_rules_of(save_layer_text(kOrderBase));
    T2D_REQUIRE(base_rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *base_rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    const Tutorial tutorial = layer.plots()[0]->tutorial();
    T2D_REQUIRE(tutorial.valid());
    {
        Keys keys;
        keys.press(TutorialKey::Q);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
    }
    {
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.4f), 0u);
    }
    T2D_CHECK_EQ(tutorial.id(), std::string_view("b"));
    T2D_CHECK_NEAR(tutorial.elapsed(0), 0.4f, 1e-5f);
    const t2d::save::File file = save_tutorial_world(content, *world);

    // b keeps its id but its detector now has two leaves instead of one: the saved state does not fit
    // the new shape, so the progress restarts on the same tutorial and a warning says so.
    {
        const std::optional<LayerRules> alt = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        a::
            id:"a"
            description:"d"
            detector::
                op:"key"
                key:"Q"
        b::
            id:"b"
            description:"d"
            detector::
                op:"and"
                detectors::
                    hold::
                        op:"key"
                        key:"W"
                        trigger:"hold"
                        time:1.0
                    press::
                        op:"key"
                        key:"T"
)ecfg"));
        T2D_REQUIRE(alt.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*alt);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_REQUIRE(report.warnings.size() == 1u);
        T2D_CHECK_MSG(report.warnings[0].find("'b'") != std::string::npos &&
                          report.warnings[0].find("changed shape") != std::string::npos,
                      "warning: {}", report.warnings[0]);
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.current(), 1u);
        T2D_CHECK_EQ(restored.id(), std::string_view("b"));
        T2D_CHECK_EQ(restored.latched(), 0u);
        T2D_CHECK_EQ(restored.elapsed(0), 0.0f);
        T2D_CHECK_EQ(restored.elapsed(1), 0.0f);
        T2D_CHECK_FALSE(restored.judging());
        // The new shape really is the two-leaf one: holding W alone leaves the AND false.
        Keys keys;
        keys.hold(TutorialKey::W);
        T2D_CHECK_EQ(loaded->world->layer().tick_tutorials(keys.input, 1.2f), 0u);
        T2D_CHECK_EQ(restored.current(), 1u);
        T2D_CHECK_NEAR(restored.elapsed(0), 1.0f, 1e-5f); // the hold clamps at its one second
    }
}
T2D_TEST(a_malformed_tuts_chunk_is_refused) {
    LayerFixture content;
    content.add_task_block("task_block");
    // Two plots (the second without a tutorial) so the count bound and "twice" can both be exercised.
    const std::optional<LayerRules> rules = layer_rules_of(save_two_block_layer_text(kSimpleBase, ""));
    T2D_REQUIRE(rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *rules);
    T2D_REQUIRE(world != nullptr);
    const t2d::save::File base = save_tutorial_world(content, *world);
    T2D_REQUIRE(base.find(game_save_chunk::kTutorials) != nullptr);
    T2D_CHECK(base.find(game_save_chunk::kTutorials)->version == kTutorialsChunkVersion);
    const auto valid_payload = [] {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 0, 0.0f, {0.0f});
        return writer.finish();
    };
    const auto refuses = [&](const t2d::save::File& file, std::string_view expected) {
        GameLoadReport report;
        T2D_CHECK_FALSE(
            load_game_save(file, content.registry, content.definitions, &report, &*rules).has_value());
        T2D_CHECK_MSG(!report.ok && report.error.find(expected) != std::string::npos, "error: {}",
                      report.error);
    };
    // The hand-written payload is the shape the writer produces: it loads and restores fine.
    {
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(with_tutorials(base, valid_payload()), content.registry, content.definitions,
                           &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        T2D_CHECK_EQ(loaded->world->layer().plots()[0]->tutorial().id(), std::string_view("a"));
    }
    // Another version: version 3 is beyond what this build reads.
    refuses(with_tutorials(base, valid_payload(), 3), "TUTS chunk is at version 3");
    // Version 1 (the shape before variables) is still read: the record loads and its variables are
    // all unset.
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        writer.write_u32(0); // plot
        writer.write_u32(0); // current
        writer.write_string("a");
        writer.write_u32(0); // latched
        writer.write_u8(0);  // judging
        writer.write_f32(0.0f);
        writer.write_u32(1); // elapsed_count
        writer.write_f32(0.0f);
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(with_tutorials(base, writer.finish(), 1), content.registry, content.definitions,
                           &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        const Tutorial tutorial = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(tutorial.valid());
        T2D_CHECK_EQ(tutorial.id(), std::string_view("a"));
        T2D_CHECK_EQ(tutorial.variable_count(), 0u);
    }
    // More records than the save has plots.
    {
        t2d::save::Writer writer;
        writer.write_u32(3);
        refuses(with_tutorials(base, writer.finish()), "claims 3 records");
    }
    // A plot the save does not have.
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 9, 0, "a", 0, 0, 0.0f, {0.0f});
        refuses(with_tutorials(base, writer.finish()), "names plot 9");
    }
    // The same plot twice.
    {
        t2d::save::Writer writer;
        writer.write_u32(2);
        write_tutorial_record(writer, 0, 0, "a", 0, 0, 0.0f, {0.0f});
        write_tutorial_record(writer, 0, 0, "a", 0, 0, 0.0f, {0.0f});
        refuses(with_tutorials(base, writer.finish()), "twice");
    }
    // judging is a flag, not a number.
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 2, 0.0f, {0.0f});
        refuses(with_tutorials(base, writer.finish()), "judging");
    }
    // Judge time and elapsed times are finite and never negative.
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 0, -0.5f, {0.0f});
        refuses(with_tutorials(base, writer.finish()), "judge time");
    }
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 0,
                              std::numeric_limits<t2d::f32>::quiet_NaN(), {0.0f});
        refuses(with_tutorials(base, writer.finish()), "judge time");
    }
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 0, 0.0f, {-1.0f});
        refuses(with_tutorials(base, writer.finish()), "elapsed time");
    }
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 0, 0.0f,
                              {std::numeric_limits<t2d::f32>::infinity()});
        refuses(with_tutorials(base, writer.finish()), "elapsed time");
    }
    // More elapsed times than a tutorial has leaves (kMaxTutorialLeaves = 8).
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, "a", 0, 0, 0.0f, std::vector<t2d::f32>(9, 0.0f));
        refuses(with_tutorials(base, writer.finish()), "at most 8 leaves");
    }
    // An id longer than a tutorial id may be: the string field's own bound.
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        write_tutorial_record(writer, 0, 0, std::string(129, 'x'), 0, 0, 0.0f, {0.0f});
        refuses(with_tutorials(base, writer.finish()), "TUTS record cannot be read");
    }
    // TUTS version 2 variables: a record is a count, then name / kind / x / y for each set variable.
    const auto payload_with_variables = [](const std::vector<TutorialVariableRecord>& variables,
                                           t2d::u8 kind = static_cast<t2d::u8>(runtime::content::kTutorialValuePosition)) {
        t2d::save::Writer writer;
        writer.write_u32(1);
        writer.write_u32(0); // plot
        writer.write_u32(0); // current
        writer.write_string("a");
        writer.write_u32(0); // latched
        writer.write_u8(0);  // judging
        writer.write_f32(0.0f);
        writer.write_u32(1); // elapsed_count
        writer.write_f32(0.0f);
        writer.write_u32(static_cast<t2d::u32>(variables.size()));
        for (const TutorialVariableRecord& variable : variables) {
            writer.write_string(variable.name);
            writer.write_u8(kind);
            writer.write_i32(variable.x);
            writer.write_i32(variable.y);
        }
        return writer.finish();
    };
    // A well-formed variable that the content does not declare loads: the record is kept, the variable
    // is dropped, and a warning names it.
    {
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(with_tutorials(base, payload_with_variables({{"pos", 3, 5}})),
                           content.registry, content.definitions, &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_REQUIRE(report.warnings.size() == 1u);
        T2D_CHECK_MSG(report.warnings[0].find("the tutorial variable 'pos' is no longer defined; dropped") !=
                          std::string::npos,
                      "{}", report.warnings[0]);
        T2D_CHECK_EQ(loaded->world->layer().plots()[0]->tutorial().variable_count(), 0u);
    }
    // More variables than a block may define.
    {
        t2d::save::Writer writer;
        writer.write_u32(1);
        writer.write_u32(0);
        writer.write_u32(0);
        writer.write_string("a");
        writer.write_u32(0);
        writer.write_u8(0);
        writer.write_f32(0.0f);
        writer.write_u32(1);
        writer.write_f32(0.0f);
        writer.write_u32(9);
        refuses(with_tutorials(base, writer.finish()), "holds 9 variables");
    }
    // The kind has to be the one position kind this build writes (1); 0 and anything else are refused.
    refuses(with_tutorials(base, payload_with_variables({{"pos", 1, 2}}, 0u)), "has kind 0");
    refuses(with_tutorials(base, payload_with_variables({{"pos", 1, 2}}, 2u)), "has kind 2");
    // A variable name follows the same ASCII rule the content reader enforces.
    refuses(with_tutorials(base, payload_with_variables({{"1bad", 1, 2}})), "names variable '1bad'");
    refuses(with_tutorials(base, payload_with_variables({{"", 1, 2}})), "names variable ''");
    refuses(with_tutorials(base, payload_with_variables({{"pos", 1, 2}, {"pos", 3, 4}})),
            "names variable 'pos' twice");
    // A variable name longer than kMaxTutorialVariableNameBytes is the string field's own bound.
    refuses(with_tutorials(base, payload_with_variables({{std::string(33, 'x'), 1, 2}})),
            "TUTS record cannot be read");
    // A variable cut short: the record cannot be read at all.
    {
        std::vector<t2d::u8> payload = payload_with_variables({{"pos", 1, 2}});
        payload.resize(payload.size() - 2u);
        refuses(with_tutorials(base, payload), "cannot be read");
    }
    // Bytes after the last record, and a payload cut short.
    {
        std::vector<t2d::u8> payload = valid_payload();
        t2d::save::Writer writer;
        writer.write_u32(0);
        const std::vector<t2d::u8> extra = writer.finish();
        payload.insert(payload.end(), extra.begin(), extra.end());
        refuses(with_tutorials(base, payload), "bytes after");
    }
    {
        std::vector<t2d::u8> payload = valid_payload();
        payload.resize(payload.size() - 3u);
        refuses(with_tutorials(base, payload), "cannot be read");
    }
}
// --- build detectors and the variables they dump --------------------------------------------------

const TutorialBuildEvent kDrillAt9x4[] = {{"stone", "drill", 9, 4}};

/// One frame of tutorial input carrying build events and no keys.
[[nodiscard]] TutorialInput with_builds(const TutorialBuildEvent* events, t2d::u32 count) {
    TutorialInput input{};
    input.builds = events;
    input.build_count = count;
    return input;
}

[[nodiscard]] TutorialValue tutorial_position(t2d::i32 x, t2d::i32 y) {
    return TutorialValue{kTutorialValuePosition, x, y};
}

void check_tutorial_variable(const Tutorial& view, usize index, t2d::u32 kind, t2d::i32 x, t2d::i32 y) {
    const TutorialValue value = view.variable(index);
    T2D_CHECK_MSG(value.kind == kind && value.x == x && value.y == y,
                  "variable {} is {{{}, {}, {}}}, expected {{{}, {}, {}}}", index, value.kind, value.x,
                  value.y, kind, x, y);
}

T2D_TEST(a_build_detector_parses_with_defaults_a_kind_and_a_dump_position) {
    {
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        built::
            id:"built"
            description:"d"
            detector::
                op:"build"
                content:"stone"
)ecfg");
        T2D_REQUIRE(rule.has_value());
        const TutorialDetector& detector = rule->tutorials[0].detector;
        T2D_CHECK_EQ(static_cast<u32>(detector.op), static_cast<u32>(TutorialOp::Build));
        T2D_CHECK_EQ(static_cast<u32>(detector.persistence), static_cast<u32>(TutorialPersistence::Persistent));
        T2D_CHECK_EQ(static_cast<u32>(detector.trigger), static_cast<u32>(TutorialTrigger::Press));
        T2D_CHECK_EQ(detector.content, std::string("stone"));
        T2D_CHECK(detector.kind.empty());
        T2D_CHECK(detector.dump_position.empty());
        T2D_CHECK(detector.children.empty());
    }
    {
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        drill::
            id:"drill"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"drill"
                dump_position:"aaa"
                mode:"temporary"
)ecfg");
        T2D_REQUIRE(rule.has_value());
        const TutorialDetector& detector = rule->tutorials[0].detector;
        T2D_CHECK_EQ(static_cast<u32>(detector.op), static_cast<u32>(TutorialOp::Build));
        T2D_CHECK_EQ(static_cast<u32>(detector.persistence), static_cast<u32>(TutorialPersistence::Temporary));
        T2D_CHECK_EQ(detector.content, std::string("stone"));
        T2D_CHECK_EQ(detector.kind, std::string("drill"));
        T2D_CHECK_EQ(detector.dump_position, std::string("aaa"));
    }
    // Every content kind the registry knows is a usable filter.
    for (const std::string_view kind : {"item", "structure", "machine", "recipe", "layer", "channel", "floor",
                                        "ore", "drop", "drill", "warehouse"}) {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"build\"\n                content:\"stone\"\n                kind:\"";
        text += kind;
        text += "\"\n";
        const std::optional<TutorialRule> rule = read_rule(text);
        T2D_REQUIRE(rule.has_value());
        T2D_CHECK_EQ(rule->tutorials[0].detector.kind, std::string(kind));
    }
}

T2D_TEST(the_tutorial_rule_refuses_bad_build_detectors_and_the_variable_limit) {
    const char* const build_base = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"build"
                content:"stone"
)ecfg";
    struct BuildRefusalCase {
        const char* name;
        std::string text;
        const char* needle;
    };
    const BuildRefusalCase cases[] = {
        {"missingcontent", replaced(build_base, "                content:\"stone\"\n", ""),
         "a build detector needs content"},
        {"contentnotstring", replaced(build_base, "content:\"stone\"", "content:5"), "content must be a string"},
        {"contentempty", replaced(build_base, "content:\"stone\"", "content:\"\""), "content must not be empty"},
        {"kindnotstring", replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                kind:5"),
         "kind must be a string"},
        {"kindempty", replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                kind:\"\""),
         "kind must not be empty"},
        {"unknownkind",
         replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                kind:\"widget\""),
         "unknown kind 'widget'"},
        {"kindcase", replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                kind:\"Drill\""),
         "unknown kind 'Drill'"},
        {"dumpnotstring",
         replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                dump_position:5"),
         "dump_position must be a string"},
        {"dumpempty",
         replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                dump_position:\"\""),
         "dump_position ''"},
        {"dumbleadingdigit",
         replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                dump_position:\"1bad\""),
         "dump_position '1bad'"},
        {"dumphyphen",
         replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                dump_position:\"bad-name\""),
         "dump_position 'bad-name'"},
        {"buildwithkey", replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                key:\"W\""),
         "field 'key' is not allowed in a 'build' detector"},
        {"buildwithtrigger",
         replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                trigger:\"press\""),
         "field 'trigger' is not allowed in a 'build' detector"},
        {"buildwithtime", replaced(build_base, "content:\"stone\"", "content:\"stone\"\n                time:1"),
         "field 'time' is not allowed in a 'build' detector"},
        {"buildwithdetectors",
         replaced(build_base, "content:\"stone\"",
                  "content:\"stone\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\""),
         "field 'detectors' is not allowed in a 'build' detector"},
        {"keywithcontent", replaced(kBaseTutorial, "key:\"W\"", "key:\"W\"\n                content:\"stone\""),
         "field 'content' is not allowed in a 'key' detector"},
        {"keywithdump",
         replaced(kBaseTutorial, "key:\"W\"", "key:\"W\"\n                dump_position:\"x\""),
         "field 'dump_position' is not allowed in a 'key' detector"},
        {"andwithdump", R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                dump_position:"x"
                detectors::
                    a::
                        op:"key"
                        key:"A"
                    b::
                        op:"key"
                        key:"B"
)ecfg",
         "field 'dump_position' is not allowed in a 'and' detector"},
    };
    for (const BuildRefusalCase& test_case : cases) {
        std::string error;
        T2D_CHECK_MSG(!read_rule(test_case.text, &error).has_value(), "{}. was accepted", test_case.name);
        T2D_CHECK_MSG(error.find(test_case.needle) != std::string::npos, "{}: expected '{}' in '{}'",
                      test_case.name, test_case.needle, error);
        T2D_CHECK_MSG(error.rfind("tutorial: ", 0) == 0, "{}: error has no prefix: '{}'", test_case.name,
                      error);
    }
    // A dump_position longer than kMaxTutorialVariableNameBytes bytes is refused; the limit is named
    // and the name that broke it is quoted.
    {
        const std::string too_long(kMaxTutorialVariableNameBytes + 1u, 'x');
        const std::string text = replaced(
            build_base, "content:\"stone\"",
            "content:\"stone\"\n                dump_position:\"" + too_long + "\"");
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("1..32") != std::string::npos, "{}", error);
        T2D_CHECK_MSG(error.find(too_long) != std::string::npos, "{}", error);
    }
    // The longest allowed name is accepted.
    {
        const std::string longest(kMaxTutorialVariableNameBytes, 'x');
        const std::string text = replaced(
            build_base, "content:\"stone\"",
            "content:\"stone\"\n                dump_position:\"" + longest + "\"");
        T2D_CHECK(read_rule(text).has_value());
    }
    // An unknown op names the ops that do exist, build among them.
    {
        std::string error;
        T2D_CHECK_FALSE(read_rule(replaced(kBaseTutorial, "op:\"key\"", "op:\"nand\""), &error).has_value());
        T2D_CHECK_MSG(error.find("unknown op 'nand'") != std::string::npos, "{}", error);
        T2D_CHECK_MSG(error.find("build") != std::string::npos, "{}", error);
        T2D_CHECK_MSG(error.find("key") != std::string::npos, "{}", error);
    }
    // A build leaf counts against the per-expression leaf bound like a key leaf does.
    {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"and\"\n                detectors::\n";
        for (u32 index = 0; index < kMaxTutorialLeaves + 1u; ++index) {
            text += std::format("                    b{}::\n                        op:\"build\"\n                        content:\"stone\"\n",
                                index);
        }
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("at most 8 leaves") != std::string::npos, "{}", error);
    }
    {
        std::string text = "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"and\"\n                detectors::\n";
        for (u32 index = 0; index < kMaxTutorialLeaves; ++index) {
            text += std::format("                    b{}::\n                        op:\"build\"\n                        content:\"stone\"\n",
                                index);
        }
        T2D_CHECK(read_rule(text).has_value());
    }
    // Nine distinct dump_position names are one over the block bound.
    {
        std::string text = "tutorial::\n    tutorials::\n";
        for (u32 index = 0; index < kMaxTutorialVariables + 1u; ++index) {
            text += std::format("        t{}::\n            id:\"t{}\"\n            description:\"d\"\n            detector::\n                op:\"build\"\n                content:\"stone\"\n                dump_position:\"v{}\"\n",
                                index, index, index);
        }
        std::string error;
        T2D_CHECK_FALSE(read_rule(text, &error).has_value());
        T2D_CHECK_MSG(error.find("at most 8 dump_position variables are allowed") != std::string::npos, "{}",
                      error);
    }
    // Eight distinct names fit, and one name used by nine tutorials is still one variable.
    {
        std::string distinct = "tutorial::\n    tutorials::\n";
        for (u32 index = 0; index < kMaxTutorialVariables; ++index) {
            distinct += std::format("        t{}::\n            id:\"t{}\"\n            description:\"d\"\n            detector::\n                op:\"build\"\n                content:\"stone\"\n                dump_position:\"v{}\"\n",
                                    index, index, index);
        }
        T2D_CHECK(read_rule(distinct).has_value());
        std::string shared = "tutorial::\n    tutorials::\n";
        for (u32 index = 0; index < kMaxTutorialVariables + 1u; ++index) {
            shared += std::format("        t{}::\n            id:\"t{}\"\n            description:\"d\"\n            detector::\n                op:\"build\"\n                content:\"stone\"\n                dump_position:\"same\"\n",
                                  index, index);
        }
        T2D_CHECK(read_rule(shared).has_value());
    }
}

T2D_TEST(build_detectors_compile_to_leaves_and_share_variable_slots) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"aaa"
                    pressed::
                        op:"key"
                        key:"A"
        two::
            id:"two"
            description:"d"
            detector::
                op:"not"
                detectors::
                    only::
                        op:"build"
                        content:"stone"
                        dump_position:"aaa"
        three::
            id:"three"
            description:"d"
            detector::
                op:"or"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"warehouse"
                        dump_position:"bbb"
                    other::
                        op:"build"
                        content:"stone"
                        dump_position:"aaa"
        four::
            id:"four"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                    other::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialProgram& program = *session->program;
    T2D_REQUIRE(program.steps.size() == 4u);
    T2D_CHECK_EQ(program.variables.size(), 2u);
    T2D_CHECK_EQ(program.variables[0], std::string("aaa"));
    T2D_CHECK_EQ(program.variables[1], std::string("bbb"));
    const TutorialStep& one = program.steps[0];
    T2D_REQUIRE(one.leaves.size() == 2u);
    T2D_REQUIRE(one.nodes.size() == 3u);
    T2D_CHECK_EQ(static_cast<u32>(one.leaves[0].op), static_cast<u32>(TutorialOp::Build));
    T2D_CHECK_EQ(one.leaves[0].content, std::string("stone"));
    T2D_CHECK_EQ(one.leaves[0].kind, std::string("drill"));
    T2D_CHECK_EQ(one.leaves[0].dump_position, 0u);
    T2D_CHECK_EQ(static_cast<u32>(one.leaves[1].op), static_cast<u32>(TutorialOp::Key));
    T2D_CHECK_EQ(static_cast<u32>(one.nodes[0].op), static_cast<u32>(TutorialOp::Build));
    T2D_CHECK_EQ(one.nodes[0].leaf, 0u);
    T2D_CHECK_EQ(static_cast<u32>(one.nodes[1].op), static_cast<u32>(TutorialOp::Key));
    T2D_CHECK_EQ(one.nodes[1].leaf, 1u);
    T2D_CHECK_EQ(static_cast<u32>(one.nodes[2].op), static_cast<u32>(TutorialOp::And));
    T2D_REQUIRE(one.nodes[2].children.size() == 2u);
    T2D_CHECK_EQ(one.nodes[2].children[0], 0u);
    T2D_CHECK_EQ(one.nodes[2].children[1], 1u);
    T2D_CHECK_EQ(one.root, 2u);
    const TutorialStep& two = program.steps[1];
    T2D_REQUIRE(two.leaves.size() == 1u && two.nodes.size() == 2u);
    T2D_CHECK_EQ(static_cast<u32>(two.nodes[0].op), static_cast<u32>(TutorialOp::Build));
    T2D_CHECK_EQ(two.leaves[0].dump_position, 0u); // same name, same slot
    T2D_CHECK_EQ(static_cast<u32>(two.nodes[1].op), static_cast<u32>(TutorialOp::Not));
    T2D_CHECK_EQ(two.root, 1u);
    const TutorialStep& three = program.steps[2];
    T2D_REQUIRE(three.leaves.size() == 2u && three.nodes.size() == 3u);
    T2D_CHECK_EQ(three.leaves[0].kind, std::string("warehouse"));
    T2D_CHECK_EQ(three.leaves[0].dump_position, 1u);
    T2D_CHECK_EQ(three.leaves[1].dump_position, 0u);
    T2D_CHECK_EQ(static_cast<u32>(three.nodes[2].op), static_cast<u32>(TutorialOp::Or));
    const TutorialStep& four = program.steps[3];
    T2D_REQUIRE(four.leaves.size() == 2u && four.nodes.size() == 3u);
    T2D_CHECK_EQ(static_cast<u32>(four.nodes[0].op), static_cast<u32>(TutorialOp::Build));
    T2D_CHECK_EQ(static_cast<u32>(four.nodes[1].op), static_cast<u32>(TutorialOp::Key));
    T2D_CHECK_EQ(static_cast<u32>(four.nodes[2].op), static_cast<u32>(TutorialOp::Xor));
    T2D_CHECK_EQ(four.leaves[0].dump_position, static_cast<u32>(kNoTutorialVariable));
    // Nothing has run yet, so every variable reads as None.
    check_tutorial_variable(session->view(), 0, kTutorialValueNone, 0, 0);
    check_tutorial_variable(session->view(), 1, kTutorialValueNone, 0, 0);
}

T2D_TEST(tutorial_variables_are_read_and_written_through_the_view) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                dump_position:"aaa"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    T2D_REQUIRE(view.valid());
    T2D_CHECK_EQ(view.variable_count(), 1u);
    T2D_CHECK_EQ(view.variable_name(0), std::string_view("aaa"));
    T2D_CHECK(view.variable_name(1).empty());
    T2D_CHECK_EQ(view.find_variable("aaa"), std::optional<usize>(0));
    T2D_CHECK_FALSE(view.find_variable("bbb").has_value());
    T2D_CHECK_FALSE(view.find_variable("").has_value());
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    // Out-of-range slots read as None, and writes to them are ignored.
    check_tutorial_variable(view, 1, kTutorialValueNone, 0, 0);
    view.set_variable(0, tutorial_position(7, 9));
    check_tutorial_variable(view, 0, kTutorialValuePosition, 7, 9);
    view.set_variable(1, tutorial_position(3, 4));
    T2D_CHECK_EQ(view.variable_count(), 1u);
    // Writing None clears the value and its coordinates; a kind this build does not know is None too.
    view.set_variable(0, TutorialValue{kTutorialValueNone, 5, 6});
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    view.set_variable(0, tutorial_position(8, 8));
    view.set_variable(0, TutorialValue{42, 1, 2});
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    // The component table is the same contract, with nullable output and out-of-range guards.
    const runtime::content::TutorialFunctions& functions = runtime::content::kTutorialFunctions;
    TutorialValue out{kTutorialValuePosition, 99, 99};
    T2D_CHECK_EQ(functions.variable_get(session->program.get(), &session->data, 0, &out), kTutorialValueNone);
    T2D_CHECK_EQ(out.kind, kTutorialValueNone);
    T2D_CHECK_EQ(out.x, 0);
    T2D_CHECK_EQ(out.y, 0);
    functions.variable_set(session->program.get(), &session->data, 0, tutorial_position(1, 2));
    T2D_CHECK_EQ(functions.variable_get(session->program.get(), &session->data, 0, &out),
                 kTutorialValuePosition);
    T2D_CHECK_EQ(out.x, 1);
    T2D_CHECK_EQ(out.y, 2);
    T2D_CHECK_EQ(functions.variable_get(session->program.get(), &session->data, 0, nullptr),
                 kTutorialValuePosition);
    functions.variable_set(session->program.get(), &session->data, 5, tutorial_position(3, 4));
    check_tutorial_variable(view, 0, kTutorialValuePosition, 1, 2);
    functions.variable_set(session->program.get(), &session->data, 0, TutorialValue{9, 3, 4});
    T2D_CHECK_EQ(functions.variable_get(session->program.get(), &session->data, 0, nullptr),
                 kTutorialValueNone);
    // A view with no data, no program or no table answers as if there were no variables.
    for (const Tutorial& empty : {Tutorial(nullptr, session->program.get(), &functions),
                                  Tutorial(&session->data, nullptr, &functions),
                                  Tutorial(&session->data, session->program.get(), nullptr)}) {
        T2D_CHECK_FALSE(empty.valid());
        T2D_CHECK_EQ(empty.variable_count(), 0u);
        T2D_CHECK(empty.variable_name(0).empty());
        T2D_CHECK_FALSE(empty.find_variable("aaa").has_value());
        check_tutorial_variable(empty, 0, kTutorialValueNone, 0, 0);
        empty.set_variable(0, tutorial_position(1, 2));
        T2D_CHECK_EQ(empty.interpolate("at {aaa}"), std::string("at {aaa}"));
    }
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
}

T2D_TEST(interpolate_replaces_only_set_position_variables) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"Built at {aaa} and {bbb}."
            detector::
                op:"and"
                detectors::
                    first::
                        op:"build"
                        content:"stone"
                        dump_position:"aaa"
                    second::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"bbb"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    T2D_REQUIRE(view.variable_count() == 2u);
    // Unset variables stay as written.
    T2D_CHECK_EQ(view.interpolate("Built at {aaa} and {bbb}."),
                 std::string("Built at {aaa} and {bbb}."));
    view.set_variable(0, tutorial_position(7, 9));
    T2D_CHECK_EQ(view.interpolate("Built at {aaa} and {bbb}."),
                 std::string("Built at (7, 9) and {bbb}."));
    // The same variable several times, and literal outer braces around a replaced name.
    T2D_CHECK_EQ(view.interpolate("{aaa}-{aaa}"), std::string("(7, 9)-(7, 9)"));
    T2D_CHECK_EQ(view.interpolate("{{aaa}}"), std::string("{(7, 9)}"));
    view.set_variable(1, tutorial_position(-2, 13));
    T2D_CHECK_EQ(view.interpolate("{aaa} {bbb}"), std::string("(7, 9) (-2, 13)"));
    // Undeclared names, invalid names, incomplete braces and plain text all stay as written.
    T2D_CHECK_EQ(view.interpolate("{ccc}"), std::string("{ccc}"));
    T2D_CHECK_EQ(view.interpolate("{1bad}"), std::string("{1bad}"));
    T2D_CHECK_EQ(view.interpolate("{aaa"), std::string("{aaa"));
    T2D_CHECK_EQ(view.interpolate("{}"), std::string("{}"));
    T2D_CHECK_EQ(view.interpolate("plain text"), std::string("plain text"));
    T2D_CHECK_EQ(view.interpolate(""), std::string(""));
    // A cleared variable stops replacing again.
    view.set_variable(0, TutorialValue{kTutorialValueNone, 0, 0});
    T2D_CHECK_EQ(view.interpolate("Built at {aaa}."), std::string("Built at {aaa}."));
}

T2D_TEST(tutorial_variable_names_follow_the_ascii_rule) {
    T2D_CHECK(tutorial_variable_name_valid("a"));
    T2D_CHECK(tutorial_variable_name_valid("A"));
    T2D_CHECK(tutorial_variable_name_valid("_"));
    T2D_CHECK(tutorial_variable_name_valid("_a1"));
    T2D_CHECK(tutorial_variable_name_valid("dump_position_2"));
    T2D_CHECK(tutorial_variable_name_valid(std::string(kMaxTutorialVariableNameBytes, 'x')));
    T2D_CHECK_FALSE(tutorial_variable_name_valid(""));
    T2D_CHECK_FALSE(tutorial_variable_name_valid("1bad"));
    T2D_CHECK_FALSE(tutorial_variable_name_valid("bad-name"));
    T2D_CHECK_FALSE(tutorial_variable_name_valid("bad name"));
    T2D_CHECK_FALSE(tutorial_variable_name_valid("bad.name"));
    T2D_CHECK_FALSE(tutorial_variable_name_valid(std::string(kMaxTutorialVariableNameBytes + 1u, 'x')));
    T2D_CHECK_FALSE(tutorial_variable_name_valid("\xc3\xa9"));
}

T2D_TEST(a_persistent_build_detector_latches_on_the_first_matching_event) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"build a drill"
            detector::
                op:"build"
                content:"stone"
                kind:"drill"
                dump_position:"built_at"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    // No events at all (null pointer, or a build count with a null pointer): nothing happens.
    T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK_EQ(session->tick(with_builds(nullptr, 4u), 0.1f), kNone);
    const TutorialBuildEvent wrong_content[] = {{"dirt", "drill", 1, 1}};
    T2D_CHECK_EQ(session->tick(with_builds(wrong_content, 1u), 0.1f), kNone);
    const TutorialBuildEvent wrong_kind[] = {{"stone", "warehouse", 2, 2}};
    T2D_CHECK_EQ(session->tick(with_builds(wrong_kind, 1u), 0.1f), kNone);
    const TutorialBuildEvent anonymous_kind[] = {{"stone", "", 3, 3}};
    T2D_CHECK_EQ(session->tick(with_builds(anonymous_kind, 1u), 0.1f), kNone);
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    T2D_CHECK_EQ(session->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kAdvanced);
    T2D_CHECK(view.complete());
    check_tutorial_variable(view, 0, kTutorialValuePosition, 9, 4);
    // A finished tutorial does not run again, and the variable it wrote is still there.
    T2D_CHECK_EQ(session->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kNone);
    check_tutorial_variable(view, 0, kTutorialValuePosition, 9, 4);
}

T2D_TEST(a_build_detector_without_kind_matches_any_kind) {
    const auto completes = [](const TutorialBuildEvent* events, u32 count) {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"build"
                content:"stone"
)ecfg");
        return session.has_value() && session->tick(with_builds(events, count), 0.1f) == kAdvanced;
    };
    const TutorialBuildEvent drill[] = {{"stone", "drill", 9, 4}};
    const TutorialBuildEvent warehouse[] = {{"stone", "warehouse", 5, 4}};
    const TutorialBuildEvent anonymous[] = {{"stone", "", 1, 2}};
    const TutorialBuildEvent dirt[] = {{"dirt", "drill", 9, 4}};
    T2D_CHECK(completes(drill, 1u));
    T2D_CHECK(completes(warehouse, 1u));
    T2D_CHECK(completes(anonymous, 1u));
    T2D_CHECK_FALSE(completes(dirt, 1u));
    T2D_CHECK_FALSE(completes(nullptr, 1u));
}

T2D_TEST(a_temporary_build_leaf_only_sees_the_frame_of_its_event) {
    const std::optional<Session> temporary = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            detector::
                op:"build"
                content:"stone"
                mode:"temporary"
)ecfg");
    T2D_REQUIRE(temporary.has_value());
    const Tutorial temporary_view = temporary->view();
    T2D_CHECK_EQ(temporary->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kNone);
    T2D_CHECK(temporary_view.judging());
    T2D_CHECK_EQ(temporary->tick(TutorialInput{}, 0.2f), kNone);
    T2D_CHECK_EQ(temporary_view.judge_elapsed(), 0.2f);
    T2D_CHECK_EQ(temporary->tick(TutorialInput{}, 0.3f), kFailed);
    T2D_CHECK_EQ(temporary_view.current(), 0u);
    T2D_CHECK_FALSE(temporary_view.judging());
    // The same tutorial with the default persistent leaf: the event latches, so the judge delay ends
    // with the root still true and the tutorial succeeds.
    const std::optional<Session> persistent = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            detector::
                op:"build"
                content:"stone"
)ecfg");
    T2D_REQUIRE(persistent.has_value());
    T2D_CHECK_EQ(persistent->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kNone);
    T2D_CHECK(persistent->view().judging());
    T2D_CHECK_EQ(persistent->tick(TutorialInput{}, 0.2f), kNone);
    T2D_CHECK_EQ(persistent->tick(TutorialInput{}, 0.3f), kAdvanced);
}

T2D_TEST(build_events_dump_the_first_matching_position_into_a_variable) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"drill"
                dump_position:"pos"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialBuildEvent events[] = {
        {"stone", "warehouse", 1, 1},
        {"stone", "drill", 7, 5},
        {"stone", "drill", 9, 4},
    };
    T2D_CHECK_EQ(session->tick(with_builds(events, 3u), 0.1f), kAdvanced);
    check_tutorial_variable(session->view(), 0, kTutorialValuePosition, 7, 5);
}

T2D_TEST(a_persistent_build_leaf_dumps_once_and_a_temporary_one_dumps_every_match) {
    // Persistent: the first match latches the leaf and writes the variable; later events do not
    // overwrite it. A temporary key leaf makes the root true only on frames with the key down.
    const std::optional<Session> persistent = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"pos"
                    armed::
                        op:"key"
                        key:"A"
                        trigger:"down"
                        mode:"temporary"
)ecfg");
    T2D_REQUIRE(persistent.has_value());
    const Tutorial persistent_view = persistent->view();
    {
        const TutorialInput input = with_builds(kDrillAt9x4, 1u); // no key: root false, leaf latches + dumps
        T2D_CHECK_EQ(persistent->tick(input, 0.1f), kNone);
        check_tutorial_variable(persistent_view, 0, kTutorialValuePosition, 9, 4);
    }
    {
        const TutorialBuildEvent later[] = {{"stone", "drill", 2, 2}};
        TutorialInput input = with_builds(later, 1u);
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(persistent->tick(input, 0.1f), kNone);
        T2D_CHECK(persistent_view.judging());
        check_tutorial_variable(persistent_view, 0, kTutorialValuePosition, 9, 4);
    }
    {
        TutorialInput input{};
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(persistent->tick(input, 0.5f), kAdvanced);
        check_tutorial_variable(persistent_view, 0, kTutorialValuePosition, 9, 4);
    }
    // Temporary: every matching event writes its position again while the judge delay runs.
    const std::optional<Session> temporary = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:1.0
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"pos"
                        mode:"temporary"
                    armed::
                        op:"key"
                        key:"A"
                        trigger:"down"
                        mode:"temporary"
)ecfg");
    T2D_REQUIRE(temporary.has_value());
    const Tutorial temporary_view = temporary->view();
    {
        const TutorialBuildEvent first[] = {{"stone", "drill", 1, 1}};
        TutorialInput input = with_builds(first, 1u);
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(temporary->tick(input, 0.1f), kNone);
        T2D_CHECK(temporary_view.judging());
        check_tutorial_variable(temporary_view, 0, kTutorialValuePosition, 1, 1);
    }
    {
        const TutorialBuildEvent second[] = {{"stone", "drill", 2, 2}};
        TutorialInput input = with_builds(second, 1u);
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(temporary->tick(input, 0.2f), kNone);
        check_tutorial_variable(temporary_view, 0, kTutorialValuePosition, 2, 2);
    }
    {
        const TutorialBuildEvent third[] = {{"stone", "drill", 3, 3}};
        TutorialInput input = with_builds(third, 1u);
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(temporary->tick(input, 0.9f), kAdvanced);
        check_tutorial_variable(temporary_view, 0, kTutorialValuePosition, 3, 3);
    }
}

T2D_TEST(a_build_detector_combines_with_keys_and_nested_operators) {
    // AND(build persistent, key press): the build latches in the first frame, the key completes the
    // tutorial in a later frame, and the variable written by the build stays.
    const std::optional<Session> persistent = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"pos"
                    confirm::
                        op:"key"
                        key:"A"
)ecfg");
    T2D_REQUIRE(persistent.has_value());
    {
        const TutorialInput input = with_builds(kDrillAt9x4, 1u);
        T2D_CHECK_EQ(persistent->tick(input, 0.1f), kNone);
        check_tutorial_variable(persistent->view(), 0, kTutorialValuePosition, 9, 4);
    }
    {
        Keys keys;
        keys.press(TutorialKey::A);
        T2D_CHECK_EQ(persistent->tick(keys.input, 0.1f), kAdvanced);
        check_tutorial_variable(persistent->view(), 0, kTutorialValuePosition, 9, 4);
    }
    // Nested: AND(key press, OR(build drill, build warehouse)) completes in the frame where the key
    // and either build arrive.
    for (const std::string_view kind : {"drill", "warehouse"}) {
        const std::optional<Session> nested = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    confirm::
                        op:"key"
                        key:"A"
                    either::
                        op:"or"
                        detectors::
                            drill::
                                op:"build"
                                content:"stone"
                                kind:"drill"
                            warehouse::
                                op:"build"
                                content:"stone"
                                kind:"warehouse"
)ecfg");
        T2D_REQUIRE(nested.has_value());
        const TutorialBuildEvent event[] = {{"stone", kind, 4, 6}};
        Keys keys;
        keys.press(TutorialKey::A);
        TutorialInput input = keys.input;
        input.builds = event;
        input.build_count = 1u;
        T2D_CHECK_MSG(nested->tick(input, 0.1f) == kAdvanced, "{} did not satisfy the nested OR", kind);
    }
    // XOR of two temporary build leaves: exactly one built content satisfies it, both in one frame
    // do not (they are temporary so the frame that saw both does not latch them for good).
    const std::optional<Session> either_one = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    drill::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        mode:"temporary"
                    warehouse::
                        op:"build"
                        content:"stone"
                        kind:"warehouse"
                        mode:"temporary"
)ecfg");
    T2D_REQUIRE(either_one.has_value());
    {
        const TutorialBuildEvent both[] = {{"stone", "drill", 1, 1}, {"stone", "warehouse", 2, 2}};
        T2D_CHECK_EQ(either_one->tick(with_builds(both, 2u), 0.1f), kNone);
    }
    {
        const TutorialBuildEvent one[] = {{"stone", "drill", 1, 1}};
        T2D_CHECK_EQ(either_one->tick(with_builds(one, 1u), 0.1f), kAdvanced);
    }
}

T2D_TEST(tutorial_variables_survive_advance_retry_and_branch) {
    // Advance: a finished tutorial keeps the variables it dumped for the next one.
    const std::optional<Session> advance = session_of(R"ecfg(tutorial::
    tutorials::
        first::
            id:"first"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"drill"
                dump_position:"pos"
        second::
            id:"second"
            description:"d"
            detector::
                op:"key"
                key:"C"
)ecfg");
    T2D_REQUIRE(advance.has_value());
    T2D_CHECK_EQ(advance->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kAdvanced);
    T2D_CHECK_EQ(advance->view().id(), std::string_view("second"));
    check_tutorial_variable(advance->view(), 0, kTutorialValuePosition, 9, 4);
    Keys keys;
    keys.press(TutorialKey::C);
    T2D_CHECK_EQ(advance->tick(keys.input, 0.1f), kAdvanced);
    T2D_CHECK(advance->view().complete());
    check_tutorial_variable(advance->view(), 0, kTutorialValuePosition, 9, 4);

    // Retry: the failed tutorial resets its latches and counters, not its variables.
    const std::optional<Session> retry = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            retry:true
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"pos"
                    armed::
                        op:"key"
                        key:"A"
                        trigger:"down"
                        mode:"temporary"
)ecfg");
    T2D_REQUIRE(retry.has_value());
    {
        TutorialInput input = with_builds(kDrillAt9x4, 1u);
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(retry->tick(input, 0.1f), kNone);
        T2D_CHECK(retry->view().judging());
        check_tutorial_variable(retry->view(), 0, kTutorialValuePosition, 9, 4);
    }
    {
        T2D_CHECK_EQ(retry->tick(TutorialInput{}, 0.5f), kRetried);
        T2D_CHECK_EQ(retry->view().current(), 0u);
        T2D_CHECK_FALSE(retry->view().judging());
        T2D_CHECK_EQ(retry->view().latched(), 0u);
        check_tutorial_variable(retry->view(), 0, kTutorialValuePosition, 9, 4);
    }

    // Branch: jumping to another tutorial keeps the variables as well.
    const std::optional<Session> branch = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            on_fail:"two"
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"drill"
                        dump_position:"pos"
                    armed::
                        op:"key"
                        key:"A"
                        trigger:"down"
                        mode:"temporary"
        two::
            id:"two"
            description:"d"
            detector::
                op:"key"
                key:"B"
)ecfg");
    T2D_REQUIRE(branch.has_value());
    {
        TutorialInput input = with_builds(kDrillAt9x4, 1u);
        input.down[key_index(TutorialKey::A)] = 1;
        T2D_CHECK_EQ(branch->tick(input, 0.1f), kNone);
        T2D_CHECK(branch->view().judging());
    }
    {
        T2D_CHECK_EQ(branch->tick(TutorialInput{}, 0.5f), kBranched);
        T2D_CHECK_EQ(branch->view().id(), std::string_view("two"));
        check_tutorial_variable(branch->view(), 0, kTutorialValuePosition, 9, 4);
        Keys b;
        b.press(TutorialKey::B);
        T2D_CHECK_EQ(branch->tick(b.input, 0.1f), kAdvanced);
        check_tutorial_variable(branch->view(), 0, kTutorialValuePosition, 9, 4);
    }
}

T2D_TEST(restore_clears_the_variables_and_they_can_be_set_again) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"Built at {pos}."
            detector::
                op:"build"
                content:"stone"
                kind:"drill"
                dump_position:"pos"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    T2D_CHECK_EQ(session->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kAdvanced);
    check_tutorial_variable(view, 0, kTutorialValuePosition, 9, 4);
    T2D_CHECK_EQ(view.interpolate("Built at {pos}."), std::string("Built at (9, 4)."));
    // Restoring wipes the variables: a save carries the progress it names, not old values.
    view.restore(0, 0, false, 0.0f, {});
    T2D_CHECK_EQ(view.current(), 0u);
    T2D_CHECK_FALSE(view.complete());
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    T2D_CHECK_EQ(view.interpolate("Built at {pos}."), std::string("Built at {pos}."));
    // Ticking after the restore without an event does not bring the old value back.
    T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK_EQ(view.current(), 0u);
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    // Setting a variable after the restore works, and a new matching event replaces it.
    view.set_variable(0, tutorial_position(3, 5));
    check_tutorial_variable(view, 0, kTutorialValuePosition, 3, 5);
    T2D_CHECK_EQ(view.interpolate("Built at {pos}."), std::string("Built at (3, 5)."));
    T2D_CHECK_EQ(session->tick(with_builds(kDrillAt9x4, 1u), 0.1f), kAdvanced);
    check_tutorial_variable(view, 0, kTutorialValuePosition, 9, 4);
}

T2D_TEST(the_requirement_of_a_build_detector_names_the_built_content_in_every_language) {
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        drill::
            id:"drill"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"drill"
                dump_position:"built_at"
        warehouse::
            id:"warehouse"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"warehouse"
        plain::
            id:"plain"
            description:"d"
            detector::
                op:"build"
                content:"stone"
        bench::
            id:"bench"
            description:"d"
            detector::
                op:"build"
                content:"bench"
        nested::
            id:"nested"
            description:"d"
            detector::
                op:"and"
                detectors::
                    built::
                        op:"build"
                        content:"stone"
                        kind:"warehouse"
                    press::
                        op:"key"
                        key:"W"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialProgram& program = *session->program;
    T2D_REQUIRE(program.steps.size() == 5u);
    const auto text_of = [&](usize index) { return tutorial_requirement_text(program.steps[index], locale); };
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(text_of(0), std::string("BUILD STONE"));
    T2D_CHECK_EQ(text_of(1), std::string("BUILD STONE WAREHOUSE"));
    T2D_CHECK_EQ(text_of(2), std::string("BUILD STONE"));
    T2D_CHECK_EQ(text_of(3), std::string("BUILD bench"));
    T2D_CHECK_EQ(text_of(4), std::string("BUILD STONE WAREHOUSE AND PRESS W"));
    // The requirement never mentions the dump_position variable or a {placeholder}.
    for (usize index = 0; index < program.steps.size(); ++index) {
        const std::string text = text_of(index);
        T2D_CHECK_MSG(text.find('{') == std::string::npos && text.find("built_at") == std::string::npos,
                      "step {} mentions a variable: '{}'", index, text);
    }
    locale.set_language(t2d::Language::SimplifiedChinese);
    T2D_CHECK_EQ(text_of(0), std::string("建造 石头"));
    T2D_CHECK_EQ(text_of(1), std::string("建造 石头仓库"));
    T2D_CHECK_EQ(text_of(2), std::string("建造 石头"));
    T2D_CHECK_EQ(text_of(3), std::string("建造 bench"));
    T2D_CHECK_EQ(text_of(4), std::string("建造 石头仓库 且 按下 W"));
    locale.set_language(t2d::Language::TraditionalChinese);
    T2D_CHECK_EQ(text_of(0), std::string("建造 石頭"));
    T2D_CHECK_EQ(text_of(1), std::string("建造 石頭倉庫"));
    T2D_CHECK_EQ(text_of(4), std::string("建造 石頭倉庫 且 按下 W"));
}

T2D_TEST(a_build_event_advances_at_most_one_tutorial_per_frame) {
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        first::
            id:"first"
            description:"d"
            detector::
                op:"build"
                content:"stone"
        second::
            id:"second"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"warehouse"
        third::
            id:"third"
            description:"d"
            detector::
                op:"key"
                key:"C"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialBuildEvent warehouse[] = {{"stone", "warehouse", 5, 4}};
    T2D_CHECK_EQ(session->tick(with_builds(warehouse, 1u), 0.1f), kAdvanced);
    T2D_CHECK_EQ(session->view().current(), 1u); // the second tutorial sees the same event next frame
    T2D_CHECK_EQ(session->tick(with_builds(warehouse, 1u), 0.1f), kAdvanced);
    T2D_CHECK_EQ(session->view().current(), 2u);
    Keys keys;
    keys.press(TutorialKey::C);
    T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    T2D_CHECK(session->view().complete());
}

// --- the layer side: build.completed listeners, the tutorial inbox and TUTS version 2 ---------------

const char* const kSaveVariable = R"ecfg(tutorial::
    tutorials::
        build_one::
            id:"build_one"
            description:"Built at {built_at}."
            detector::
                op:"build"
                content:"stone"
                kind:"structure"
                dump_position:"built_at"
        done::
            id:"done"
            description:"done"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg";

T2D_TEST(the_layer_hears_a_finished_build_and_hands_it_to_the_tutorials) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_warehouse("stone", 100);
    content.add_structure("stone");
    content.add_task_block("task_block");
    MineLayer layer(0, LayerShape{8, 8, 3}, 3);
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        build_drill::
            id:"build_drill"
            description:"Drill built at {built_at}. Press C to centre the view."
            detector::
                op:"build"
                kind:"warehouse"
                content:"stone"
                dump_position:"built_at"
        centred::
            id:"centred"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    LayerBuildReport report;
    Tile* task_plot = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task_plot != nullptr);
    const Tutorial tutorial = task_plot->tutorial();
    T2D_REQUIRE(tutorial.valid());
    // The layer's own build listener is the only trigger on a layer built on its own.
    T2D_CHECK_EQ(layer.events().trigger_count(kBuildCompletedEvent), 1u);

    // A build of structure::stone fires build.completed, but its kind is not the warehouse the detector
    // names: nothing moves and no variable is written.
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          block_at(ContentKind::Structure, "stone", 1, 5, 1), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    check_tutorial_variable(tutorial, 0, kTutorialValueNone, 0, 0);

    // A warehouse::stone at (5,4) is the kind the detector names: tick() only fires and holds the event,
    // and tick_tutorials() hands it over: the tutorial advances and dumps the anchor cell.
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          block_at(ContentKind::Warehouse, "stone", 1, 5, 4), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u); // build events are not applied by tick()
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("centred"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 5, 4);
    T2D_CHECK_EQ(tutorial.interpolate("Drill built at {built_at}. Press C to centre the view."),
                 std::string("Drill built at (5, 4). Press C to centre the view."));
    // The event was consumed by that call: the next tick_tutorials has nothing left to give.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("centred"));
    // Pressing C finishes the chain; the variable the block wrote is still there.
    Keys keys;
    keys.press(TutorialKey::C);
    T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.016f), 1u);
    T2D_CHECK(tutorial.complete());
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 5, 4);
}

T2D_TEST(a_batch_of_build_events_uses_the_first_matching_one_in_placement_order) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_structure("stone");
    content.add_warehouse("stone", 100);
    content.add_task_block("task_block");
    MineLayer layer(0, LayerShape{8, 8, 3}, 3);
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        first::
            id:"first"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                dump_position:"pos"
        second::
            id:"second"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"warehouse"
                dump_position:"pos"
        third::
            id:"third"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    LayerBuildReport report;
    Tile* task_plot = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task_plot != nullptr);
    const Tutorial tutorial = task_plot->tutorial();
    T2D_REQUIRE(tutorial.valid());
    // Two builds finish on the same tick: both events wait for the next tutorial tick.
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          block_at(ContentKind::Structure, "stone", 1, 5, 1), 1.0f, &report) !=
                nullptr);
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          block_at(ContentKind::Warehouse, "stone", 1, 5, 4), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("second"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 5, 1); // the first event matched
    // The batch is gone: the second tutorial does not see the warehouse event that was in it.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("second"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 5, 1);
    // A later warehouse build is a new batch: the second tutorial matches it and writes (5, 5).
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          block_at(ContentKind::Warehouse, "stone", 1, 5, 5), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("third"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 5, 5);
}

T2D_TEST(an_event_fired_directly_on_the_layer_has_no_kind_and_matches_an_unkinded_detector) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_structure("stone");
    content.add_warehouse("stone", 100);
    content.add_task_block("task_block");
    // A detector without a kind matches an externally fired event: it has no kind...
    {
        MineLayer layer(0, LayerShape{8, 8, 3}, 3);
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        any_stone::
            id:"any_stone"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                dump_position:"pos"
        done::
            id:"done"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
        T2D_REQUIRE(rule.has_value());
        PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
        block.tutorial = *rule;
        LayerBuildReport report;
        Tile* task_plot = layer.place(content.registry, content.definitions, block, &report);
        T2D_REQUIRE(task_plot != nullptr);
        T2D_CHECK_EQ(layer.events().trigger_count(kBuildCompletedEvent), 1u);
        // Only the layer's own listener runs: fire returns 1, and the event is in the tutorial inbox.
        T2D_CHECK_EQ(layer.events().fire(kBuildCompletedEvent, "stone", GridPos{4, 4}), 1u);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        T2D_CHECK_EQ(task_plot->tutorial().id(), std::string_view("done"));
        check_tutorial_variable(task_plot->tutorial(), 0, kTutorialValuePosition, 4, 4);
    }
    // ...while a detector that names a kind does not match it (the event has no kind).
    {
        MineLayer layer(0, LayerShape{8, 8, 3}, 3);
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        typed::
            id:"typed"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"warehouse"
                dump_position:"pos"
        done::
            id:"done"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
        T2D_REQUIRE(rule.has_value());
        PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
        block.tutorial = *rule;
        LayerBuildReport report;
        Tile* task_plot = layer.place(content.registry, content.definitions, block, &report);
        T2D_REQUIRE(task_plot != nullptr);
        T2D_CHECK_EQ(layer.events().fire(kBuildCompletedEvent, "stone", GridPos{4, 4}), 1u);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
        T2D_REQUIRE(task_plot->tutorial().current() == 0u);
        check_tutorial_variable(task_plot->tutorial(), 0, kTutorialValueNone, 0, 0);
        // A real warehouse::stone build carries the kind the detector names.
        T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                              block_at(ContentKind::Warehouse, "stone", 1, 5, 4), 0.0f,
                                              &report) != nullptr);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        T2D_CHECK_EQ(task_plot->tutorial().id(), std::string_view("done"));
        check_tutorial_variable(task_plot->tutorial(), 0, kTutorialValuePosition, 5, 4);
    }
}

T2D_TEST(the_layers_build_listener_moves_with_its_event_table_and_goes_with_the_layer) {
    LayerFixture content;
    content.add_floor("dirt");
    auto layer = std::make_unique<MineLayer>(0, LayerShape{6, 6, 2}, 9);
    T2D_CHECK_EQ(layer->events().trigger_count(kBuildCompletedEvent), 1u);
    // Moving to another table: the listener is submitted to the new one and removed from the old one.
    auto first = std::make_shared<EventTable>();
    layer->use_events(first);
    T2D_CHECK(&layer->events() == first.get());
    T2D_CHECK_EQ(first->trigger_count(kBuildCompletedEvent), 1u);
    auto second = std::make_shared<EventTable>();
    layer->use_events(second);
    T2D_CHECK_EQ(first->trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(second->trigger_count(kBuildCompletedEvent), 1u);
    // Switching to the same table again does not double the listener.
    layer->use_events(second);
    T2D_CHECK_EQ(second->trigger_count(kBuildCompletedEvent), 1u);
    // A null table gives the layer a fresh table of its own: the old table loses the listener.
    layer->use_events(nullptr);
    T2D_CHECK(&layer->events() != second.get());
    T2D_CHECK_EQ(second->trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(layer->events().trigger_count(kBuildCompletedEvent), 1u);
    // Destroying the layer removes its listener from the table it is on.
    auto third = std::make_shared<EventTable>();
    layer->use_events(third);
    T2D_CHECK_EQ(third->trigger_count(kBuildCompletedEvent), 1u);
    layer.reset();
    T2D_CHECK_EQ(third->trigger_count(kBuildCompletedEvent), 0u);

    // A world shares one table with the layer it plays: the layer's listener is on it, moves with
    // world.use_events, and goes when the layer does.
    const auto empty_generator = [](u64, i32 index) {
        LayerSpec spec;
        spec.index = index;
        spec.shape = LayerShape{6, 6, 2};
        return spec;
    };
    auto world = std::make_unique<MineWorld>(5, LayerShape{6, 6, 2});
    world->set_generator(empty_generator);
    T2D_CHECK_EQ(world->events().trigger_count(kBuildCompletedEvent), 0u);
    (void)world->enter(0, content.registry, content.definitions);
    T2D_CHECK_EQ(world->events().trigger_count(kBuildCompletedEvent), 1u);
    T2D_CHECK(&world->layer().events() == &world->events());
    auto game = std::make_shared<EventTable>();
    world->use_events(game);
    T2D_CHECK_EQ(game->trigger_count(kBuildCompletedEvent), 1u);
    T2D_CHECK_EQ(world->events().trigger_count(kBuildCompletedEvent), 1u);
    world->use_events(nullptr);
    T2D_CHECK_EQ(game->trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(world->events().trigger_count(kBuildCompletedEvent), 1u);
    world->use_events(game);
    T2D_CHECK_EQ(game->trigger_count(kBuildCompletedEvent), 1u);
    world.reset();
    T2D_CHECK_EQ(game->trigger_count(kBuildCompletedEvent), 0u);

    // Installing a layer built elsewhere moves its listener onto the world's table too.
    auto incoming = std::make_unique<MineLayer>(0, LayerShape{6, 6, 2}, 3);
    auto incoming_table = std::make_shared<EventTable>();
    incoming->use_events(incoming_table);
    T2D_CHECK_EQ(incoming_table->trigger_count(kBuildCompletedEvent), 1u);
    auto installed = std::make_unique<MineWorld>(5, LayerShape{6, 6, 2});
    installed->install_layer(std::move(incoming), LayerBuildReport{});
    T2D_CHECK_EQ(incoming_table->trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(installed->events().trigger_count(kBuildCompletedEvent), 1u);
    installed.reset();
}

T2D_TEST(tuts_v2_saves_the_dumped_variables_and_restores_them_by_name) {
    LayerFixture content;
    content.add_task_block("task_block");
    content.add_structure("stone");
    const std::optional<LayerRules> rules = layer_rules_of(save_layer_text(kSaveVariable));
    T2D_REQUIRE(rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    const Tutorial tutorial = layer.plots()[0]->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(tutorial.variable_count(), 1u);
    // A zero-second structure::stone build at (5,4) fires build.completed at once; the next
    // tick_tutorials hands the event over, the tutorial advances and dumps the cell.
    LayerBuildReport build_report;
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          block_at(ContentKind::Structure, "stone", 1, 5, 4), 0.0f,
                                          &build_report) != nullptr);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("done"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 5, 4);
    T2D_CHECK_EQ(tutorial.interpolate("Built at {built_at}."), std::string("Built at (5, 4)."));

    const t2d::save::File file = save_tutorial_world(content, *world);
    {
        const t2d::save::Chunk* chunk = file.find(game_save_chunk::kTutorials);
        T2D_REQUIRE(chunk != nullptr);
        T2D_CHECK_EQ(chunk->version, kTutorialsChunkVersion);
        t2d::save::Reader reader(chunk->payload);
        t2d::u32 count = 0;
        t2d::u32 plot = 9;
        t2d::u32 current = 9;
        std::string id;
        t2d::u32 latched = 9;
        t2d::u8 judging = 9;
        t2d::f32 judge_elapsed = -1.0f;
        t2d::u32 elapsed_count = 9;
        t2d::f32 elapsed = -1.0f;
        t2d::u32 variable_count = 9;
        std::string variable_name;
        t2d::u8 kind = 9;
        t2d::i32 x = 0;
        t2d::i32 y = 0;
        T2D_REQUIRE(reader.read_u32(count));
        T2D_REQUIRE(reader.read_u32(plot));
        T2D_REQUIRE(reader.read_u32(current));
        T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
        T2D_REQUIRE(reader.read_u32(latched));
        T2D_REQUIRE(reader.read_u8(judging));
        T2D_REQUIRE(reader.read_f32(judge_elapsed));
        T2D_REQUIRE(reader.read_u32(elapsed_count));
        T2D_REQUIRE(reader.read_f32(elapsed));
        T2D_REQUIRE(reader.read_u32(variable_count));
        T2D_REQUIRE(reader.read_string(variable_name, runtime::content::kMaxTutorialVariableNameBytes));
        T2D_REQUIRE(reader.read_u8(kind));
        T2D_REQUIRE(reader.read_i32(x));
        T2D_REQUIRE(reader.read_i32(y));
        T2D_CHECK_EQ(count, 1u);
        T2D_CHECK_EQ(plot, 0u);
        T2D_CHECK_EQ(current, 1u);
        T2D_CHECK_EQ(id, std::string("done"));
        T2D_CHECK_EQ(latched, 0u);
        T2D_CHECK_EQ(static_cast<unsigned>(judging), 0u);
        T2D_CHECK_EQ(judge_elapsed, 0.0f);
        T2D_CHECK_EQ(elapsed_count, 1u);
        T2D_CHECK_EQ(elapsed, 0.0f);
        T2D_CHECK_EQ(variable_count, 1u);
        T2D_CHECK_EQ(variable_name, std::string("built_at"));
        T2D_CHECK_EQ(static_cast<unsigned>(kind),
                     static_cast<unsigned>(runtime::content::kTutorialValuePosition));
        T2D_CHECK_EQ(x, 5);
        T2D_CHECK_EQ(y, 4);
        T2D_CHECK(reader.empty());
    }
    // Same content: the record loads, the variable comes back by name, and the description interpolates
    // it again.
    {
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.id(), std::string_view("done"));
        check_tutorial_variable(restored, 0, kTutorialValuePosition, 5, 4);
        T2D_CHECK_EQ(restored.interpolate("Built at {built_at}."), std::string("Built at (5, 4)."));
        // The restored chain finishes with C, and the variable is still the block's.
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(loaded->world->layer().tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(restored.complete());
        check_tutorial_variable(restored, 0, kTutorialValuePosition, 5, 4);
    }
    // The content reorders the chain: the saved tutorial (done) is now first, found by id, and the
    // variable comes back by name too.
    {
        const std::optional<LayerRules> reordered = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        done::
            id:"done"
            description:"done"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        build_one::
            id:"build_one"
            description:"Built at {built_at}."
            detector::
                op:"build"
                content:"stone"
                kind:"structure"
                dump_position:"built_at"
)ecfg"));
        T2D_REQUIRE(reordered.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*reordered);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_CHECK_EQ(restored.current(), 0u);
        T2D_CHECK_EQ(restored.id(), std::string_view("done"));
        check_tutorial_variable(restored, 0, kTutorialValuePosition, 5, 4);
    }
    // The content removes the variable's declaration: the record loads, the variable is dropped, and
    // the warning names it. The saved tutorial id (done) is still found, so that part is clean.
    {
        const std::optional<LayerRules> no_variable = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        build_one::
            id:"build_one"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                kind:"structure"
        done::
            id:"done"
            description:"done"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg"));
        T2D_REQUIRE(no_variable.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*no_variable);
        T2D_REQUIRE(loaded.has_value());
        T2D_REQUIRE(report.warnings.size() == 1u);
        T2D_CHECK_MSG(report.warnings[0] == "the tutorial variable 'built_at' is no longer defined; dropped",
                      "{}", report.warnings[0]);
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_REQUIRE(restored.valid());
        T2D_CHECK_EQ(restored.id(), std::string_view("done"));
        T2D_CHECK_EQ(restored.variable_count(), 0u);
    }
    // The content changes the shape of the saved tutorial: its progress restarts (with a warning), but
    // the variable is still declared and restored anyway.
    {
        const std::optional<LayerRules> reshaped = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        build_one::
            id:"build_one"
            description:"Built at {built_at}."
            detector::
                op:"build"
                content:"stone"
                kind:"structure"
                dump_position:"built_at"
        done::
            id:"done"
            description:"done"
            detector::
                op:"and"
                detectors::
                    c::
                        op:"key"
                        key:"C"
                        trigger:"press"
                    d::
                        op:"key"
                        key:"D"
                        trigger:"press"
)ecfg"));
        T2D_REQUIRE(reshaped.has_value());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*reshaped);
        T2D_REQUIRE(loaded.has_value());
        T2D_REQUIRE(report.warnings.size() == 1u);
        T2D_CHECK_MSG(report.warnings[0].find("changed shape; its progress restarted") != std::string::npos,
                      "{}", report.warnings[0]);
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_CHECK_EQ(restored.id(), std::string_view("done"));
        T2D_CHECK_EQ(restored.current(), 1u);
        check_tutorial_variable(restored, 0, kTutorialValuePosition, 5, 4);
    }
    // The saved chain is complete and the content appends a tutorial: the variable the block wrote is
    // still written, and restored, after every tutorial is done.
    {
        const std::unique_ptr<MineWorld> finished = enter_tutorial_world(content, *rules);
        T2D_REQUIRE(finished != nullptr);
        MineLayer& finished_layer = finished->layer();
        const Tutorial finished_tutorial = finished_layer.plots()[0]->tutorial();
        LayerBuildReport finished_report;
        T2D_REQUIRE(finished_layer.place_sys_building(content.registry, content.definitions,
                                                       block_at(ContentKind::Structure, "stone", 1, 5, 4), 0.0f,
                                                       &finished_report) != nullptr);
        T2D_CHECK_EQ(finished_layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(finished_layer.tick_tutorials(keys.input, 0.016f), 1u);
        T2D_CHECK(finished_tutorial.complete());
        const t2d::save::File done_file = save_tutorial_world(content, *finished);
        const t2d::save::Chunk* chunk = done_file.find(game_save_chunk::kTutorials);
        T2D_REQUIRE(chunk != nullptr);
        t2d::save::Reader reader(chunk->payload);
        t2d::u32 count = 0;
        t2d::u32 plot = 9;
        t2d::u32 current = 9;
        std::string id = "x";
        t2d::u32 latched = 9;
        t2d::u8 judging = 9;
        t2d::f32 judge_elapsed = -1.0f;
        t2d::u32 elapsed_count = 9;
        t2d::u32 variable_count = 9;
        std::string variable_name;
        t2d::u8 kind = 9;
        t2d::i32 x = 0;
        t2d::i32 y = 0;
        T2D_REQUIRE(reader.read_u32(count));
        T2D_REQUIRE(reader.read_u32(plot));
        T2D_REQUIRE(reader.read_u32(current));
        T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
        T2D_REQUIRE(reader.read_u32(latched));
        T2D_REQUIRE(reader.read_u8(judging));
        T2D_REQUIRE(reader.read_f32(judge_elapsed));
        T2D_REQUIRE(reader.read_u32(elapsed_count));
        T2D_REQUIRE(reader.read_u32(variable_count));
        T2D_REQUIRE(reader.read_string(variable_name, runtime::content::kMaxTutorialVariableNameBytes));
        T2D_REQUIRE(reader.read_u8(kind));
        T2D_REQUIRE(reader.read_i32(x));
        T2D_REQUIRE(reader.read_i32(y));
        T2D_CHECK_EQ(count, 1u);
        T2D_CHECK_EQ(plot, 0u);
        T2D_CHECK_EQ(current, 2u);
        T2D_CHECK(id.empty());
        T2D_CHECK_EQ(latched, 0u);
        T2D_CHECK_EQ(static_cast<unsigned>(judging), 0u);
        T2D_CHECK_EQ(judge_elapsed, 0.0f);
        T2D_CHECK_EQ(elapsed_count, 0u);
        T2D_CHECK_EQ(variable_count, 1u);
        T2D_CHECK_EQ(variable_name, std::string("built_at"));
        T2D_CHECK_EQ(static_cast<unsigned>(kind),
                     static_cast<unsigned>(runtime::content::kTutorialValuePosition));
        T2D_CHECK_EQ(x, 5);
        T2D_CHECK_EQ(y, 4);
        T2D_CHECK(reader.empty());
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(done_file, content.registry, content.definitions, &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.warnings.empty());
        const Tutorial restored = loaded->world->layer().plots()[0]->tutorial();
        T2D_CHECK(restored.complete());
        check_tutorial_variable(restored, 0, kTutorialValuePosition, 5, 4);
    }
}

// --- container detectors (docs/GAME_DESIGN.md section 1.61) ---------------------------------------

/// One fake world for the container probe: (x, y, item) -> stock; a missing or taken entry is found=false.
struct ContainerProbeState {
    struct Stock {
        i32 x = 0;
        i32 y = 0;
        u32 item = 0;
        u32 count = 0;
        bool present = false;
    };
    std::vector<Stock> stocks;
    u32 calls = 0;

    static bool lookup(void* context, i32 x, i32 y, u32 item, u32* out) {
        ContainerProbeState& self = *static_cast<ContainerProbeState*>(context);
        ++self.calls;
        if (out != nullptr) *out = 0;
        for (const Stock& stock : self.stocks) {
            if (stock.present && stock.x == x && stock.y == y && stock.item == item) {
                if (out != nullptr) *out = stock.count;
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] TutorialContainerProbe probe() {
        TutorialContainerProbe result;
        result.context = this;
        result.count = &ContainerProbeState::lookup;
        return result;
    }
    void put(i32 x, i32 y, u32 item, u32 count) {
        for (Stock& stock : stocks) {
            if (stock.x == x && stock.y == y && stock.item == item) {
                stock.count = count;
                stock.present = true;
                return;
            }
        }
        stocks.push_back(Stock{x, y, item, count, true});
    }
    void take(i32 x, i32 y, u32 item) {
        for (Stock& stock : stocks) {
            if (stock.x == x && stock.y == y && stock.item == item) stock.present = false;
        }
    }
};

[[nodiscard]] TutorialInput with_containers(const TutorialContainerProbe* probe) {
    TutorialInput input{};
    input.containers = probe;
    return input;
}

[[nodiscard]] std::optional<Session> session_with(std::string_view text, const ContentRegistry* registry) {
    const std::optional<TutorialRule> rule = read_rule(text);
    if (!rule.has_value()) return std::nullopt;
    Session session;
    session.program = build_tutorial_program(*rule, registry);
    if (session.program == nullptr) return std::nullopt;
    return session;
}

const TutorialBuildEvent kCrateAt5x4[] = {{"crate", "", 5, 4}};

/// A build leaf declaring crate_at, then a count leaf watching stone in that container (count 5).
const char* const kContainerCountWatch = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                count:5
                item:"stone"
)ecfg";

/// The same with a track:add leaf (no count).
const char* const kContainerAddWatch = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg";

T2D_TEST(a_container_detector_parses_defaults_tracks_and_forward_targets) {
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        add_stone::
            id:"add_stone"
            description:"d"
            detector::
                op:"and"
                detectors::
                    grew::
                        op:"container"
                        target:"crate_at"
                        track:"add"
                        item:"stone"
                    pressed::
                        op:"key"
                        key:"B"
        hold_five::
            id:"hold_five"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
                mode:"temporary"
        later::
            id:"later"
            description:"d"
            detector::
                op:"container"
                target:"later_at"
                track:"count"
                count:2
                item:"stone"
        declares_later::
            id:"declares_later"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                dump_position:"later_at"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    T2D_REQUIRE(rule->tutorials.size() == 5u);
    const TutorialDetector& add = rule->tutorials[1].detector;
    T2D_CHECK_EQ(static_cast<u32>(add.op), static_cast<u32>(TutorialOp::And));
    T2D_REQUIRE(add.children.size() == 2u);
    T2D_CHECK_EQ(static_cast<u32>(add.children[0].op), static_cast<u32>(TutorialOp::Container));
    T2D_CHECK_EQ(static_cast<u32>(add.children[0].persistence),
                 static_cast<u32>(TutorialPersistence::Persistent));
    T2D_CHECK_EQ(add.children[0].target, std::string("crate_at"));
    T2D_CHECK_EQ(add.children[0].track, std::string("add"));
    T2D_CHECK_EQ(add.children[0].item, std::string("stone"));
    T2D_CHECK_EQ(add.children[0].count, 0u);
    const TutorialDetector& hold = rule->tutorials[2].detector;
    T2D_CHECK_EQ(static_cast<u32>(hold.op), static_cast<u32>(TutorialOp::Container));
    T2D_CHECK_EQ(static_cast<u32>(hold.persistence), static_cast<u32>(TutorialPersistence::Temporary));
    T2D_CHECK_EQ(hold.target, std::string("crate_at"));
    T2D_CHECK_EQ(hold.track, std::string("count"));
    T2D_CHECK_EQ(hold.item, std::string("stone"));
    T2D_CHECK_EQ(hold.count, 5u);
    // The target may name a dump_position a later tutorial declares (forward reference).
    const TutorialDetector& later = rule->tutorials[3].detector;
    T2D_CHECK_EQ(static_cast<u32>(later.op), static_cast<u32>(TutorialOp::Container));
    T2D_CHECK_EQ(later.target, std::string("later_at"));
    T2D_CHECK_EQ(later.track, std::string("count"));
    T2D_CHECK_EQ(later.count, 2u);
    T2D_CHECK_EQ(rule->tutorials[4].detector.dump_position, std::string("later_at"));
}

T2D_TEST(the_tutorial_rule_refuses_bad_container_detectors) {
    const std::string base = R"ecfg(tutorial::
    tutorials::
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
)ecfg";
    const RefusalCase cases[] = {
        {"missingtarget", replaced(base, "                target:\"crate_at\"\n", ""),
         "a container detector needs target"},
        {"targetnotstring", replaced(base, "target:\"crate_at\"", "target:3"), "target must be a string"},
        {"targetinvalid", replaced(base, "target:\"crate_at\"", "target:\"1bad\""),
         "target '1bad' must be 1..32 characters"},
        {"targetundeclared", replaced(base, "target:\"crate_at\"", "target:\"other\""),
         "target 'other' is not a declared variable (declare it with dump_position)"},
        {"missingtrack", replaced(base, "                track:\"count\"\n", ""),
         "a container detector needs track"},
        {"tracknotstring", replaced(base, "track:\"count\"", "track:1"), "track must be a string"},
        {"trackunknown", replaced(base, "track:\"count\"", "track:\"grow\""),
         "unknown track 'grow'; the tracks are add and count"},
        {"missingitem", replaced(base, "                item:\"stone\"\n", ""),
         "a container detector needs item"},
        {"itemnotstring", replaced(base, "item:\"stone\"", "item:7"), "item must be a string"},
        {"itemempty", replaced(base, "item:\"stone\"", "item:\"\""), "item must not be empty"},
        {"countmissing", replaced(base, "                count:5\n", ""),
         "a container count detector needs count"},
        {"countzero", replaced(base, "count:5", "count:0"), "count must be a positive integer"},
        {"countnegative", replaced(base, "count:5", "count:-1"), "count must be a positive integer"},
        {"countfloat", replaced(base, "count:5", "count:5.5"), "count must be a positive integer"},
        {"countstring", replaced(base, "count:5", "count:\"5\""), "count must be a positive integer"},
        {"countbool", replaced(base, "count:5", "count:true"), "count must be a positive integer"},
        {"counttoolarge", replaced(base, "count:5", "count:4294967296"), "larger than 32 bits"},
        {"countonadd", replaced(base, "track:\"count\"", "track:\"add\""),
         "count is only allowed with track count"},
        {"keyoncontainer",
         replaced(base, "                item:\"stone\"\n", "                item:\"stone\"\n                key:\"A\"\n"),
         "field 'key' is not allowed in a 'container' detector"},
        {"contentoncontainer",
         replaced(base, "                item:\"stone\"\n",
                  "                item:\"stone\"\n                content:\"stone\"\n"),
         "field 'content' is not allowed in a 'container' detector"},
        {"kindoncontainer",
         replaced(base, "                item:\"stone\"\n", "                item:\"stone\"\n                kind:\"drill\"\n"),
         "field 'kind' is not allowed in a 'container' detector"},
        {"dumponcontainer",
         replaced(base, "                item:\"stone\"\n",
                  "                item:\"stone\"\n                dump_position:\"x\"\n"),
         "field 'dump_position' is not allowed in a 'container' detector"},
        {"triggeroncontainer",
         replaced(base, "                item:\"stone\"\n", "                item:\"stone\"\n                trigger:\"press\"\n"),
         "field 'trigger' is not allowed in a 'container' detector"},
        {"timeoncontainer",
         replaced(base, "                item:\"stone\"\n", "                item:\"stone\"\n                time:1\n"),
         "field 'time' is not allowed in a 'container' detector"},
        {"detectorsoncontainer",
         replaced(base, "                item:\"stone\"\n",
                  "                item:\"stone\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n"),
         "field 'detectors' is not allowed in a 'container' detector"},
        {"keywithtarget", replaced(base, "op:\"container\"", "op:\"key\""),
         "field 'target' is not allowed in a 'key' detector"},
    };
    for (const RefusalCase& test_case : cases) {
        std::string error;
        T2D_CHECK_MSG(!read_rule(test_case.text, &error).has_value(), "{}. was accepted", test_case.name);
        T2D_CHECK_MSG(error.find(test_case.needle) != std::string::npos, "{}: expected '{}' in '{}'",
                      test_case.name, test_case.needle, error);
        T2D_CHECK_MSG(error.rfind("tutorial: ", 0) == 0, "{}: error has no prefix: '{}'", test_case.name,
                      error);
    }
    // A block with no dump_position at all: the target cannot be declared anywhere.
    {
        std::string error;
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg", &error);
        T2D_CHECK_FALSE(rule.has_value());
        T2D_CHECK_MSG(error.find("target 'crate_at' is not a declared variable") != std::string::npos,
                      "{}", error);
    }
    // A variable declared by a build leaf with a bad name is not reusable as a target either; the
    // target rule itself is the same ASCII name rule dump_position uses.
    {
        std::string error;
        const std::optional<TutorialRule> rule =
            read_rule(replaced(base, "target:\"crate_at\"", "target:\"\""), &error);
        T2D_CHECK_FALSE(rule.has_value());
        T2D_CHECK_MSG(error.find("target '' must be 1..32 characters") != std::string::npos, "{}", error);
    }
    // The unknown op message lists container among the ops.
    {
        std::string error;
        const std::optional<TutorialRule> rule =
            read_rule(replaced(base, "op:\"container\"", "op:\"nand\""), &error);
        T2D_CHECK_FALSE(rule.has_value());
        T2D_CHECK_MSG(error.find("key, build, container, research, dialog, and, or, xor and not") !=
                          std::string::npos,
                      "{}", error);
    }
}

T2D_TEST(container_leaves_compile_with_target_slots_and_item_ids) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    const std::string text = R"ecfg(tutorial::
    tutorials::
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                count:3
                item:"stone"
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        add_bench::
            id:"add_bench"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"bench"
        add_stone::
            id:"add_stone"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg";
    const std::optional<TutorialRule> rule = read_rule(text);
    T2D_REQUIRE(rule.has_value());
    const std::shared_ptr<const TutorialProgram> program = build_tutorial_program(*rule, &registry);
    T2D_REQUIRE(program != nullptr);
    // The build leaf later in the file declares the variable the first tutorial targets.
    T2D_REQUIRE(program->variables.size() == 1u);
    T2D_CHECK_EQ(program->variables[0], std::string("crate_at"));
    T2D_REQUIRE(program->steps.size() == 4u);
    const TutorialStep& watch = program->steps[0];
    T2D_REQUIRE(watch.leaves.size() == 1u && watch.nodes.size() == 1u);
    const TutorialLeaf& watch_leaf = watch.leaves[0];
    T2D_CHECK_EQ(static_cast<u32>(watch_leaf.op), static_cast<u32>(TutorialOp::Container));
    T2D_CHECK_EQ(watch_leaf.target, 0u);
    T2D_CHECK_EQ(static_cast<u32>(watch_leaf.track), static_cast<u32>(TutorialTrack::Count));
    T2D_CHECK_EQ(watch_leaf.item, std::string("stone"));
    T2D_CHECK_EQ(watch_leaf.item_id, stone);
    T2D_CHECK_EQ(watch_leaf.count, 3u);
    T2D_CHECK_EQ(static_cast<u32>(watch.nodes[0].op), static_cast<u32>(TutorialOp::Container));
    T2D_CHECK_EQ(watch.nodes[0].leaf, 0u);
    T2D_CHECK_EQ(program->steps[1].leaves[0].dump_position, 0u);
    const TutorialLeaf& bench = program->steps[2].leaves[0];
    T2D_CHECK_EQ(static_cast<u32>(bench.track), static_cast<u32>(TutorialTrack::Add));
    T2D_CHECK_EQ(bench.target, 0u);
    T2D_CHECK_EQ(bench.item, std::string("bench"));
    T2D_CHECK_EQ(bench.item_id, 0u); // not registered: the leaf can never look it up
    T2D_CHECK_EQ(bench.count, 0u);
    const TutorialLeaf& add = program->steps[3].leaves[0];
    T2D_CHECK_EQ(static_cast<u32>(add.track), static_cast<u32>(TutorialTrack::Add));
    T2D_CHECK_EQ(add.item_id, stone);
    T2D_CHECK_EQ(add.count, 0u);
    // A program compiled without a registry resolves no items: item_id is 0, slots are unchanged.
    const std::shared_ptr<const TutorialProgram> plain = build_tutorial_program(*rule);
    T2D_REQUIRE(plain != nullptr);
    T2D_CHECK_EQ(plain->steps[0].leaves[0].item_id, 0u);
    T2D_CHECK_EQ(plain->steps[2].leaves[0].item_id, 0u);
    T2D_REQUIRE(plain->variables.size() == 1u);
    T2D_CHECK_EQ(plain->variables[0], std::string("crate_at"));
    T2D_CHECK_EQ(plain->steps[0].leaves[0].target, 0u);
}

T2D_TEST(the_requirement_of_a_container_detector_names_the_item_in_every_language) {
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        add::
            id:"add"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
        count::
            id:"count"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
        unknown_item::
            id:"unknown_item"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"bench"
        nested::
            id:"nested"
            description:"d"
            detector::
                op:"and"
                detectors::
                    grew::
                        op:"container"
                        target:"crate_at"
                        track:"add"
                        item:"stone"
                    pressed::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialProgram& program = *session->program;
    T2D_REQUIRE(program.steps.size() == 5u);
    const auto text_of = [&](usize index) { return tutorial_requirement_text(program.steps[index], locale); };
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(text_of(1), std::string("ADD STONE TO THE CONTAINER"));
    T2D_CHECK_EQ(text_of(2), std::string("HAVE 5 STONE IN THE CONTAINER"));
    T2D_CHECK_EQ(text_of(3), std::string("ADD bench TO THE CONTAINER"));
    T2D_CHECK_EQ(text_of(4), std::string("ADD STONE TO THE CONTAINER AND PRESS B"));
    locale.set_language(t2d::Language::SimplifiedChinese);
    T2D_CHECK_EQ(text_of(1), std::string("把石头放进容器"));
    T2D_CHECK_EQ(text_of(2), std::string("容器中有 5 个石头"));
    T2D_CHECK_EQ(text_of(3), std::string("把bench放进容器"));
    T2D_CHECK_EQ(text_of(4), std::string("把石头放进容器 且 按下 B"));
    locale.set_language(t2d::Language::TraditionalChinese);
    T2D_CHECK_EQ(text_of(1), std::string("把石頭放進容器"));
    T2D_CHECK_EQ(text_of(2), std::string("容器中有 5 個石頭"));
    T2D_CHECK_EQ(text_of(4), std::string("把石頭放進容器 且 按下 B"));
    // A requirement never interpolates a variable and never says xor.
    for (const TutorialStep& step : program.steps) {
        const std::string text = tutorial_requirement_text(step, locale);
        T2D_CHECK_MSG(text.find('{') == std::string::npos && text.find('}') == std::string::npos,
                      "{} has braces: '{}'", step.id, text);
        T2D_CHECK_MSG(text.find("XOR") == std::string::npos && text.find("xor") == std::string::npos &&
                          text.find("异或") == std::string::npos && text.find("異或") == std::string::npos,
                      "{} says xor: '{}'", step.id, text);
    }
}

T2D_TEST(a_container_probe_looks_up_the_cell_the_target_variable_names) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                count:5
                item:"stone"
        unknown::
            id:"unknown"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                count:2
                item:"bench"
)ecfg", &registry);
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    ContainerProbeState state;
    TutorialContainerProbe probe = state.probe();
    state.put(5, 4, stone, 5);
    // Reaching the second tutorial through the build event sets the target variable to (5, 4).
    T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
    check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
    // Back to the second tutorial with the variable cleared and no observation memory.
    view.restore(1, 0, false, 0.0f, {});
    T2D_CHECK_EQ(view.current(), 1u);
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    // An unset target variable is false without looking anything up.
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 0u);
    // A variable holding a kind other than Position does not resolve either.
    session->data.variables[0] = TutorialValue{7, 3, 4};
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 0u);
    // A missing probe table or a missing callback is false as well, even with a position set.
    view.set_variable(0, tutorial_position(5, 4));
    T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kNone);
    TutorialContainerProbe no_callback{};
    TutorialInput empty_probe{};
    empty_probe.containers = &no_callback;
    T2D_CHECK_EQ(session->tick(empty_probe, 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 0u);
    // The probe is asked for the cell the variable names and the resolved item id: nothing found is
    // false, and an entry under another item id is not found either.
    state.stocks.clear();
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 1u);
    state.put(5, 4, stone + 1u, 9);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 2u);
    // Found but below the count is false; reaching the count completes the tutorial.
    state.stocks.clear();
    state.put(5, 4, stone, 4);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 3u);
    state.put(5, 4, stone, 5);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    T2D_CHECK_EQ(state.calls, 4u);
    T2D_CHECK_FALSE(view.complete());
    // A container leaf whose item is not registered resolves item_id 0 and looks nothing up under a
    // real item id: an entry under id 0 is what it watches.
    state.stocks.clear();
    state.put(5, 4, 0u, 2);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    T2D_CHECK_EQ(state.calls, 5u);
    T2D_CHECK(view.complete());
}

T2D_TEST(a_count_container_leaf_latches_once_the_stock_reaches_count) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    const std::string base = kContainerCountWatch;
    // Below, then at the count.
    {
        const std::optional<Session> session = session_with(base, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK(session->view().complete());
    }
    // Above the count.
    {
        const std::optional<Session> session = session_with(base, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    const std::string delayed =
        replaced(base, "id:\"watch\"\n            description:\"d\"",
                 "id:\"watch\"\n            description:\"d\"\n            judge:0.5");
    const std::string delayed_temporary =
        replaced(delayed, "target:\"crate_at\"", "target:\"crate_at\"\n                mode:\"temporary\"");
    // Persistent with a judge delay: the latch keeps the leaf true through the delay even when the
    // stock drops again, and the probe is not called again.
    {
        const std::optional<Session> session = session_with(delayed, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(state.calls, 1u);
        state.put(5, 4, stone, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.5f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 1u);
    }
    // Temporary with a judge delay: the leaf only sees the current frame, so the stock being below
    // the count when the delay expires fails the tutorial.
    {
        const std::optional<Session> session = session_with(delayed_temporary, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kFailed);
        T2D_CHECK_FALSE(view.judging());
    }
    // Temporary count with retry: a below-count frame at expiry fails and retries; the latch is
    // clear and a later stock at or above the count starts the delay again.
    {
        const std::string retrying =
            replaced(delayed_temporary, "id:\"watch\"\n            description:\"d\"",
                     "id:\"watch\"\n            description:\"d\"\n            retry:true");
        const std::optional<Session> session = session_with(retrying, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kRetried);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.latched(), 0u);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
    }
    // Temporary stock holding at or above the count through the delay succeeds.
    {
        const std::optional<Session> session = session_with(delayed_temporary, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
    }
    // The target variable picks the container: changing it to another cell checks that one at once.
    {
        const std::optional<Session> session = session_with(base, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 2);
        state.put(6, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        view.set_variable(0, tutorial_position(6, 4));
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
}

T2D_TEST(an_add_container_leaf_tracks_the_rise_since_its_last_look) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    const std::string base = kContainerAddWatch;
    const std::string delayed =
        replaced(base, "id:\"watch\"\n            description:\"d\"",
                 "id:\"watch\"\n            description:\"d\"\n            judge:0.5");
    const std::string delayed_temporary =
        replaced(delayed, "target:\"crate_at\"", "target:\"crate_at\"\n                mode:\"temporary\"");
    // Persistent add: the first look sets the baseline (existing stock is not something new), a flat
    // stock is false, and the first rise advances.
    {
        const std::optional<Session> session = session_with(base, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK(session->view().complete());
    }
    // A drop is observed and does not trigger; a later rise from the lower stock does.
    {
        const std::optional<Session> session = session_with(base, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 3);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    // Persistent with a judge delay: after the first rise the leaf latches, so a later rise does not
    // probe again and the delay completes with the root true.
    {
        const std::optional<Session> session = session_with(delayed, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_FALSE(view.judging());
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(state.calls, 2u);
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.5f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 2u);
    }
    // Temporary add: a rise starts the judge delay, but a flat frame when the delay expires is a
    // failure - the leaf only sees this frame's rise.
    {
        const std::optional<Session> session = session_with(delayed_temporary, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kFailed);
        T2D_CHECK_FALSE(view.judging());
    }
    // Temporary add: every rise is seen, so two consecutive rises keep the root true through the
    // delay and the tutorial succeeds.
    {
        const std::optional<Session> session = session_with(delayed_temporary, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
    }
    // Temporary add: a drop is observed without triggering, and a rise from the lower stock does.
    {
        const std::optional<Session> session = session_with(delayed_temporary, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 3);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_FALSE(view.judging());
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
    }
}

T2D_TEST(the_add_baseline_resets_on_new_targets_reappearing_containers_and_new_tutorials) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    // Advancing into a second add tutorial starts its own baseline: the stock after the advance is
    // not compared with the previous tutorial's observation.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        first_add::
            id:"first_add"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
        second_add::
            id:"second_add"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 8);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // The variable has no position (a restore cleared it): nothing is looked up. Setting it to a
    // container that already holds stock takes that stock as the baseline, so only a later rise
    // triggers.
    {
        const std::optional<Session> session = session_with(kContainerAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        view.restore(1, 0, false, 0.0f, {});
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 0u);
        view.set_variable(0, tutorial_position(5, 4));
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    // A container that disappears and comes back with more stock is a new baseline.
    {
        const std::optional<Session> session = session_with(kContainerAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.take(5, 4, stone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 8);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    // Moving the target variable to another cell takes that container's stock as a new baseline
    // even when it is larger than the old stock.
    {
        const std::optional<Session> session = session_with(kContainerAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        state.put(6, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        view.set_variable(0, tutorial_position(6, 4));
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(6, 4, stone, 10);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
}

T2D_TEST(a_container_leaf_can_target_a_variable_a_later_tutorial_declares) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                count:3
                item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    T2D_REQUIRE(view.variable_count() == 1u);
    T2D_CHECK_EQ(view.variable_name(0), std::string_view("crate_at"));
    check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
    ContainerProbeState state;
    TutorialContainerProbe probe = state.probe();
    state.put(2, 2, stone, 3);
    // The variable is declared by the later tutorial and still unset: nothing is looked up.
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(state.calls, 0u);
    // Set once, the forward-declared variable resolves the cell for the first tutorial's leaf.
    view.set_variable(0, tutorial_position(2, 2));
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    T2D_CHECK_EQ(state.calls, 1u);
    T2D_CHECK_EQ(view.current(), 1u);
    // Finally the declaring tutorial runs: its build leaf dumps its own event's position.
    T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
    T2D_CHECK(view.complete());
    check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
}

T2D_TEST(container_leaves_combine_with_keys_and_the_nested_operators) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    // and(container count 5, press B): both the stock and the key must hold.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    }
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 4);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
    }
    // or(container count 5, press B): either one is enough.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"or"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"or"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    }
    // xor(container count 5, press B): exactly one of the two.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
    }
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 4);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    }
    // not(container count 5): only below the count is true.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"not"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"not"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    }
    // A persistent container leaf under and latches: once the stock reached the count a later
    // missing container does not undo it, and the key then completes the tutorial.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"and"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        count:5
                        item:"stone"
                    press::
                        op:"key"
                        key:"C"
                        trigger:"press"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        session->view().set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        state.take(5, 4, stone);
        Keys keys;
        keys.press(TutorialKey::C);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 1u);
    }
}

T2D_TEST(a_container_failure_retries_or_branches_and_clears_its_observations) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    // retry: a temporary add leaf with a judge delay fails on a flat frame at expiry; the retry
    // clears the observation memory, so the next look is a new baseline (stock 7 is not a rise over
    // the 6 seen before the retry).
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            retry:true
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                mode:"temporary"
                item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        view.restore(0, 0, false, 0.0f, {});
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kRetried);
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.latched(), 0u);
        // The memory is gone: the stock of 7 is the first look of the new run, not a rise from 6.
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_FALSE(view.judging());
        state.put(5, 4, stone, 8);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 1u); // the declaring tutorial is next
    }
    // on_fail: the failed tutorial branches to another tutorial whose observation memory starts
    // empty as well.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            on_fail:"three"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                mode:"temporary"
                item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        three::
            id:"three"
            description:"d"
            judge:0.5
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        view.restore(0, 0, false, 0.0f, {});
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kBranched);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.latched(), 0u);
        // At the branch target the stock of 7 is a new baseline, not a rise over the old 6.
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_FALSE(view.judging());
        state.put(5, 4, stone, 8);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
        T2D_CHECK(view.complete());
    }
}

T2D_TEST(restore_clears_the_container_memory_and_variables) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    // restore clears the variables and the observation memory: with the variable unset nothing is
    // looked up, and after setting it again the stock seen before the restore is not a rise over.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            judge:0.5
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                mode:"temporary"
                item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        view.restore(0, 0, false, 0.0f, {});
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        const u32 calls_before = state.calls;
        view.restore(0, 0, false, 0.0f, {});
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.latched(), 0u);
        check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, calls_before);
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_FALSE(view.judging());
        state.put(5, 4, stone, 8);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 1u); // the declaring tutorial is next
    }
    // After a restore a count leaf checks the current stock at once.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                count:5
                item:"stone"
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        view.restore(0, 0, false, 0.0f, {});
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
}

// --- container detectors on the layer (probe, build-event dump, save/load) -------------------------

/// Build a crate at its dumped position, then count five stone in it.
const char* const kLayerCountTutorial = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                kind:"warehouse"
                content:"crate"
                dump_position:"crate_at"
        count_stone::
            id:"count_stone"
            description:"crate at {crate_at}"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
)ecfg";

/// Build a crate at its dumped position, then watch a stone added to it.
const char* const kLayerAddTutorial = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                kind:"warehouse"
                content:"crate"
                dump_position:"crate_at"
        add_stone::
            id:"add_stone"
            description:"drop at {crate_at}"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg";

/// Build a wall (no container) at its dumped position; a count leaf then looks at that cell.
const char* const kLayerWallTutorial = R"ecfg(tutorial::
    tutorials::
        build_wall::
            id:"build_wall"
            description:"d"
            detector::
                op:"build"
                kind:"structure"
                content:"wall"
                dump_position:"wall_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"wall_at"
                track:"count"
                item:"stone"
                count:5
)ecfg";

T2D_TEST(the_layer_container_probe_counts_the_stock_at_the_dumped_position) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerCountTutorial);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    // A crate built at (6, 5): the sweep fires build.completed and the next tick_tutorials hears it,
    // dumps the build position into crate_at and advances to the container tutorial.
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(tutorial.id(), std::string_view("build_crate"));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("count_stone"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    T2D_CHECK_EQ(tutorial.interpolate("crate at {crate_at}"), std::string("crate at (6, 5)"));
    // An empty crate: the probe finds the container at (6, 5) and reports 0, nothing advances.
    Tile* crate = layer.plot_at(2, GridPos{6, 5});
    T2D_REQUIRE(crate != nullptr && crate->has_container());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    // Four stone is below the count of five.
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 4), 4u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    // Another container with enough stone elsewhere does not count for the target cell.
    Tile* other = layer.place(content.registry, content.definitions,
                              block_at(ContentKind::Warehouse, "crate", 2, 8, 6), &report);
    T2D_REQUIRE(other != nullptr && other->has_container());
    T2D_CHECK_EQ(other->container().add(ContentKind::Item, stone, 9), 9u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    // One more stone reaches five: the tutorial completes.
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 1), 1u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK(tutorial.complete());
    // A completed chain is not looking any more.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
}

T2D_TEST(the_layer_container_add_track_takes_a_baseline_before_counting_rises) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerAddTutorial);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("add_stone"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    Tile* crate = layer.plot_at(2, GridPos{6, 5});
    T2D_REQUIRE(crate != nullptr && crate->has_container());
    // Stock already in the crate before the first look is the baseline, not something added.
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 2), 2u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    // One more stone is a rise over the observation: the tutorial completes.
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 1), 1u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK(tutorial.complete());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
}

T2D_TEST(the_layer_container_probe_skips_plots_without_containers_and_looks_down_the_tile_layers) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_structure("wall");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerWallTutorial);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    // Build a wall at (6, 5): it has no container, so watching its cell never advances.
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Structure, "wall", 2, 6, 5), 0.5f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(0.5f), 0u);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("watch"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    // Off the map, an empty cell, an unset variable: all false, nothing advances, nothing crashes.
    tutorial.set_variable(0, tutorial_position(99, 99));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    tutorial.set_variable(0, tutorial_position(4, 4));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    tutorial.set_variable(0, TutorialValue{kTutorialValueNone, 0, 0});
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    // A container under a plot without one: the probe walks down the tile layers and finds the crate
    // on tile layer 1 beneath the wall on tile layer 2.
    T2D_REQUIRE(layer.place(content.registry, content.definitions,
                            block_at(ContentKind::Warehouse, "crate", 1, 5, 4), &report) != nullptr);
    T2D_REQUIRE(layer.place(content.registry, content.definitions,
                            block_at(ContentKind::Structure, "wall", 2, 5, 4), &report) != nullptr);
    Tile* lower = layer.plot_at(1, GridPos{5, 4});
    T2D_REQUIRE(lower != nullptr && lower->has_container());
    T2D_CHECK_EQ(lower->container().add(ContentKind::Item, stone, 5), 5u);
    tutorial.set_variable(0, tutorial_position(5, 4));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK(tutorial.complete());
}

T2D_TEST(tuts_v2_keeps_the_crate_and_its_stock_while_the_container_track_restarts_on_load) {
    LayerFixture content;
    content.add_item("stone");
    const ContentId stone = content.registry.find(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_task_block("task_block");
    // Count: progress, the dumped variable and the crate's stock survive the round trip.
    {
        const std::optional<LayerRules> rules = layer_rules_of(save_layer_text(kLayerCountTutorial));
        T2D_REQUIRE(rules.has_value());
        const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *rules);
        T2D_REQUIRE(world != nullptr);
        MineLayer& layer = world->layer();
        T2D_REQUIRE(layer.plots().size() == 1u);
        const Tutorial tutorial = layer.plots()[0]->tutorial();
        T2D_REQUIRE(tutorial.valid());
        LayerBuildReport build_report;
        T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                             block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                             &build_report) != nullptr);
        T2D_CHECK_MSG(build_report.clean(), "{}",
                      build_report.errors.empty() ? std::string{} : build_report.errors.front());
        T2D_CHECK_EQ(layer.tick(1.0f), 0u);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        T2D_CHECK_EQ(tutorial.id(), std::string_view("count_stone"));
        check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
        Tile* crate = layer.plot_at(2, GridPos{6, 5});
        T2D_REQUIRE(crate != nullptr && crate->has_container());
        T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 4), 4u);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
        const t2d::save::File file = save_tutorial_world(content, *world);
        const t2d::save::Chunk* chunk = file.find(game_save_chunk::kTutorials);
        T2D_REQUIRE(chunk != nullptr);
        T2D_CHECK_EQ(chunk->version, kTutorialsChunkVersion);
        T2D_CHECK_EQ(kTutorialsChunkVersion, 2u);
        {
            t2d::save::Reader reader(chunk->payload);
            t2d::u32 count = 0;
            t2d::u32 plot = 9;
            t2d::u32 current = 9;
            std::string id;
            t2d::u32 latched = 9;
            t2d::u8 judging = 9;
            t2d::f32 judge_elapsed = -1.0f;
            t2d::u32 elapsed_count = 9;
            t2d::u32 variables = 9;
            std::string variable_name;
            t2d::u8 kind = 9;
            t2d::i32 x = 0;
            t2d::i32 y = 0;
            T2D_REQUIRE(reader.read_u32(count));
            T2D_CHECK_EQ(count, 1u);
            T2D_REQUIRE(reader.read_u32(plot));
            T2D_REQUIRE(reader.read_u32(current));
            T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
            T2D_REQUIRE(reader.read_u32(latched));
            T2D_REQUIRE(reader.read_u8(judging));
            T2D_REQUIRE(reader.read_f32(judge_elapsed));
            T2D_REQUIRE(reader.read_u32(elapsed_count));
            T2D_REQUIRE(elapsed_count == 1u);
            t2d::f32 elapsed = -1.0f;
            T2D_REQUIRE(reader.read_f32(elapsed));
            T2D_REQUIRE(reader.read_u32(variables));
            T2D_REQUIRE(reader.read_string(variable_name, runtime::content::kMaxTutorialVariableNameBytes));
            T2D_REQUIRE(reader.read_u8(kind));
            T2D_REQUIRE(reader.read_i32(x));
            T2D_REQUIRE(reader.read_i32(y));
            T2D_CHECK_EQ(plot, 0u);
            T2D_CHECK_EQ(current, 1u);
            T2D_CHECK_EQ(id, std::string("count_stone"));
            T2D_CHECK_EQ(latched, 0u);
            T2D_CHECK_EQ(static_cast<unsigned>(judging), 0u);
            T2D_CHECK_EQ(judge_elapsed, 0.0f);
            T2D_CHECK_EQ(elapsed, 0.0f);
            T2D_CHECK_EQ(variables, 1u);
            T2D_CHECK_EQ(variable_name, std::string("crate_at"));
            T2D_CHECK_EQ(static_cast<unsigned>(kind),
                         static_cast<unsigned>(runtime::content::kTutorialValuePosition));
            T2D_CHECK_EQ(x, 6);
            T2D_CHECK_EQ(y, 5);
            T2D_CHECK(reader.empty());
        }
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_CHECK(report.warnings.empty());
        MineLayer& restored = loaded->world->layer();
        Tile* restored_task = restored.plot_at(2, GridPos{2, 2});
        T2D_REQUIRE(restored_task != nullptr);
        const Tutorial restored_tutorial = restored_task->tutorial();
        T2D_REQUIRE(restored_tutorial.valid());
        T2D_CHECK_EQ(restored_tutorial.id(), std::string_view("count_stone"));
        check_tutorial_variable(restored_tutorial, 0, kTutorialValuePosition, 6, 5);
        Tile* restored_crate = restored.plot_at(2, GridPos{6, 5});
        T2D_REQUIRE(restored_crate != nullptr && restored_crate->has_container());
        T2D_CHECK_EQ(restored_crate->container().count_of(ContentKind::Item, stone), 4u);
        // Four stone is still below the count; the fifth completes.
        T2D_CHECK_EQ(restored.tick_tutorials(TutorialInput{}, 0.0f), 0u);
        T2D_CHECK_EQ(restored_crate->container().add(ContentKind::Item, stone, 1), 1u);
        T2D_CHECK_EQ(restored.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        T2D_CHECK(restored_tutorial.complete());
    }
    // Add: the observation memory is not saved. Stock added before the first tick after a load is
    // the new baseline, not a rise over what the crate held when the save was written.
    {
        const std::optional<LayerRules> rules = layer_rules_of(save_layer_text(kLayerAddTutorial));
        T2D_REQUIRE(rules.has_value());
        const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *rules);
        T2D_REQUIRE(world != nullptr);
        MineLayer& layer = world->layer();
        T2D_REQUIRE(layer.plots().size() == 1u);
        const Tutorial tutorial = layer.plots()[0]->tutorial();
        T2D_REQUIRE(tutorial.valid());
        LayerBuildReport build_report;
        T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                             block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                             &build_report) != nullptr);
        T2D_CHECK_MSG(build_report.clean(), "{}",
                      build_report.errors.empty() ? std::string{} : build_report.errors.front());
        T2D_CHECK_EQ(layer.tick(1.0f), 0u);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        T2D_CHECK_EQ(tutorial.id(), std::string_view("add_stone"));
        Tile* crate = layer.plot_at(2, GridPos{6, 5});
        T2D_REQUIRE(crate != nullptr && crate->has_container());
        T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 3), 3u);
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u); // baseline: 3 stone
        const t2d::save::File file = save_tutorial_world(content, *world);
        GameLoadReport report;
        const std::optional<GameSaveData> loaded =
            load_game_save(file, content.registry, content.definitions, &report, &*rules);
        T2D_REQUIRE(loaded.has_value());
        T2D_CHECK(report.ok);
        T2D_CHECK(report.warnings.empty());
        MineLayer& restored = loaded->world->layer();
        Tile* restored_task = restored.plot_at(2, GridPos{2, 2});
        T2D_REQUIRE(restored_task != nullptr);
        const Tutorial restored_tutorial = restored_task->tutorial();
        T2D_REQUIRE(restored_tutorial.valid());
        T2D_CHECK_EQ(restored_tutorial.id(), std::string_view("add_stone"));
        check_tutorial_variable(restored_tutorial, 0, kTutorialValuePosition, 6, 5);
        Tile* restored_crate = restored.plot_at(2, GridPos{6, 5});
        T2D_REQUIRE(restored_crate != nullptr && restored_crate->has_container());
        T2D_CHECK_EQ(restored_crate->container().count_of(ContentKind::Item, stone), 3u);
        // One more stone before the first tick is the baseline of the new run: no rise is seen yet.
        T2D_CHECK_EQ(restored_crate->container().add(ContentKind::Item, stone, 1), 1u);
        T2D_CHECK_EQ(restored.tick_tutorials(TutorialInput{}, 0.0f), 0u);
        T2D_CHECK_EQ(restored_tutorial.current(), 1u);
        // The next stone is a rise over that baseline: the tutorial completes.
        T2D_CHECK_EQ(restored_crate->container().add(ContentKind::Item, stone, 1), 1u);
        T2D_CHECK_EQ(restored.tick_tutorials(TutorialInput{}, 0.0f), 1u);
        T2D_CHECK(restored_tutorial.complete());
    }
}

// --- container read errors and on_error branches (docs/GAME_DESIGN.md section 1.62) -----------------

/// Build a crate (dumping crate_at), watch its stone with an error branch to the last tutorial
/// ("rescue", index 3) and put the normal next tutorial ("after", index 2) in between: a normal
/// success advances to "after", a read error jumps straight to "rescue".
const char* const kErrorCountWatch = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
                on_error:"rescue"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        rescue::
            id:"rescue"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg";

/// The same chain with a track:add watch leaf.
const char* const kErrorAddWatch = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
                on_error:"rescue"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        rescue::
            id:"rescue"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg";

T2D_TEST(a_container_on_error_parses_compiles_and_keeps_the_requirement) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
                on_error:"later"
        add_one::
            id:"add_one"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                mode:"temporary"
                track:"add"
                item:"stone"
                on_error:"watch"
        later::
            id:"later"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        tail::
            id:"tail"
            description:"d"
            detector::
                op:"and"
                detectors::
                    a::
                        op:"container"
                        target:"crate_at"
                        track:"add"
                        item:"stone"
                        on_error:"later"
                    b::
                        op:"key"
                        key:"C"
                        trigger:"press"
        plain::
            id:"plain"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"add"
                item:"stone"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    T2D_REQUIRE(rule->tutorials.size() == 5u);
    // Parsing keeps the id on the container leaf only; mode/track/target are unaffected.
    const TutorialDetector& watch = rule->tutorials[0].detector;
    T2D_CHECK_EQ(static_cast<u32>(watch.op), static_cast<u32>(TutorialOp::Container));
    T2D_CHECK_EQ(watch.on_error, std::string("later"));
    const TutorialDetector& add_one = rule->tutorials[1].detector;
    T2D_CHECK_EQ(add_one.on_error, std::string("watch"));
    T2D_CHECK_EQ(static_cast<u32>(add_one.persistence), static_cast<u32>(TutorialPersistence::Temporary));
    T2D_CHECK_EQ(add_one.track, std::string("add"));
    const TutorialDetector& tail = rule->tutorials[3].detector;
    T2D_REQUIRE(tail.children.size() == 2u);
    T2D_CHECK_EQ(tail.children[0].on_error, std::string("later"));
    T2D_CHECK(tail.children[1].on_error.empty());
    T2D_CHECK(rule->tutorials[4].detector.on_error.empty());
    // Compiling resolves on_error to the target tutorial's index, forwards or backwards.
    const std::shared_ptr<const TutorialProgram> program = build_tutorial_program(*rule, &registry);
    T2D_REQUIRE(program != nullptr);
    T2D_REQUIRE(program->steps.size() == 5u);
    T2D_REQUIRE(program->steps[0].leaves.size() == 1u);
    T2D_CHECK_EQ(program->steps[0].leaves[0].on_error, 2u); // forward reference to later
    T2D_CHECK_EQ(program->steps[1].leaves[0].on_error, 0u); // backward reference to watch
    T2D_CHECK_EQ(program->steps[1].leaves[0].item_id, stone);
    T2D_REQUIRE(program->steps[3].leaves.size() == 2u);
    T2D_CHECK_EQ(program->steps[3].leaves[0].on_error, 2u);
    T2D_CHECK_EQ(program->steps[3].leaves[1].on_error, static_cast<u32>(kNoTutorial));
    T2D_CHECK_EQ(program->steps[4].leaves[0].on_error, static_cast<u32>(kNoTutorial));
    // on_error never shows in the requirement text.
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(tutorial_requirement_text(program->steps[0], locale),
                 std::string("HAVE 5 STONE IN THE CONTAINER"));
    T2D_CHECK_EQ(tutorial_requirement_text(program->steps[1], locale),
                 std::string("ADD STONE TO THE CONTAINER"));
    T2D_CHECK_EQ(tutorial_requirement_text(program->steps[3], locale),
                 std::string("ADD STONE TO THE CONTAINER AND PRESS C"));
    // A hand-built rule whose on_error names nothing (or itself) compiles to no branch at all.
    TutorialRule handmade = *rule;
    handmade.tutorials[0].detector.on_error = "ghost";
    handmade.tutorials[1].detector.on_error = "add_one";
    const std::shared_ptr<const TutorialProgram> defensive = build_tutorial_program(handmade, &registry);
    T2D_REQUIRE(defensive != nullptr);
    T2D_CHECK_EQ(defensive->steps[0].leaves[0].on_error, static_cast<u32>(kNoTutorial));
    T2D_CHECK_EQ(defensive->steps[1].leaves[0].on_error, static_cast<u32>(kNoTutorial));
}

T2D_TEST(the_tutorial_rule_refuses_bad_container_on_error_fields) {
    const std::string base = R"ecfg(tutorial::
    tutorials::
        declare::
            id:"declare"
            description:"d"
            detector::
                op:"build"
                content:"stone"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
                on_error:"declare"
)ecfg";
    const RefusalCase cases[] = {
        {"errornotstring", replaced(base, "on_error:\"declare\"", "on_error:5"),
         "on_error must be a string"},
        {"errorempty", replaced(base, "on_error:\"declare\"", "on_error:\"\""),
         "on_error must not be empty"},
        {"errorself", replaced(base, "on_error:\"declare\"", "on_error:\"watch\""),
         "on_error 'watch' must name another tutorial"},
        {"errormissing", replaced(base, "on_error:\"declare\"", "on_error:\"ghost\""),
         "on_error 'ghost' does not name a tutorial"},
        {"erroremptyid", replaced(base, "on_error:\"declare\"", "on_error:\"\""),
         "on_error must not be empty"},
        {"onerroronkey",
         replaced(kBaseTutorial, "                key:\"W\"",
                  "                key:\"W\"\n                on_error:\"one\""),
         "field 'on_error' is not allowed in a 'key' detector"},
        {"onerroronbuild",
         replaced(base, "                content:\"stone\"\n                dump_position:\"crate_at\"",
                  "                content:\"stone\"\n                dump_position:\"crate_at\"\n                on_error:\"watch\""),
         "field 'on_error' is not allowed in a 'build' detector"},
        {"onerroronand",
         replaced(kBaseTutorial, "                op:\"key\"\n                key:\"W\"",
                  "                op:\"and\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n                    b::\n                        op:\"key\"\n                        key:\"B\"\n                on_error:\"one\""),
         "field 'on_error' is not allowed in a 'and' detector"},
        {"onerroronor",
         replaced(kBaseTutorial, "                op:\"key\"\n                key:\"W\"",
                  "                op:\"or\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n                    b::\n                        op:\"key\"\n                        key:\"B\"\n                on_error:\"one\""),
         "field 'on_error' is not allowed in a 'or' detector"},
        {"onerroronxor",
         replaced(kBaseTutorial, "                op:\"key\"\n                key:\"W\"",
                  "                op:\"xor\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n                    b::\n                        op:\"key\"\n                        key:\"B\"\n                on_error:\"one\""),
         "field 'on_error' is not allowed in a 'xor' detector"},
        {"onerroronnot",
         replaced(kBaseTutorial, "                op:\"key\"\n                key:\"W\"",
                  "                op:\"not\"\n                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"A\"\n                on_error:\"one\""),
         "field 'on_error' is not allowed in a 'not' detector"},
    };
    for (const RefusalCase& test_case : cases) {
        std::string error;
        T2D_CHECK_MSG(!read_rule(test_case.text, &error).has_value(), "{}. was accepted", test_case.name);
        T2D_CHECK_MSG(error.find(test_case.needle) != std::string::npos, "{}: expected '{}' in '{}'",
                      test_case.name, test_case.needle, error);
        T2D_CHECK_MSG(error.rfind("tutorial: ", 0) == 0, "{}: error has no prefix: '{}'", test_case.name,
                      error);
    }
}

T2D_TEST(a_container_read_error_branches_immediately_and_clears_the_tutorial_state) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    // An unset target variable: the read fails before the probe is called, and the branch is taken
    // at once (straight to rescue, not to the next tutorial); the target runs on the next tick.
    {
        const std::optional<Session> session = session_with(kErrorCountWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_EQ(view.id(), std::string_view("watch"));
        view.restore(1, 0, false, 0.0f, {});
        check_tutorial_variable(view, 0, kTutorialValueNone, 0, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 0u);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("rescue"));
        T2D_CHECK_FALSE(view.complete());
        T2D_CHECK_EQ(view.latched(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(view.elapsed(0), 0.0f);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // A variable holding a kind other than Position fails the read the same way; variable slots are
    // kept as they are across the branch (reset_state does not clear them).
    {
        const std::optional<Session> session = session_with(kErrorCountWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        session->data.variables[0] = TutorialValue{7, 5, 4};
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 0u);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(session->data.variables[0].kind, 7u);
        T2D_CHECK_EQ(session->data.variables[0].x, 5);
        T2D_CHECK_EQ(session->data.variables[0].y, 4);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // A missing probe table or a probe with no callback is a read error as well; the dumped
    // position in the variable is kept for the target tutorial.
    for (const int variant : {0, 1}) {
        const std::optional<Session> session = session_with(kErrorCountWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
        if (variant == 0) {
            T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kReadError);
        } else {
            TutorialContainerProbe no_callback{};
            TutorialInput input{};
            input.containers = &no_callback;
            T2D_CHECK_EQ(session->tick(input, 0.1f), kReadError);
        }
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("rescue"));
        check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
}

T2D_TEST(a_container_read_error_fires_for_both_tracks_when_the_container_is_gone) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    // Count: the very first look finds no container at the cell.
    {
        const std::optional<Session> session = session_with(kErrorCountWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(view.current(), 3u);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // Add: the very first look finds no container (no baseline was ever taken).
    {
        const std::optional<Session> session = session_with(kErrorAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(view.current(), 3u);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // Add: the baseline was taken, then the container disappears (the cell reads nothing).
    {
        const std::optional<Session> session = session_with(kErrorAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        state.take(5, 4, stone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(view.current(), 3u);
        check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // Add: the target variable moves to a cell that has no container.
    {
        const std::optional<Session> session = session_with(kErrorAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        view.set_variable(0, tutorial_position(6, 5));
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(view.current(), 3u);
    }
    // Count: the cell read fine once, then the target variable moves to an empty cell.
    {
        const std::optional<Session> session = session_with(kErrorCountWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        view.set_variable(0, tutorial_position(6, 5));
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(view.current(), 3u);
    }
}

T2D_TEST(a_container_reading_a_cell_does_not_error_while_the_stock_is_read) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    // Count below, then at the count: a normal advance to "after" (index 2), never a read error.
    {
        const std::optional<Session> session = session_with(kErrorCountWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_EQ(view.id(), std::string_view("watch"));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("after"));
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 3u);
        keys = Keys{};
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // An item this build does not register resolves to item_id 0: the probe reporting a stock for
    // id 0 is a normal read (below then at the count), not an error.
    {
        const std::optional<Session> session =
            session_with(replaced(kErrorCountWatch, "item:\"stone\"", "item:\"bench\""), &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, 0u, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        state.put(5, 4, 0u, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
    }
    // Add with an unregistered item: found=true baseline and flat frames are false, a rise advances.
    {
        const std::optional<Session> session =
            session_with(replaced(kErrorAddWatch, "item:\"stone\"", "item:\"bench\""), &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, 0u, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, 0u, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
    }
    // Add with on_error: baseline, flat and drop frames stay normal; a rise advances normally.
    {
        const std::optional<Session> session = session_with(kErrorAddWatch, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 3);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("after"));
    }
    // A temporary count leaf with a judge delay: found=true below the count at expiry is a plain
    // failure (Failed), not a read error, and the error branch is not taken.
    {
        const std::string block = replaced(
            replaced(kErrorCountWatch, "id:\"watch\"\n            description:\"d\"",
                     "id:\"watch\"\n            description:\"d\"\n            judge:0.5"),
            "item:\"stone\"", "item:\"stone\"\n                mode:\"temporary\"");
        const std::optional<Session> session = session_with(block, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.put(5, 4, stone, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kFailed);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_EQ(view.id(), std::string_view("watch"));
        T2D_CHECK_FALSE(view.judging());
    }
}

T2D_TEST(a_container_without_on_error_keeps_the_plain_false_read_failure) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    const std::string count_plain = replaced(kErrorCountWatch, "                on_error:\"rescue\"\n", "");
    const std::string add_plain = replaced(kErrorAddWatch, "                on_error:\"rescue\"\n", "");
    // No on_error: found=false, an unset variable and a missing probe are just false; no branch.
    {
        const std::optional<Session> session = session_with(count_plain, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        view.restore(1, 0, false, 0.0f, {});
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        view.set_variable(0, tutorial_position(5, 4));
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("after"));
    }
    // No on_error on an add leaf: found=false clears the observation; reappearing stock is a new baseline.
    {
        const std::optional<Session> session = session_with(add_plain, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.take(5, 4, stone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        state.put(5, 4, stone, 8);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 9);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    }
    // No on_error on a latched leaf: once latched it stops probing; proven by the call count.
    {
        const std::string guarded = replaced(add_plain, "id:\"watch\"\n            description:\"d\"",
                                            "id:\"watch\"\n            description:\"d\"\n            judge:0.5");
        const std::optional<Session> session = session_with(guarded, &registry);
        T2D_REQUIRE(session.has_value());
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.5f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 2u);
    }
}

T2D_TEST(a_latched_container_with_on_error_still_probes_for_a_vanished_container) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    const std::string count_judged = replaced(
        kErrorCountWatch, "id:\"watch\"\n            description:\"d\"",
        "id:\"watch\"\n            description:\"d\"\n            judge:0.5");
    const std::string add_judged = replaced(
        kErrorAddWatch, "id:\"watch\"\n            description:\"d\"",
        "id:\"watch\"\n            description:\"d\"\n            judge:0.5");
    // A latched count leaf with on_error keeps probing; while the cell still reads it stays latched
    // even when the stock has dropped, and the judge delay confirms it.
    {
        const std::optional<Session> session = session_with(count_judged, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK(view.latched() != 0u);
        T2D_CHECK_EQ(state.calls, 1u);
        state.put(5, 4, stone, 0);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK(view.judging());
        T2D_CHECK(view.latched() != 0u);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.5f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("after"));
    }
    // The same latched count leaf: the container disappears during the judge delay, so the read
    // fails and the branch is taken, clearing latches, the judge countdown and the observations.
    {
        const std::optional<Session> session = session_with(count_judged, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK(view.latched() != 0u);
        state.take(5, 4, stone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("rescue"));
        T2D_CHECK_EQ(view.latched(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
        T2D_CHECK_EQ(view.elapsed(0), 0.0f);
        check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
        for (const runtime::content::TutorialContainerSeen& seen : session->data.container) {
            T2D_CHECK_EQ(seen.valid, 0u);
            T2D_CHECK_EQ(seen.count, 0u);
            T2D_CHECK_EQ(seen.x, 0);
            T2D_CHECK_EQ(seen.y, 0);
        }
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // A latched add leaf with on_error also keeps probing; a successful read keeps the latch and
    // leaves the observation untouched, and a disappearing container branches.
    {
        const std::optional<Session> session = session_with(add_judged, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        state.put(5, 4, stone, 6);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK(view.latched() != 0u);
        T2D_CHECK_EQ(state.calls, 2u);
        state.put(5, 4, stone, 7);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK(view.judging());
        // Latched: the stock was read (probe called) but neither compared nor recorded.
        T2D_CHECK_EQ(session->data.container[0].valid, 1u);
        T2D_CHECK_EQ(session->data.container[0].count, 6u);
        T2D_CHECK_EQ(session->data.container[0].x, 5);
        T2D_CHECK_EQ(session->data.container[0].y, 4);
        state.take(5, 4, stone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.latched(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(session->data.container[0].valid, 0u);
        T2D_CHECK_EQ(session->data.container[0].count, 0u);
        check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
}

T2D_TEST(a_container_read_error_takes_priority_over_the_root_and_the_judge) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    // or(container on_error rescue, press B): the container cannot be read while B is pressed; the
    // read error branches instead of the root turning true and advancing to "after".
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"or"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        item:"stone"
                        count:5
                        on_error:"rescue"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        rescue::
            id:"rescue"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kReadError);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("rescue"));
        T2D_CHECK_FALSE(view.complete());
        keys = Keys{};
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // not(container on_error rescue): an unreadable container branches instead of reading as false
    // and making the not true.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"not"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        item:"stone"
                        count:5
                        on_error:"rescue"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        rescue::
            id:"rescue"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("rescue"));
    }
    // and(container on_error rescue, press B) with a judge delay: the target reads while the judge
    // starts, then the container disappears on the frame the judge would confirm; the read error
    // runs first, branches, and clears the judging state and the latches.
    {
        const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            judge:0.5
            detector::
                op:"and"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        item:"stone"
                        count:5
                        on_error:"rescue"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        rescue::
            id:"rescue"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg", &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.containers = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK(view.latched() != 0u);
        state.take(5, 4, stone);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.6f), kReadError);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("rescue"));
        T2D_CHECK_EQ(view.latched(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
        keys = Keys{};
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
}

T2D_TEST(the_first_container_read_error_in_leaf_order_branches) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    const char* const kTwoWatches = R"ecfg(tutorial::
    tutorials::
        prepare::
            id:"prepare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"and"
                detectors::
                    stone_count::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        item:"stone"
                        count:5
                        on_error:"fallback_a"
                    bench_add::
                        op:"container"
                        target:"crate_at"
                        track:"add"
                        item:"bench"
                        on_error:"fallback_b"
        fallback_a::
            id:"fallback_a"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        fallback_b::
            id:"fallback_b"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg";
    // Both leaves unreadable: the first leaf (stone_count) branches to fallback_a (index 2); the
    // target tutorial runs on the next tick.
    {
        const std::optional<Session> session = session_with(kTwoWatches, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 1u); // the first leaf failed; the second was never evaluated
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("fallback_a"));
        T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 2u);
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("fallback_b"));
        keys = Keys{};
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // Only the second leaf is unreadable: the first reads true, the second branches to fallback_b.
    {
        const std::optional<Session> session = session_with(kTwoWatches, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(view.current(), 3u);
        T2D_CHECK_EQ(view.id(), std::string_view("fallback_b"));
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // Only the first leaf is unreadable: it branches to fallback_a before the readable second leaf.
    {
        const std::optional<Session> session = session_with(kTwoWatches, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, 0u, 3);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("fallback_a"));
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 3u);
    }
    // Both readable: normal evaluation (stone at the count, bench baseline false -> root false, no
    // error); a bench rise then completes the and and advances to the next tutorial (fallback_a).
    {
        const std::optional<Session> session = session_with(kTwoWatches, &registry);
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ContainerProbeState state;
        TutorialContainerProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
        state.put(5, 4, stone, 5);
        state.put(5, 4, 0u, 3);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 1u);
        T2D_CHECK_EQ(state.calls, 2u);
        state.put(5, 4, 0u, 4);
        T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(view.current(), 2u);
        T2D_CHECK_EQ(view.id(), std::string_view("fallback_a"));
    }
}

T2D_TEST(a_read_error_branch_keeps_the_variables_the_target_tutorial_uses) {
    ContentRegistry registry;
    const ContentId stone = registry.register_content(ContentKind::Item, "stone");
    T2D_REQUIRE(stone != kNoContent);
    const std::optional<Session> session = session_with(R"ecfg(tutorial::
    tutorials::
        prepare::
            id:"prepare"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
                on_error:"after"
        after::
            id:"after"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:4
)ecfg", &registry);
    T2D_REQUIRE(session.has_value());
    const Tutorial view = session->view();
    ContainerProbeState state;
    TutorialContainerProbe probe = state.probe();
    T2D_CHECK_EQ(session->tick(with_builds(kCrateAt5x4, 1u), 0.1f), kAdvanced);
    T2D_CHECK_EQ(view.current(), 1u);
    check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kReadError);
    T2D_CHECK_EQ(view.current(), 2u);
    T2D_CHECK_EQ(view.id(), std::string_view("after"));
    check_tutorial_variable(view, 0, kTutorialValuePosition, 5, 4);
    state.put(5, 4, stone, 3);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kNone);
    T2D_CHECK_EQ(view.current(), 2u);
    state.put(5, 4, stone, 4);
    T2D_CHECK_EQ(session->tick(with_containers(&probe), 0.1f), kAdvanced);
    T2D_CHECK(view.complete());
}

// --- container read errors on the layer (on_error branches, probe gone, latched + on_error) -------

/// The error demo chain: await_crate's target variable is declared (forward) by build_crate.
const char* const kLayerErrorChain = R"ecfg(tutorial::
    tutorials::
        await_crate::
            id:"await_crate"
            description:"Bring 5 stone into the crate at {crate_at}."
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
                on_error:"build_crate"
        build_crate::
            id:"build_crate"
            description:"Double-click the stone warehouse, press B, pick the crate in storage and place it on an empty cell."
            detector::
                op:"build"
                kind:"warehouse"
                content:"crate"
                dump_position:"crate_at"
        hold_five::
            id:"hold_five"
            description:"Put 5 stone into the crate at {crate_at}."
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                item:"stone"
                count:5
)ecfg";

/// Build a wall (no container) and watch its cell with an error branch to a key tutorial.
const char* const kLayerErrorNoContainer = R"ecfg(tutorial::
    tutorials::
        build_wall::
            id:"build_wall"
            description:"d"
            detector::
                op:"build"
                kind:"structure"
                content:"wall"
                dump_position:"wall_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"wall_at"
                track:"count"
                item:"stone"
                count:1
                on_error:"recover"
        recover::
            id:"recover"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg";

/// Build a crate, then watch five stone in it (temporary count) with an error branch.
const char* const kLayerErrorGone = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                kind:"warehouse"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            detector::
                op:"container"
                target:"crate_at"
                track:"count"
                mode:"temporary"
                item:"stone"
                count:5
                on_error:"recover"
        recover::
            id:"recover"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg";

/// Build a crate, then a latched container leaf with on_error inside a judge-delayed and.
const char* const kLayerErrorLatched = R"ecfg(tutorial::
    tutorials::
        build_crate::
            id:"build_crate"
            description:"d"
            detector::
                op:"build"
                kind:"warehouse"
                content:"crate"
                dump_position:"crate_at"
        watch::
            id:"watch"
            description:"d"
            judge:0.5
            detector::
                op:"and"
                detectors::
                    in_crate::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        item:"stone"
                        count:5
                        on_error:"recover"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        recover::
            id:"recover"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg";

T2D_TEST(a_layer_read_error_branches_to_its_on_error_tutorial) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerErrorChain);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("await_crate"));
    check_tutorial_variable(tutorial, 0, kTutorialValueNone, 0, 0);
    // The first frame: crate_at is unset, so await_crate cannot read its target and branches to
    // build_crate (index 1); the target tutorial is evaluated on the next tick only.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("build_crate"));
    T2D_CHECK_FALSE(tutorial.complete());
    T2D_CHECK_EQ(tutorial.latched(), 0u);
    T2D_CHECK_FALSE(tutorial.judging());
    T2D_CHECK_EQ(tutorial.judge_elapsed(), 0.0f);
    T2D_CHECK_EQ(tutorial.elapsed(0), 0.0f);
    check_tutorial_variable(tutorial, 0, kTutorialValueNone, 0, 0);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    // Build a crate at (6, 5): the build event advances to hold_five and dumps crate_at.
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("hold_five"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    T2D_CHECK_EQ(tutorial.interpolate("crate at {crate_at}"), std::string("crate at (6, 5)"));
    Tile* crate = layer.plot_at(2, GridPos{6, 5});
    T2D_REQUIRE(crate != nullptr && crate->has_container());
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 5), 5u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK(tutorial.complete());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
}

T2D_TEST(a_layer_read_error_fires_when_the_target_cell_has_no_container) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_structure("wall");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerErrorNoContainer);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Structure, "wall", 2, 6, 5), 0.5f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(0.5f), 0u);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("watch"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    // A wall has no container: the probe finds nothing at (6, 5), so the read fails and the leaf
    // branches to recover (index 2); the dumped variable is kept.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("recover"));
    T2D_CHECK_FALSE(tutorial.complete());
    T2D_CHECK_EQ(tutorial.latched(), 0u);
    T2D_CHECK_FALSE(tutorial.judging());
    T2D_CHECK_EQ(tutorial.judge_elapsed(), 0.0f);
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    Keys keys;
    keys.press(TutorialKey::C);
    T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    T2D_CHECK(tutorial.complete());
}

T2D_TEST(a_layer_read_error_fires_when_the_target_container_is_gone) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerErrorGone);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("watch"));
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 6, 5);
    Tile* crate = layer.plot_at(2, GridPos{6, 5});
    T2D_REQUIRE(crate != nullptr && crate->has_container());
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 2), 2u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    // Move the target variable to an empty cell (the crate is no longer under it): the probe finds
    // nothing there, so the temporary count leaf reports a read error and branches to recover.
    tutorial.set_variable(0, tutorial_position(4, 4));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("recover"));
    T2D_CHECK_FALSE(tutorial.complete());
    T2D_CHECK_EQ(tutorial.latched(), 0u);
    T2D_CHECK_FALSE(tutorial.judging());
    T2D_CHECK_EQ(tutorial.judge_elapsed(), 0.0f);
    // The variable keeps the new position it held when the read failed; the crate is untouched.
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 4, 4);
    T2D_CHECK_EQ(crate->container().count_of(ContentKind::Item, stone), 2u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    Keys keys;
    keys.press(TutorialKey::C);
    T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    T2D_CHECK(tutorial.complete());
}

T2D_TEST(a_latched_layer_container_with_on_error_keeps_checking_and_branches) {
    LayerFixture content;
    content.add_floor("dirt");
    const ContentId stone = content.add_item("stone");
    T2D_REQUIRE(stone != kNoContent);
    content.add_warehouse("crate", 10);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(kLayerErrorLatched);
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                         block_at(ContentKind::Warehouse, "crate", 2, 6, 5), 1.0f,
                                         &report) != nullptr);
    T2D_CHECK_MSG(report.clean(), "{}", report.errors.empty() ? std::string{} : report.errors.front());
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.0f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    Tile* crate = layer.plot_at(2, GridPos{6, 5});
    T2D_REQUIRE(crate != nullptr && crate->has_container());
    T2D_CHECK_EQ(crate->container().add(ContentKind::Item, stone, 5), 5u);
    Keys keys;
    keys.press(TutorialKey::B);
    // The container count and B are both persistent: true now starts the judge delay (latched).
    T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 0u);
    T2D_CHECK(tutorial.judging());
    T2D_CHECK(tutorial.latched() != 0u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    // Latched but with on_error: the next tick still probes; the target reads, so the latch holds.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK(tutorial.judging());
    T2D_CHECK(tutorial.latched() != 0u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    // The target moves to an empty cell during the judge delay: the read error wins and branches,
    // clearing the latch and the judge countdown while the variable is kept.
    tutorial.set_variable(0, tutorial_position(4, 4));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("recover"));
    T2D_CHECK_EQ(tutorial.latched(), 0u);
    T2D_CHECK_FALSE(tutorial.judging());
    T2D_CHECK_EQ(tutorial.judge_elapsed(), 0.0f);
    check_tutorial_variable(tutorial, 0, kTutorialValuePosition, 4, 4);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    keys = Keys{};
    keys.press(TutorialKey::C);
    T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    T2D_CHECK(tutorial.complete());
}

// --- research detectors and the research probe (docs/GAME_DESIGN.md section 1.63) ----------------

/// A fake research probe: records every query and answers from a small (content, kind) table.
struct ResearchProbeState {
    struct Entry {
        std::string content;
        std::string kind;
        bool researched = false;
    };
    std::vector<Entry> entries;
    u32 calls = 0;
    std::string last_content;
    std::string last_kind;

    void set(std::string content, std::string kind, bool researched) {
        for (Entry& entry : entries) {
            if (entry.content == content && entry.kind == kind) {
                entry.researched = researched;
                return;
            }
        }
        entries.push_back(Entry{std::move(content), std::move(kind), researched});
    }
    static bool answer(void* context, std::string_view content, std::string_view kind) {
        ResearchProbeState& state = *static_cast<ResearchProbeState*>(context);
        ++state.calls;
        state.last_content = std::string(content);
        state.last_kind = std::string(kind);
        for (const Entry& entry : state.entries) {
            if (entry.content == content && entry.kind == kind) return entry.researched;
        }
        return false;
    }
    [[nodiscard]] TutorialResearchProbe probe() { return TutorialResearchProbe{this, &ResearchProbeState::answer}; }
};

[[nodiscard]] TutorialInput with_research(const TutorialResearchProbe* probe) {
    TutorialInput input{};
    input.research = probe;
    return input;
}

T2D_TEST(a_research_detector_parses_with_defaults_kind_and_mode) {
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        plain::
            id:"plain"
            description:"d"
            detector::
                op:"research"
                content:"stone"
        typed::
            id:"typed"
            description:"d"
            detector::
                op:"research"
                content:"stone"
                kind:"warehouse"
        temporary::
            id:"temporary"
            description:"d"
            detector::
                op:"research"
                content:"stone"
                kind:"drill"
                mode:"temporary"
        nested::
            id:"nested"
            description:"d"
            detector::
                op:"or"
                detectors::
                    study::
                        op:"research"
                        content:"stone"
                        kind:"warehouse"
                    press::
                        op:"key"
                        key:"W"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    T2D_REQUIRE(rule->tutorials.size() == 4u);
    const TutorialDetector& plain = rule->tutorials[0].detector;
    T2D_CHECK_EQ(static_cast<u32>(plain.op), static_cast<u32>(TutorialOp::Research));
    T2D_CHECK_EQ(static_cast<u32>(plain.persistence), static_cast<u32>(TutorialPersistence::Persistent));
    T2D_CHECK_EQ(plain.content, std::string("stone"));
    T2D_CHECK(plain.kind.empty());
    T2D_CHECK(plain.dump_position.empty());
    T2D_CHECK(plain.target.empty());
    T2D_CHECK(plain.on_error.empty());
    T2D_CHECK(plain.children.empty());
    const TutorialDetector& typed = rule->tutorials[1].detector;
    T2D_CHECK_EQ(typed.content, std::string("stone"));
    T2D_CHECK_EQ(typed.kind, std::string("warehouse"));
    T2D_CHECK_EQ(static_cast<u32>(typed.persistence), static_cast<u32>(TutorialPersistence::Persistent));
    const TutorialDetector& temporary = rule->tutorials[2].detector;
    T2D_CHECK_EQ(static_cast<u32>(temporary.persistence), static_cast<u32>(TutorialPersistence::Temporary));
    T2D_CHECK_EQ(temporary.content, std::string("stone"));
    T2D_CHECK_EQ(temporary.kind, std::string("drill"));
    const TutorialDetector& nested = rule->tutorials[3].detector;
    T2D_REQUIRE(nested.children.size() == 2u);
    T2D_CHECK_EQ(static_cast<u32>(nested.children[0].op), static_cast<u32>(TutorialOp::Research));
    T2D_CHECK_EQ(nested.children[0].content, std::string("stone"));
    T2D_CHECK_EQ(nested.children[0].kind, std::string("warehouse"));
    T2D_CHECK_EQ(static_cast<u32>(nested.children[1].op), static_cast<u32>(TutorialOp::Key));
    // The unknown op message lists research with the other ops.
    std::string error;
    const std::string unknown = replaced(kBaseTutorial, "op:\"key\"", "op:\"nano\"");
    T2D_CHECK_FALSE(read_rule(unknown, &error).has_value());
    T2D_CHECK_MSG(error.find("unknown op 'nano'") != std::string::npos, "{}", error);
    T2D_CHECK_MSG(error.find("key, build, container, research, dialog, and, or, xor and not") !=
                      std::string::npos,
                  "{}", error);
}

T2D_TEST(the_tutorial_rule_refuses_bad_research_detectors_and_its_field_list) {
    const std::string base = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"research"
                content:"stone"
)ecfg";
    struct ResearchRefusalCase {
        const char* name;
        std::string text;
        const char* needle;
    };
    const auto with_line = [&](std::string_view line) {
        return replaced(base, "                content:\"stone\"",
                        std::string("                content:\"stone\"\n") + std::string(line));
    };
    const ResearchRefusalCase cases[] = {
        {"missingcontent", replaced(base, "                content:\"stone\"\n", ""),
         "a research detector needs content"},
        {"contentnotstring", replaced(base, "content:\"stone\"", "content:5"),
         "content must be a string"},
        {"contentempty", replaced(base, "content:\"stone\"", "content:\"\""),
         "content must not be empty"},
        {"kindnotstring", with_line("                kind:5"), "kind must be a string"},
        {"kindempty", with_line("                kind:\"\""), "kind must not be empty"},
        {"unknownkind", with_line("                kind:\"widget\""), "unknown kind 'widget'"},
        {"kindcase", with_line("                kind:\"Drill\""), "unknown kind 'Drill'"},
        {"researchwithkey", with_line("                key:\"W\""),
         "field 'key' is not allowed in a 'research' detector"},
        {"researchwithtrigger", with_line("                trigger:\"press\""),
         "field 'trigger' is not allowed in a 'research' detector"},
        {"researchwithtime", with_line("                time:1"),
         "field 'time' is not allowed in a 'research' detector"},
        {"researchwithdump", with_line("                dump_position:\"at\""),
         "field 'dump_position' is not allowed in a 'research' detector"},
        {"researchwithtarget", with_line("                target:\"at\""),
         "field 'target' is not allowed in a 'research' detector"},
        {"researchwithtrack", with_line("                track:\"add\""),
         "field 'track' is not allowed in a 'research' detector"},
        {"researchwithitem", with_line("                item:\"stone\""),
         "field 'item' is not allowed in a 'research' detector"},
        {"researchwithcount", with_line("                count:5"),
         "field 'count' is not allowed in a 'research' detector"},
        {"researchwithonerror", with_line("                on_error:\"one\""),
         "field 'on_error' is not allowed in a 'research' detector"},
        {"researchwithdetectors",
         with_line("                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"W\""),
         "field 'detectors' is not allowed in a 'research' detector"},
    };
    for (const ResearchRefusalCase& test_case : cases) {
        std::string error;
        T2D_CHECK_MSG(!read_rule(test_case.text, &error).has_value(), "{}. was accepted", test_case.name);
        T2D_CHECK_MSG(error.find(test_case.needle) != std::string::npos, "{}: expected '{}' in '{}'",
                      test_case.name, test_case.needle, error);
        T2D_CHECK_MSG(error.rfind("tutorial: ", 0) == 0, "{}: error has no prefix: '{}'", test_case.name,
                      error);
    }
    // Research leaves share the per-expression budget of 8 leaves with key/build/container leaves.
    const auto many_leaves = [](u32 research_count, u32 key_count) {
        std::string text =
            "tutorial::\n    tutorials::\n        one::\n            id:\"one\"\n            description:\"d\"\n            detector::\n                op:\"and\"\n                detectors::\n";
        u32 index = 0;
        for (u32 i = 0; i < research_count; ++i, ++index) {
            text += std::format("                    c{}::\n                        op:\"research\"\n                        content:\"stone\"\n", index);
        }
        for (u32 i = 0; i < key_count; ++i, ++index) {
            text += std::format("                    c{}::\n                        op:\"key\"\n                        key:\"W\"\n", index);
        }
        return text;
    };
    T2D_CHECK(read_rule(many_leaves(8, 0)).has_value());
    T2D_CHECK(read_rule(many_leaves(4, 4)).has_value());
    {
        std::string error;
        T2D_CHECK_FALSE(read_rule(many_leaves(9, 0), &error).has_value());
        T2D_CHECK_MSG(error.find("at most 8 leaves") != std::string::npos, "{}", error);
        error.clear();
        T2D_CHECK_FALSE(read_rule(many_leaves(4, 5), &error).has_value());
        T2D_CHECK_MSG(error.find("at most 8 leaves") != std::string::npos, "{}", error);
    }
}

T2D_TEST(research_detectors_compile_to_leaves_and_mix_with_other_leaves) {
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"research"
                content:"stone"
                kind:"warehouse"
        plain::
            id:"plain"
            description:"d"
            detector::
                op:"research"
                content:"stone"
        mixed::
            id:"mixed"
            description:"d"
            detector::
                op:"and"
                detectors::
                    study_more::
                        op:"research"
                        content:"stone"
                        mode:"temporary"
                    press::
                        op:"key"
                        key:"C"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    const std::shared_ptr<const TutorialProgram> program = build_tutorial_program(*rule, nullptr);
    T2D_REQUIRE(program != nullptr);
    T2D_CHECK(program->variables.empty());
    T2D_REQUIRE(program->steps.size() == 3u);
    const TutorialStep& study = program->steps[0];
    T2D_REQUIRE(study.leaves.size() == 1u);
    T2D_REQUIRE(study.nodes.size() == 1u);
    T2D_CHECK_EQ(static_cast<u32>(study.nodes[0].op), static_cast<u32>(TutorialOp::Research));
    T2D_CHECK_EQ(study.nodes[0].leaf, 0u);
    T2D_CHECK_EQ(static_cast<u32>(study.leaves[0].op), static_cast<u32>(TutorialOp::Research));
    T2D_CHECK_EQ(study.leaves[0].content, std::string("stone"));
    T2D_CHECK_EQ(study.leaves[0].kind, std::string("warehouse"));
    T2D_CHECK_EQ(study.leaves[0].dump_position, static_cast<u32>(kNoTutorialVariable));
    T2D_CHECK_EQ(study.leaves[0].on_error, static_cast<u32>(kNoTutorial));
    const TutorialStep& plain = program->steps[1];
    T2D_REQUIRE(plain.leaves.size() == 1u);
    T2D_CHECK_EQ(plain.leaves[0].content, std::string("stone"));
    T2D_CHECK(plain.leaves[0].kind.empty());
    const TutorialStep& mixed = program->steps[2];
    T2D_REQUIRE(mixed.leaves.size() == 2u);
    T2D_REQUIRE(mixed.nodes.size() == 3u);
    T2D_CHECK_EQ(static_cast<u32>(mixed.nodes[0].op), static_cast<u32>(TutorialOp::Research));
    T2D_CHECK_EQ(static_cast<u32>(mixed.nodes[0].persistence), static_cast<u32>(TutorialPersistence::Temporary));
    T2D_CHECK_EQ(mixed.nodes[0].leaf, 0u);
    T2D_CHECK_EQ(static_cast<u32>(mixed.nodes[1].op), static_cast<u32>(TutorialOp::Key));
    T2D_CHECK_EQ(mixed.nodes[1].leaf, 1u);
    T2D_CHECK_EQ(static_cast<u32>(mixed.nodes[2].op), static_cast<u32>(TutorialOp::And));
    T2D_CHECK_EQ(static_cast<u32>(mixed.leaves[0].op), static_cast<u32>(TutorialOp::Research));
    T2D_CHECK_EQ(static_cast<u32>(mixed.leaves[1].op), static_cast<u32>(TutorialOp::Key));
    // All four leaf kinds share one leaf list and one budget: research, build, container and key.
    const std::optional<TutorialRule> quartet = read_rule(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                    build_leaf::
                        op:"build"
                        content:"crate"
                        dump_position:"crate_at"
                    container_leaf::
                        op:"container"
                        target:"crate_at"
                        track:"count"
                        item:"stone"
                        count:2
                    key_leaf::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(quartet.has_value());
    const std::shared_ptr<const TutorialProgram> mixed_program = build_tutorial_program(*quartet, nullptr);
    T2D_REQUIRE(mixed_program != nullptr);
    T2D_CHECK_EQ(mixed_program->variables.size(), 1u);
    const TutorialStep& step = mixed_program->steps[0];
    T2D_REQUIRE(step.leaves.size() == 4u);
    T2D_REQUIRE(step.nodes.size() == 5u);
    const TutorialOp leaf_ops[] = {TutorialOp::Research, TutorialOp::Build, TutorialOp::Container, TutorialOp::Key};
    for (usize index = 0; index < 4u; ++index) {
        T2D_CHECK_EQ(static_cast<u32>(step.leaves[index].op), static_cast<u32>(leaf_ops[index]));
        T2D_CHECK_EQ(step.nodes[index].leaf, static_cast<u32>(index));
    }
    T2D_CHECK_EQ(step.leaves[1].dump_position, 0u);
    T2D_CHECK_EQ(step.leaves[2].target, 0u);
    T2D_CHECK_EQ(step.leaves[2].item_id, 0u);
    T2D_CHECK_EQ(static_cast<u32>(step.nodes[4].op), static_cast<u32>(TutorialOp::Xor));
}
T2D_TEST(the_requirement_of_a_research_detector_names_the_researched_content_in_every_language) {
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        plain::
            id:"plain"
            description:"d"
            detector::
                op:"research"
                content:"stone"
        typed::
            id:"typed"
            description:"d"
            detector::
                op:"research"
                content:"stone"
                kind:"warehouse"
        bench::
            id:"bench"
            description:"d"
            detector::
                op:"research"
                content:"bench"
        nested::
            id:"nested"
            description:"d"
            detector::
                op:"and"
                detectors::
                    study::
                        op:"research"
                        content:"stone"
                        kind:"warehouse"
                    press::
                        op:"key"
                        key:"W"
        choice::
            id:"choice"
            description:"d"
            detector::
                op:"or"
                detectors::
                    study::
                        op:"research"
                        content:"stone"
                    press::
                        op:"key"
                        key:"B"
        negated::
            id:"negated"
            description:"d"
            detector::
                op:"not"
                detectors::
                    study::
                        op:"research"
                        content:"stone"
        either::
            id:"either"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    study::
                        op:"research"
                        content:"stone"
                    press::
                        op:"key"
                        key:"B"
)ecfg");
    T2D_REQUIRE(session.has_value());
    const TutorialProgram& program = *session->program;
    T2D_REQUIRE(program.steps.size() == 7u);
    const auto text_of = [&](usize index) { return tutorial_requirement_text(program.steps[index], locale); };
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(text_of(0), std::string("RESEARCH STONE"));
    T2D_CHECK_EQ(text_of(1), std::string("RESEARCH STONE WAREHOUSE"));
    T2D_CHECK_EQ(text_of(2), std::string("RESEARCH bench"));
    T2D_CHECK_EQ(text_of(3), std::string("RESEARCH STONE WAREHOUSE AND PRESS W"));
    T2D_CHECK_EQ(text_of(4), std::string("RESEARCH STONE OR PRESS B"));
    T2D_CHECK_EQ(text_of(5), std::string("NOT RESEARCH STONE"));
    T2D_CHECK_EQ(text_of(6), std::string("ONLY ONE OF: RESEARCH STONE / PRESS B"));
    locale.set_language(t2d::Language::SimplifiedChinese);
    T2D_CHECK_EQ(text_of(0), std::string("研究石头"));
    T2D_CHECK_EQ(text_of(1), std::string("研究石头仓库"));
    T2D_CHECK_EQ(text_of(2), std::string("研究bench"));
    T2D_CHECK_EQ(text_of(3), std::string("研究石头仓库 且 按下 W"));
    T2D_CHECK_EQ(text_of(4), std::string("研究石头 或 按下 B"));
    T2D_CHECK_EQ(text_of(5), std::string("非 研究石头"));
    T2D_CHECK_EQ(text_of(6), std::string("只完成其中一个：研究石头 / 按下 B"));
    locale.set_language(t2d::Language::TraditionalChinese);
    T2D_CHECK_EQ(text_of(0), std::string("研究石頭"));
    T2D_CHECK_EQ(text_of(1), std::string("研究石頭倉庫"));
    T2D_CHECK_EQ(text_of(2), std::string("研究bench"));
    T2D_CHECK_EQ(text_of(3), std::string("研究石頭倉庫 且 按下 W"));
    T2D_CHECK_EQ(text_of(4), std::string("研究石頭 或 按下 B"));
    T2D_CHECK_EQ(text_of(5), std::string("非 研究石頭"));
    T2D_CHECK_EQ(text_of(6), std::string("只完成其中一個：研究石頭 / 按下 B"));
    // No placeholder, no kind name, and the interface never says XOR/xor/异或/異或.
    for (usize index = 0; index < program.steps.size(); ++index) {
        const std::string text = text_of(index);
        T2D_CHECK_MSG(text.find('{') == std::string::npos, "step {} has a placeholder: '{}'", index, text);
        T2D_CHECK_MSG(text.find("XOR") == std::string::npos && text.find("xor") == std::string::npos &&
                          text.find("异或") == std::string::npos && text.find("異或") == std::string::npos,
                      "step {} says xor: '{}'", index, text);
    }
}

T2D_TEST(a_research_probe_value_drives_the_research_leaf) {
    // An explicit kind: the probe is asked for that content and kind, and a matching name of another
    // kind does not satisfy the leaf (the fake probe answers exact (content, kind) pairs).
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"research"
                content:"stone"
                kind:"warehouse"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        // No input, a null research table and a table with a null callback all read as false.
        T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kNone);
        TutorialResearchProbe empty{};
        T2D_CHECK_EQ(session->tick(with_research(&empty), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 0u);
        // The probe answers false: nothing advances, and the leaf asked for its own content and kind.
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(state.last_content, std::string("stone"));
        T2D_CHECK_EQ(state.last_kind, std::string("warehouse"));
        // Same content of another / no kind does not satisfy a leaf that names warehouse.
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(state.last_kind, std::string("warehouse"));
        state.set("stone", "warehouse", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK(view.complete());
    }
    // Without a kind the leaf asks with an empty kind (any kind with that content name in the app).
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"research"
                content:"stone"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "warehouse", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(state.last_content, std::string("stone"));
        T2D_CHECK(state.last_kind.empty());
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 2u);
    }
    // An unknown content name is passed to the probe as written; it is not an error by itself.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"research"
                content:"bench"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.last_content, std::string("bench"));
        T2D_CHECK(state.last_kind.empty());
        state.set("bench", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kAdvanced);
    }
    // A missing probe is simply false (never a read error): not(research) turns true without one.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"not"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
)ecfg");
        T2D_REQUIRE(session.has_value());
        T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.1f), kAdvanced);
        const std::optional<Session> and_session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                    press::
                        op:"key"
                        key:"B"
)ecfg");
        T2D_REQUIRE(and_session.has_value());
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(and_session->tick(keys.input, 0.1f), kNone);
    }
}

T2D_TEST(a_temporary_research_leaf_rechecks_every_tick) {
    // A temporary research leaf with a judge delay fails when the research is gone at expiry.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"research"
                content:"stone"
                mode:"temporary"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(state.calls, 1u);
        state.set("stone", "", false);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.2f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(view.judge_elapsed(), 0.2f);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.4f), kFailed);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_FALSE(view.judging());
    }
    // A temporary leaf with retry: the failed judge countdown resets and stays on the tutorial.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            retry:true
            detector::
                op:"research"
                content:"stone"
                mode:"temporary"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        state.set("stone", "", false);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.6f), kRetried);
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK_EQ(view.judge_elapsed(), 0.0f);
    }
    // Keeping it researched: the temporary leaf is asked every frame and the judge succeeds.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"research"
                content:"stone"
                mode:"temporary"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.5f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK(session->view().complete());
    }
    // A temporary research leaf does not latch: inside an and with a latched key, losing the
    // research during the judge delay fails the tutorial (a persistent leaf would stay true).
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                        mode:"temporary"
                    press::
                        op:"key"
                        key:"B"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(state.calls, 1u);
        state.set("stone", "", false);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.2f), kNone);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.4f), kFailed);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK_EQ(view.current(), 0u);
        T2D_CHECK_FALSE(view.judging());
    }
}

T2D_TEST(a_persistent_research_leaf_latches_and_stops_asking) {
    // With a judge delay the leaf latches on the first true read; later reads are not made and the
    // tutorial still succeeds when the probe table is gone.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"research"
                content:"stone"
                kind:"warehouse"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "warehouse", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK(view.judging());
        T2D_CHECK(view.latched() != 0u);
        T2D_CHECK_EQ(state.calls, 1u);
        state.set("stone", "warehouse", false);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.2f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(view.judge_elapsed(), 0.2f);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.3f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK(view.complete());
    }
    // Inside a judge-delayed and(research, key B): the research latches while B is up; later the
    // probe answers false and the leaf is not asked again, so pressing B completes the tutorial.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                        kind:"warehouse"
                    press::
                        op:"key"
                        key:"B"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "warehouse", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_FALSE(view.judging());
        T2D_CHECK(view.latched() != 0u);
        state.set("stone", "warehouse", false);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK(view.judging());
        T2D_CHECK_EQ(session->tick(TutorialInput{}, 0.6f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK(view.complete());
    }
    // A persistent leaf is not asked while latched even with no judge delay: and(research, B) keeps
    // the research latched after the first tick and the probe's later false answer is ignored.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                    press::
                        op:"key"
                        key:"B"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        T2D_CHECK_EQ(state.calls, 1u);
        state.set("stone", "", false);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK(session->view().complete());
    }
}

T2D_TEST(a_research_detector_combines_with_keys_and_nested_operators) {
    // and(research, press C): both required.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                    press::
                        op:"key"
                        key:"C"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        // Research false, no key: nothing advances.
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        // Research true, no key: the leaf latches, but the and still needs C.
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        // C pressed with the research already latched: the and completes.
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    }
    // or(research, press B): either satisfies it.
    for (const bool researched : {true, false}) {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"or"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                    press::
                        op:"key"
                        key:"B"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        if (researched) state.set("stone", "", true);
        Keys keys;
        if (!researched) keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    }
    // xor(research temporary, press B temporary): exactly one is true; both true does not advance.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"xor"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                        mode:"temporary"
                    press::
                        op:"key"
                        key:"B"
                        mode:"temporary"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
        T2D_CHECK_EQ(view.current(), 0u);
        state.set("stone", "", false);
        Keys again;
        again.press(TutorialKey::B);
        again.input.research = &probe;
        T2D_CHECK_EQ(session->tick(again.input, 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // not(research): true only when it is not researched.
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"not"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                        mode:"temporary"
)ecfg");
        T2D_REQUIRE(session.has_value());
        const Tutorial view = session->view();
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "", true);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kNone);
        state.set("stone", "", false);
        T2D_CHECK_EQ(session->tick(with_research(&probe), 0.1f), kAdvanced);
        T2D_CHECK(view.complete());
    }
    // Nested: and(research, or(press A, press B)).
    {
        const std::optional<Session> session = session_of(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                    either::
                        op:"or"
                        detectors::
                            a::
                                op:"key"
                                key:"A"
                            b::
                                op:"key"
                                key:"B"
)ecfg");
        T2D_REQUIRE(session.has_value());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        Keys keys;
        keys.press(TutorialKey::A);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kNone);
        keys = Keys{};
        state.set("stone", "", true);
        keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(session->tick(keys.input, 0.1f), kAdvanced);
    }
}

// --- research detectors on the layer -----------------------------------------------------------------

/// A two-tutorial chain: study with the given detector lines, then a press-C key tutorial.
[[nodiscard]] std::optional<TutorialRule> research_chain(std::string_view first_detector) {
    const std::string text = std::string(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            detector::)ecfg") + std::string(first_detector) + R"ecfg(
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg";
    return read_rule(text);
}

T2D_TEST(a_layer_research_leaf_reads_the_callers_probe) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_warehouse("stone", 100);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = research_chain(
        "\n                op:\"research\"\n                content:\"stone\"\n                kind:\"warehouse\"");
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("study"));
    ResearchProbeState state;
    TutorialResearchProbe probe = state.probe();
    TutorialInput input{};
    input.research = &probe;
    // The probe answers false: the layer hands the caller's probe through and nothing advances.
    T2D_CHECK_EQ(layer.tick_tutorials(input, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(state.calls, 1u);
    T2D_CHECK_EQ(state.last_content, std::string("stone"));
    T2D_CHECK_EQ(state.last_kind, std::string("warehouse"));
    // The probe answers true: the research tutorial completes and advances to the next one.
    state.set("stone", "warehouse", true);
    T2D_CHECK_EQ(layer.tick_tutorials(input, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("after"));
    T2D_CHECK_EQ(state.calls, 2u);
    Keys keys;
    keys.press(TutorialKey::C);
    keys.input.research = &probe;
    T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    T2D_CHECK(tutorial.complete());
    T2D_CHECK_EQ(state.calls, 2u); // the key tutorial never asks the probe
}

T2D_TEST(the_layer_passes_research_through_and_a_kindless_leaf_asks_for_any_kind) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_warehouse("stone", 100);
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = research_chain(
        "\n                op:\"research\"\n                content:\"stone\"");
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    block.tutorial = *rule;
    Tile* task = layer.place(content.registry, content.definitions, block, &report);
    T2D_REQUIRE(task != nullptr);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    // Without a caller probe the layer has none of its own to substitute: the research leaf is false.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    // With a caller probe the layer keeps it (it only fills builds and containers): the leaf asks
    // with an empty kind (any kind of that content name) and advances on true.
    ResearchProbeState state;
    TutorialResearchProbe probe = state.probe();
    state.set("stone", "", true);
    TutorialInput input{};
    input.research = &probe;
    T2D_CHECK_EQ(layer.tick_tutorials(input, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("after"));
    T2D_CHECK_EQ(state.calls, 1u);
    T2D_CHECK_EQ(state.last_content, std::string("stone"));
    T2D_CHECK(state.last_kind.empty());
}

T2D_TEST(a_latched_layer_research_leaf_stops_asking_and_a_temporary_one_does_not) {
    // Persistent: latched inside a judge-delayed and(research, key B); the probe is not asked again
    // after the latch, so a later false answer and the missing probe do not stop the tutorial.
    {
        LayerFixture content;
        content.add_floor("dirt");
        content.add_warehouse("stone", 100);
        content.add_task_block("task_block");
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"and"
                detectors::
                    research_leaf::
                        op:"research"
                        content:"stone"
                        kind:"warehouse"
                    press::
                        op:"key"
                        key:"B"
                        trigger:"press"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
        T2D_REQUIRE(rule.has_value());
        MineLayer layer(0, LayerShape{10, 8, 3}, 5);
        LayerBuildReport report;
        PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
        block.tutorial = *rule;
        Tile* task = layer.place(content.registry, content.definitions, block, &report);
        T2D_REQUIRE(task != nullptr);
        const Tutorial tutorial = task->tutorial();
        T2D_REQUIRE(tutorial.valid());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        state.set("stone", "warehouse", true);
        TutorialInput input{};
        input.research = &probe;
        T2D_CHECK_EQ(layer.tick_tutorials(input, 0.1f), 0u);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK(tutorial.latched() != 0u);
        T2D_CHECK_FALSE(tutorial.judging());
        state.set("stone", "warehouse", false);
        Keys keys;
        keys.press(TutorialKey::B);
        keys.input.research = &probe;
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 0u);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK(tutorial.judging());
        T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.6f), 1u);
        T2D_CHECK_EQ(state.calls, 1u);
        T2D_CHECK_EQ(tutorial.current(), 1u);
        T2D_CHECK_EQ(tutorial.id(), std::string_view("after"));
    }
    // Temporary: asked every tick; a false answer during the judge delay fails the tutorial.
    {
        LayerFixture content;
        content.add_floor("dirt");
        content.add_warehouse("stone", 100);
        content.add_task_block("task_block");
        const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        study::
            id:"study"
            description:"d"
            judge:0.5
            detector::
                op:"research"
                content:"stone"
                kind:"warehouse"
                mode:"temporary"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
        T2D_REQUIRE(rule.has_value());
        MineLayer layer(0, LayerShape{10, 8, 3}, 5);
        LayerBuildReport report;
        PlacedContent block = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
        block.tutorial = *rule;
        Tile* task = layer.place(content.registry, content.definitions, block, &report);
        T2D_REQUIRE(task != nullptr);
        const Tutorial tutorial = task->tutorial();
        T2D_REQUIRE(tutorial.valid());
        ResearchProbeState state;
        TutorialResearchProbe probe = state.probe();
        TutorialInput input{};
        input.research = &probe;
        state.set("stone", "warehouse", true);
        T2D_CHECK_EQ(layer.tick_tutorials(input, 0.1f), 0u);
        T2D_CHECK(tutorial.judging());
        T2D_CHECK_EQ(state.calls, 1u);
        state.set("stone", "warehouse", false);
        T2D_CHECK_EQ(layer.tick_tutorials(input, 0.2f), 0u);
        T2D_CHECK_EQ(state.calls, 2u);
        T2D_CHECK_EQ(tutorial.judge_elapsed(), 0.2f);
        T2D_CHECK(tutorial.judging());
        T2D_CHECK_EQ(layer.tick_tutorials(input, 0.4f), 1u);
        T2D_CHECK_EQ(state.calls, 3u);
        T2D_CHECK_EQ(tutorial.current(), 0u);
        T2D_CHECK_FALSE(tutorial.judging());
        T2D_CHECK_FALSE(tutorial.complete());
    }
}


// --- dialog detectors (docs/GAME_DESIGN.md section 1.64) -----------------------------------------

T2D_TEST(a_dialog_detector_parses_with_optional_description_and_texts) {
    const auto list_of = [](u32 count) {
        std::string list = "[";
        for (u32 index = 0; index < count; ++index) {
            if (index > 0) list += ",";
            list += std::format("\"text {}\"", index);
        }
        list += "]";
        return list;
    };
    const std::string document = std::string(R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            detector::
                op:"dialog"
                texts:["Hello"]
        three::
            id:"three"
            description:"d"
            detector::
                op:"dialog"
                texts:["First", "tutorial.dialog.next", "Move to {spot}"]
        sixteen::
            id:"sixteen"
            detector::
                op:"dialog"
                texts:)ecfg") + list_of(16) + "\n";
    const std::optional<TutorialRule> rule = read_rule(document);
    T2D_REQUIRE(rule.has_value());
    T2D_REQUIRE(rule->tutorials.size() == 3u);
    T2D_CHECK_EQ(static_cast<u32>(TutorialOp::Dialog), 9u);
    const TutorialSpec& one = rule->tutorials[0];
    T2D_CHECK(one.description.empty());
    T2D_CHECK_EQ(static_cast<u32>(one.detector.op), static_cast<u32>(TutorialOp::Dialog));
    T2D_CHECK_EQ(static_cast<u32>(one.detector.persistence),
                 static_cast<u32>(TutorialPersistence::Persistent));
    T2D_REQUIRE(one.detector.texts.size() == 1u);
    T2D_CHECK_EQ(one.detector.texts[0], std::string("Hello"));
    T2D_CHECK(one.detector.children.empty());
    T2D_CHECK(one.detector.content.empty());
    T2D_CHECK(one.detector.kind.empty());
    T2D_CHECK(one.detector.dump_position.empty());
    T2D_CHECK(one.detector.target.empty());
    T2D_CHECK(one.detector.on_error.empty());
    T2D_CHECK_EQ(one.judge, 0.0f);
    T2D_CHECK_FALSE(one.retry);
    T2D_CHECK(one.on_fail.empty());
    const TutorialSpec& three = rule->tutorials[1];
    T2D_CHECK_EQ(three.description, std::string("d"));
    T2D_REQUIRE(three.detector.texts.size() == 3u);
    T2D_CHECK_EQ(three.detector.texts[0], std::string("First"));
    T2D_CHECK_EQ(three.detector.texts[1], std::string("tutorial.dialog.next"));
    T2D_CHECK_EQ(three.detector.texts[2], std::string("Move to {spot}"));
    T2D_CHECK(three.detector.children.empty());
    const TutorialSpec& sixteen = rule->tutorials[2];
    T2D_CHECK(sixteen.description.empty());
    T2D_REQUIRE(sixteen.detector.texts.size() == 16u);
    for (u32 index = 0; index < 16; ++index) {
        T2D_CHECK_EQ(sixteen.detector.texts[index], std::format("text {}", index));
    }
    // The unknown op message lists dialog with the other ops.
    std::string error;
    const std::string unknown = replaced(kBaseTutorial, "op:\"key\"", "op:\"nano\"");
    T2D_CHECK_FALSE(read_rule(unknown, &error).has_value());
    T2D_CHECK_MSG(error.find("unknown op 'nano'") != std::string::npos, "{}", error);
    T2D_CHECK_MSG(error.find("key, build, container, research, dialog, and, or, xor and not") !=
                      std::string::npos,
                  "{}", error);
}

T2D_TEST(the_tutorial_rule_refuses_bad_dialog_detectors_and_fields) {
    const std::string base = R"ecfg(tutorial::
    tutorials::
        one::
            id:"one"
            description:"d"
            detector::
                op:"dialog"
                texts:["First", "Second"]
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
)ecfg";
    const std::string texts_line = "                texts:[\"First\", \"Second\"]";
    const std::string detector_lines =
        "                op:\"dialog\"\n                texts:[\"First\", \"Second\"]";
    const std::string marker = "            description:\"d\"\n            detector::\n                op:\"dialog\"";
    struct DialogRefusalCase {
        const char* name;
        std::string text;
        const char* needle;
    };
    const auto with_texts = [&](std::string_view value) {
        return replaced(base, texts_line, std::string("                texts:") + std::string(value));
    };
    const auto with_extra = [&](std::string_view line) {
        return replaced(base, texts_line, texts_line + "\n" + std::string(line));
    };
    const auto with_tutorial_field = [&](std::string_view line) {
        return replaced(base, marker,
                        "            description:\"d\"\n" + std::string("            ") +
                            std::string(line) +
                            "\n            detector::\n                op:\"dialog\"");
    };
    const auto with_detector = [&](std::string_view replacement) {
        return replaced(base, detector_lines, replacement);
    };
    std::string seventeen = "[";
    for (u32 index = 0; index < 17; ++index) {
        if (index > 0) seventeen += ",";
        seventeen += std::format("\"t{}\"", index);
    }
    seventeen += "]";
    const DialogRefusalCase cases[] = {
        {"missingtexts", replaced(base, std::string("                texts:[\"First\", \"Second\"]\n"), ""),
         "a dialog detector needs texts"},
        {"textsstring", with_texts("\"hello\""), "texts must be an array"},
        {"textsnumber", with_texts("5"), "texts must be an array"},
        {"textstable", replaced(base, texts_line,
                               "                texts::\n                    first:\"a\""),
         "texts must be an array"},
        {"textsempty", with_texts("[]"), "texts needs at least one text"},
        {"textsseventeen", with_texts(seventeen), "at most 16 dialog texts are allowed"},
        {"textnotstring", with_texts("[\"First\",5]"), "a dialog text must be a string"},
        {"textempty", with_texts("[\"First\",\"\"]"), "a dialog text must not be empty"},
        {"withmode", with_extra("                mode:\"persistent\""),
         "field 'mode' is not allowed in a 'dialog' detector"},
        {"withkey", with_extra("                key:\"W\""),
         "field 'key' is not allowed in a 'dialog' detector"},
        {"withtrigger", with_extra("                trigger:\"press\""),
         "field 'trigger' is not allowed in a 'dialog' detector"},
        {"withtime", with_extra("                time:1"),
         "field 'time' is not allowed in a 'dialog' detector"},
        {"withcontent", with_extra("                content:\"stone\""),
         "field 'content' is not allowed in a 'dialog' detector"},
        {"withkind", with_extra("                kind:\"warehouse\""),
         "field 'kind' is not allowed in a 'dialog' detector"},
        {"withdump", with_extra("                dump_position:\"at\""),
         "field 'dump_position' is not allowed in a 'dialog' detector"},
        {"withtarget", with_extra("                target:\"at\""),
         "field 'target' is not allowed in a 'dialog' detector"},
        {"withtrack", with_extra("                track:\"add\""),
         "field 'track' is not allowed in a 'dialog' detector"},
        {"withitem", with_extra("                item:\"stone\""),
         "field 'item' is not allowed in a 'dialog' detector"},
        {"withcount", with_extra("                count:2"),
         "field 'count' is not allowed in a 'dialog' detector"},
        {"withonerror", with_extra("                on_error:\"after\""),
         "field 'on_error' is not allowed in a 'dialog' detector"},
        {"withdetectors",
         with_extra("                detectors::\n                    a::\n                        op:\"key\"\n                        key:\"W\""),
         "field 'detectors' is not allowed in a 'dialog' detector"},
        // A dialog leaf is only allowed as the whole detector of its own tutorial.
        {"andwithkey",
         with_detector("                op:\"and\"\n                detectors::\n"
                       "                    talk::\n                        op:\"dialog\"\n"
                       "                        texts:[\"Hello\"]\n"
                       "                    press::\n                        op:\"key\"\n"
                       "                        key:\"W\""),
         "a dialog detector must be the whole detector of its tutorial"},
        {"notdialog",
         with_detector("                op:\"not\"\n                detectors::\n"
                       "                    talk::\n                        op:\"dialog\"\n"
                       "                        texts:[\"Hello\"]"),
         "a dialog detector must be the whole detector of its tutorial"},
        {"ordialogdialog",
         with_detector("                op:\"or\"\n                detectors::\n"
                       "                    first::\n                        op:\"dialog\"\n"
                       "                        texts:[\"One\"]\n"
                       "                    second::\n                        op:\"dialog\"\n"
                       "                        texts:[\"Two\"]"),
         "a dialog detector must be the whole detector of its tutorial"},
        {"deepdialog",
         with_detector("                op:\"and\"\n                detectors::\n"
                       "                    left::\n                        op:\"or\"\n"
                       "                        detectors::\n"
                       "                            press::\n                                op:\"key\"\n"
                       "                                key:\"W\"\n"
                       "                            talk::\n                                op:\"dialog\"\n"
                       "                                texts:[\"Hello\"]\n"
                       "                    right::\n                        op:\"key\"\n"
                       "                        key:\"B\""),
         "a dialog detector must be the whole detector of its tutorial"},
        // A dialog tutorial takes only id, optional description and the detector.
        {"judgezero", with_tutorial_field("judge:0"), "judge is not allowed in a dialog tutorial"},
        {"judgenumber", with_tutorial_field("judge:1"), "judge is not allowed in a dialog tutorial"},
        {"judgestring", with_tutorial_field("judge:\"x\""),
         "judge is not allowed in a dialog tutorial"},
        {"retryfalse", with_tutorial_field("retry:false"),
         "retry is not allowed in a dialog tutorial"},
        {"retrytrue", with_tutorial_field("retry:true"),
         "retry is not allowed in a dialog tutorial"},
        {"onfail", with_tutorial_field("on_fail:\"after\""),
         "on_fail is not allowed in a dialog tutorial"},
        // An optional description that is present still has to be a non-empty string.
        {"descnumber",
         replaced(base, marker, "            description:5\n            detector::\n                op:\"dialog\""),
         "description must be a string in tutorial 'one'"},
        {"descempty",
         replaced(base, marker, "            description:\"\"\n            detector::\n                op:\"dialog\""),
         "description must not be empty in tutorial 'one'"},
        // Non-dialog tutorials still require a description.
        {"keynodesc", replaced(kBaseTutorial, "            description:\"d\"\n", ""),
         "tutorial 'one' needs description"},
    };
    for (const DialogRefusalCase& test_case : cases) {
        std::string error;
        T2D_CHECK_MSG(!read_rule(test_case.text, &error).has_value(), "{}. was accepted",
                      test_case.name);
        T2D_CHECK_MSG(error.find(test_case.needle) != std::string::npos, "{}: expected '{}' in '{}'",
                      test_case.name, test_case.needle, error);
        T2D_CHECK_MSG(error.rfind("tutorial: ", 0) == 0, "{}: error has no prefix: '{}'",
                      test_case.name, error);
    }
    // A dialog tutorial without a description still parses, even with the strictest sibling present.
    T2D_CHECK(read_rule(base).has_value());
}

T2D_TEST(dialog_detectors_compile_to_one_leaf_and_have_no_requirement) {
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        welcome::
            id:"welcome"
            detector::
                op:"dialog"
                texts:["First", "tutorial.dialog.next", "Move to {spot}"]
        described::
            id:"described"
            description:"Intro text."
            detector::
                op:"dialog"
                texts:["Only one"]
        mark::
            id:"mark"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"spot"
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    const std::shared_ptr<const TutorialProgram> program = build_tutorial_program(*rule, nullptr);
    T2D_REQUIRE(program != nullptr);
    T2D_REQUIRE(program->variables.size() == 1u);
    T2D_CHECK_EQ(program->variables[0], std::string("spot"));
    T2D_REQUIRE(program->steps.size() == 4u);
    const TutorialStep& welcome = program->steps[0];
    T2D_CHECK(welcome.description.empty());
    T2D_CHECK_EQ(welcome.judge, 0.0f);
    T2D_CHECK_FALSE(welcome.retry);
    T2D_CHECK_EQ(welcome.on_fail, static_cast<u32>(kNoTutorial));
    T2D_REQUIRE(welcome.leaves.size() == 1u);
    T2D_REQUIRE(welcome.nodes.size() == 1u);
    T2D_CHECK_EQ(static_cast<u32>(welcome.nodes[0].op), static_cast<u32>(TutorialOp::Dialog));
    T2D_CHECK_EQ(static_cast<u32>(welcome.nodes[0].persistence),
                 static_cast<u32>(TutorialPersistence::Persistent));
    T2D_CHECK_EQ(welcome.nodes[0].leaf, 0u);
    T2D_CHECK(welcome.nodes[0].children.empty());
    T2D_CHECK_EQ(welcome.root, 0u);
    const TutorialLeaf& talk = welcome.leaves[0];
    T2D_CHECK_EQ(static_cast<u32>(talk.op), static_cast<u32>(TutorialOp::Dialog));
    T2D_REQUIRE(talk.texts.size() == 3u);
    T2D_CHECK_EQ(talk.texts[0], std::string("First"));
    T2D_CHECK_EQ(talk.texts[1], std::string("tutorial.dialog.next"));
    T2D_CHECK_EQ(talk.texts[2], std::string("Move to {spot}"));
    T2D_CHECK(talk.content.empty());
    T2D_CHECK(talk.kind.empty());
    T2D_CHECK_EQ(talk.dump_position, static_cast<u32>(kNoTutorialVariable));
    T2D_CHECK_EQ(talk.target, static_cast<u32>(kNoTutorialVariable));
    T2D_CHECK_EQ(talk.on_error, static_cast<u32>(kNoTutorial));
    const TutorialStep& described = program->steps[1];
    T2D_CHECK_EQ(described.description, std::string("Intro text."));
    T2D_REQUIRE(described.leaves.size() == 1u);
    T2D_CHECK_EQ(static_cast<u32>(described.leaves[0].op), static_cast<u32>(TutorialOp::Dialog));
    T2D_REQUIRE(described.leaves[0].texts.size() == 1u);
    T2D_CHECK_EQ(described.leaves[0].texts[0], std::string("Only one"));
    const TutorialStep& mark = program->steps[2];
    T2D_REQUIRE(mark.leaves.size() == 1u);
    T2D_CHECK_EQ(mark.leaves[0].dump_position, 0u);
    const TutorialStep& after = program->steps[3];
    T2D_REQUIRE(after.leaves.size() == 1u);
    T2D_CHECK_EQ(static_cast<u32>(after.leaves[0].op), static_cast<u32>(TutorialOp::Key));
    // A dialog has no requirement text in any language, with or without a description; the next
    // key tutorial still renders its own.
    const std::optional<t2d::Locale> loaded = load_ui_locale();
    T2D_REQUIRE(loaded.has_value());
    t2d::Locale locale = *loaded;
    for (const t2d::Language language : {t2d::Language::English, t2d::Language::SimplifiedChinese,
                                         t2d::Language::TraditionalChinese}) {
        locale.set_language(language);
        T2D_CHECK_EQ(tutorial_requirement_text(welcome, locale), std::string{});
        T2D_CHECK_EQ(tutorial_requirement_text(described, locale), std::string{});
    }
    locale.set_language(t2d::Language::English);
    T2D_CHECK_EQ(tutorial_requirement_text(after, locale), std::string("PRESS C"));
    Session session;
    session.program = program;
    T2D_CHECK(session.view().dialog());
    T2D_CHECK(session.view().requirement(locale).empty());
    T2D_CHECK(session.view().description().empty());
    // Restoring to the described dialog step keeps the description but still has no requirement.
    session.view().restore(1, 0, false, 0.0f, {});
    T2D_CHECK_EQ(session.view().description(), std::string_view("Intro text."));
    T2D_CHECK(session.view().requirement(locale).empty());
}

T2D_TEST(a_dialog_leaf_page_is_read_and_advanced_through_the_view) {
    const std::optional<Session> parsed = session_of(R"ecfg(tutorial::
    tutorials::
        talk::
            id:"talk"
            detector::
                op:"dialog"
                texts:["First", "Second", "Third"]
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        one::
            id:"one"
            detector::
                op:"dialog"
                texts:["Single"]
        last::
            id:"last"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(parsed.has_value());
    Session session = *parsed;
    const Tutorial view = session.view();
    T2D_REQUIRE(view.valid());
    T2D_CHECK(view.dialog());
    T2D_CHECK_EQ(view.dialog_texts(), 3u);
    T2D_CHECK_EQ(view.dialog_text(0), std::string_view("First"));
    T2D_CHECK_EQ(view.dialog_text(1), std::string_view("Second"));
    T2D_CHECK_EQ(view.dialog_text(2), std::string_view("Third"));
    T2D_CHECK(view.dialog_text(3).empty());
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    T2D_CHECK(view.description().empty());
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK_EQ(view.current(), 0u);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 2u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK_EQ(view.current(), 0u);
    // restore clears the dialog page: the first text shows again.
    view.restore(0, 0, false, 0.0f, {});
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    T2D_CHECK_EQ(view.current(), 0u);
    T2D_CHECK(view.dialog());
    // Three clicks: the page walks to the text count and stays there on a fourth click.
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 2u);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 3u);
    T2D_CHECK_EQ(view.dialog_page(), view.dialog_texts());
    T2D_CHECK_FALSE(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 3u);
    // Every text has been shown: the tick advances right away to the next tutorial, and no further.
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kAdvanced);
    T2D_CHECK_EQ(view.current(), 1u);
    T2D_CHECK_EQ(view.id(), std::string_view("after"));
    T2D_CHECK_FALSE(view.dialog());
    T2D_CHECK_EQ(view.dialog_texts(), 0u);
    T2D_CHECK(view.dialog_text(0).empty());
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    T2D_CHECK_FALSE(view.dialog_advance());
    T2D_CHECK_EQ(view.description(), std::string_view("d"));
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kAdvanced);
    }
    T2D_CHECK_EQ(view.current(), 2u);
    T2D_CHECK_EQ(view.id(), std::string_view("one"));
    T2D_CHECK(view.dialog());
    T2D_CHECK_EQ(view.dialog_texts(), 1u);
    T2D_CHECK_EQ(view.dialog_text(0), std::string_view("Single"));
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    // A single-text dialog: one click shows its only text, the next tick advances it.
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK_FALSE(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kAdvanced);
    T2D_CHECK_EQ(view.current(), 3u);
    T2D_CHECK_EQ(view.id(), std::string_view("last"));
    T2D_CHECK_FALSE(view.dialog());
    {
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kAdvanced);
    }
    T2D_CHECK(view.complete());
    T2D_CHECK_EQ(view.current(), 4u);
    // Complete and invalid views answer safely.
    T2D_CHECK_FALSE(view.dialog());
    T2D_CHECK_EQ(view.dialog_texts(), 0u);
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    T2D_CHECK_FALSE(view.dialog_advance());
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    const Tutorial invalid(nullptr, nullptr, nullptr);
    T2D_CHECK_FALSE(invalid.valid());
    T2D_CHECK_FALSE(invalid.dialog());
    T2D_CHECK_EQ(invalid.dialog_texts(), 0u);
    T2D_CHECK(invalid.dialog_text(0).empty());
    T2D_CHECK_EQ(invalid.dialog_page(), 0u);
    T2D_CHECK_FALSE(invalid.dialog_advance());
    T2D_CHECK_EQ(invalid.tick(TutorialInput{}, 0.1f), TutorialTick::None);
    TutorialData bare{};
    const Tutorial null_program(&bare, nullptr, &runtime::content::kTutorialFunctions);
    T2D_CHECK_FALSE(null_program.dialog());
    T2D_CHECK_EQ(null_program.dialog_page(), 0u);
    T2D_CHECK_FALSE(null_program.dialog_advance());
    const Tutorial null_functions(&bare, session.program.get(), nullptr);
    T2D_CHECK_FALSE(null_functions.dialog());
    T2D_CHECK_EQ(null_functions.dialog_page(), 0u);
    T2D_CHECK_FALSE(null_functions.dialog_advance());
    // The function table carries both dialog entries and answers non-dialog leaves safely.
    const auto& functions = runtime::content::kTutorialFunctions;
    T2D_CHECK_EQ(functions.header.struct_size,
                 static_cast<u32>(sizeof(runtime::content::TutorialFunctions)));
    T2D_REQUIRE(functions.dialog_page != nullptr);
    T2D_REQUIRE(functions.dialog_advance != nullptr);
    TutorialData direct{};
    const TutorialProgram* program = session.program.get();
    T2D_REQUIRE(program != nullptr);
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 0), 0u);
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 7), 0u);
    T2D_CHECK_EQ(functions.dialog_page(nullptr, &direct, 0), 0u);
    T2D_CHECK_EQ(functions.dialog_page(program, nullptr, 0), 0u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 7), 0u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 1u);
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 0), 1u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 2u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 3u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 3u);
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 0), 3u);
    direct.dialog[0] = 99u;
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 0), 3u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 3u);
    direct.current = 1u;
    direct.dialog[0] = 5u;
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 0), 0u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 0u);
    T2D_CHECK_EQ(direct.dialog[0], 5u);
    direct.current = 99u;
    T2D_CHECK_EQ(functions.dialog_page(program, &direct, 0), 0u);
    T2D_CHECK_EQ(functions.dialog_advance(program, &direct, 0), 0u);
    // Preset texts keep string-table ids and {var} placeholders as written; interpolate handles the
    // placeholder the same way it handles a description.
    const std::optional<Session> interp = session_of(R"ecfg(tutorial::
    tutorials::
        talk::
            id:"talk"
            detector::
                op:"dialog"
                texts:["Move to {spot}", "tutorial.dialog.next"]
        mark::
            id:"mark"
            description:"d"
            detector::
                op:"build"
                content:"crate"
                dump_position:"spot"
)ecfg");
    T2D_REQUIRE(interp.has_value());
    const Tutorial talk = interp->view();
    T2D_REQUIRE(talk.dialog());
    T2D_CHECK_EQ(talk.dialog_text(0), std::string_view("Move to {spot}"));
    T2D_CHECK_EQ(talk.dialog_text(1), std::string_view("tutorial.dialog.next"));
    T2D_CHECK_EQ(talk.interpolate(talk.dialog_text(0)), std::string("Move to {spot}"));
    const std::optional<usize> slot = talk.find_variable("spot");
    T2D_REQUIRE(slot.has_value());
    talk.set_variable(*slot, TutorialValue{kTutorialValuePosition, 4, 5});
    T2D_CHECK_EQ(talk.interpolate(talk.dialog_text(0)), std::string("Move to (4, 5)"));
    T2D_CHECK_EQ(talk.interpolate(talk.dialog_text(1)), std::string("tutorial.dialog.next"));
}

T2D_TEST(a_dialog_tutorial_advances_only_once_every_text_was_shown) {
    const std::optional<Session> parsed = session_of(R"ecfg(tutorial::
    tutorials::
        first::
            id:"first"
            detector::
                op:"dialog"
                texts:["One", "Two"]
        second::
            id:"second"
            detector::
                op:"dialog"
                texts:["Alpha", "Beta"]
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
        last::
            id:"last"
            description:"d"
            detector::
                op:"key"
                key:"D"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(parsed.has_value());
    Session session = *parsed;
    const Tutorial view = session.view();
    T2D_CHECK_EQ(view.id(), std::string_view("first"));
    T2D_CHECK(view.dialog());
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    // Pressing C while the dialog is still showing does not advance it.
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kNone);
    }
    T2D_CHECK_EQ(view.current(), 0u);
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 2u);
    // The last click completes the dialog: the same tick advances exactly one tutorial (first ->
    // second), never two; the second dialog starts at its first text.
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kAdvanced);
    T2D_CHECK_EQ(view.current(), 1u);
    T2D_CHECK_EQ(view.id(), std::string_view("second"));
    T2D_CHECK(view.dialog());
    T2D_CHECK_EQ(view.dialog_texts(), 2u);
    T2D_CHECK_EQ(view.dialog_text(0), std::string_view("Alpha"));
    T2D_CHECK_EQ(view.dialog_page(), 0u);
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kNone);
    }
    T2D_CHECK_EQ(view.current(), 1u);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 1u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kNone);
    T2D_CHECK(view.dialog_advance());
    T2D_CHECK_EQ(view.dialog_page(), 2u);
    T2D_CHECK_EQ(session.tick(TutorialInput{}, 0.1f), kAdvanced);
    T2D_CHECK_EQ(view.current(), 2u);
    T2D_CHECK_EQ(view.id(), std::string_view("after"));
    T2D_CHECK_FALSE(view.dialog());
    // The tutorial after the dialogs is an ordinary key tutorial; one advance per frame still holds.
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kAdvanced);
    }
    T2D_CHECK_EQ(view.current(), 3u);
    T2D_CHECK_EQ(view.id(), std::string_view("last"));
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kNone);
    }
    {
        Keys keys;
        keys.press(TutorialKey::D);
        T2D_CHECK_EQ(session.tick(keys.input, 0.1f), kAdvanced);
    }
    T2D_CHECK(view.complete());
}

T2D_TEST(a_dialog_page_is_not_saved_and_a_load_shows_the_first_text_again) {
    LayerFixture content;
    content.add_task_block("task_block");
    const std::optional<LayerRules> rules = layer_rules_of(save_layer_text(R"ecfg(tutorial::
    tutorials::
        talk::
            id:"talk"
            detector::
                op:"dialog"
                texts:["First", "Second", "Third"]
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg"));
    T2D_REQUIRE(rules.has_value());
    const std::unique_ptr<MineWorld> world = enter_tutorial_world(content, *rules);
    T2D_REQUIRE(world != nullptr);
    MineLayer& layer = world->layer();
    T2D_REQUIRE(layer.plots().size() == 1u);
    const Tutorial tutorial = layer.plots()[0]->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_REQUIRE(tutorial.dialog());
    T2D_CHECK_EQ(tutorial.dialog_texts(), 3u);
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 2u);
    // The tick never advances a dialog: the page stays at 2 (Third is showing, not finished).
    T2D_CHECK_EQ(layer.tick_tutorials(Keys{}.input, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.dialog_page(), 2u);
    const t2d::save::File file = save_tutorial_world(content, *world);
    const t2d::save::Chunk* chunk = file.find(game_save_chunk::kTutorials);
    T2D_REQUIRE(chunk != nullptr);
    T2D_CHECK_EQ(chunk->version, kTutorialsChunkVersion);
    {
        t2d::save::Reader reader(chunk->payload);
        t2d::u32 count = 0;
        t2d::u32 plot = 9;
        t2d::u32 current = 9;
        std::string id;
        t2d::u32 latched = 9;
        t2d::u8 judging = 9;
        t2d::f32 judge_elapsed = -1.0f;
        t2d::u32 elapsed_count = 9;
        t2d::f32 elapsed = -1.0f;
        t2d::u32 variables = 9;
        T2D_REQUIRE(reader.read_u32(count));
        T2D_CHECK_EQ(count, 1u);
        T2D_REQUIRE(reader.read_u32(plot));
        T2D_REQUIRE(reader.read_u32(current));
        T2D_REQUIRE(reader.read_string(id, runtime::content::kMaxTutorialIdBytes));
        T2D_REQUIRE(reader.read_u32(latched));
        T2D_REQUIRE(reader.read_u8(judging));
        T2D_REQUIRE(reader.read_f32(judge_elapsed));
        T2D_REQUIRE(reader.read_u32(elapsed_count));
        T2D_REQUIRE(reader.read_f32(elapsed));
        T2D_REQUIRE(reader.read_u32(variables));
        T2D_CHECK_EQ(plot, 0u);
        T2D_CHECK_EQ(current, 0u);
        T2D_CHECK_EQ(id, std::string("talk"));
        T2D_CHECK_EQ(latched, 0u);
        T2D_CHECK_EQ(static_cast<unsigned>(judging), 0u);
        T2D_CHECK_EQ(judge_elapsed, 0.0f);
        T2D_CHECK_EQ(elapsed_count, 1u);
        T2D_CHECK_EQ(elapsed, 0.0f);
        T2D_CHECK_EQ(variables, 0u);
        T2D_CHECK(reader.empty());
    }
    GameLoadReport report;
    const std::optional<GameSaveData> loaded =
        load_game_save(file, content.registry, content.definitions, &report, &*rules);
    T2D_REQUIRE(loaded.has_value());
    T2D_CHECK(report.ok);
    T2D_CHECK(report.warnings.empty());
    MineLayer& restored = loaded->world->layer();
    T2D_REQUIRE(restored.plots().size() == 1u);
    const Tutorial rtalk = restored.plots()[0]->tutorial();
    T2D_REQUIRE(rtalk.valid());
    T2D_CHECK_EQ(rtalk.id(), std::string_view("talk"));
    T2D_CHECK(rtalk.dialog());
    T2D_CHECK_EQ(rtalk.dialog_page(), 0u);
    T2D_CHECK_EQ(rtalk.dialog_text(0), std::string_view("First"));
    T2D_CHECK(rtalk.dialog_advance());
    T2D_CHECK_EQ(rtalk.dialog_page(), 1u);
    T2D_CHECK(rtalk.dialog_advance());
    T2D_CHECK_EQ(rtalk.dialog_page(), 2u);
    T2D_CHECK_EQ(restored.tick_tutorials(Keys{}.input, 0.1f), 0u);
    T2D_CHECK(rtalk.dialog_advance());
    T2D_CHECK_EQ(rtalk.dialog_page(), 3u);
    T2D_CHECK_EQ(restored.tick_tutorials(Keys{}.input, 0.1f), 1u);
    T2D_CHECK_EQ(rtalk.current(), 1u);
    T2D_CHECK_EQ(rtalk.id(), std::string_view("after"));
    T2D_CHECK_FALSE(rtalk.dialog());
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(restored.tick_tutorials(keys.input, 0.1f), 1u);
    }
    T2D_CHECK(rtalk.complete());
}

// --- dialog detectors on the layer (docs/GAME_DESIGN.md section 1.64) -----------------------------

T2D_TEST(a_layer_dialog_advances_on_clicks_and_then_moves_on) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        welcome::
            id:"welcome"
            detector::
                op:"dialog"
                texts:["one", "two", "three"]
        press_c::
            id:"press_c"
            description:"Press C to centre the view."
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    where.tutorial = *rule;
    types::Tile* task = layer.place(content.registry, content.definitions, where, &report);
    T2D_REQUIRE(task != nullptr);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_REQUIRE(tutorial.dialog());
    T2D_CHECK_EQ(tutorial.id(), std::string_view("welcome"));
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.dialog_texts(), 3u);
    T2D_CHECK_EQ(tutorial.dialog_text(0), std::string_view("one"));
    T2D_CHECK_EQ(tutorial.dialog_text(1), std::string_view("two"));
    T2D_CHECK_EQ(tutorial.dialog_text(2), std::string_view("three"));
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    // No click yet: the layer tick never advances a dialog by itself.
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 1u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 2u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK_EQ(tutorial.current(), 0u);
    // The last click shows the last text: the tick then sees every text shown and advances once.
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 3u);
    T2D_CHECK_EQ(tutorial.dialog_page(), tutorial.dialog_texts());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("press_c"));
    T2D_CHECK_FALSE(tutorial.dialog());
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK_FALSE(tutorial.dialog_advance());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    }
    T2D_CHECK(tutorial.complete());
}

T2D_TEST(a_single_text_dialog_finishes_on_its_one_click) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        welcome::
            id:"welcome"
            detector::
                op:"dialog"
                texts:["only"]
        press_b::
            id:"press_b"
            description:"d"
            detector::
                op:"key"
                key:"B"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    where.tutorial = *rule;
    types::Tile* task = layer.place(content.registry, content.definitions, where, &report);
    T2D_REQUIRE(task != nullptr);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK(tutorial.dialog());
    T2D_CHECK_EQ(tutorial.dialog_texts(), 1u);
    T2D_CHECK_EQ(tutorial.dialog_text(0), std::string_view("only"));
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 1u);
    T2D_CHECK_FALSE(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 1u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("press_b"));
    T2D_CHECK_FALSE(tutorial.dialog());
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    {
        Keys keys;
        keys.press(TutorialKey::B);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    }
    T2D_CHECK(tutorial.complete());
}

T2D_TEST(restore_clears_a_dialog_back_to_its_first_text) {
    LayerFixture content;
    content.add_floor("dirt");
    content.add_task_block("task_block");
    const std::optional<TutorialRule> rule = read_rule(R"ecfg(tutorial::
    tutorials::
        first::
            id:"first"
            detector::
                op:"dialog"
                texts:["first text", "second text", "third text"]
        second::
            id:"second"
            detector::
                op:"dialog"
                texts:["alpha", "beta"]
        after::
            id:"after"
            description:"d"
            detector::
                op:"key"
                key:"C"
                trigger:"press"
)ecfg");
    T2D_REQUIRE(rule.has_value());
    MineLayer layer(0, LayerShape{10, 8, 3}, 5);
    LayerBuildReport report;
    PlacedContent where = block_at(ContentKind::Structure, "task_block", 2, 1, 1);
    where.tutorial = *rule;
    types::Tile* task = layer.place(content.registry, content.definitions, where, &report);
    T2D_REQUIRE(task != nullptr);
    const Tutorial tutorial = task->tutorial();
    T2D_REQUIRE(tutorial.valid());
    T2D_CHECK_EQ(tutorial.id(), std::string_view("first"));
    T2D_CHECK(tutorial.dialog());
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 2u);
    // restore clears the dialog page: the first text shows again.
    tutorial.restore(0, 0, false, 0.0f, {});
    T2D_CHECK_EQ(tutorial.current(), 0u);
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK_EQ(tutorial.dialog_text(0), std::string_view("first text"));
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 0u);
    // Walk the first dialog to its end; the second dialog starts at its own first text (reset_state).
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 3u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("second"));
    T2D_CHECK(tutorial.dialog());
    T2D_CHECK_EQ(tutorial.dialog_texts(), 2u);
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK_EQ(tutorial.dialog_text(0), std::string_view("alpha"));
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 1u);
    // Restore the second dialog step itself: its page is cleared as well.
    tutorial.restore(1, 0, false, 0.0f, {});
    T2D_CHECK_EQ(tutorial.current(), 1u);
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK_EQ(tutorial.dialog_text(0), std::string_view("alpha"));
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK(tutorial.dialog_advance());
    T2D_CHECK_EQ(tutorial.dialog_page(), 2u);
    T2D_CHECK_EQ(layer.tick_tutorials(TutorialInput{}, 0.1f), 1u);
    T2D_CHECK_EQ(tutorial.current(), 2u);
    T2D_CHECK_EQ(tutorial.id(), std::string_view("after"));
    T2D_CHECK_FALSE(tutorial.dialog());
    T2D_CHECK_EQ(tutorial.dialog_page(), 0u);
    T2D_CHECK_FALSE(tutorial.dialog_advance());
    {
        Keys keys;
        keys.press(TutorialKey::C);
        T2D_CHECK_EQ(layer.tick_tutorials(keys.input, 0.1f), 1u);
    }
    T2D_CHECK(tutorial.complete());
}
} // namespace

T2D_TEST_MAIN


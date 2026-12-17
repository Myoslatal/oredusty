#include <mine/types/tutorial.h>

#include <mine/registry.h>
#include <mine/runtime/content/builtin.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <string>
#include <utility>

namespace mine::types {

using runtime::content::kMaxTutorialDepth;
using runtime::content::kMaxTutorialDetectors;
using runtime::content::kMaxTutorialIdBytes;
using runtime::content::kMaxTutorialDialogTexts;
using runtime::content::kMaxTutorialLeaves;
using runtime::content::kMaxTutorialSteps;
using runtime::content::kMaxTutorialVariables;
using runtime::content::kMaxTutorialVariableNameBytes;
using runtime::content::kTutorialValueNone;
using runtime::content::kTutorialValuePosition;

namespace {

constexpr const char* kTutorialErrorPrefix = "tutorial: ";

[[nodiscard]] bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::string(kTutorialErrorPrefix) + std::move(message);
    return false;
}

[[nodiscard]] std::optional<TutorialOp> op_from_name(std::string_view name) {
    if (name == "key") return TutorialOp::Key;
    if (name == "build") return TutorialOp::Build;
    if (name == "container") return TutorialOp::Container;
    if (name == "research") return TutorialOp::Research;
    if (name == "dialog") return TutorialOp::Dialog;
    if (name == "and") return TutorialOp::And;
    if (name == "or") return TutorialOp::Or;
    if (name == "xor") return TutorialOp::Xor;
    if (name == "not") return TutorialOp::Not;
    return std::nullopt;
}

[[nodiscard]] std::optional<TutorialTrigger> trigger_from_name(std::string_view name) {
    if (name == "press") return TutorialTrigger::Press;
    if (name == "hold") return TutorialTrigger::Hold;
    if (name == "down") return TutorialTrigger::Down;
    if (name == "release") return TutorialTrigger::Release;
    return std::nullopt;
}

[[nodiscard]] std::optional<TutorialPersistence> persistence_from_name(std::string_view name) {
    if (name == "persistent") return TutorialPersistence::Persistent;
    if (name == "temporary") return TutorialPersistence::Temporary;
    return std::nullopt;
}

[[nodiscard]] std::optional<TutorialTrack> track_from_name(std::string_view name) {
    if (name == "add") return TutorialTrack::Add;
    if (name == "count") return TutorialTrack::Count;
    return std::nullopt;
}

/// A field the content file writes as a number: an integer or a float.
[[nodiscard]] bool read_number(const t2d::EcfgValue& value, t2d::f64& out) {
    if (value.type() == t2d::EcfgType::Int) {
        out = static_cast<t2d::f64>(value.as_int());
        return true;
    }
    if (value.type() == t2d::EcfgType::Float) {
        out = value.as_float();
        return true;
    }
    return false;
}

/// The per-expression bounds of one tutorial: the total number of detector nodes and of key leaves.
struct DetectorBudget {
    u32 nodes = 0;
    u32 leaves = 0;
};

/// Parses one detector node (and its children) into \p out. \p depth is 1 for the root.
[[nodiscard]] bool parse_detector(const t2d::EcfgValue& value, u32 depth, DetectorBudget& budget,
                                  TutorialDetector& out, std::string* error) {
    if (depth > kMaxTutorialDepth) {
        return fail(error, std::format("detectors nest deeper than {} levels", kMaxTutorialDepth));
    }
    if (!value.is_table()) return fail(error, "a detector must be a table");
    if (budget.nodes >= kMaxTutorialDetectors) {
        return fail(error, std::format("a detector expression may have at most {} nodes",
                                        kMaxTutorialDetectors));
    }
    ++budget.nodes;

    const t2d::EcfgValue* op_value = value.find("op");
    if (op_value == nullptr) return fail(error, "a detector needs op");
    if (!op_value->is_string()) return fail(error, "op must be a string");
    const std::string_view op_text = op_value->as_string();
    const std::optional<TutorialOp> op = op_from_name(op_text);
    if (!op.has_value()) {
        return fail(error,
                    std::format("unknown op '{}'; the ops are key, build, container, research, dialog, and, or, xor and not",
                                op_text));
    }

    const auto check_fields = [&](std::initializer_list<std::string_view> allowed) -> bool {
        for (const t2d::EcfgValue& field : value.children()) {
            bool known = false;
            for (const std::string_view name : allowed) {
                if (field.key() == name) {
                    known = true;
                    break;
                }
            }
            if (!known) {
                return fail(error, std::format("field '{}' is not allowed in a '{}' detector", field.key(),
                                                op_text));
            }
        }
        return true;
    };
    const auto read_mode = [&](TutorialPersistence fallback) -> std::optional<TutorialPersistence> {
        const t2d::EcfgValue* mode_value = value.find("mode");
        if (mode_value == nullptr) return fallback;
        if (!mode_value->is_string()) {
            (void)fail(error, "mode must be a string");
            return std::nullopt;
        }
        const std::optional<TutorialPersistence> parsed = persistence_from_name(mode_value->as_string());
        if (!parsed.has_value()) {
            (void)fail(error, std::format("unknown mode '{}'", mode_value->as_string()));
            return std::nullopt;
        }
        return *parsed;
    };

    if (*op == TutorialOp::Key) {
        if (!check_fields({"op", "mode", "key", "trigger", "time"})) return false;
        // A key leaf latches once it has been pressed/held: persistent unless the file says temporary.
        const std::optional<TutorialPersistence> mode = read_mode(TutorialPersistence::Persistent);
        if (!mode.has_value()) return false;
        const t2d::EcfgValue* key_value = value.find("key");
        if (key_value == nullptr) return fail(error, "a key detector needs key");
        if (!key_value->is_string()) return fail(error, "key must be a string");
        const std::optional<TutorialKey> key = tutorial_key_from_name(key_value->as_string());
        if (!key.has_value()) return fail(error, std::format("unknown key '{}'", key_value->as_string()));
        TutorialTrigger trigger = TutorialTrigger::Press;
        if (const t2d::EcfgValue* trigger_value = value.find("trigger"); trigger_value != nullptr) {
            if (!trigger_value->is_string()) return fail(error, "trigger must be a string");
            const std::optional<TutorialTrigger> parsed = trigger_from_name(trigger_value->as_string());
            if (!parsed.has_value()) {
                return fail(error, std::format("unknown trigger '{}'", trigger_value->as_string()));
            }
            trigger = *parsed;
        }
        f32 time = 0.0f;
        const t2d::EcfgValue* time_value = value.find("time");
        if (trigger == TutorialTrigger::Hold) {
            if (time_value == nullptr) return fail(error, "a hold detector needs time");
            t2d::f64 seconds = 0.0;
            if (!read_number(*time_value, seconds)) return fail(error, "time must be a number");
            if (!std::isfinite(seconds)) return fail(error, "time must be finite");
            if (seconds <= 0.0) return fail(error, "time must be greater than zero");
            time = static_cast<f32>(seconds);
        } else if (time_value != nullptr) {
            return fail(error, "time is only allowed with trigger hold");
        }
        if (budget.leaves >= kMaxTutorialLeaves) {
            return fail(error, std::format("a detector expression may have at most {} leaves",
                                            kMaxTutorialLeaves));
        }
        ++budget.leaves;
        TutorialDetector parsed;
        parsed.op = TutorialOp::Key;
        parsed.persistence = *mode;
        parsed.trigger = trigger;
        parsed.key = *key;
        parsed.time = time;
        out = std::move(parsed);
        return true;
    }

    if (*op == TutorialOp::Build) {
        if (!check_fields({"op", "mode", "content", "kind", "dump_position"})) return false;
        // A build leaf latches on the first matching build.completed event: persistent unless temporary.
        const std::optional<TutorialPersistence> mode = read_mode(TutorialPersistence::Persistent);
        if (!mode.has_value()) return false;
        const t2d::EcfgValue* content_value = value.find("content");
        if (content_value == nullptr) return fail(error, "a build detector needs content");
        if (!content_value->is_string()) return fail(error, "content must be a string");
        const std::string_view content_text = content_value->as_string();
        if (content_text.empty()) return fail(error, "content must not be empty");
        std::string kind;
        if (const t2d::EcfgValue* kind_value = value.find("kind"); kind_value != nullptr) {
            if (!kind_value->is_string()) return fail(error, "kind must be a string");
            const std::string_view kind_text = kind_value->as_string();
            if (kind_text.empty()) return fail(error, "kind must not be empty");
            const ContentKind parsed_kind = content_kind_from_name(kind_text);
            if (parsed_kind == ContentKind::Count) {
                return fail(error, std::format("unknown kind '{}'", kind_text));
            }
            kind = content_kind_name(parsed_kind);
        }
        std::string dump_position;
        if (const t2d::EcfgValue* dump_value = value.find("dump_position"); dump_value != nullptr) {
            if (!dump_value->is_string()) return fail(error, "dump_position must be a string");
            dump_position = std::string(dump_value->as_string());
            if (!tutorial_variable_name_valid(dump_position)) {
                return fail(error,
                            std::format("dump_position '{}' must be 1..{} characters of ASCII letters, digits "
                                        "or '_', starting with a letter or '_'",
                                        dump_position, kMaxTutorialVariableNameBytes));
            }
        }
        if (budget.leaves >= kMaxTutorialLeaves) {
            return fail(error, std::format("a detector expression may have at most {} leaves",
                                            kMaxTutorialLeaves));
        }
        ++budget.leaves;
        TutorialDetector parsed;
        parsed.op = TutorialOp::Build;
        parsed.persistence = *mode;
        parsed.content = std::string(content_text);
        parsed.kind = std::move(kind);
        parsed.dump_position = std::move(dump_position);
        out = std::move(parsed);
        return true;
    }

    if (*op == TutorialOp::Research) {
        if (!check_fields({"op", "mode", "content", "kind"})) return false;
        // A research leaf checks whether a content's research node is researched: persistent unless temporary.
        const std::optional<TutorialPersistence> mode = read_mode(TutorialPersistence::Persistent);
        if (!mode.has_value()) return false;
        const t2d::EcfgValue* content_value = value.find("content");
        if (content_value == nullptr) return fail(error, "a research detector needs content");
        if (!content_value->is_string()) return fail(error, "content must be a string");
        const std::string_view content_text = content_value->as_string();
        if (content_text.empty()) return fail(error, "content must not be empty");
        std::string kind;
        if (const t2d::EcfgValue* kind_value = value.find("kind"); kind_value != nullptr) {
            if (!kind_value->is_string()) return fail(error, "kind must be a string");
            const std::string_view kind_text = kind_value->as_string();
            if (kind_text.empty()) return fail(error, "kind must not be empty");
            const ContentKind parsed_kind = content_kind_from_name(kind_text);
            if (parsed_kind == ContentKind::Count) {
                return fail(error, std::format("unknown kind '{}'", kind_text));
            }
            kind = content_kind_name(parsed_kind);
        }
        if (budget.leaves >= kMaxTutorialLeaves) {
            return fail(error, std::format("a detector expression may have at most {} leaves",
                                            kMaxTutorialLeaves));
        }
        ++budget.leaves;
        TutorialDetector parsed;
        parsed.op = TutorialOp::Research;
        parsed.persistence = *mode;
        parsed.content = std::string(content_text);
        parsed.kind = std::move(kind);
        out = std::move(parsed);
        return true;
    }

    if (*op == TutorialOp::Dialog) {
        // A dialog leaf is the whole detector of its own tutorial: preset texts shown in order. It
        // has no mode, no key, no variable and no on_error (the app's NEXT clicks advance it).
        if (!check_fields({"op", "texts"})) return false;
        const t2d::EcfgValue* texts_value = value.find("texts");
        if (texts_value == nullptr) return fail(error, "a dialog detector needs texts");
        if (!texts_value->is_array()) return fail(error, "texts must be an array");
        const t2d::usize text_count = texts_value->children().size();
        if (text_count == 0) return fail(error, "texts needs at least one text");
        if (text_count > kMaxTutorialDialogTexts) {
            return fail(error, std::format("at most {} dialog texts are allowed",
                                            kMaxTutorialDialogTexts));
        }
        std::vector<std::string> texts;
        texts.reserve(text_count);
        for (const t2d::EcfgValue& item : texts_value->children()) {
            if (!item.is_string()) return fail(error, "a dialog text must be a string");
            const std::string_view text = item.as_string();
            if (text.empty()) return fail(error, "a dialog text must not be empty");
            texts.emplace_back(text);
        }
        if (budget.leaves >= kMaxTutorialLeaves) {
            return fail(error, std::format("a detector expression may have at most {} leaves",
                                            kMaxTutorialLeaves));
        }
        ++budget.leaves;
        TutorialDetector parsed;
        parsed.op = TutorialOp::Dialog;
        parsed.texts = std::move(texts);
        out = std::move(parsed);
        return true;
    }

    if (*op == TutorialOp::Container) {
        if (!check_fields({"op", "mode", "target", "track", "item", "count", "on_error"})) {
            return false;
        }
        // A container leaf looks a cell up through the layer's probe: persistent unless temporary.
        const std::optional<TutorialPersistence> mode = read_mode(TutorialPersistence::Persistent);
        if (!mode.has_value()) return false;
        const t2d::EcfgValue* target_value = value.find("target");
        if (target_value == nullptr) return fail(error, "a container detector needs target");
        if (!target_value->is_string()) return fail(error, "target must be a string");
        const std::string_view target_text = target_value->as_string();
        if (!tutorial_variable_name_valid(target_text)) {
            return fail(error, std::format("target '{}' must be 1..{} characters of ASCII letters, digits or "
                                           "'_', starting with a letter or '_'",
                                           target_text, kMaxTutorialVariableNameBytes));
        }
        const t2d::EcfgValue* track_value = value.find("track");
        if (track_value == nullptr) return fail(error, "a container detector needs track");
        if (!track_value->is_string()) return fail(error, "track must be a string");
        const std::string_view track_text = track_value->as_string();
        if (track_text != "add" && track_text != "count") {
            return fail(error, std::format("unknown track '{}'; the tracks are add and count", track_text));
        }
        const t2d::EcfgValue* item_value = value.find("item");
        if (item_value == nullptr) return fail(error, "a container detector needs item");
        if (!item_value->is_string()) return fail(error, "item must be a string");
        const std::string_view item_text = item_value->as_string();
        if (item_text.empty()) return fail(error, "item must not be empty");
        u32 count = 0;
        const t2d::EcfgValue* count_value = value.find("count");
        if (track_text == "count") {
            if (count_value == nullptr) return fail(error, "a container count detector needs count");
            if (count_value->type() != t2d::EcfgType::Int) {
                return fail(error, "count must be a positive integer");
            }
            const t2d::i64 raw = count_value->as_int();
            if (raw <= 0) {
                return fail(error, std::format("count must be a positive integer, and got {}", raw));
            }
            if (raw > static_cast<t2d::i64>(0xFFFFFFFFu)) {
                return fail(error, std::format("count {} is larger than 32 bits", raw));
            }
            count = static_cast<u32>(raw);
        } else if (count_value != nullptr) {
            return fail(error, "count is only allowed with track count");
        }
        std::string on_error;
        if (const t2d::EcfgValue* on_error_value = value.find("on_error"); on_error_value != nullptr) {
            if (!on_error_value->is_string()) return fail(error, "on_error must be a string");
            on_error = std::string(on_error_value->as_string());
            if (on_error.empty()) return fail(error, "on_error must not be empty");
        }
        if (budget.leaves >= kMaxTutorialLeaves) {
            return fail(error, std::format("a detector expression may have at most {} leaves",
                                            kMaxTutorialLeaves));
        }
        ++budget.leaves;
        TutorialDetector parsed;
        parsed.op = TutorialOp::Container;
        parsed.persistence = *mode;
        parsed.target = std::string(target_text);
        parsed.track = std::string(track_text);
        parsed.item = std::string(item_text);
        parsed.count = count;
        parsed.on_error = std::move(on_error);
        out = std::move(parsed);
        return true;
    }

    // and/or/xor/not: operators default to temporary, they are recomputed from their children every tick.
    if (!check_fields({"op", "mode", "detectors"})) return false;
    const std::optional<TutorialPersistence> mode = read_mode(TutorialPersistence::Temporary);
    if (!mode.has_value()) return false;
    const t2d::EcfgValue* detectors = value.find("detectors");
    const bool is_not = *op == TutorialOp::Not;
    if (detectors == nullptr) {
        return fail(error, is_not ? std::string("a 'not' detector needs detectors")
                                  : std::format("a '{}' detector needs detectors", op_text));
    }
    if (!detectors->is_table()) return fail(error, "detectors must be a table");
    const t2d::usize child_count = detectors->children().size();
    if (is_not) {
        if (child_count != 1) return fail(error, "'not' needs exactly one detector");
    } else if (child_count < 2) {
        return fail(error, std::format("'{}' needs at least two detectors", op_text));
    }
    TutorialDetector parsed;
    parsed.op = *op;
    parsed.persistence = *mode;
    parsed.children.reserve(child_count);
    for (const t2d::EcfgValue& child_value : detectors->children()) {
        TutorialDetector child;
        if (!parse_detector(child_value, depth + 1, budget, child, error)) return false;
        parsed.children.push_back(std::move(child));
    }
    out = std::move(parsed);
    return true;
}

/// Adds the distinct dump_position names of \p detector's subtree to \p names, in first-seen order.
/// False when that would go over kMaxTutorialVariables.
[[nodiscard]] bool collect_variable_names(const TutorialDetector& detector, std::vector<std::string>& names) {
    if (detector.op == TutorialOp::Build && !detector.dump_position.empty() &&
        std::find(names.begin(), names.end(), detector.dump_position) == names.end()) {
        if (names.size() >= kMaxTutorialVariables) return false;
        names.push_back(detector.dump_position);
    }
    for (const TutorialDetector& child : detector.children) {
        if (!collect_variable_names(child, names)) return false;
    }
    return true;
}

/// Checks that every container leaf's target names a dump_position variable declared anywhere in the
/// block (a target may name a variable a later tutorial declares).
[[nodiscard]] bool validate_container_targets(const TutorialDetector& detector,
                                              const std::vector<std::string>& names, std::string* error) {
    if (detector.op == TutorialOp::Container &&
        std::find(names.begin(), names.end(), detector.target) == names.end()) {
        return fail(error, std::format("target '{}' is not a declared variable (declare it with dump_position)",
                                       detector.target));
    }
    for (const TutorialDetector& child : detector.children) {
        if (!validate_container_targets(child, names, error)) return false;
    }
    return true;
}

/// Checks that every container leaf's on_error names another tutorial of the block (either
/// direction: a later tutorial may be the target).
[[nodiscard]] bool validate_container_on_error(const TutorialDetector& detector, const TutorialSpec& spec,
                                               const TutorialRule& rule, std::string* error) {
    if (detector.op == TutorialOp::Container && !detector.on_error.empty()) {
        if (detector.on_error == spec.id) {
            return fail(error, std::format("on_error '{}' must name another tutorial", detector.on_error));
        }
        bool found = false;
        for (const TutorialSpec& other : rule.tutorials) {
            if (other.id == detector.on_error) {
                found = true;
                break;
            }
        }
        if (!found) return fail(error, std::format("on_error '{}' does not name a tutorial", detector.on_error));
    }
    for (const TutorialDetector& child : detector.children) {
        if (!validate_container_on_error(child, spec, rule, error)) return false;
    }
    return true;
}

/// The slot of variable name \p name in \p variables, or kNoTutorialVariable when the block does not
/// declare it (or the block is over the slot limit).
[[nodiscard]] u32 variable_slot(const std::vector<std::string>& variables, std::string_view name) {
    const auto found = std::find(variables.begin(), variables.end(), name);
    if (found == variables.end()) return kNoTutorialVariable;
    const usize slot = static_cast<usize>(found - variables.begin());
    return slot < kMaxTutorialVariables ? static_cast<u32>(slot) : kNoTutorialVariable;
}

/// Appends \p detector to \p step in post-order (children first, root last) and returns its index.
/// Key, build, container, research and dialog leaves are numbered left to right as they are met,
/// which is the order
/// their elapsed seconds (keys), dialog pages and leaf records use. \p variables already holds every
/// dump_position
/// name of the block (first-seen order, one slot per name): a build leaf's dump_position and a
/// container leaf's target both look their slot up there, so a target may name a variable a later
/// tutorial declares. \p registry resolves a container leaf's item name to its ContentId; \p tutorial_ids
/// with \p step_index resolves a container leaf's on_error id to its target step index.
u32 append_node(const TutorialDetector& detector, TutorialStep& step, const std::vector<std::string>& variables,
                const std::vector<std::string>& tutorial_ids, usize step_index,
                const ContentRegistry* registry) {
    TutorialNode node;
    node.op = detector.op;
    node.persistence = detector.persistence;
    node.key = detector.key;
    node.trigger = detector.trigger;
    node.time = detector.time;
    node.children.reserve(detector.children.size());
    for (const TutorialDetector& child : detector.children) {
        node.children.push_back(append_node(child, step, variables, tutorial_ids, step_index, registry));
    }
    if (detector.op == TutorialOp::Key) {
        node.leaf = static_cast<u32>(step.leaves.size());
        TutorialLeaf leaf;
        leaf.op = TutorialOp::Key;
        leaf.key = detector.key;
        leaf.trigger = detector.trigger;
        leaf.time = detector.time;
        step.leaves.push_back(std::move(leaf));
    } else if (detector.op == TutorialOp::Build) {
        node.leaf = static_cast<u32>(step.leaves.size());
        TutorialLeaf leaf;
        leaf.op = TutorialOp::Build;
        leaf.content = detector.content;
        leaf.kind = detector.kind;
        if (!detector.dump_position.empty()) {
            leaf.dump_position = variable_slot(variables, detector.dump_position);
        }
        step.leaves.push_back(std::move(leaf));
    } else if (detector.op == TutorialOp::Research) {
        node.leaf = static_cast<u32>(step.leaves.size());
        TutorialLeaf leaf;
        leaf.op = TutorialOp::Research;
        leaf.content = detector.content;
        leaf.kind = detector.kind;
        step.leaves.push_back(std::move(leaf));
    } else if (detector.op == TutorialOp::Dialog) {
        node.leaf = static_cast<u32>(step.leaves.size());
        TutorialLeaf leaf;
        leaf.op = TutorialOp::Dialog;
        leaf.texts = detector.texts;
        step.leaves.push_back(std::move(leaf));
    } else if (detector.op == TutorialOp::Container) {
        node.leaf = static_cast<u32>(step.leaves.size());
        TutorialLeaf leaf;
        leaf.op = TutorialOp::Container;
        leaf.target = variable_slot(variables, detector.target);
        leaf.track = track_from_name(detector.track).value_or(TutorialTrack::Add);
        leaf.item = detector.item;
        leaf.item_id = registry != nullptr ? registry->find(ContentKind::Item, detector.item) : 0u;
        leaf.count = detector.count;
        if (!detector.on_error.empty()) {
            for (usize other = 0; other < tutorial_ids.size(); ++other) {
                if (other != step_index && tutorial_ids[other] == detector.on_error) {
                    leaf.on_error = static_cast<u32>(other);
                    break;
                }
            }
        }
        step.leaves.push_back(std::move(leaf));
    }
    step.nodes.push_back(std::move(node));
    return static_cast<u32>(step.nodes.size() - 1);
}

/// True when \p detector contains a node with \p op anywhere in the tree (a dialog leaf may only be
/// the root of its whole detector: nested anywhere else is refused).
[[nodiscard]] bool detector_contains(const TutorialDetector& detector, TutorialOp op) {
    if (detector.op == op) return true;
    for (const TutorialDetector& child : detector.children) {
        if (detector_contains(child, op)) return true;
    }
    return false;
}

} // namespace

bool tutorial_variable_name_valid(std::string_view name) {
    if (name.empty() || name.size() > kMaxTutorialVariableNameBytes) return false;
    const auto letter_or_underscore = [](char character) {
        return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
               character == '_';
    };
    if (!letter_or_underscore(name[0])) return false;
    for (usize index = 1; index < name.size(); ++index) {
        const char character = name[index];
        if (!letter_or_underscore(character) && !(character >= '0' && character <= '9')) return false;
    }
    return true;
}

std::optional<TutorialRule> read_tutorial_rule(const t2d::EcfgValue& entry, std::string* error) {
    const auto refuse = [&](std::string message) -> std::optional<TutorialRule> {
        (void)fail(error, std::move(message));
        return std::nullopt;
    };
    if (!entry.is_table()) return refuse("the tutorial block must be a table");
    for (const t2d::EcfgValue& field : entry.children()) {
        if (field.key() != "ui" && field.key() != "tutorials") {
            return refuse(std::format("unknown field '{}' in the tutorial block", field.key()));
        }
    }

    TutorialRule rule;
    if (const t2d::EcfgValue* ui = entry.find("ui"); ui != nullptr) {
        if (!ui->is_table()) return refuse("ui must be a table");
        for (const t2d::EcfgValue& field : ui->children()) {
            if (field.key() != "x" && field.key() != "y") {
                return refuse(std::format("unknown field '{}' in ui", field.key()));
            }
        }
        const auto read_coordinate = [&](std::string_view name, f32& out) -> bool {
            const t2d::EcfgValue* value = ui->find(name);
            if (value == nullptr) return true;
            t2d::f64 number = 0.0;
            if (!read_number(*value, number)) {
                (void)fail(error, std::format("ui {} must be a number", name));
                return false;
            }
            if (!std::isfinite(number)) {
                (void)fail(error, std::format("ui {} must be finite", name));
                return false;
            }
            if (number < 0.0 || number > 1.0) {
                (void)fail(error, std::format("ui {} must be between 0 and 1", name));
                return false;
            }
            out = static_cast<f32>(number);
            return true;
        };
        if (!read_coordinate("x", rule.ui_x)) return std::nullopt;
        if (!read_coordinate("y", rule.ui_y)) return std::nullopt;
    }

    const t2d::EcfgValue* tutorials = entry.find("tutorials");
    if (tutorials == nullptr) return refuse("tutorials is required");
    if (!tutorials->is_table()) return refuse("tutorials must be a table");
    const t2d::usize tutorial_count = tutorials->children().size();
    if (tutorial_count == 0) return refuse("tutorials needs at least one tutorial");
    if (tutorial_count > kMaxTutorialSteps) {
        return refuse(std::format("at most {} tutorials are allowed", kMaxTutorialSteps));
    }
    rule.tutorials.reserve(tutorial_count);
    for (const t2d::EcfgValue& tutorial_value : tutorials->children()) {
        const std::string_view entry_name = tutorial_value.key();
        if (!tutorial_value.is_table()) {
            return refuse(std::format("tutorial '{}' must be a table", entry_name));
        }
        for (const t2d::EcfgValue& field : tutorial_value.children()) {
            const std::string_view key = field.key();
            if (key != "id" && key != "description" && key != "detector" && key != "judge" &&
                key != "retry" && key != "on_fail") {
                return refuse(std::format("unknown field '{}' in tutorial '{}'", key, entry_name));
            }
        }
        TutorialSpec spec;
        spec.name = std::string(entry_name);

        const t2d::EcfgValue* id_value = tutorial_value.find("id");
        if (id_value == nullptr) return refuse(std::format("tutorial '{}' needs id", entry_name));
        if (!id_value->is_string()) {
            return refuse(std::format("id must be a string in tutorial '{}'", entry_name));
        }
        spec.id = std::string(id_value->as_string());
        if (spec.id.empty()) return refuse(std::format("tutorial '{}' has an empty id", entry_name));
        if (spec.id.size() > kMaxTutorialIdBytes) {
            return refuse(std::format("id '{}' is longer than {} bytes", spec.id, kMaxTutorialIdBytes));
        }
        for (const TutorialSpec& existing : rule.tutorials) {
            if (existing.id == spec.id) return refuse(std::format("id '{}' is used twice", spec.id));
        }

        // A dialog tutorial may omit its description: its panel is the preset texts. Peek at the
        // detector's op (a dialog leaf is the whole detector of its own tutorial) so a missing
        // description is only accepted when the detector really is dialog.
        const t2d::EcfgValue* peek_detector = tutorial_value.find("detector");
        const t2d::EcfgValue* peek_op =
            peek_detector != nullptr && peek_detector->is_table() ? peek_detector->find("op") : nullptr;
        const bool peek_dialog = peek_op != nullptr && peek_op->is_string() &&
                                 peek_op->as_string() == "dialog";
        const t2d::EcfgValue* description_value = tutorial_value.find("description");
        if (description_value == nullptr) {
            if (!peek_dialog) return refuse(std::format("tutorial '{}' needs description", entry_name));
        } else {
            if (!description_value->is_string()) {
                return refuse(std::format("description must be a string in tutorial '{}'", entry_name));
            }
            spec.description = std::string(description_value->as_string());
            if (spec.description.empty()) {
                return refuse(
                    std::format("description must not be empty in tutorial '{}'", entry_name));
            }
        }

        const t2d::EcfgValue* detector_value = tutorial_value.find("detector");
        if (detector_value == nullptr) {
            return refuse(std::format("tutorial '{}' needs a detector", entry_name));
        }
        if (!detector_value->is_table()) {
            return refuse(std::format("detector must be a table in tutorial '{}'", entry_name));
        }
        DetectorBudget budget;
        if (!parse_detector(*detector_value, 1, budget, spec.detector, error)) return std::nullopt;

        // A dialog leaf is only allowed as the whole detector of its own tutorial: never nested in
        // and/or/xor/not and never mixed with another leaf.
        if (detector_contains(spec.detector, TutorialOp::Dialog) &&
            (spec.detector.op != TutorialOp::Dialog || !spec.detector.children.empty())) {
            return refuse("a dialog detector must be the whole detector of its tutorial");
        }
        // A dialog tutorial only takes id, optional description and the detector: its page order is
        // the texts list, there is nothing to judge, retry or branch to.
        if (spec.detector.op == TutorialOp::Dialog) {
            if (tutorial_value.find("judge") != nullptr) {
                return refuse("judge is not allowed in a dialog tutorial");
            }
            if (tutorial_value.find("retry") != nullptr) {
                return refuse("retry is not allowed in a dialog tutorial");
            }
            if (tutorial_value.find("on_fail") != nullptr) {
                return refuse("on_fail is not allowed in a dialog tutorial");
            }
        }

        if (const t2d::EcfgValue* judge_value = tutorial_value.find("judge"); judge_value != nullptr) {
            t2d::f64 seconds = 0.0;
            if (!read_number(*judge_value, seconds)) {
                return refuse(std::format("judge must be a number in tutorial '{}'", entry_name));
            }
            if (!std::isfinite(seconds)) {
                return refuse(std::format("judge must be finite in tutorial '{}'", entry_name));
            }
            if (seconds < 0.0) {
                return refuse(std::format("judge must not be negative in tutorial '{}'", entry_name));
            }
            spec.judge = static_cast<f32>(seconds);
        }
        if (const t2d::EcfgValue* retry_value = tutorial_value.find("retry"); retry_value != nullptr) {
            if (retry_value->type() != t2d::EcfgType::Bool) {
                return refuse(std::format("retry must be true or false in tutorial '{}'", entry_name));
            }
            spec.retry = retry_value->as_bool();
        }
        if (const t2d::EcfgValue* on_fail_value = tutorial_value.find("on_fail"); on_fail_value != nullptr) {
            if (!on_fail_value->is_string()) {
                return refuse(std::format("on_fail must be a string in tutorial '{}'", entry_name));
            }
            spec.on_fail = std::string(on_fail_value->as_string());
            if (spec.on_fail.empty()) {
                return refuse(std::format("on_fail must not be empty in tutorial '{}'", entry_name));
            }
        }
        if (spec.retry && !spec.on_fail.empty()) {
            return refuse(std::format("retry and on_fail cannot both be set in tutorial '{}'", entry_name));
        }
        rule.tutorials.push_back(std::move(spec));
    }

    // on_fail names another tutorial: resolved once every tutorial's id is known.
    for (const TutorialSpec& spec : rule.tutorials) {
        if (spec.on_fail.empty()) continue;
        if (spec.on_fail == spec.id) {
            return refuse(std::format("on_fail '{}' must name another tutorial", spec.on_fail));
        }
        bool found = false;
        for (const TutorialSpec& other : rule.tutorials) {
            if (other.id == spec.on_fail) {
                found = true;
                break;
            }
        }
        if (!found) return refuse(std::format("on_fail '{}' does not name a tutorial", spec.on_fail));
    }
    // The whole block shares kMaxTutorialVariables variable slots: dump_position names count once
    // across every tutorial.
    std::vector<std::string> variable_names;
    for (const TutorialSpec& spec : rule.tutorials) {
        if (!collect_variable_names(spec.detector, variable_names)) {
            return refuse(std::format("at most {} dump_position variables are allowed", kMaxTutorialVariables));
        }
    }
    // Container targets name one of those dump_position variables (a later tutorial may declare it).
    for (const TutorialSpec& spec : rule.tutorials) {
        if (!validate_container_targets(spec.detector, variable_names, error)) return std::nullopt;
    }
    // A container leaf's on_error names another tutorial of the block.
    for (const TutorialSpec& spec : rule.tutorials) {
        if (!validate_container_on_error(spec.detector, spec, rule, error)) return std::nullopt;
    }
    return rule;
}

std::shared_ptr<const TutorialProgram> build_tutorial_program(const TutorialRule& rule,
                                                                           const ContentRegistry* registry) {
    auto program = std::make_shared<TutorialProgram>();
    program->ui_x = rule.ui_x;
    program->ui_y = rule.ui_y;
    // First pass: every dump_position variable of the block, in first-seen order (tutorials in file
    // order, then the detector tree's traversal order), before any leaf is compiled - a container
    // leaf's target may name a variable a later tutorial declares.
    for (const TutorialSpec& spec : rule.tutorials) {
        (void)collect_variable_names(spec.detector, program->variables);
    }
    std::vector<std::string> tutorial_ids;
    tutorial_ids.reserve(rule.tutorials.size());
    for (const TutorialSpec& spec : rule.tutorials) tutorial_ids.push_back(spec.id);
    program->steps.reserve(rule.tutorials.size());
    for (usize index = 0; index < rule.tutorials.size(); ++index) {
        const TutorialSpec& spec = rule.tutorials[index];
        TutorialStep step;
        step.id = spec.id;
        step.description = spec.description;
        step.judge = spec.judge;
        step.retry = spec.retry;
        step.root = append_node(spec.detector, step, program->variables, tutorial_ids, index, registry);
        program->steps.push_back(std::move(step));
    }
    for (usize index = 0; index < rule.tutorials.size(); ++index) {
        const std::string& target = rule.tutorials[index].on_fail;
        if (target.empty()) continue;
        for (usize other = 0; other < rule.tutorials.size(); ++other) {
            if (other != index && rule.tutorials[other].id == target) {
                program->steps[index].on_fail = static_cast<u32>(other);
                break;
            }
        }
    }
    return program;
}

namespace {

/// A localized pattern is runtime text, so vformat rather than format.
template <class... Args>
[[nodiscard]] std::string format_text(std::string_view pattern, Args&&... args) {
    return std::vformat(pattern, std::make_format_args(args...));
}

/// The display name of content \p name of kind \p kind in \p locale: content.name.<kind>.<name> (only
/// when a kind is given), then content.name.<name>, then the name as the designer wrote it.
[[nodiscard]] std::string content_display_name(const t2d::Locale& locale, std::string_view kind,
                                               std::string_view name) {
    if (!kind.empty()) {
        const std::string by_kind = std::format("content.name.{}.{}", kind, name);
        const std::string_view localized = locale.text(by_kind);
        if (localized != by_kind) return std::string(localized);
    }
    const std::string plain = std::format("content.name.{}", name);
    const std::string_view localized = locale.text(plain);
    return localized != plain ? std::string(localized) : std::string(name);
}

/// Renders one node's requirement text. Composite children (anything but a key leaf) are wrapped in
/// parentheses when they sit under another node; the root is not.
[[nodiscard]] std::string render_requirement(const TutorialStep& step, u32 index, bool nested,
                                             const t2d::Locale& locale) {
    if (index >= step.nodes.size()) return std::string{};
    const TutorialNode& node = step.nodes[index];
    const auto child_text = [&](u32 child) { return render_requirement(step, child, true, locale); };
    switch (node.op) {
    case TutorialOp::Key: {
        const TutorialLeaf* leaf = node.leaf < step.leaves.size() ? &step.leaves[node.leaf] : nullptr;
        const TutorialKey key = leaf != nullptr ? leaf->key : node.key;
        const TutorialTrigger trigger = leaf != nullptr ? leaf->trigger : node.trigger;
        const f32 time = leaf != nullptr ? leaf->time : node.time;
        const std::string key_name(tutorial_key_name(key));
        switch (trigger) {
        case TutorialTrigger::Hold:
            return format_text(locale.text("tutorial.requirement.hold"), key_name,
                               std::format("{}", time));
        case TutorialTrigger::Down: return format_text(locale.text("tutorial.requirement.down"), key_name);
        case TutorialTrigger::Release:
            return format_text(locale.text("tutorial.requirement.release"), key_name);
        case TutorialTrigger::Press:
        default: return format_text(locale.text("tutorial.requirement.press"), key_name);
        }
    }
    case TutorialOp::Build: {
        const TutorialLeaf* leaf = node.leaf < step.leaves.size() ? &step.leaves[node.leaf] : nullptr;
        const std::string content = leaf != nullptr ? leaf->content : std::string{};
        const std::string kind = leaf != nullptr ? leaf->kind : std::string{};
        if (content.empty()) return std::string{};
        const std::string label = content_display_name(locale, kind, content);
        return format_text(locale.text("tutorial.requirement.build"), label);
    }
    case TutorialOp::Research: {
        const TutorialLeaf* leaf = node.leaf < step.leaves.size() ? &step.leaves[node.leaf] : nullptr;
        const std::string content = leaf != nullptr ? leaf->content : std::string{};
        const std::string kind = leaf != nullptr ? leaf->kind : std::string{};
        if (content.empty()) return std::string{};
        const std::string label = content_display_name(locale, kind, content);
        return format_text(locale.text("tutorial.requirement.research"), label);
    }
    case TutorialOp::Dialog:
        // A dialog is not a task: it shows its preset texts and has no requirement line.
        return std::string{};
    case TutorialOp::Container: {
        const TutorialLeaf* leaf = node.leaf < step.leaves.size() ? &step.leaves[node.leaf] : nullptr;
        if (leaf == nullptr || leaf->item.empty()) return std::string{};
        const std::string item = content_display_name(locale, "item", leaf->item);
        if (leaf->track == TutorialTrack::Count) {
            return format_text(locale.text("tutorial.requirement.container.count"),
                               std::format("{}", leaf->count), item);
        }
        return format_text(locale.text("tutorial.requirement.container.add"), item);
    }
    case TutorialOp::And:
    case TutorialOp::Or: {
        if (node.children.empty()) return std::string{};
        const std::string_view id = node.op == TutorialOp::And ? "tutorial.requirement.and"
                                                               : "tutorial.requirement.or";
        std::string text = child_text(node.children[0]);
        for (usize position = 1; position < node.children.size(); ++position) {
            text = format_text(locale.text(id), text, child_text(node.children[position]));
        }
        return nested ? "(" + text + ")" : text;
    }
    case TutorialOp::Xor: {
        if (node.children.empty()) return std::string{};
        std::string joined;
        for (usize position = 0; position < node.children.size(); ++position) {
            if (position > 0) joined += " / ";
            joined += child_text(node.children[position]);
        }
        const std::string text = format_text(locale.text("tutorial.requirement.xor"), joined);
        return nested ? "(" + text + ")" : text;
    }
    case TutorialOp::Not: {
        if (node.children.empty()) return std::string{};
        const std::string text =
            format_text(locale.text("tutorial.requirement.not"), child_text(node.children[0]));
        return nested ? "(" + text + ")" : text;
    }
    }
    return std::string{};
}

} // namespace

std::string tutorial_requirement_text(const TutorialStep& step, const t2d::Locale& locale) {
    if (step.nodes.empty() || step.root >= step.nodes.size()) return std::string{};
    return render_requirement(step, step.root, false, locale);
}

const TutorialStep* Tutorial::step() const {
    if (!valid()) return nullptr;
    const usize index = current();
    if (index >= program_->steps.size()) return nullptr;
    return &program_->steps[index];
}

usize Tutorial::count() const {
    return valid() ? static_cast<usize>(functions_->count(program_, data_)) : 0;
}

usize Tutorial::current() const {
    return valid() ? static_cast<usize>(functions_->current(program_, data_)) : 0;
}

std::string_view Tutorial::id() const {
    const TutorialStep* current_step = step();
    return current_step != nullptr ? std::string_view(current_step->id) : std::string_view{};
}

std::string_view Tutorial::description() const {
    const TutorialStep* current_step = step();
    return current_step != nullptr ? std::string_view(current_step->description) : std::string_view{};
}

u32 Tutorial::latched() const {
    return valid() ? functions_->latched(program_, data_) : 0;
}

bool Tutorial::judging() const { return valid() && functions_->judging(program_, data_) != 0; }

f32 Tutorial::judge_elapsed() const {
    return valid() ? functions_->judge_elapsed(program_, data_) : 0.0f;
}

f32 Tutorial::elapsed(usize leaf) const {
    return valid() ? functions_->elapsed_of(program_, data_, static_cast<u32>(leaf)) : 0.0f;
}

TutorialTick Tutorial::tick(const TutorialInput& input, f32 delta_seconds) const {
    if (!valid()) return TutorialTick::None;
    const u32 outcome = functions_->tick(program_, data_, &input, delta_seconds);
    return outcome <= static_cast<u32>(TutorialTick::ReadError) ? static_cast<TutorialTick>(outcome)
                                                               : TutorialTick::None;
}

void Tutorial::restore(usize current, u32 latched, bool judging, f32 judge_elapsed,
                       const std::vector<f32>& elapsed) const {
    if (!valid()) return;
    functions_->restore(program_, data_, static_cast<u32>(current), latched, judging ? 1 : 0, judge_elapsed,
                        elapsed.empty() ? nullptr : elapsed.data(), static_cast<u32>(elapsed.size()));
}

f32 Tutorial::ui_x() const { return program_ != nullptr ? program_->ui_x : kTutorialUiDefaultX; }

f32 Tutorial::ui_y() const { return program_ != nullptr ? program_->ui_y : kTutorialUiDefaultY; }

std::string Tutorial::requirement(const t2d::Locale& locale) const {
    const TutorialStep* current_step = step();
    return current_step != nullptr ? tutorial_requirement_text(*current_step, locale) : std::string{};
}

usize Tutorial::variable_count() const {
    if (!valid()) return 0;
    return std::min<usize>(program_->variables.size(), static_cast<usize>(kMaxTutorialVariables));
}

std::string_view Tutorial::variable_name(usize index) const {
    if (!valid() || index >= variable_count()) return {};
    return program_->variables[index];
}

TutorialValue Tutorial::variable(usize index) const {
    TutorialValue value{kTutorialValueNone, 0, 0};
    if (!valid()) return value;
    (void)functions_->variable_get(program_, data_, static_cast<u32>(index), &value);
    return value;
}

std::optional<usize> Tutorial::find_variable(std::string_view name) const {
    const usize count = variable_count();
    for (usize index = 0; index < count; ++index) {
        if (program_->variables[index] == name) return index;
    }
    return std::nullopt;
}

void Tutorial::set_variable(usize index, TutorialValue value) const {
    if (!valid()) return;
    functions_->variable_set(program_, data_, static_cast<u32>(index), value);
}

std::string Tutorial::interpolate(std::string_view text) const {
    if (!valid()) return std::string(text);
    std::string out;
    out.reserve(text.size());
    for (usize index = 0; index < text.size();) {
        if (text[index] == '{') {
            usize close = index + 1;
            while (close < text.size() && text[close] != '}' && text[close] != '{') ++close;
            if (close < text.size() && text[close] == '}' && close > index + 1) {
                const std::string_view name = text.substr(index + 1, close - index - 1);
                if (tutorial_variable_name_valid(name)) {
                    const std::optional<usize> slot = find_variable(name);
                    if (slot.has_value()) {
                        const TutorialValue value = variable(*slot);
                        if (value.kind == kTutorialValuePosition) {
                            out += std::format("({}, {})", value.x, value.y);
                            index = close + 1;
                            continue;
                        }
                    }
                }
            }
        }
        out.push_back(text[index]);
        ++index;
    }
    return out;
}

const TutorialLeaf* Tutorial::dialog_leaf() const {
    if (!valid()) return nullptr;
    const TutorialStep* current_step = step();
    if (current_step == nullptr || current_step->root >= current_step->nodes.size()) return nullptr;
    const TutorialNode& node = current_step->nodes[current_step->root];
    if (node.op != TutorialOp::Dialog || node.leaf >= current_step->leaves.size()) return nullptr;
    const TutorialLeaf& leaf = current_step->leaves[node.leaf];
    return leaf.op == TutorialOp::Dialog ? &leaf : nullptr;
}

bool Tutorial::dialog() const { return dialog_leaf() != nullptr; }

usize Tutorial::dialog_texts() const {
    const TutorialLeaf* leaf = dialog_leaf();
    return leaf != nullptr ? leaf->texts.size() : 0;
}

std::string_view Tutorial::dialog_text(usize index) const {
    const TutorialLeaf* leaf = dialog_leaf();
    if (leaf == nullptr || index >= leaf->texts.size()) return {};
    return leaf->texts[index];
}

u32 Tutorial::dialog_page() const {
    const TutorialLeaf* leaf = dialog_leaf();
    if (leaf == nullptr) return 0u;
    const TutorialStep* current_step = step();
    return functions_->dialog_page(program_, data_, current_step->nodes[current_step->root].leaf);
}

bool Tutorial::dialog_advance() const {
    const TutorialLeaf* leaf = dialog_leaf();
    if (leaf == nullptr) return false;
    const TutorialStep* current_step = step();
    const u32 index = current_step->nodes[current_step->root].leaf;
    const u32 before = functions_->dialog_page(program_, data_, index);
    const u32 after = functions_->dialog_advance(program_, data_, index);
    return after > before;
}

} // namespace mine::types

// --- the tutorial component's function table ----------------------------------------------------

namespace mine::runtime {
namespace content {
namespace {

using namespace mine::types;

[[nodiscard]] const TutorialProgram* program_of(const void* program) {
    return static_cast<const TutorialProgram*>(program);
}

[[nodiscard]] TutorialData* data_of(void* data) {
    return static_cast<TutorialData*>(data);
}

/// The bit mask of the first \p nodes bits: nodes is bounded by kMaxTutorialDetectors (16), the 32 case
/// keeps the shift defined for anything a caller manages to build.
[[nodiscard]] u32 node_mask(u32 nodes) { return nodes >= 32 ? 0xFFFFFFFFu : ((1u << nodes) - 1u); }

[[nodiscard]] u32 tutorial_count(const void* program, void*) {
    const TutorialProgram* parsed = program_of(program);
    return parsed != nullptr ? static_cast<u32>(parsed->steps.size()) : 0u;
}

[[nodiscard]] u32 tutorial_current(const void* program, void* data) {
    const TutorialProgram* parsed = program_of(program);
    const TutorialData* state = data_of(data);
    if (parsed == nullptr || state == nullptr) return 0u;
    const u32 count = static_cast<u32>(parsed->steps.size());
    return state->current < count ? state->current : count;
}

[[nodiscard]] u32 tutorial_latched(const void* program, void* data) {
    const TutorialProgram* parsed = program_of(program);
    const TutorialData* state = data_of(data);
    if (parsed == nullptr || state == nullptr) return 0u;
    const u32 current = tutorial_current(program, data);
    if (current >= parsed->steps.size()) return 0u;
    return state->latched & node_mask(static_cast<u32>(parsed->steps[current].nodes.size()));
}

u8 tutorial_judging(const void* program, void* data) {
    if (program_of(program) == nullptr || data_of(data) == nullptr) return 0u;
    return data_of(data)->judging != 0 ? 1u : 0u;
}

f32 tutorial_judge_elapsed(const void* program, void* data) {
    if (program_of(program) == nullptr || data_of(data) == nullptr) return 0.0f;
    const f32 seconds = data_of(data)->judge_elapsed;
    return std::isfinite(seconds) && seconds > 0.0f ? seconds : 0.0f;
}

f32 tutorial_elapsed_of(const void* program, void* data, u32 leaf) {
    const TutorialProgram* parsed = program_of(program);
    const TutorialData* state = data_of(data);
    if (parsed == nullptr || state == nullptr) return 0.0f;
    const u32 current = tutorial_current(program, data);
    if (current >= parsed->steps.size()) return 0.0f;
    if (leaf >= parsed->steps[current].leaves.size() || leaf >= kMaxTutorialLeaves) return 0.0f;
    const f32 seconds = state->elapsed[leaf];
    return std::isfinite(seconds) && seconds > 0.0f ? seconds : 0.0f;
}

/// One tick of the tutorial system: evaluates the current tutorial's detector expression against the
/// frame's input, latches persistent nodes, then runs the judge countdown / success / failure rules.
u32 tutorial_tick(const void* program_raw, void* data_raw, const TutorialInput* input, f32 delta_seconds) {
    const TutorialProgram* program = program_of(program_raw);
    TutorialData* data = data_of(data_raw);
    constexpr u32 kNone = static_cast<u32>(TutorialTick::None);
    if (program == nullptr || data == nullptr) return kNone;
    const u32 count = static_cast<u32>(program->steps.size());
    if (data->current >= count) return kNone;
    const TutorialStep& step = program->steps[data->current];
    const u32 node_count = static_cast<u32>(step.nodes.size());
    const u32 leaf_count = static_cast<u32>(step.leaves.size());
    if (node_count == 0 || node_count > kMaxTutorialDetectors || leaf_count > kMaxTutorialLeaves ||
        step.root >= node_count) {
        return kNone;
    }
    const f32 delta = std::isfinite(delta_seconds) && delta_seconds > 0.0f ? delta_seconds : 0.0f;
    const TutorialInput no_input{};
    const TutorialInput& keys = input != nullptr ? *input : no_input;
    const auto key_bit = [&](TutorialKey key, const std::array<u8, kTutorialKeyCodeCount>& array) -> bool {
        const t2d::i32 code = static_cast<t2d::i32>(key);
        return code >= 0 && code < kTutorialKeyCodeCount && array[static_cast<usize>(code)] != 0;
    };
    // Build events for this tick: null or zero count means there were none.
    const TutorialBuildEvent* builds = input != nullptr && input->builds != nullptr ? input->builds : nullptr;
    const u32 build_count = builds != nullptr ? input->build_count : 0u;
    // The layer's container probe for this tick; a missing table or callback is like no probe at all.
    const TutorialContainerProbe* containers =
        input != nullptr && input->containers != nullptr && input->containers->count != nullptr
            ? input->containers
            : nullptr;
    // The app's research query; a missing table or callback reads as nothing researched.
    const TutorialResearchProbe* research =
        input != nullptr && input->research != nullptr && input->research->researched != nullptr
            ? input->research
            : nullptr;

    // Clears the per-run state of the current tutorial (its latches, judge countdown, hold seconds and
    // container observations); the variables are kept - a branch target may still use what a build
    // leaf dumped earlier. Used by advances, retry/on_fail failures and a container read error.
    const auto reset_state = [&]() {
        data->latched = 0u;
        data->judging = 0u;
        data->judge_elapsed = 0.0f;
        for (f32& seconds : data->elapsed) seconds = 0.0f;
        // The container observations are per tutorial run: the next run takes a new stock baseline
        // (variables are kept - a container target can point at a position dumped earlier).
        for (TutorialContainerSeen& seen : data->container) seen = TutorialContainerSeen{0, 0, 0, 0};
        // Dialog pages are per run too: a tutorial starting over (or the next tutorial) shows its
        // first preset text again.
        for (u32& page : data->dialog) page = 0u;
    };

    std::array<u8, kMaxTutorialDetectors> value{};
    for (u32 node_index = 0; node_index < node_count; ++node_index) {
        const TutorialNode& node = step.nodes[node_index];
        bool computed = false;
        if (node.op == TutorialOp::Key) {
            const TutorialLeaf* leaf = node.leaf < step.leaves.size() ? &step.leaves[node.leaf] : nullptr;
            const TutorialKey key = leaf != nullptr ? leaf->key : node.key;
            const TutorialTrigger trigger = leaf != nullptr ? leaf->trigger : node.trigger;
            const f32 time = leaf != nullptr ? leaf->time : node.time;
            const bool latched_already =
                node.persistence == TutorialPersistence::Persistent &&
                (data->latched & (1u << node_index)) != 0;
            if (trigger == TutorialTrigger::Hold) {
                const bool valid_leaf = node.leaf < kMaxTutorialLeaves && node.leaf < leaf_count;
                f32& elapsed = data->elapsed[valid_leaf ? node.leaf : 0];
                if (!latched_already && valid_leaf) {
                    const f32 limit = std::isfinite(time) && time > 0.0f ? time : 0.0f;
                    if (key_bit(key, keys.down)) {
                        const f32 before = std::isfinite(elapsed) && elapsed > 0.0f ? elapsed : 0.0f;
                        elapsed = std::min(before + delta, limit);
                        computed = elapsed >= limit;
                    } else {
                        elapsed = 0.0f;
                        computed = false;
                    }
                } else {
                    computed = latched_already;
                }
            } else if (trigger == TutorialTrigger::Release) {
                computed = key_bit(key, keys.released);
            } else if (trigger == TutorialTrigger::Down) {
                computed = key_bit(key, keys.down);
            } else {
                computed = key_bit(key, keys.pressed);
            }
        } else if (node.op == TutorialOp::Build) {
            const TutorialLeaf* leaf = node.leaf < step.leaves.size() && node.leaf < kMaxTutorialLeaves
                                           ? &step.leaves[node.leaf]
                                           : nullptr;
            const bool latched_already =
                node.persistence == TutorialPersistence::Persistent &&
                (data->latched & (1u << node_index)) != 0;
            if (leaf != nullptr && leaf->op == TutorialOp::Build) {
                if (latched_already) {
                    // A persistent build leaf remembers its first matching event and dumps no more.
                    computed = true;
                } else {
                    for (u32 event_index = 0; event_index < build_count; ++event_index) {
                        const TutorialBuildEvent& event = builds[event_index];
                        if (event.content != std::string_view(leaf->content)) continue;
                        if (!leaf->kind.empty() && event.kind != std::string_view(leaf->kind)) continue;
                        computed = true;
                        if (leaf->dump_position < kMaxTutorialVariables &&
                            leaf->dump_position < program->variables.size()) {
                            data->variables[leaf->dump_position] =
                                TutorialValue{kTutorialValuePosition, event.x, event.y};
                        }
                        break;
                    }
                }
            }
        } else if (node.op == TutorialOp::Research) {
            const TutorialLeaf* leaf = node.leaf < step.leaves.size() && node.leaf < kMaxTutorialLeaves
                                           ? &step.leaves[node.leaf]
                                           : nullptr;
            const bool latched_already =
                node.persistence == TutorialPersistence::Persistent &&
                (data->latched & (1u << node_index)) != 0;
            if (leaf != nullptr && leaf->op == TutorialOp::Research) {
                if (latched_already) {
                    // A persistent research leaf remembers it was satisfied; it stops asking (research
                    // only grows within a save). A missing probe reads as nothing researched.
                    computed = true;
                } else if (research != nullptr) {
                    computed = research->researched(research->context, leaf->content, leaf->kind);
                }
            }
        } else if (node.op == TutorialOp::Dialog) {
            const TutorialLeaf* leaf = node.leaf < step.leaves.size() && node.leaf < kMaxTutorialLeaves
                                           ? &step.leaves[node.leaf]
                                           : nullptr;
            if (leaf != nullptr && leaf->op == TutorialOp::Dialog) {
                // A dialog tutorial is satisfied only after every preset text has been shown: the app
                // advances the page on NEXT clicks (dialog_advance), the tick never advances it.
                computed = static_cast<usize>(data->dialog[node.leaf]) >= leaf->texts.size();
            }
        } else if (node.op == TutorialOp::Container) {
            const TutorialLeaf* leaf = node.leaf < step.leaves.size() && node.leaf < kMaxTutorialLeaves
                                           ? &step.leaves[node.leaf]
                                           : nullptr;
            const bool latched_already =
                node.persistence == TutorialPersistence::Persistent &&
                (data->latched & (1u << node_index)) != 0;
            if (leaf != nullptr && leaf->op == TutorialOp::Container) {
                const bool has_error_branch = leaf->on_error < count;
                // A persistent leaf that already latched stops probing - unless it has an error branch:
                // then it still checks every tick that its target can be read (the container may be
                // gone), while a successful read keeps the latch without touching the stock.
                if (latched_already && !has_error_branch) {
                    computed = true;
                } else {
                    TutorialContainerSeen& memory =
                        data->container[node.leaf < kMaxTutorialLeaves ? node.leaf : 0];
                    // The target cell is the position the named variable holds (a build leaf's dump).
                    bool resolved = false;
                    TutorialValue target_value{kTutorialValueNone, 0, 0};
                    if (leaf->target < kMaxTutorialVariables && leaf->target < program->variables.size()) {
                        target_value = data->variables[leaf->target];
                        resolved = target_value.kind == kTutorialValuePosition;
                    }
                    bool read_error = !resolved || containers == nullptr;
                    u32 stock = 0;
                    if (!read_error) {
                        read_error = !containers->count(containers->context, target_value.x, target_value.y,
                                                        leaf->item_id, &stock);
                    }
                    if (read_error && has_error_branch) {
                        // The target cannot be read (variable unset or not a position, no probe, or no
                        // container covers the cell): branch at once, before the rest of the tree, the
                        // root or the judge runs. The target tutorial starts on the next tick.
                        data->current = leaf->on_error;
                        reset_state();
                        return static_cast<u32>(TutorialTick::ReadError);
                    }
                    if (read_error) {
                        computed = false;
                        if (leaf->track == TutorialTrack::Add) {
                            memory = TutorialContainerSeen{0, 0, 0, 0};
                        }
                    } else if (latched_already) {
                        // Target still readable: the latch holds; no stock comparison, no observation update.
                        computed = true;
                    } else if (leaf->track == TutorialTrack::Count) {
                        // Stock now: >= count is done (persistent latches; temporary only while held).
                        computed = stock >= leaf->count;
                    } else if (!memory.valid || memory.x != target_value.x || memory.y != target_value.y) {
                        // First look at this cell (tutorial start, a new target, or the container
                        // came back): current stock is the baseline, not something newly added.
                        memory = TutorialContainerSeen{target_value.x, target_value.y, stock, 1};
                        computed = false;
                    } else {
                        // Add is the rise since the last look; every look updates the observation,
                        // so a drop followed by a rise still counts as added.
                        computed = stock > memory.count;
                        memory.count = stock;
                    }
                }
            }
        } else if (node.op == TutorialOp::And) {
            computed = !node.children.empty();
            for (const u32 child : node.children) {
                if (child >= node_count || value[child] == 0) {
                    computed = false;
                    break;
                }
            }
        } else if (node.op == TutorialOp::Or) {
            computed = false;
            for (const u32 child : node.children) {
                if (child < node_count && value[child] != 0) {
                    computed = true;
                    break;
                }
            }
        } else if (node.op == TutorialOp::Xor) {
            // "Only one of them": exactly one child true, not parity.
            u32 true_children = 0;
            for (const u32 child : node.children) {
                if (child < node_count && value[child] != 0) ++true_children;
            }
            computed = true_children == 1;
        } else if (node.op == TutorialOp::Not) {
            computed = !node.children.empty() && node.children[0] < node_count && value[node.children[0]] == 0;
        }
        bool result = computed;
        if (node.persistence == TutorialPersistence::Persistent) {
            if (computed) data->latched |= (1u << node_index);
            result = computed || (data->latched & (1u << node_index)) != 0;
        }
        value[node_index] = result ? 1u : 0u;
    }

    const bool root_true = value[step.root] != 0;
    const auto advance = [&]() -> u32 {
        // One advance per call: the next tutorial starts from the next tick, never from inside this one.
        data->current = data->current + 1u;
        reset_state();
        return static_cast<u32>(TutorialTick::Advanced);
    };
    const f32 judge = std::isfinite(step.judge) && step.judge > 0.0f ? step.judge : 0.0f;
    if (judge <= 0.0f) {
        if (root_true) return advance();
        // Not satisfied and nothing to wait for: the judge countdown must not linger from an earlier frame.
        data->judging = 0u;
        data->judge_elapsed = 0.0f;
        return kNone;
    }
    if (data->judging == 0u) {
        if (!root_true) {
            data->judge_elapsed = 0.0f;
            return kNone;
        }
        // The root just turned true: start the confirmation delay; this frame does not count towards it.
        data->judging = 1u;
        data->judge_elapsed = 0.0f;
        return kNone;
    }
    const f32 before = std::isfinite(data->judge_elapsed) && data->judge_elapsed > 0.0f ? data->judge_elapsed : 0.0f;
    data->judge_elapsed = before + delta;
    if (data->judge_elapsed < judge) return kNone;
    if (root_true) return advance();
    if (step.retry) {
        reset_state();
        return static_cast<u32>(TutorialTick::Retried);
    }
    if (step.on_fail < count) {
        data->current = step.on_fail;
        reset_state();
        return static_cast<u32>(TutorialTick::Branched);
    }
    // Neither retry nor a branch: keep what was latched and held, stop judging, and leave it to the
    // designer (a tutorial that cannot come back really does get stuck - that is their choice).
    data->judging = 0u;
    data->judge_elapsed = 0.0f;
    return static_cast<u32>(TutorialTick::Failed);
}

void tutorial_restore(const void* program_raw, void* data_raw, u32 current, u32 latched, u8 judging,
                      f32 judge_elapsed, const f32* elapsed, u32 elapsed_count) {
    const TutorialProgram* program = program_of(program_raw);
    TutorialData* data = data_of(data_raw);
    if (program == nullptr || data == nullptr) return;
    const u32 count = static_cast<u32>(program->steps.size());
    data->current = current < count ? current : count;
    u32 nodes = 0;
    u32 leaves = 0;
    if (data->current < count) {
        nodes = static_cast<u32>(program->steps[data->current].nodes.size());
        leaves = static_cast<u32>(program->steps[data->current].leaves.size());
    }
    data->latched = latched & node_mask(nodes);
    const bool has_current = data->current < count;
    data->judging = has_current && judging != 0 ? 1u : 0u;
    data->judge_elapsed =
        has_current && std::isfinite(judge_elapsed) && judge_elapsed > 0.0f ? judge_elapsed : 0.0f;
    data->reserved = 0u;
    for (u32 leaf = 0; leaf < kMaxTutorialLeaves; ++leaf) {
        f32 seconds = 0.0f;
        if (leaf < leaves && elapsed != nullptr && leaf < elapsed_count) {
            const f32 candidate = elapsed[leaf];
            if (std::isfinite(candidate) && candidate > 0.0f) seconds = candidate;
        }
        data->elapsed[leaf] = seconds;
    }
    for (TutorialValue& value : data->variables) value = TutorialValue{kTutorialValueNone, 0, 0};
    // Container observations are transient (not in TUTS): a load takes a fresh baseline for track:add.
    for (TutorialContainerSeen& seen : data->container) seen = TutorialContainerSeen{0, 0, 0, 0};
    // Dialog pages are transient too (not in TUTS): a load shows the first preset text again.
    for (u32& page : data->dialog) page = 0u;
}

/// Reads one variable slot: out-of-range, unset or a value kind this build does not know all read as
/// None (and out is zeroed).
u32 tutorial_variable_get(const void* program_raw, void* data_raw, u32 index, TutorialValue* out) {
    if (out != nullptr) *out = TutorialValue{kTutorialValueNone, 0, 0};
    const TutorialProgram* program = program_of(program_raw);
    TutorialData* data = data_of(data_raw);
    if (program == nullptr || data == nullptr) return kTutorialValueNone;
    if (index >= program->variables.size() || index >= kMaxTutorialVariables) return kTutorialValueNone;
    const TutorialValue value = data->variables[index];
    if (value.kind != kTutorialValuePosition) return kTutorialValueNone;
    if (out != nullptr) *out = TutorialValue{kTutorialValuePosition, value.x, value.y};
    return kTutorialValuePosition;
}

/// Writes one variable slot: out of range is ignored, a kind other than None or Position is stored as
/// None.
void tutorial_variable_set(const void* program_raw, void* data_raw, u32 index, TutorialValue value) {
    const TutorialProgram* program = program_of(program_raw);
    TutorialData* data = data_of(data_raw);
    if (program == nullptr || data == nullptr) return;
    if (index >= program->variables.size() || index >= kMaxTutorialVariables) return;
    if (value.kind != kTutorialValueNone && value.kind != kTutorialValuePosition) {
        value = TutorialValue{kTutorialValueNone, 0, 0};
    }
    if (value.kind == kTutorialValueNone) value = TutorialValue{kTutorialValueNone, 0, 0};
    data->variables[index] = value;
}

/// Resolves the dialog leaf \p leaf of the current tutorial: the leaf and its text count, or null
/// when the program/data is missing, the tutorial is complete or \p leaf is not a dialog leaf.
[[nodiscard]] const TutorialLeaf* dialog_leaf_of(const TutorialProgram* program, const TutorialData* data,
                                                 u32 leaf, u32* out_count) {
    if (out_count != nullptr) *out_count = 0u;
    if (program == nullptr || data == nullptr) return nullptr;
    if (data->current >= program->steps.size()) return nullptr;
    const TutorialStep& step = program->steps[data->current];
    if (leaf >= step.leaves.size() || leaf >= kMaxTutorialLeaves) return nullptr;
    const TutorialLeaf& entry = step.leaves[leaf];
    if (entry.op != TutorialOp::Dialog) return nullptr;
    if (out_count != nullptr) *out_count = static_cast<u32>(entry.texts.size());
    return &entry;
}

/// The page a dialog leaf is showing: clamped to its text count; 0 for a leaf that is not a dialog.
u32 tutorial_dialog_page(const void* program_raw, void* data_raw, u32 leaf) {
    const TutorialLeaf* entry =
        dialog_leaf_of(program_of(program_raw), data_of(data_raw), leaf, nullptr);
    if (entry == nullptr) return 0u;
    const TutorialData* data = data_of(data_raw);
    const u32 count = static_cast<u32>(entry->texts.size());
    const u32 page = data->dialog[leaf];
    return page < count ? page : count;
}

/// Shows the next preset text of a dialog leaf: increments the page while it is below the text
/// count and returns the new page (unchanged at the last page); 0 for a leaf that is not a dialog.
u32 tutorial_dialog_advance(const void* program_raw, void* data_raw, u32 leaf) {
    const TutorialLeaf* entry =
        dialog_leaf_of(program_of(program_raw), data_of(data_raw), leaf, nullptr);
    if (entry == nullptr) return 0u;
    TutorialData* data = data_of(data_raw);
    const u32 count = static_cast<u32>(entry->texts.size());
    u32& page = data->dialog[leaf];
    if (page < count) page = page + 1u;
    return page < count ? page : count;
}

} // namespace

const TutorialFunctions kTutorialFunctions = {
    {static_cast<u32>(sizeof(TutorialFunctions)), 1},
    &tutorial_count,
    &tutorial_current,
    &tutorial_latched,
    &tutorial_judging,
    &tutorial_judge_elapsed,
    &tutorial_elapsed_of,
    &tutorial_tick,
    &tutorial_restore,
    &tutorial_variable_get,
    &tutorial_variable_set,
    &tutorial_dialog_page,
    &tutorial_dialog_advance,
};

} // namespace content
} // namespace mine::runtime

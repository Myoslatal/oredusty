// Mine - the event table: named events, and triggers that run when one is fired.
//
// An event is a string (kBuildCompletedEvent today); a trigger is a plain function pointer of one of
// four shapes: one that takes nothing, one that takes the name of a thing plus a cell, and the same
// two with a caller-owned context first (what the mod host bridges a C callback through). Any object
// may submit a trigger; firing runs every trigger of that event in submission order, whatever its
// shape, and a trigger that submits another one during a fire does not change the list being walked -
// what it submits runs on the next fire (docs/GAME_DESIGN.md sections 1.57 and 1.58).
//
// The table is the **whole game's**, not a world's or a layer's: RuntimeContext holds it by shared
// pointer (RuntimeContext::event_table) and every world and layer plays on it. A trigger is code, not
// save state. The mod host submits a mod's C callbacks with the record it keeps as the context and
// removes them with remove_context() before the library that holds the code is unloaded.
#pragma once

#include <mine/content_grid.h>

#include <string>
#include <string_view>
#include <vector>

namespace mine {

/// The event a system building fires when its sweep finishes. The string an informed trigger gets is
/// the target content's name; the position is the anchor cell the target will occupy.
inline constexpr std::string_view kBuildCompletedEvent = "build.completed";

class EventTable {
public:
    using VoidTrigger = void (*)();
    using InfoTrigger = void (*)(std::string_view info, GridPos position);
    /// A trigger that also gets a caller-owned pointer back, handed through exactly as it was given.
    /// This is the shape the mod host bridges a C callback through: the context is the host's record,
    /// which is also what remove_context() removes by.
    using ContextVoidTrigger = void (*)(void* context);
    using ContextInfoTrigger = void (*)(void* context, std::string_view info, GridPos position);

    /// Submits a trigger for an event. A null pointer is ignored. Triggers run in submission order,
    /// whatever their shape. A context-null submit is allowed - it is a trigger like any other, and
    /// remove_context(nullptr) removes nothing.
    void submit(std::string_view event, VoidTrigger trigger);
    void submit(std::string_view event, InfoTrigger trigger);
    void submit(std::string_view event, ContextVoidTrigger trigger, void* context);
    void submit(std::string_view event, ContextInfoTrigger trigger, void* context);
    /// Removes every trigger submitted with \p context and returns how many were removed. Triggers
    /// submitted without a context are never removed; a null context removes nothing.
    usize remove_context(void* context);
    /// Runs every trigger of \p event, in submission order: void triggers take nothing, informed ones get
    /// \p info and \p position, and a context trigger gets its context back first. Returns how many ran.
    /// The list is copied before the walk, so a trigger may submit another safely - what it submits runs
    /// on the next fire, not this one.
    usize fire(std::string_view event, std::string_view info, GridPos position);
    [[nodiscard]] usize trigger_count(std::string_view event) const;
    void clear();

private:
    struct Trigger {
        VoidTrigger plain = nullptr;
        InfoTrigger informed = nullptr;
        ContextVoidTrigger context_plain = nullptr;
        ContextInfoTrigger context_informed = nullptr;
        void* context = nullptr;
    };
    struct Entry {
        std::string event;
        Trigger trigger;
    };
    std::vector<Entry> entries_;
};

} // namespace mine

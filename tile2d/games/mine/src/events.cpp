#include <mine/events.h>

#include <algorithm>
#include <iterator>

namespace mine {

void EventTable::submit(std::string_view event, VoidTrigger trigger) {
    if (trigger == nullptr) return;
    entries_.push_back(Entry{std::string(event), Trigger{trigger, nullptr, nullptr, nullptr, nullptr}});
}

void EventTable::submit(std::string_view event, InfoTrigger trigger) {
    if (trigger == nullptr) return;
    entries_.push_back(Entry{std::string(event), Trigger{nullptr, trigger, nullptr, nullptr, nullptr}});
}

void EventTable::submit(std::string_view event, ContextVoidTrigger trigger, void* context) {
    if (trigger == nullptr) return;
    entries_.push_back(Entry{std::string(event), Trigger{nullptr, nullptr, trigger, nullptr, context}});
}

void EventTable::submit(std::string_view event, ContextInfoTrigger trigger, void* context) {
    if (trigger == nullptr) return;
    entries_.push_back(Entry{std::string(event), Trigger{nullptr, nullptr, nullptr, trigger, context}});
}

usize EventTable::remove_context(void* context) {
    // Only triggers that carry a context can match; a plain or informed one is never removed, and a
    // null context removes nothing (a context-null trigger is still a trigger with a context slot).
    if (context == nullptr) return 0;
    const auto removed = std::remove_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        const Trigger& trigger = entry.trigger;
        const bool carries_context = trigger.context_plain != nullptr || trigger.context_informed != nullptr;
        return carries_context && trigger.context == context;
    });
    const usize count = static_cast<usize>(std::distance(removed, entries_.end()));
    entries_.erase(removed, entries_.end());
    return count;
}

usize EventTable::fire(std::string_view event, std::string_view info, GridPos position) {
    // Copy the list first: what a trigger submits while this walk runs belongs to the next fire, not
    // to the list being iterated (a vector that grew under the walk would be a dangling read).
    std::vector<Entry> running;
    for (const Entry& entry : entries_) {
        if (entry.event == event) running.push_back(entry);
    }
    usize ran = 0;
    for (const Entry& entry : running) {
        const Trigger& trigger = entry.trigger;
        if (trigger.plain != nullptr) {
            trigger.plain();
            ++ran;
        } else if (trigger.informed != nullptr) {
            trigger.informed(info, position);
            ++ran;
        } else if (trigger.context_plain != nullptr) {
            trigger.context_plain(trigger.context);
            ++ran;
        } else if (trigger.context_informed != nullptr) {
            trigger.context_informed(trigger.context, info, position);
            ++ran;
        }
    }
    return ran;
}

usize EventTable::trigger_count(std::string_view event) const {
    return static_cast<usize>(
        std::count_if(entries_.begin(), entries_.end(),
                      [&](const Entry& entry) { return entry.event == event; }));
}

void EventTable::clear() {
    entries_.clear();
}

} // namespace mine

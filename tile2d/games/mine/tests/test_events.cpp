// The event table: named events and the four trigger shapes submitted to them - plain, informed, and
// the two that take a caller-owned context back (docs/GAME_DESIGN.md sections 1.57 and 1.58).
// No content, no layer, no clock: a trigger is a function pointer and firing is the whole subject.
#include <mine/events.h>

#include <support/test_support.h>

#include <format>
#include <string>
#include <vector>

using namespace mine;

namespace {

std::vector<std::string> log_;
EventTable* resubmit_table = nullptr;

void plain_first() {
    log_.emplace_back("plain:first");
}

void plain_second() {
    log_.emplace_back("plain:second");
}

void informed(const std::string_view info, GridPos position) {
    log_.emplace_back(std::format("info:{}:{},{}", info, position.x, position.y));
}

void informed_second(const std::string_view info, GridPos position) {
    log_.emplace_back(std::format("info2:{}:{},{}", info, position.x, position.y));
}

void resubmit(const std::string_view info, GridPos position) {
    log_.emplace_back(std::format("resubmit:{}:{},{}", info, position.x, position.y));
    resubmit_table->submit("late", &plain_first);
}

/// What the context triggers get back: a pointer the table never looks inside, exactly as submitted -
/// the shape the mod host bridges a C callback through (its own record).
struct HostRecord {
    std::string name;
};

HostRecord host_a{"a"};
HostRecord host_b{"b"};
EventTable* context_table = nullptr;

void context_plain(void* context) {
    log_.emplace_back(std::format("cplain:{}", static_cast<HostRecord*>(context)->name));
}

void context_informed(void* context, const std::string_view info, GridPos position) {
    log_.emplace_back(std::format("cinfo:{}:{}:{},{}", static_cast<HostRecord*>(context)->name, info, position.x,
                                  position.y));
}

void context_resubmit(void* context, const std::string_view info, GridPos position) {
    log_.emplace_back(
        std::format("cresubmit:{}:{}:{},{}", static_cast<HostRecord*>(context)->name, info, position.x, position.y));
    context_table->submit("late", &plain_first);
}

/// A context trigger submitted with a null context: firing hands the null back, and no remove_context()
/// takes it away.
void context_never(void* context) {
    log_.emplace_back(context == nullptr ? std::string("cnever:null") : std::string("cnever:other"));
}

} // namespace

T2D_TEST(a_fire_runs_every_trigger_in_submission_order_and_passes_info_and_position) {
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit(kBuildCompletedEvent, &informed);
    table.submit(kBuildCompletedEvent, &plain_second);
    table.submit(kBuildCompletedEvent, &informed_second);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 4u);

    const usize ran = table.fire(kBuildCompletedEvent, "task_block", GridPos{7, 4});
    T2D_CHECK_EQ(ran, 4u);
    T2D_REQUIRE(log_.size() == 4u);
    T2D_CHECK_EQ(log_[0], std::string("plain:first"));
    T2D_CHECK_EQ(log_[1], std::string("info:task_block:7,4"));
    T2D_CHECK_EQ(log_[2], std::string("plain:second"));
    T2D_CHECK_EQ(log_[3], std::string("info2:task_block:7,4"));
}

T2D_TEST(an_event_nobody_submitted_to_runs_nothing) {
    EventTable table;
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "task_block", GridPos{7, 4}), 0u);
    T2D_CHECK_EQ(table.fire("never.submitted", "", GridPos{0, 0}), 0u);
}

T2D_TEST(events_do_not_see_each_others_triggers) {
    log_.clear();
    EventTable table;
    table.submit("first.event", &plain_first);
    table.submit("first.event", &informed);
    table.submit("second.event", &plain_second);
    T2D_CHECK_EQ(table.trigger_count("first.event"), 2u);
    T2D_CHECK_EQ(table.trigger_count("second.event"), 1u);
    T2D_CHECK_EQ(table.trigger_count("third.event"), 0u);

    T2D_CHECK_EQ(table.fire("second.event", "x", GridPos{1, 2}), 1u);
    T2D_REQUIRE(log_.size() == 1u);
    T2D_CHECK_EQ(log_[0], std::string("plain:second"));
    T2D_CHECK_EQ(table.fire("first.event", "y", GridPos{3, 4}), 2u);
    T2D_REQUIRE(log_.size() == 3u);
    T2D_CHECK_EQ(log_[1], std::string("plain:first"));
    T2D_CHECK_EQ(log_[2], std::string("info:y:3,4"));
}

T2D_TEST(a_trigger_submitted_during_a_fire_runs_on_the_next_fire) {
    // The list being walked is copied before the walk: what a trigger submits does not run in this
    // fire (and does not invalidate the walk), it runs the next time the event is fired.
    log_.clear();
    EventTable table;
    resubmit_table = &table;
    table.submit("late", &plain_first);
    table.submit("build.completed", &resubmit);

    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "rig", GridPos{2, 2}), 1u);
    T2D_REQUIRE(log_.size() == 1u);
    T2D_CHECK_EQ(log_[0], std::string("resubmit:rig:2,2"));
    T2D_CHECK_EQ(table.trigger_count("late"), 2u);

    const usize second = table.fire(kBuildCompletedEvent, "rig", GridPos{2, 2});
    T2D_CHECK_EQ(second, 1u); // the resubmit trigger ran again, and submitted one more for later
    T2D_CHECK_EQ(table.trigger_count("late"), 3u);
    T2D_CHECK_EQ(table.fire("late", "", GridPos{0, 0}), 3u);
    T2D_REQUIRE(log_.size() == 5u);
    T2D_CHECK_EQ(log_[1], std::string("resubmit:rig:2,2"));
    T2D_CHECK_EQ(log_[2], std::string("plain:first"));
    T2D_CHECK_EQ(log_[3], std::string("plain:first"));
    T2D_CHECK_EQ(log_[4], std::string("plain:first"));
    resubmit_table = nullptr;
}

T2D_TEST(a_null_trigger_is_ignored) {
    EventTable table;
    table.submit(kBuildCompletedEvent, static_cast<EventTable::VoidTrigger>(nullptr));
    table.submit(kBuildCompletedEvent, static_cast<EventTable::InfoTrigger>(nullptr));
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "stone", GridPos{0, 0}), 0u);
}

T2D_TEST(the_same_trigger_submitted_twice_runs_twice) {
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit(kBuildCompletedEvent, &informed);
    table.submit(kBuildCompletedEvent, &informed);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 4u);
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "stone", GridPos{0, 0}), 4u);
    T2D_REQUIRE(log_.size() == 4u);
    T2D_CHECK_EQ(log_[0], std::string("plain:first"));
    T2D_CHECK_EQ(log_[1], std::string("plain:first"));
    T2D_CHECK_EQ(log_[2], std::string("info:stone:0,0"));
    T2D_CHECK_EQ(log_[3], std::string("info:stone:0,0"));
}

T2D_TEST(clear_drops_every_event_and_trigger) {
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit("other.event", &informed);
    table.submit("other.event", &informed_second);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 1u);
    T2D_CHECK_EQ(table.trigger_count("other.event"), 2u);
    table.clear();
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(table.trigger_count("other.event"), 0u);
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "stone", GridPos{0, 0}), 0u);
    T2D_CHECK_EQ(table.fire("other.event", "stone", GridPos{0, 0}), 0u);
    T2D_CHECK(log_.empty());
}

T2D_TEST(the_build_completed_event_has_its_fixed_name) {
    T2D_CHECK_EQ(kBuildCompletedEvent, std::string_view("build.completed"));
}

T2D_TEST(context_triggers_get_their_context_back_with_info_and_position_in_order) {
    // Four trigger shapes on one event, mixed: submission order is the only order, and each trigger gets
    // exactly the arguments its shape promises (docs/GAME_DESIGN.md sections 1.57 and 1.58).
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit(kBuildCompletedEvent, &context_plain, &host_a);
    table.submit(kBuildCompletedEvent, &informed);
    table.submit(kBuildCompletedEvent, &context_informed, &host_b);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 4u);

    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "bench", GridPos{3, 4}), 4u);
    T2D_REQUIRE(log_.size() == 4u);
    T2D_CHECK_EQ(log_[0], std::string("plain:first"));
    T2D_CHECK_EQ(log_[1], std::string("cplain:a"));
    T2D_CHECK_EQ(log_[2], std::string("info:bench:3,4"));
    T2D_CHECK_EQ(log_[3], std::string("cinfo:b:bench:3,4"));
}

T2D_TEST(remove_context_removes_only_its_own_triggers) {
    // The mod host's cleanup: every trigger submitted with one context goes, whatever event it was on
    // and whichever context shape it was; triggers without a context and other contexts stay in order.
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit(kBuildCompletedEvent, &informed);
    table.submit(kBuildCompletedEvent, &context_plain, &host_a);
    table.submit(kBuildCompletedEvent, &context_plain, &host_b);
    table.submit("other.event", &context_informed, &host_a);
    table.submit(kBuildCompletedEvent, &context_informed, &host_a);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 5u);
    T2D_CHECK_EQ(table.trigger_count("other.event"), 1u);

    T2D_CHECK_EQ(table.remove_context(&host_a), 3u);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 3u);
    T2D_CHECK_EQ(table.trigger_count("other.event"), 0u);
    T2D_CHECK_EQ(table.remove_context(&host_a), 0u); // nothing left to remove

    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "bench", GridPos{1, 1}), 3u);
    T2D_REQUIRE(log_.size() == 3u);
    T2D_CHECK_EQ(log_[0], std::string("plain:first"));
    T2D_CHECK_EQ(log_[1], std::string("info:bench:1,1"));
    T2D_CHECK_EQ(log_[2], std::string("cplain:b"));

    // Submitting again listens again, and lands at the end like any new submission.
    table.submit(kBuildCompletedEvent, &context_plain, &host_a);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 4u);
    log_.clear();
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "bench", GridPos{1, 1}), 4u);
    T2D_REQUIRE(log_.size() == 4u);
    T2D_CHECK_EQ(log_[3], std::string("cplain:a"));
}

T2D_TEST(remove_context_with_a_null_context_removes_nothing) {
    // A trigger submitted with a null context is allowed, and remove_context(nullptr) removes nothing:
    // the contextless triggers and the context-null one both survive.
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &plain_first);
    table.submit(kBuildCompletedEvent, &informed);
    table.submit(kBuildCompletedEvent, &context_never, nullptr);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 3u);

    T2D_CHECK_EQ(table.remove_context(nullptr), 0u);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 3u);
    // A context nobody submitted with removes nothing either.
    T2D_CHECK_EQ(table.remove_context(&host_b), 0u);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 3u);

    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "stone", GridPos{0, 0}), 3u);
    T2D_REQUIRE(log_.size() == 3u);
    T2D_CHECK_EQ(log_[0], std::string("plain:first"));
    T2D_CHECK_EQ(log_[1], std::string("info:stone:0,0"));
    T2D_CHECK_EQ(log_[2], std::string("cnever:null"));
}

T2D_TEST(a_context_trigger_submitted_during_a_fire_runs_on_the_next_fire) {
    // The copy-before-the-walk rule holds for the context shapes too: a C callback that submits another
    // trigger from inside the fire does not grow the list being walked.
    log_.clear();
    EventTable table;
    context_table = &table;
    table.submit(kBuildCompletedEvent, &context_resubmit, &host_a);

    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "rig", GridPos{2, 2}), 1u);
    T2D_REQUIRE(log_.size() == 1u);
    T2D_CHECK_EQ(log_[0], std::string("cresubmit:a:rig:2,2"));
    T2D_CHECK_EQ(table.trigger_count("late"), 1u);

    log_.clear();
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "rig", GridPos{2, 2}), 1u);
    T2D_CHECK_EQ(table.trigger_count("late"), 2u);
    T2D_CHECK_EQ(table.fire("late", "", GridPos{0, 0}), 2u);
    T2D_REQUIRE(log_.size() == 3u);
    T2D_CHECK_EQ(log_[1], std::string("plain:first"));
    T2D_CHECK_EQ(log_[2], std::string("plain:first"));
    context_table = nullptr;
}

T2D_TEST(context_null_trigger_pointers_are_ignored) {
    EventTable table;
    table.submit(kBuildCompletedEvent, static_cast<EventTable::ContextVoidTrigger>(nullptr), &host_a);
    table.submit(kBuildCompletedEvent, static_cast<EventTable::ContextInfoTrigger>(nullptr), &host_b);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "stone", GridPos{0, 0}), 0u);
    T2D_CHECK_EQ(table.remove_context(&host_a), 0u);
}

T2D_TEST(clear_drops_context_triggers_too) {
    log_.clear();
    EventTable table;
    table.submit(kBuildCompletedEvent, &context_plain, &host_a);
    table.submit(kBuildCompletedEvent, &context_informed, &host_b);
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 2u);
    table.clear();
    T2D_CHECK_EQ(table.trigger_count(kBuildCompletedEvent), 0u);
    T2D_CHECK_EQ(table.remove_context(&host_a), 0u);
    T2D_CHECK_EQ(table.fire(kBuildCompletedEvent, "stone", GridPos{0, 0}), 0u);
    T2D_CHECK(log_.empty());
}

T2D_TEST_MAIN

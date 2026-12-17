// The system building: the intermediate plot a placement exists as while it is built, the sweep that
// ends in its target, and the completed event that fires while it still stands (docs/GAME_DESIGN.md
// section 1.57).
//
// The content in here is a **test double**: names like "bench" or "rig" are the fixture's, not the
// game's - the game names no content at all.
#include <mine/events.h>
#include <mine/types/sys_building.h>
#include <mine/types/tile_definition.h>
#include <mine/world.h>

#include <support/test_support.h>

#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace mine;
using namespace mine::types;

namespace {

struct Fixture {
    ContentRegistry registry;
    ContentDefinitions definitions;

    ContentId add_item(std::string_view name) {
        const ContentId id = registry.register_content(ContentKind::Item, name);
        TileDefinition definition;
        definition.kind = ContentKind::Item;
        definition.name = std::string(name);
        definitions.add(std::move(definition));
        return id;
    }

    ContentId add_floor(std::string_view name) {
        const ContentId id = registry.register_content(ContentKind::Floor, name);
        TileDefinition definition;
        definition.kind = ContentKind::Floor;
        definition.name = std::string(name);
        definitions.add(std::move(definition));
        return id;
    }

    ContentId add_ore(std::string_view name, f32 hardness, std::string drop) {
        const ContentId id = registry.register_content(ContentKind::Ore, name);
        TileDefinition definition;
        definition.kind = ContentKind::Ore;
        definition.name = std::string(name);
        definition.hardness = hardness;
        definition.drop = std::move(drop);
        definitions.add(std::move(definition));
        return id;
    }

    ContentId add_drill(std::string_view name, f32 power) {
        const ContentId id = registry.register_content(ContentKind::Drill, name);
        TileDefinition definition;
        definition.kind = ContentKind::Drill;
        definition.name = std::string(name);
        definition.dig_power = power;
        definitions.add(std::move(definition));
        return id;
    }

    /// A plain structure with the footprint and mirroring a test asks for.
    ContentId add_structure(std::string_view name, i32 width = 1, i32 height = 1, bool random_reverse = false) {
        const ContentId id = registry.register_content(ContentKind::Structure, name);
        TileDefinition definition;
        definition.kind = ContentKind::Structure;
        definition.name = std::string(name);
        definition.width = width;
        definition.height = height;
        definition.random_reverse = random_reverse;
        definitions.add(std::move(definition));
        return id;
    }

    ContentId add_warehouse(std::string_view name, usize capacity, i32 width = 1, i32 height = 1) {
        const ContentId id = registry.register_content(ContentKind::Warehouse, name);
        TileDefinition definition;
        definition.kind = ContentKind::Warehouse;
        definition.name = std::string(name);
        definition.capacity = capacity;
        definition.width = width;
        definition.height = height;
        definitions.add(std::move(definition));
        return id;
    }

    /// A 2x1 task block whose one step is a rate step: three stone a second over one second, and the
    /// condition has to hold for two - enough to see the task list after a build finishes.
    ContentId add_task_block(std::string_view name) {
        const ContentId id = registry.register_content(ContentKind::Structure, name);
        TileDefinition definition;
        definition.kind = ContentKind::Structure;
        definition.name = std::string(name);
        definition.tile_type = "task_block";
        definition.capacity = 100;
        definition.width = 2;
        definition.height = 1;
        TaskSpec feed;
        feed.name = "feed";
        feed.type = TaskType::Rate;
        feed.item = "stone";
        feed.rate = 3.0f;
        feed.window = 1.0f;
        feed.hold = 2.0f;
        definition.tasks = {feed};
        definitions.add(std::move(definition));
        return id;
    }
};

[[nodiscard]] PlacedContent at(ContentKind kind, std::string name, i32 tile_layer, i32 x, i32 y) {
    PlacedContent where;
    where.kind = kind;
    where.name = std::move(name);
    where.layer = tile_layer;
    where.anchor = GridPos{x, y};
    return where;
}

/// The event triggers the tests submit and the one record they write into. A trigger is a plain
/// function pointer, so the record it writes to is reached through this one pointer.
struct EventRecorder {
    MineLayer* layer = nullptr;
    Fixture* content = nullptr;
    std::vector<std::string> calls;
    bool system_still_on_cells = false;
    GridPos second{};
    EventTable* table = nullptr;
};

EventRecorder* recorder = nullptr;

void record_plain() {
    recorder->calls.emplace_back("plain");
}

void record_info(const std::string_view info, GridPos position) {
    recorder->calls.emplace_back(std::format("info:{}:{},{}", info, position.x, position.y));
    if (recorder->layer != nullptr) {
        const Tile* plot = recorder->layer->plot_at(1, position);
        recorder->system_still_on_cells = plot != nullptr && plot->is_sys_building();
    }
}

void record_late() {
    recorder->calls.emplace_back("late");
}

void record_submit(const std::string_view info, GridPos position) {
    recorder->calls.emplace_back(std::format("submit:{}:{},{}", info, position.x, position.y));
    if (recorder->table != nullptr) recorder->table->submit("later.event", &record_late);
}

void record_place(const std::string_view info, GridPos position) {
    recorder->calls.emplace_back(std::format("place:{}:{},{}", info, position.x, position.y));
    PlacedContent where;
    where.kind = ContentKind::Structure;
    where.name = "bench";
    where.layer = 1;
    where.anchor = recorder->second;
    (void)recorder->layer->place_sys_building(recorder->content->registry, recorder->content->definitions, where,
                                              1.0f);
}

} // namespace

T2D_TEST(a_placed_building_stands_as_a_sys_building_until_its_sweep_ends) {
    Fixture content;
    const ContentId bench = content.add_structure("bench", 3, 2);
    const ContentId store = content.add_warehouse("store", 40, 2, 1);
    MineLayer layer(0, LayerShape{8, 8, 2}, 42);
    LayerBuildReport report;

    // The footprint of the system building is the target's: a 3x2 thing is 3x2 while it is being built.
    Tile* building = layer.place_sys_building(content.registry, content.definitions,
                                              at(ContentKind::Structure, "bench", 1, 1, 1), 5.0f, &report);
    T2D_REQUIRE(building != nullptr);
    T2D_CHECK(report.clean());
    T2D_CHECK_EQ(report.placed, 1u);
    T2D_CHECK_EQ(report.cells, 6u);
    T2D_CHECK_EQ(report.ticking, 0u); // the system building itself does not run on a cadence
    T2D_CHECK(layer.plot_count() == 1u);
    T2D_CHECK(building->is_sys_building());
    T2D_CHECK(building->has_sys_building());
    T2D_CHECK(building->kind() == kSysBuildingKind);
    T2D_CHECK_EQ(building->id(), kSysBuildingContentId);
    T2D_CHECK_EQ(building->name(content.registry), std::string("sys_building"));
    T2D_CHECK_EQ(building->width(), 3);
    T2D_CHECK_EQ(building->height(), 2);
    T2D_CHECK((building->anchor() == GridPos{1, 1}));
    T2D_CHECK_EQ(building->layer(), 1);
    T2D_CHECK(layer.plot_at(1, GridPos{3, 2}) == building);
    T2D_CHECK(layer.top_plot_at(GridPos{3, 2}) == building);
    // The grid says what is actually standing there: the reserved system identity, not the target.
    const ContentRef cell = layer.ref_at(1, GridPos{3, 2});
    T2D_CHECK(cell.kind == kSysBuildingKind);
    T2D_CHECK_EQ(cell.id, kSysBuildingContentId);
    T2D_CHECK_FALSE(cell.stale);
    T2D_CHECK_EQ(layer.filled_cells(1), 6u);

    // Its build state: what it will become and how long it takes, and the target waiting beside it.
    SysBuilding view = building->sys_building();
    T2D_REQUIRE(view.valid());
    T2D_CHECK(view.target_kind() == ContentKind::Structure);
    T2D_CHECK_EQ(view.target_id(), bench);
    T2D_CHECK_EQ(view.elapsed(), 0.0f);
    T2D_CHECK_EQ(view.seconds(), 5.0f);
    T2D_CHECK_EQ(view.progress(), 0.0f);
    T2D_CHECK_FALSE(view.finished());
    const Tile* target = layer.build_target(*building);
    T2D_REQUIRE(target != nullptr);
    T2D_CHECK_FALSE(target->is_sys_building());
    T2D_CHECK(target->kind() == ContentKind::Structure);
    T2D_CHECK_EQ(target->id(), bench);
    T2D_CHECK_EQ(target->name(content.registry), std::string("bench"));
    T2D_CHECK_EQ(target->width(), 3);
    T2D_CHECK_EQ(target->height(), 2);
    T2D_CHECK(target->owner() == nullptr); // not on the map yet
    T2D_CHECK(layer.plot_at(1, GridPos{1, 1}) != target);
    T2D_CHECK(layer.build_target(*target) == nullptr); // a plain plot builds nothing

    // A warehouse being built has no container until it is done: the system building holds no items.
    Tile* warehouse = layer.place_sys_building(content.registry, content.definitions,
                                               at(ContentKind::Warehouse, "store", 1, 5, 5), 2.0f, &report);
    T2D_REQUIRE(warehouse != nullptr);
    T2D_CHECK(warehouse->is_sys_building());
    T2D_CHECK_FALSE(warehouse->has_container());
    T2D_CHECK_FALSE(warehouse->has_click());
    T2D_CHECK_FALSE(warehouse->has_drag());
    const Tile* warehouse_target = layer.build_target(*warehouse);
    T2D_REQUIRE(warehouse_target != nullptr);
    T2D_CHECK_EQ(warehouse_target->id(), store);
    T2D_CHECK(warehouse_target->has_container());
    T2D_CHECK(warehouse_target->has_click());
    T2D_CHECK(warehouse_target->has_drag());
    T2D_CHECK_EQ(warehouse_target->container().capacity(), 40u);

    // The map's own checks apply to the target's footprint, before anything stands there.
    std::string why;
    T2D_CHECK_FALSE(layer.can_place(content.definitions, at(ContentKind::Structure, "bench", 1, 2, 2), &why));
    T2D_CHECK(why.find("already there") != std::string::npos);
    LayerBuildReport refused;
    T2D_CHECK(layer.place_sys_building(content.registry, content.definitions,
                                       at(ContentKind::Structure, "bench", 1, 3, 1), 1.0f, &refused) == nullptr);
    T2D_CHECK(refused.errors.size() == 1u);
    T2D_CHECK(refused.errors.front().find("overlaps") != std::string::npos);
    T2D_CHECK_EQ(layer.plot_count(), 2u);
    T2D_CHECK_EQ(layer.filled_cells(1), 8u);

    // A build time that is not a finite, non-negative span is refused with the placement named.
    LayerBuildReport bad_time;
    T2D_CHECK(layer.place_sys_building(content.registry, content.definitions,
                                       at(ContentKind::Structure, "bench", 1, 0, 5), -1.0f, &bad_time) == nullptr);
    T2D_CHECK(bad_time.errors.size() == 1u);
    T2D_CHECK(bad_time.errors.front().find("cannot be negative") != std::string::npos);
    T2D_CHECK(layer.place_sys_building(content.registry, content.definitions,
                                       at(ContentKind::Structure, "bench", 1, 0, 5),
                                       std::numeric_limits<f32>::quiet_NaN(), &bad_time) == nullptr);
    T2D_CHECK(layer.place_sys_building(content.registry, content.definitions,
                                       at(ContentKind::Structure, "nothing", 1, 0, 5), 1.0f, &bad_time) == nullptr);
    T2D_CHECK(bad_time.errors.back().find("is registered") != std::string::npos);
    T2D_CHECK_EQ(layer.plot_count(), 2u);
}

T2D_TEST(a_sweep_finishes_into_the_target_in_the_same_place) {
    Fixture content;
    const ContentId stone = content.add_item("stone");
    const ContentId block = content.add_task_block("task_block");
    const ContentId dirt = content.add_floor("dirt");
    (void)dirt;
    MineLayer layer(0, LayerShape{8, 6, 3}, 11);
    LayerBuildReport report;
    const GridPos anchor{2, 2};
    Tile* building = layer.place_sys_building(content.registry, content.definitions,
                                              at(ContentKind::Structure, "task_block", 1, anchor.x, anchor.y),
                                              5.0f, &report);
    T2D_REQUIRE(building != nullptr);
    T2D_CHECK_EQ(layer.plot_count(), 1u);
    const bool mirrored = building->mirrored();
    const usize serial_before = 0;

    // Two seconds in: progress is the ratio, the system building is still what stands there, and the
    // layer did not tick a plot (a sweep is time passing, not a turn).
    T2D_CHECK_EQ(layer.tick(2.0f), 0u);
    T2D_CHECK_EQ(layer.clock_seconds(), 2.0f);
    T2D_CHECK(layer.plots()[0]->is_sys_building());
    T2D_CHECK_MSG(std::abs(layer.plots()[0]->sys_building().progress() - 0.4f) < 1e-4f, "progress: {}",
                  layer.plots()[0]->sys_building().progress());
    T2D_CHECK_EQ(layer.plots()[0]->sys_building().elapsed(), 2.0f);
    T2D_CHECK(layer.top_plot_at(GridPos{3, 2})->is_sys_building());

    // The rest of the sweep: the same serial, the same cells, now the target.
    T2D_CHECK_EQ(layer.tick(3.0f), 0u);
    T2D_CHECK_EQ(layer.plot_count(), 1u);
    Tile* finished = layer.plots()[serial_before].get();
    T2D_REQUIRE(finished != nullptr);
    T2D_CHECK_FALSE(finished->is_sys_building());
    T2D_CHECK_FALSE(finished->has_sys_building());
    T2D_CHECK(finished->kind() == ContentKind::Structure);
    T2D_CHECK_EQ(finished->id(), block);
    T2D_CHECK_EQ(finished->name(content.registry), std::string("task_block"));
    T2D_CHECK_EQ(finished->width(), 2);
    T2D_CHECK_EQ(finished->height(), 1);
    T2D_CHECK(finished->anchor() == anchor);
    T2D_CHECK_EQ(finished->layer(), 1);
    T2D_CHECK(layer.plot_at(1, GridPos{2, 2}) == finished);
    T2D_CHECK(layer.plot_at(1, GridPos{3, 2}) == finished);
    T2D_CHECK(layer.top_plot_at(GridPos{3, 2}) == finished);
    T2D_CHECK(layer.build_target(*finished) == nullptr);
    T2D_CHECK(finished->has_container());
    T2D_CHECK(finished->has_click());
    T2D_CHECK(finished->has_drag());
    T2D_CHECK(finished->has_task());
    T2D_CHECK(finished->task().complete() == false);
    T2D_CHECK_EQ(finished->mirrored(), mirrored);
    T2D_CHECK_EQ(layer.mirrored_count(), mirrored ? 1u : 0u);
    // The grid now names the target in both cells of the footprint.
    for (const GridPos cell : {GridPos{2, 2}, GridPos{3, 2}}) {
        const ContentRef ref = layer.ref_at(1, cell);
        T2D_CHECK(ref.kind == ContentKind::Structure);
        T2D_CHECK_EQ(ref.id, block);
        T2D_CHECK_FALSE(ref.stale);
    }
    T2D_CHECK_EQ(layer.filled_cells(1), 2u);
    T2D_CHECK_EQ(layer.ticking_count(), 0u);

    // It joined the task list: three stone satisfy the window (need 3), and the hold starts counting
    // on the next tick - which only happens for a plot the layer kept as a task plot.
    T2D_CHECK(finished->drag_receive(ContentKind::Item, stone, 3));
    T2D_CHECK_EQ(finished->task().current(), 0u);
    T2D_CHECK_EQ(finished->task().held(), 0.0f);
    T2D_CHECK_EQ(layer.tick(0.5f), 0u);
    T2D_CHECK_EQ(finished->task().held(), 0.5f);
    T2D_CHECK_EQ(finished->task().current(), 0u);
}

T2D_TEST(a_drill_starts_running_when_its_sweep_ends) {
    Fixture content;
    const ContentId ingot = content.add_item("ingot");
    const ContentId ore = content.add_ore("iron", 1.0f, "ingot");
    const ContentId rig = content.add_drill("rig", 1.0f);
    (void)ingot;
    MineLayer layer(0, LayerShape{6, 6, 3}, 7);
    T2D_REQUIRE(layer.place(content.registry, content.definitions, at(ContentKind::Ore, "iron", 0, 2, 2)) !=
                nullptr);

    LayerBuildReport report;
    Tile* building = layer.place_sys_building(content.registry, content.definitions,
                                              at(ContentKind::Drill, "rig", 1, 2, 2), 3.0f, &report);
    T2D_REQUIRE(building != nullptr);
    T2D_CHECK(building->is_sys_building());
    // The drill is already configured - it knows its ore, its period and what it drops - it just is not
    // running yet and is not in the tick list.
    T2D_CHECK_EQ(layer.plot_count(), 2u);
    T2D_CHECK_EQ(layer.ticking_count(), 0u);
    const Tile* target = layer.build_target(*building);
    T2D_REQUIRE(target != nullptr);
    T2D_CHECK(target->is_drill());
    T2D_CHECK(target->ready());
    T2D_CHECK_EQ(target->job().ore_id, ore);
    T2D_CHECK_EQ(target->job().period_seconds, 1.0f);

    // While it is being built it does not tick and produces nothing.
    T2D_CHECK_EQ(layer.tick(2.0f), 0u);
    T2D_CHECK_EQ(layer.ticking_count(), 0u);
    T2D_CHECK_EQ(layer.entity_count(), 0u);
    T2D_CHECK_EQ(layer.plot_at(1, GridPos{2, 2})->produced(), 0u);

    // The sweep ends: the drill is on the map, in the tick list, and starts producing on its cadence.
    T2D_CHECK_EQ(layer.tick(1.0f), 0u); // the finishing tick does not also run the drill
    T2D_CHECK_EQ(layer.ticking_count(), 1u);
    Tile* rig_plot = layer.plot_at(1, GridPos{2, 2});
    T2D_REQUIRE(rig_plot != nullptr);
    T2D_CHECK_FALSE(rig_plot->is_sys_building());
    T2D_CHECK(rig_plot->is_drill());
    T2D_CHECK_EQ(rig_plot->id(), rig);
    T2D_CHECK_EQ(layer.entity_count(), 0u);
    T2D_CHECK_EQ(layer.tick(1.0f), 1u);
    T2D_CHECK_EQ(rig_plot->produced(), 1u);
    T2D_CHECK_EQ(layer.entity_count(), 1u);
    T2D_CHECK_EQ(rig_plot->job().drop_id, ingot);
}

T2D_TEST(the_completed_event_fires_before_the_target_replaces_the_system_building) {
    Fixture content;
    content.add_structure("bench", 2, 1);
    MineLayer layer(0, LayerShape{8, 6, 2}, 3);
    EventRecorder log;
    log.layer = &layer;
    log.content = &content;
    recorder = &log;

    layer.events().submit(kBuildCompletedEvent, &record_plain);
    layer.events().submit(kBuildCompletedEvent, &record_info);
    // Two triggers from the test and the layer's own internal listener (docs/GAME_DESIGN.md 1.60).
    T2D_CHECK_EQ(layer.events().trigger_count(kBuildCompletedEvent), 3u);

    LayerBuildReport report;
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          at(ContentKind::Structure, "bench", 1, 2, 1), 1.0f, &report) != nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);

    // Both triggers ran, in submission order, with the target's content name and the anchor cell.
    T2D_REQUIRE(log.calls.size() == 2u);
    T2D_CHECK_EQ(log.calls[0], std::string("plain"));
    T2D_CHECK_EQ(log.calls[1], std::string("info:bench:2,1"));
    // The event fires **before** the swap: a trigger still sees the system building on the cells...
    T2D_CHECK(log.system_still_on_cells);
    // ...and by the time the tick returns, the target has taken its place, both cells of its 2x1
    // footprint answering for it.
    const Tile* plot = layer.plot_at(1, GridPos{2, 1});
    T2D_REQUIRE(plot != nullptr);
    T2D_CHECK(layer.plot_at(1, GridPos{3, 1}) == plot);
    T2D_CHECK_FALSE(plot->is_sys_building());
    T2D_CHECK_EQ(plot->name(content.registry), std::string("bench"));
    recorder = nullptr;
}

T2D_TEST(a_trigger_submitted_during_completion_runs_on_the_next_fire) {
    Fixture content;
    content.add_structure("bench", 1, 1);
    MineLayer layer(0, LayerShape{8, 6, 2}, 3);
    EventRecorder log;
    log.layer = &layer;
    log.content = &content;
    log.table = &layer.events();
    recorder = &log;

    layer.events().submit(kBuildCompletedEvent, &record_plain);
    layer.events().submit(kBuildCompletedEvent, &record_submit);
    LayerBuildReport report;
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          at(ContentKind::Structure, "bench", 1, 1, 1), 1.0f, &report) != nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    // "later.event" was submitted while the completion fire was walking its list: it did not run then.
    T2D_REQUIRE(log.calls.size() == 2u);
    T2D_CHECK_EQ(log.calls[0], std::string("plain"));
    T2D_CHECK_EQ(log.calls[1], std::string("submit:bench:1,1"));
    T2D_CHECK_EQ(layer.events().trigger_count("later.event"), 1u);
    T2D_CHECK_EQ(layer.events().fire("later.event", "", GridPos{0, 0}), 1u);
    T2D_REQUIRE(log.calls.size() == 3u);
    T2D_CHECK_EQ(log.calls[2], std::string("late"));
    recorder = nullptr;
}

T2D_TEST(a_trigger_that_places_another_building_waits_for_the_next_tick) {
    Fixture content;
    content.add_structure("bench", 1, 1);
    MineLayer layer(0, LayerShape{8, 6, 2}, 3);
    EventRecorder log;
    log.layer = &layer;
    log.content = &content;
    log.second = GridPos{5, 1};
    recorder = &log;
    layer.events().submit(kBuildCompletedEvent, &record_place);
    LayerBuildReport report;
    T2D_REQUIRE(layer.place_sys_building(content.registry, content.definitions,
                                          at(ContentKind::Structure, "bench", 1, 1, 1), 1.0f, &report) != nullptr);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    T2D_REQUIRE(log.calls.size() == 1u);
    T2D_CHECK_EQ(log.calls[0], std::string("place:bench:1,1"));
    // The trigger placed a second system building on the same tick; the walk was over a copy, so it
    // has not been given this frame's time yet - it is still a system building at zero seconds.
    T2D_CHECK_EQ(layer.plot_count(), 2u);
    const Tile* second = layer.plot_at(1, GridPos{5, 1});
    T2D_REQUIRE(second != nullptr);
    T2D_CHECK(second->is_sys_building());
    T2D_CHECK_EQ(second->sys_building().elapsed(), 0.0f);
    T2D_CHECK_EQ(second->sys_building().seconds(), 1.0f);
    // The next tick finishes it; the trigger fires again (and places a third at the same cell, which
    // overlaps - not this test's subject).
    T2D_CHECK_EQ(layer.tick(1.0f), 0u);
    const Tile* done = layer.plot_at(1, GridPos{5, 1});
    T2D_REQUIRE(done != nullptr);
    T2D_CHECK_FALSE(done->is_sys_building());
    T2D_CHECK_EQ(done->name(content.registry), std::string("bench"));
    recorder = nullptr;
}

T2D_TEST(a_zero_second_build_is_finished_at_once) {
    Fixture content;
    content.add_structure("bench", 2, 1);
    MineLayer layer(0, LayerShape{8, 6, 2}, 3);
    EventRecorder log;
    log.layer = &layer;
    log.content = &content;
    recorder = &log;
    layer.events().submit(kBuildCompletedEvent, &record_info);

    LayerBuildReport report;
    Tile* plot = layer.place_sys_building(content.registry, content.definitions,
                                          at(ContentKind::Structure, "bench", 1, 1, 1), 0.0f, &report);
    T2D_REQUIRE(plot != nullptr);
    // The caller is handed what is on the map: the target, not a system building.
    T2D_CHECK_FALSE(plot->is_sys_building());
    T2D_CHECK(plot->kind() == ContentKind::Structure);
    T2D_CHECK_EQ(plot->name(content.registry), std::string("bench"));
    T2D_CHECK_EQ(plot->width(), 2);
    T2D_CHECK_EQ(plot->height(), 1);
    T2D_CHECK(layer.build_target(*plot) == nullptr);
    T2D_CHECK_EQ(layer.plot_count(), 1u);
    T2D_CHECK_EQ(layer.tick(1.0f), 0u); // nothing left to build
    // The completion event fired once, with the target's name and anchor, while the system building
    // was still there (the trigger read it on the cells).
    T2D_REQUIRE(log.calls.size() == 1u);
    T2D_CHECK_EQ(log.calls[0], std::string("info:bench:1,1"));
    T2D_CHECK(log.system_still_on_cells);
    recorder = nullptr;
}

T2D_TEST(a_world_shares_its_event_table_with_the_layer_it_plays) {
    Fixture content;
    content.add_structure("bench", 1, 1);
    MineWorld world(5, LayerShape{6, 6, 2});
    world.set_generator(empty_layer_generator(LayerShape{6, 6, 2}));
    EventRecorder log;
    log.content = &content;
    recorder = &log;
    world.events().submit(kBuildCompletedEvent, &record_info);
    T2D_CHECK_EQ(world.events().trigger_count(kBuildCompletedEvent), 1u);

    (void)world.enter(0, content.registry, content.definitions);
    log.layer = &world.layer();
    // The layer fires on the world's table: one table, whichever side submits or checks it. The world's
    // trigger and the layer's internal build listener are both on it.
    T2D_CHECK_EQ(world.layer().events().trigger_count(kBuildCompletedEvent), 2u);
    T2D_CHECK(&world.layer().events() == &world.events());

    LayerBuildReport report;
    T2D_REQUIRE(world.layer().place_sys_building(content.registry, content.definitions,
                                                  at(ContentKind::Structure, "bench", 1, 1, 1), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(world.tick(1.0f), 0u);
    T2D_REQUIRE(log.calls.size() == 1u);
    T2D_CHECK_EQ(log.calls[0], std::string("info:bench:1,1"));

    // A layer built on its own has its own table: the world's triggers do not hear it. Its own
    // internal build listener is the only trigger on that table.
    MineLayer own(0, LayerShape{6, 6, 2}, 9);
    T2D_CHECK_EQ(own.events().trigger_count(kBuildCompletedEvent), 1u);
    T2D_CHECK(&own.events() != &world.events());
    LayerBuildReport own_report;
    T2D_REQUIRE(own.place_sys_building(content.registry, content.definitions,
                                        at(ContentKind::Structure, "bench", 1, 1, 1), 1.0f, &own_report) != nullptr);
    T2D_CHECK_EQ(own.tick(1.0f), 0u);
    T2D_CHECK_EQ(log.calls.size(), 1u); // still only the world's fire
    recorder = nullptr;
}

T2D_TEST(installing_a_layer_hands_it_the_worlds_event_table) {
    Fixture content;
    content.add_structure("bench", 1, 1);
    MineWorld world(5, LayerShape{6, 6, 2});
    EventRecorder log;
    log.content = &content;
    recorder = &log;
    world.events().submit(kBuildCompletedEvent, &record_info);

    // A layer built somewhere else (a save, a tool) arrives with its own table and triggers.
    auto layer = std::make_unique<MineLayer>(0, LayerShape{6, 6, 2}, 9);
    layer->events().submit(kBuildCompletedEvent, &record_plain);
    T2D_CHECK_EQ(layer->events().trigger_count(kBuildCompletedEvent), 2u); // the test's and the layer's own
    LayerBuildReport report;
    T2D_REQUIRE(layer->place_sys_building(content.registry, content.definitions,
                                           at(ContentKind::Structure, "bench", 1, 1, 1), 1.0f, &report) != nullptr);
    world.install_layer(std::move(layer), report);
    log.layer = &world.layer();

    // Installed, it fires on the mine's table: the world's trigger hears it, the layer's own did not.
    // The layer's internal listener moved with it, so the world's table holds the world's trigger and
    // that listener.
    T2D_CHECK(&world.layer().events() == &world.events());
    T2D_CHECK_EQ(world.layer().events().trigger_count(kBuildCompletedEvent), 2u);
    T2D_CHECK_EQ(world.tick(1.0f), 0u);
    T2D_REQUIRE(log.calls.size() == 1u);
    T2D_CHECK_EQ(log.calls[0], std::string("info:bench:1,1"));
    recorder = nullptr;
}

T2D_TEST(a_world_that_switches_event_tables_takes_its_layer_with_it) {
    // The screen hands a mine the whole game's table after the world (and its layer) already exists;
    // the layer moves onto that table at once and everything the world does from then on fires there,
    // while the table it left keeps whatever was submitted to it (docs/GAME_DESIGN.md sections 1.57,
    // 1.58).
    Fixture content;
    content.add_structure("bench", 1, 1);
    MineWorld world(5, LayerShape{6, 6, 2});
    world.set_generator(empty_layer_generator(LayerShape{6, 6, 2}));
    EventRecorder log;
    log.content = &content;
    recorder = &log;

    // The world starts on a table of its own; a trigger submitted there hears the layer entered after.
    auto old_table = std::make_shared<EventTable>();
    old_table->submit(kBuildCompletedEvent, &record_plain);
    world.use_events(old_table);
    T2D_CHECK(&world.events() == old_table.get());
    (void)world.enter(0, content.registry, content.definitions);
    log.layer = &world.layer();
    T2D_CHECK(&world.layer().events() == old_table.get());

    LayerBuildReport report;
    T2D_REQUIRE(world.layer().place_sys_building(content.registry, content.definitions,
                                                  at(ContentKind::Structure, "bench", 1, 1, 1), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(world.tick(1.0f), 0u);
    T2D_REQUIRE(log.calls.size() == 1u);
    T2D_CHECK_EQ(log.calls[0], std::string("plain"));
    log.calls.clear();

    // The game's table: the world and the layer it is already playing both move to it, and the old
    // table's trigger is no longer called - it was not removed, it just is not played on any more.
    auto game_table = std::make_shared<EventTable>();
    log.table = game_table.get();
    game_table->submit(kBuildCompletedEvent, &record_submit);
    world.use_events(game_table);
    T2D_CHECK(&world.events() == game_table.get());
    T2D_CHECK(&world.layer().events() == game_table.get());
    T2D_CHECK_EQ(game_table->trigger_count(kBuildCompletedEvent), 2u); // the test's trigger + the layer's own
    T2D_CHECK_EQ(old_table->trigger_count(kBuildCompletedEvent), 1u);  // the layer's listener left with it

    T2D_REQUIRE(world.layer().place_sys_building(content.registry, content.definitions,
                                                  at(ContentKind::Structure, "bench", 1, 3, 3), 1.0f, &report) !=
                nullptr);
    T2D_CHECK_EQ(world.tick(1.0f), 0u);
    T2D_REQUIRE(log.calls.size() == 1u);
    T2D_CHECK_EQ(log.calls[0], std::string("submit:bench:3,3"));
    // A trigger submitted from inside the fire still runs on the next fire, on the shared table too.
    T2D_CHECK_EQ(game_table->trigger_count("later.event"), 1u);
    T2D_CHECK_EQ(game_table->fire("later.event", "", GridPos{0, 0}), 1u);
    T2D_CHECK_EQ(log.calls.back(), std::string("late"));
    T2D_CHECK(&world.layer().events() == game_table.get());

    // A null table gives the world a fresh one of its own, still shared with the layer it is playing.
    world.use_events(nullptr);
    T2D_CHECK(&world.events() != game_table.get());
    T2D_CHECK(&world.layer().events() == &world.events());
    T2D_CHECK_EQ(world.events().trigger_count(kBuildCompletedEvent), 1u); // the layer's own listener
    T2D_CHECK_EQ(game_table->trigger_count(kBuildCompletedEvent), 1u); // only the test's trigger is left
    recorder = nullptr;
}

T2D_TEST_MAIN

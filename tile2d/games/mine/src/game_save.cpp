#include <mine/game_save.h>

#include <mine/runtime/content/builtin.h>
#include <mine/runtime/component.h>
#include <mine/runtime/object_data.h>

#include <t2d/core/log.h>

#include <cmath>
#include <format>
#include <optional>
#include <utility>

namespace mine {

namespace {

using t2d::save::Reader;
using t2d::save::Writer;

/// Every chunk this game writes is at kGameSaveChunkVersion; a reader refuses anything else (a chunk
/// version is the game's, and this build does not know another one).
constexpr t2d::u32 kChunkVersion = kGameSaveChunkVersion;

/// Sanity limits on what one chunk may claim, so a corrupt save cannot ask for a huge table.
constexpr t2d::u32 kMaxPlots = 1u << 20;
constexpr t2d::u32 kMaxEntities = 1u << 20;
constexpr t2d::u32 kMaxBuilds = 1u << 16;
constexpr t2d::u32 kMaxSlots = 1u << 16;
constexpr t2d::u32 kMaxComponentRecords = 1u << 20;
constexpr t2d::u32 kMaxComponentBytes = 1u << 20;

/// One container slot as the PLOT chunk wrote it: content as the save's ids, plus the count.
struct SavedSlot {
    t2d::u8 kind = 0;
    t2d::u32 id = 0;
    t2d::u32 count = 0;
};

/// One plot as the PLOT chunk wrote it, before the layer is rebuilt out of it.
struct SavedPlot {
    t2d::u8 kind = 0;
    t2d::u32 id = 0;
    t2d::i32 layer = 0;
    t2d::i32 x = 0;
    t2d::i32 y = 0;
    t2d::i32 width = 1;
    t2d::i32 height = 1;
    bool mirrored = false;
    bool under_construction = false;
    bool ticking = false;
    t2d::f32 period = 0.0f;
    t2d::f32 since_last_update = 0.0f;
    bool drill = false;
    t2d::u32 produced = 0;
    bool has_container = false;
    std::vector<SavedSlot> slots;
};

/// One drop as the ENTT chunk wrote it.
struct SavedDrop {
    t2d::u8 kind = 0;
    t2d::u32 id = 0;
    t2d::f32 x = 0.0f;
    t2d::f32 y = 0.0f;
    t2d::u32 count = 1;
};

/// One sweep as the BUILD chunk wrote it: which plot (by its place in the save's order), and how far on.
struct SavedBuild {
    t2d::u32 plot = 0;
    t2d::f32 elapsed = 0.0f;
    t2d::f32 seconds = 0.0f;
};

/// The plot whose task chain a PLOT record is about: the plot itself when it carries one, or the target
/// of a system building that is still being built - a task block being put up has its task component on
/// the target waiting beside the layer (docs/SAVE.md, docs/GAME_DESIGN.md section 1.57).
[[nodiscard]] const types::Tile* task_owner(const MineLayer& layer, const types::Tile& plot) {
    if (plot.has_task()) return &plot;
    if (const types::Tile* target = layer.build_target(plot); target != nullptr && target->has_task()) {
        return target;
    }
    return nullptr;
}

[[nodiscard]] types::Tile* task_owner(MineLayer& layer, types::Tile& plot) {
    return const_cast<types::Tile*>(
        task_owner(static_cast<const MineLayer&>(layer), static_cast<const types::Tile&>(plot)));
}

/// The plot whose tutorial state a TUTS record is about: the plot itself when it carries a tutorial
/// chain, or the target of a system building that is still being built - a task block being put up has
/// its tutorial program and state on the target waiting beside the layer (docs/SAVE.md).
[[nodiscard]] const types::Tile* tutorial_owner(const MineLayer& layer, const types::Tile& plot) {
    if (plot.has_tutorial_program() && plot.has_tutorial()) return &plot;
    if (const types::Tile* target = layer.build_target(plot);
        target != nullptr && target->has_tutorial_program() && target->has_tutorial()) {
        return target;
    }
    return nullptr;
}

[[nodiscard]] types::Tile* tutorial_owner(MineLayer& layer, types::Tile& plot) {
    return const_cast<types::Tile*>(
        tutorial_owner(static_cast<const MineLayer&>(layer), static_cast<const types::Tile&>(plot)));
}

/// The place_block rule a saved plot came from. A map's tutorial sub-object lives in the layer rules,
/// not in a PLOT record, so a load matches on the tile layer, the cell, the kind and the content name
/// (docs/SAVE.md, docs/GAME_DESIGN.md section 1.59).
[[nodiscard]] const BlockRule* block_rule_for(const LayerRule* rule, i32 layer, GridPos at, ContentKind kind,
                                              std::string_view content) {
    if (rule == nullptr) return nullptr;
    for (const BlockRule& block : rule->blocks) {
        if (block.layer == layer && block.at.x == at.x && block.at.y == at.y && block.kind == kind &&
            block.content == content) {
            return &block;
        }
    }
    return nullptr;
}

/// One dump_position variable as the TUTS chunk writes it (version 2): the name, the kind (only a
/// position today) and the cell.
struct SavedTutorialVariable {
    std::string name;
    t2d::u8 kind = 0;
    t2d::i32 x = 0;
    t2d::i32 y = 0;
};

/// One custom-component state record, as the CMPT chunk writes it.
struct SavedComponent {
    t2d::u32 plot = 0;
    t2d::u64 type_id = 0;
    t2d::u32 version = 0;
    t2d::u32 size = 0;
    std::vector<t2d::u8> bytes;
};

/// The chunk a loader must have, or null with the reason in \p report. A chunk at another version is
/// refused too: a version is the game's statement that the bytes mean something else.
[[nodiscard]] const t2d::save::Chunk* required_chunk(const t2d::save::File& file, t2d::u32 id,
                                                     std::string_view name, GameLoadReport* report) {
    const t2d::save::Chunk* chunk = file.find(id);
    const auto fail = [report](std::string message) {
        if (report != nullptr) {
            report->ok = false;
            report->error = std::move(message);
        }
    };
    if (chunk == nullptr) {
        fail(std::format("the save has no {} chunk", name));
        return nullptr;
    }
    if (chunk->version != kChunkVersion) {
        fail(std::format("the {} chunk is at version {}, and this build reads version {}", name,
                         chunk->version, kChunkVersion));
        return nullptr;
    }
    return chunk;
}

} // namespace

t2d::save::File make_game_save(const MineWorld& world, const SessionConfig& session,
                               const BuildingUnlocks& unlocks, const ResearchState& research,
                               f32 world_seconds, t2d::Vec2 camera_center, f32 camera_zoom,
                               const ContentRegistry& registry) {
    t2d::save::File file;
    file.game = std::string(kGameSaveName);
    file.game_version = kGameSaveVersion;
    const MineLayer* layer = world.has_layer() ? &world.layer() : nullptr;

    // META: the session, both shapes and seeds, the layer's identity, the clock and the view.
    Writer meta;
    meta.write_u8(static_cast<t2d::u8>(session.mode));
    meta.write_u8(static_cast<t2d::u8>(session.role));
    meta.write_u32(session.seed);
    meta.write_u16(session.port);
    meta.write_string(session.connect_address);
    meta.write_u64(world.seed());
    meta.write_u32(world.shape().width);
    meta.write_u32(world.shape().height);
    meta.write_i32(world.shape().tile_layers);
    meta.write_i32(layer != nullptr ? layer->index() : -1);
    meta.write_u32(layer != nullptr ? layer->shape().width : 0u);
    meta.write_u32(layer != nullptr ? layer->shape().height : 0u);
    meta.write_i32(layer != nullptr ? layer->shape().tile_layers : 0);
    meta.write_u64(layer != nullptr ? layer->seed() : 0u);
    meta.write_f32(world_seconds);
    meta.write_f32(camera_center.x);
    meta.write_f32(camera_center.y);
    meta.write_f32(camera_zoom);
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kMeta, kChunkVersion, meta.finish()});

    // CONT: the table the ids in this save belong to, so a load can translate them by name.
    const ContentTable table = ContentTable::from_registry(registry);
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kContent, kChunkVersion, table.serialize()});

    // UNLK: which buildings this save has unlocked.
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kUnlocks, kChunkVersion, unlocks.serialize()});

    // RSCH: which research nodes this mine has studied (docs/GAME_DESIGN.md section 1.50).
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kResearch, kChunkVersion, research.serialize()});

    // PLOT: every plot, in the order it was placed - which is the order a load has to place it in again.
    Writer plots;
    plots.write_u32(layer != nullptr ? static_cast<t2d::u32>(layer->plots().size()) : 0u);
    if (layer != nullptr) {
        for (const std::unique_ptr<types::Tile>& plot : layer->plots()) {
            // A system building is written as the target it will become, with under_construction set:
            // the record is the shape a save had before system buildings existed, so a build that only
            // knows the old format reads it as a plot going up and a BUIL record (docs/SAVE.md). Its
            // cells, anchor, footprint and mirroring are the target's too.
            const types::Tile* target = layer->build_target(*plot);
            const types::Tile& state = target != nullptr ? *target : *plot;
            const bool under_construction = target != nullptr;
            plots.write_u8(static_cast<t2d::u8>(state.kind()));
            plots.write_u32(state.id());
            plots.write_i32(plot->layer());
            plots.write_i32(plot->anchor().x);
            plots.write_i32(plot->anchor().y);
            plots.write_i32(plot->width());
            plots.write_i32(plot->height());
            plots.write_bool(plot->mirrored());
            plots.write_bool(under_construction);
            const bool ticking = state.is_ticking();
            plots.write_bool(ticking);
            if (ticking) {
                plots.write_f32(state.period_seconds());
                plots.write_f32(state.since_last_update());
            }
            const bool drill = state.is_drill();
            plots.write_bool(drill);
            if (drill) plots.write_u32(static_cast<t2d::u32>(state.produced()));
            const types::Container container = state.container();
            const std::vector<types::ContainerSlot> slots = container.slots();
            plots.write_bool(state.has_container());
            if (state.has_container()) {
                plots.write_u32(static_cast<t2d::u32>(slots.size()));
                for (const types::ContainerSlot& slot : slots) {
                    plots.write_u8(static_cast<t2d::u8>(slot.kind));
                    plots.write_u32(slot.id);
                    plots.write_u32(static_cast<t2d::u32>(slot.count));
                }
            }
        }
    }
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kPlots, kChunkVersion, plots.finish()});

    // TASK: how far each task block's chain has got, and the live state its rate steps measure - the held
    // seconds and the current window's deliveries (docs/GAME_DESIGN.md sections 1.52-1.55). Optional: a
    // save with no task block writes no chunk, and a save written before tasks existed has none.
    if (layer != nullptr) {
        Writer task_states;
        t2d::u32 task_plots = 0;
        for (const std::unique_ptr<types::Tile>& plot : layer->plots()) {
            if (task_owner(*layer, *plot) != nullptr) ++task_plots;
        }
        if (task_plots > 0) {
            // The window is written as **remaining** seconds, not the time each delivery happened: a
            // load's layer clock starts at 0, so a remaining life stays exactly as long as it was
            // without the save having to carry a clock at all (docs/SAVE.md).
            const t2d::f32 now = layer->clock_seconds();
            task_states.write_u32(task_plots);
            for (t2d::usize index = 0; index < layer->plots().size(); ++index) {
                const types::Tile& plot = *layer->plots()[index];
                // A task block being built carries its task chain on the target waiting beside the
                // layer: the record is keyed by the plot's index and holds the owner's state
                // (docs/SAVE.md).
                const types::Tile* owner = task_owner(*layer, plot);
                if (owner == nullptr) continue;
                task_states.write_u32(static_cast<t2d::u32>(index));
                const types::Task task = owner->task();
                const t2d::u32 current = static_cast<t2d::u32>(task.current());
                task_states.write_u32(current);
                // The current step's stable id: a load finds the step again by it after the content's
                // tasks were reordered or new ones were added before it (docs/SAVE.md). A completed chain
                // (or a definition with no task at that index) writes an empty id, which a load reads as
                // "keep the saved count clamped to the chain".
                std::string current_id;
                if (const types::TileDefinition* definition = owner->definition();
                    definition != nullptr && static_cast<t2d::usize>(current) < definition->tasks.size()) {
                    current_id = types::task_id(definition->tasks[static_cast<t2d::usize>(current)]);
                }
                task_states.write_string(current_id);
                // The built-in task data is read here the same way PLOT reads the other built-in
                // component fields: TASK is the task component's other half (docs/SAVE.md).
                const auto* task_data = static_cast<const runtime::content::TaskData*>(
                    owner->object()->instance(runtime::content::kTaskComponent));
                t2d::f32 window = 0.0f;
                if (const std::optional<types::TaskStepView> step = task.step(current);
                    step.has_value() && step->type == types::TaskType::Rate) {
                    window = step->window;
                }
                const t2d::f32 held = task_data != nullptr ? task_data->held : 0.0f;
                // Only a rate step's window is worth keeping; a deliver step's progress is the
                // container, which PLOT already holds.
                t2d::u32 entries = 0;
                if (task_data != nullptr && window > 0.0f) {
                    for (t2d::u32 slot = 0; slot < task_data->entries; ++slot) {
                        if (window - (now - task_data->recent[slot].at) > 0.0f) ++entries;
                    }
                }
                task_states.write_f32(held);
                task_states.write_u32(entries);
                for (t2d::u32 slot = 0; task_data != nullptr && slot < task_data->entries; ++slot) {
                    const t2d::f32 remaining = window - (now - task_data->recent[slot].at);
                    if (remaining <= 0.0f) continue; // already slid out of the window
                    task_states.write_f32(remaining);
                    task_states.write_u32(task_data->recent[slot].amount);
                }
            }
            file.chunks.push_back(
                t2d::save::Chunk{game_save_chunk::kTasks, kTasksChunkVersion, task_states.finish()});
        }
    }

    // TUTS: how far each tutorial block's tutorial chain has got, and the live state that is not
    // derivable from the content - the latched detector bits, the judge countdown, each leaf's held
    // seconds and the dump_position variables (docs/GAME_DESIGN.md sections 1.59 and 1.60, docs/SAVE.md).
    // Optional: no tutorial block, no chunk.
    if (layer != nullptr) {
        Writer tutorial_states;
        t2d::u32 tutorial_plots = 0;
        for (const std::unique_ptr<types::Tile>& plot : layer->plots()) {
            const types::Tile* owner = tutorial_owner(*layer, *plot);
            if (owner == nullptr || !owner->has_tutorial_program()) continue;
            if (owner->tutorial().count() == 0) continue;
            ++tutorial_plots;
        }
        if (tutorial_plots > 0) {
            tutorial_states.write_u32(tutorial_plots);
            for (t2d::usize index = 0; index < layer->plots().size(); ++index) {
                const types::Tile* owner = tutorial_owner(*layer, *layer->plots()[index]);
                if (owner == nullptr || !owner->has_tutorial_program()) continue;
                const types::Tutorial tutorial = owner->tutorial();
                const types::TutorialProgram* program = owner->tutorial_program();
                if (tutorial.count() == 0) continue;
                const t2d::usize steps = program->steps.size();
                const t2d::usize current = tutorial.current();
                tutorial_states.write_u32(static_cast<t2d::u32>(index));
                tutorial_states.write_u32(static_cast<t2d::u32>(current));
                // The current tutorial's stable id: empty when every tutorial is done (there is no
                // current one to find again after the content changed).
                tutorial_states.write_string(current < steps ? std::string_view(program->steps[current].id)
                                                             : std::string_view{});
                tutorial_states.write_u32(static_cast<t2d::u32>(tutorial.latched()));
                tutorial_states.write_u8(tutorial.judging() ? 1u : 0u);
                tutorial_states.write_f32(tutorial.judge_elapsed());
                const t2d::usize elapsed_count =
                    current < steps ? program->steps[current].leaves.size() : 0u;
                tutorial_states.write_u32(static_cast<t2d::u32>(elapsed_count));
                for (t2d::usize leaf = 0; leaf < elapsed_count; ++leaf) {
                    tutorial_states.write_f32(tutorial.elapsed(leaf));
                }
                // TUTS version 2: the block's dump_position variables that hold a value, in slot order.
                // They belong to the block, so a finished chain writes them too; a slot that was never
                // set (kTutorialValueNone) is not written.
                t2d::u32 variable_count = 0;
                for (t2d::usize slot = 0; slot < tutorial.variable_count(); ++slot) {
                    if (tutorial.variable(slot).kind != runtime::content::kTutorialValueNone) ++variable_count;
                }
                tutorial_states.write_u32(variable_count);
                for (t2d::usize slot = 0; slot < tutorial.variable_count(); ++slot) {
                    const runtime::content::TutorialValue value = tutorial.variable(slot);
                    if (value.kind == runtime::content::kTutorialValueNone) continue;
                    tutorial_states.write_string(tutorial.variable_name(slot));
                    tutorial_states.write_u8(static_cast<t2d::u8>(value.kind));
                    tutorial_states.write_i32(value.x);
                    tutorial_states.write_i32(value.y);
                }
            }
            file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kTutorials, kTutorialsChunkVersion,
                                                  tutorial_states.finish()});
        }
    }

    // CMPT: custom component state, keyed by the plot's place in PLOT. The built-in fields already in
    // PLOT are never written here; a component without a save callback, or with nothing to say, is
    // skipped. The chunk is omitted entirely when there is no state at all, so old saves and saves of
    // pure built-in content stay byte-for-byte what they were.
    std::vector<SavedComponent> component_records;
    if (layer != nullptr) {
        const std::vector<std::unique_ptr<types::Tile>>& plots_in_layer = layer->plots();
        for (t2d::usize plot_index = 0; plot_index < plots_in_layer.size(); ++plot_index) {
            const types::Tile& plot = *plots_in_layer[plot_index];
            // A system building's custom components live on the target it will become, so both objects
            // are walked under the plot's index: a working plot and the plot that will replace it are
            // one record to the rest of the save (docs/SAVE.md).
            const auto collect = [&](const types::Tile& source) {
                const runtime::ObjectData* object = source.object();
                if (object == nullptr) return;
                for (const runtime::Archetype::ComponentLayout& layout : object->archetype().components()) {
                    const runtime::ComponentType* type = layout.type;
                    if (type == nullptr || runtime::content::is_builtin_component(type->type_id())) continue;
                    if (!type->has_save()) continue;
                    const void* data = source.instance(type->type_id());
                    if (data == nullptr) continue;
                    const void* shared = source.shared(type->type_id());
                    const t2d::u32 size = type->save_instance(shared, data, nullptr, 0);
                    if (size == 0) continue;
                    if (size > kMaxComponentBytes) {
                        T2D_WARN("save: plot {} component {} needs {} bytes, over the save limit; skipped",
                                 plot_index, type->type_id(), size);
                        continue;
                    }
                    SavedComponent record;
                    record.plot = static_cast<t2d::u32>(plot_index);
                    record.type_id = type->type_id();
                    record.version = type->version();
                    record.size = size;
                    record.bytes.resize(size);
                    if (type->save_instance(shared, data, record.bytes.data(), size) != size) {
                        T2D_WARN("save: plot {} component {} refused to write its state; skipped", plot_index,
                                 type->type_id());
                        continue;
                    }
                    component_records.push_back(std::move(record));
                }
            };
            collect(plot);
            if (const types::Tile* target = layer->build_target(plot); target != nullptr) collect(*target);
        }
    }
    if (!component_records.empty()) {
        Writer components;
        components.write_u32(static_cast<t2d::u32>(component_records.size()));
        for (const SavedComponent& record : component_records) {
            components.write_u32(record.plot);
            components.write_u64(record.type_id);
            components.write_u32(record.version);
            components.write_u32(record.size);
            components.write_bytes(ConstSpan<const t2d::u8>(record.bytes.data(), record.bytes.size()));
        }
        file.chunks.push_back(
            t2d::save::Chunk{game_save_chunk::kComponents, kChunkVersion, components.finish()});
    }

    // ENTT: the drops lying on the layer. Two passes, because a payload says how many records follow it.
    std::vector<const types::Drop*> drops;
    if (layer != nullptr) {
        for (const std::unique_ptr<types::Entity>& entity : layer->entities()) {
            // A drop that is gone but not yet swept up is not on the layer any more: a save is what is.
            if (!entity->alive()) continue;
            if (const auto* drop = dynamic_cast<const types::Drop*>(entity.get()); drop != nullptr) {
                drops.push_back(drop);
            }
        }
    }
    Writer entities;
    entities.write_u32(static_cast<t2d::u32>(drops.size()));
    for (const types::Drop* drop : drops) {
        entities.write_u8(static_cast<t2d::u8>(drop->kind()));
        entities.write_u32(drop->id());
        entities.write_f32(drop->position().x);
        entities.write_f32(drop->position().y);
        entities.write_u32(static_cast<t2d::u32>(drop->count()));
    }
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kEntities, kChunkVersion, entities.finish()});

    // BUILD: the sweeps in progress, by the plot's place in the PLOT list - every system building, with
    // the seconds it had run and the seconds it takes. The bytes are the format a build without system
    // buildings wrote (docs/SAVE.md).
    std::vector<SavedBuild> records;
    if (layer != nullptr) {
        const std::vector<std::unique_ptr<types::Tile>>& placed = layer->plots();
        for (t2d::usize index = 0; index < placed.size(); ++index) {
            if (!placed[index]->is_sys_building()) continue;
            const types::SysBuilding building = placed[index]->sys_building();
            records.push_back(SavedBuild{static_cast<t2d::u32>(index), building.elapsed(), building.seconds()});
        }
    }
    Writer build_payload;
    build_payload.write_u32(static_cast<t2d::u32>(records.size()));
    for (const SavedBuild& record : records) {
        build_payload.write_u32(record.plot);
        build_payload.write_f32(record.elapsed);
        build_payload.write_f32(record.seconds);
    }
    file.chunks.push_back(t2d::save::Chunk{game_save_chunk::kBuilds, kChunkVersion, build_payload.finish()});

    return file;
}

std::optional<GameSaveData> load_game_save(const t2d::save::File& file, const ContentRegistry& registry,
                                           const ContentDefinitions& definitions, GameLoadReport* report,
                                           const LayerRules* layers) {
    if (report != nullptr) {
        report->ok = false;
        report->error.clear();
        report->warnings.clear();
        report->plots = 0;
        report->entities = 0;
    }
    const auto refuse = [report](std::string message) -> std::optional<GameSaveData> {
        if (report != nullptr) {
            report->ok = false;
            report->error = std::move(message);
        }
        return std::nullopt;
    };
    // --- the container and its chunks ---------------------------------------------------------------
    if (file.game != kGameSaveName) {
        return refuse(std::format("this is not a mine save: it says game '{}'", file.game));
    }
    if (file.game_version != kGameSaveVersion) {
        return refuse(std::format("the save is mine version {}, and this build reads version {}",
                                  file.game_version, kGameSaveVersion));
    }
    const t2d::save::Chunk* meta_chunk = required_chunk(file, game_save_chunk::kMeta, "META", report);
    const t2d::save::Chunk* content_chunk = required_chunk(file, game_save_chunk::kContent, "CONT", report);
    const t2d::save::Chunk* unlocks_chunk = required_chunk(file, game_save_chunk::kUnlocks, "UNLK", report);
    const t2d::save::Chunk* plots_chunk = required_chunk(file, game_save_chunk::kPlots, "PLOT", report);
    const t2d::save::Chunk* entities_chunk = required_chunk(file, game_save_chunk::kEntities, "ENTT", report);
    const t2d::save::Chunk* builds_chunk = required_chunk(file, game_save_chunk::kBuilds, "BUIL", report);
    if (meta_chunk == nullptr || content_chunk == nullptr || unlocks_chunk == nullptr ||
        plots_chunk == nullptr || entities_chunk == nullptr || builds_chunk == nullptr) {
        return std::nullopt;
    }

    // --- META: the session, the shapes and seeds, the clock and the view ----------------------------
    SessionConfig session;
    t2d::u64 world_seed = 0;
    LayerShape world_shape{};
    t2d::i32 layer_index = 0;
    LayerShape layer_shape{};
    t2d::u64 layer_seed = 0;
    t2d::f32 world_seconds = 0.0f;
    t2d::Vec2 camera_center{};
    t2d::f32 camera_zoom = 1.0f;
    {
        Reader reader(meta_chunk->payload);
        t2d::u8 mode = 0;
        t2d::u8 role = 0;
        if (!reader.read_u8(mode) || !reader.read_u8(role) || !reader.read_u32(session.seed) ||
            !reader.read_u16(session.port) || !reader.read_string(session.connect_address) ||
            !reader.read_u64(world_seed) || !reader.read_u32(world_shape.width) ||
            !reader.read_u32(world_shape.height) || !reader.read_i32(world_shape.tile_layers) ||
            !reader.read_i32(layer_index) || !reader.read_u32(layer_shape.width) ||
            !reader.read_u32(layer_shape.height) || !reader.read_i32(layer_shape.tile_layers) ||
            !reader.read_u64(layer_seed) || !reader.read_f32(world_seconds) ||
            !reader.read_f32(camera_center.x) || !reader.read_f32(camera_center.y) ||
            !reader.read_f32(camera_zoom)) {
            return refuse(std::format("the META chunk cannot be read: {}", reader.error()));
        }
        if (!reader.empty()) return refuse("the META chunk has bytes after its fields");
        if (mode > static_cast<t2d::u8>(Mode::Sandbox)) {
            return refuse("the META chunk names a mode this build does not know");
        }
        if (role > static_cast<t2d::u8>(Role::Join)) {
            return refuse("the META chunk names a role this build does not know");
        }
        session.mode = static_cast<Mode>(mode);
        session.role = static_cast<Role>(role);
    }
    if (layer_index < 0) return refuse("the save has no layer in it");
    if (layer_shape.width == 0 || layer_shape.height == 0 || layer_shape.tile_layers <= 0) {
        return refuse("the layer shape in the save is empty");
    }

    // --- CONT: the content table, and the translation by name --------------------------------------
    ContentTable table;
    if (!ContentTable::deserialize(ConstSpan<const t2d::u8>(content_chunk->payload), table)) {
        return refuse("the content table in the save cannot be read");
    }
    const ContentRemap remap = ContentRemap::build(table, registry);
    if (!remap.complete()) {
        std::string names;
        for (const std::string& name : remap.missing()) {
            if (!names.empty()) names += ", ";
            names += name;
            if (names.size() > 160u) {
                names += ", ...";
                break;
            }
        }
        return refuse(std::format("the save names {} content entries this build does not have: {}",
                                  remap.missing().size(), names));
    }

    // --- PLOT: every plot, read first and placed later in the saved order --------------------------
    std::vector<SavedPlot> saved_plots;
    {
        Reader reader(plots_chunk->payload);
        t2d::u32 count = 0;
        if (!reader.read_u32(count)) {
            return refuse(std::format("the PLOT chunk cannot be read: {}", reader.error()));
        }
        if (count > kMaxPlots) return refuse("the PLOT chunk claims more plots than a save may have");
        saved_plots.reserve(count);
        for (t2d::u32 index = 0; index < count; ++index) {
            SavedPlot plot;
            if (!reader.read_u8(plot.kind) || !reader.read_u32(plot.id) || !reader.read_i32(plot.layer) ||
                !reader.read_i32(plot.x) || !reader.read_i32(plot.y) || !reader.read_i32(plot.width) ||
                !reader.read_i32(plot.height) || !reader.read_bool(plot.mirrored) ||
                !reader.read_bool(plot.under_construction) || !reader.read_bool(plot.ticking)) {
                return refuse(std::format("a plot record cannot be read: {}", reader.error()));
            }
            if (static_cast<t2d::usize>(plot.kind) >= kContentKindCount) {
                return refuse("a plot record names a content kind this build does not know");
            }
            if (plot.width < 1 || plot.height < 1) return refuse("a plot record has an empty footprint");
            if (plot.ticking) {
                if (!reader.read_f32(plot.period) || !reader.read_f32(plot.since_last_update)) {
                    return refuse(std::format("a plot record's cadence cannot be read: {}", reader.error()));
                }
            }
            if (!reader.read_bool(plot.drill)) {
                return refuse(std::format("a plot record cannot be read: {}", reader.error()));
            }
            if (plot.drill && !reader.read_u32(plot.produced)) {
                return refuse(std::format("a drill record cannot be read: {}", reader.error()));
            }
            if (!reader.read_bool(plot.has_container)) {
                return refuse(std::format("a plot record cannot be read: {}", reader.error()));
            }
            if (plot.has_container) {
                t2d::u32 slots = 0;
                if (!reader.read_u32(slots)) {
                    return refuse(std::format("a container record cannot be read: {}", reader.error()));
                }
                if (slots > kMaxSlots) {
                    return refuse("a container record claims more slots than a save may have");
                }
                plot.slots.reserve(slots);
                for (t2d::u32 slot_index = 0; slot_index < slots; ++slot_index) {
                    SavedSlot slot;
                    if (!reader.read_u8(slot.kind) || !reader.read_u32(slot.id) ||
                        !reader.read_u32(slot.count)) {
                        return refuse(std::format("a container slot cannot be read: {}", reader.error()));
                    }
                    if (static_cast<t2d::usize>(slot.kind) >= kContentKindCount) {
                        return refuse("a container slot names a content kind this build does not know");
                    }
                    if (slot.count == 0) return refuse("a container slot records nothing");
                    plot.slots.push_back(slot);
                }
            }
            saved_plots.push_back(std::move(plot));
        }
        if (!reader.empty()) return refuse("the PLOT chunk has bytes after its last record");
    }

    // --- ENTT: the drops lying on the layer --------------------------------------------------------
    std::vector<SavedDrop> saved_drops;
    {
        Reader reader(entities_chunk->payload);
        t2d::u32 count = 0;
        if (!reader.read_u32(count)) {
            return refuse(std::format("the ENTT chunk cannot be read: {}", reader.error()));
        }
        if (count > kMaxEntities) return refuse("the ENTT chunk claims more entities than a save may have");
        saved_drops.reserve(count);
        for (t2d::u32 index = 0; index < count; ++index) {
            SavedDrop drop;
            if (!reader.read_u8(drop.kind) || !reader.read_u32(drop.id) || !reader.read_f32(drop.x) ||
                !reader.read_f32(drop.y) || !reader.read_u32(drop.count)) {
                return refuse(std::format("an entity record cannot be read: {}", reader.error()));
            }
            if (static_cast<t2d::usize>(drop.kind) >= kContentKindCount) {
                return refuse("an entity record names a content kind this build does not know");
            }
            if (drop.count == 0) return refuse("an entity record carries nothing");
            saved_drops.push_back(drop);
        }
        if (!reader.empty()) return refuse("the ENTT chunk has bytes after its last record");
    }

    // --- BUIL: the sweeps in progress --------------------------------------------------------------
    std::vector<SavedBuild> saved_builds;
    {
        Reader reader(builds_chunk->payload);
        t2d::u32 count = 0;
        if (!reader.read_u32(count)) {
            return refuse(std::format("the BUIL chunk cannot be read: {}", reader.error()));
        }
        if (count > kMaxBuilds) return refuse("the BUIL chunk claims more builds than a save may have");
        saved_builds.reserve(count);
        for (t2d::u32 index = 0; index < count; ++index) {
            SavedBuild build;
            if (!reader.read_u32(build.plot) || !reader.read_f32(build.elapsed) ||
                !reader.read_f32(build.seconds)) {
                return refuse(std::format("a build record cannot be read: {}", reader.error()));
            }
            saved_builds.push_back(build);
        }
        if (!reader.empty()) return refuse("the BUIL chunk has bytes after its last record");
    }
    // The BUIL records and the PLOT list are one statement: each record names a plot that is being
    // built. Which plots those are is known before the layer is rebuilt, so the pairing is checked
    // here and then followed as each plot is moved back onto the map (docs/SAVE.md).
    std::vector<const SavedBuild*> build_for(saved_plots.size(), nullptr);
    for (const SavedBuild& saved : saved_builds) {
        if (static_cast<t2d::usize>(saved.plot) >= saved_plots.size()) {
            return refuse(std::format("the BUIL chunk names plot {}, and the save has {} plots", saved.plot,
                                      saved_plots.size()));
        }
        if (build_for[saved.plot] != nullptr) {
            return refuse(std::format("the BUIL chunk names plot {} twice", saved.plot));
        }
        build_for[saved.plot] = &saved;
    }

    // --- the layer, rebuilt in the saved order -----------------------------------------------------
    auto layer = std::make_unique<MineLayer>(layer_index, layer_shape, layer_seed);
    // The layer's rule in the content loaded right now: the map's tutorial sub-objects live there and
    // were never part of a PLOT record (docs/SAVE.md, docs/GAME_DESIGN.md section 1.59).
    const LayerRule* layer_rule =
        layers != nullptr ? layers->at(static_cast<t2d::usize>(layer_index)) : nullptr;
    LayerBuildReport build_report;
    for (std::size_t saved_index = 0; saved_index < saved_plots.size(); ++saved_index) {
        const SavedPlot& saved = saved_plots[saved_index];
        const auto kind = static_cast<ContentKind>(saved.kind);
        const ContentId current = remap.to_current(kind, saved.id);
        if (current == kNoContent) {
            return refuse(std::format("a plot names {} #{} that the save's content table cannot translate",
                                      content_kind_name(kind), saved.id));
        }
        const ContentEntry* entry = registry.find(kind, current);
        if (entry == nullptr) {
            return refuse(std::format("a plot names {} #{} that this build does not have",
                                      content_kind_name(kind), current));
        }
        PlacedContent where;
        where.kind = kind;
        where.name = entry->name;
        where.layer = saved.layer;
        where.anchor = GridPos{saved.x, saved.y};
        where.width = saved.width;
        where.height = saved.height;
        // The tutorial sub-object is the map's, not the plot record's: hang the chain on the placement
        // again before it is built, so a task block being built carries it on its target too and the TUTS
        // chunk below has a program to restore into (docs/SAVE.md, docs/GAME_DESIGN.md section 1.59).
        if (const BlockRule* block =
                block_rule_for(layer_rule, where.layer, where.anchor, where.kind, where.name);
            block != nullptr && block->tutorial.has_value()) {
            where.tutorial = block->tutorial;
        }
        const SavedBuild* build = build_for[saved_index];
        types::Tile* plot = nullptr;
        // Where the saved built-in state (ticking, drill, container) goes: a plot placed directly owns
        // it, a system building's target does (docs/SAVE.md).
        types::Tile* state = nullptr;
        if (build != nullptr) {
            // A plot with a BUIL record is a system building that is being built: the record says the
            // target is under construction, and the sweep it is at. The target comes back beside the
            // layer and the swap happens when the sweep ends, exactly as it would have in play.
            if (!saved.under_construction) {
                return refuse(std::format("the BUIL chunk names plot {}, and that plot is not under construction",
                                          build->plot));
            }
            if (!std::isfinite(build->seconds) || !(build->seconds > 0.0f) ||
                !std::isfinite(build->elapsed) || !(build->elapsed >= 0.0f) ||
                !(build->elapsed < build->seconds)) {
                return refuse(std::format("plot {} is under construction, and its build cannot be restored ({}s "
                                          "of {}s is not a sweep in progress)",
                                          build->plot, build->elapsed, build->seconds));
            }
            plot = layer->place_sys_building(registry, definitions, where, build->seconds, &build_report);
            if (plot == nullptr) {
                const std::string why = build_report.errors.empty() ? std::string("the layer refused it")
                                                                    : build_report.errors.back();
                return refuse(std::format("plot '{}' at {},{} could not be placed again: {}", where.name,
                                          saved.x, saved.y, why));
            }
            plot->set_mirrored(saved.mirrored);
            plot->sys_building().set_elapsed(build->elapsed);
            state = layer->build_target(*plot);
            if (state == nullptr) {
                return refuse(std::format("plot '{}' at {},{} lost its build target", where.name, saved.x,
                                          saved.y));
            }
            state->set_mirrored(saved.mirrored);
        } else {
            if (saved.under_construction) {
                return refuse(std::format("plot {} is under construction, and the save has no build for it",
                                          saved_index));
            }
            // Placed through the layer, not built by hand: the placement rules (footprint on the map, the
            // tile layer, a drill that has ore under it) are the same on load as they were the first time.
            plot = layer->place(registry, definitions, where, &build_report);
            if (plot == nullptr) {
                const std::string why = build_report.errors.empty() ? std::string("the layer refused it")
                                                                    : build_report.errors.back();
                return refuse(std::format("plot '{}' at {},{} could not be placed again: {}", where.name,
                                          saved.x, saved.y, why));
            }
            plot->set_mirrored(saved.mirrored);
            state = plot;
        }
        if (saved.has_container) {
            if (!state->has_container()) {
                return refuse(std::format("plot '{}' held things, and this build gives it no container",
                                          where.name));
            }
            types::Container container = state->container();
            for (const SavedSlot& slot : saved.slots) {
                const auto slot_kind = static_cast<ContentKind>(slot.kind);
                const ContentId slot_id = remap.to_current(slot_kind, slot.id);
                if (slot_id == kNoContent) {
                    return refuse(std::format("a slot of plot '{}' names content the save cannot translate",
                                              where.name));
                }
                if (container.add(slot_kind, slot_id, slot.count) != slot.count) {
                    return refuse(std::format("plot '{}' cannot hold the items it was saved with",
                                              where.name));
                }
            }
        }
        if (saved.ticking) {
            if (!state->is_ticking()) {
                return refuse(std::format("plot '{}' was ticking, and this build made it scenery",
                                          where.name));
            }
            state->set_period_seconds(saved.period);
            state->set_since_last_update(saved.since_last_update);
        } else if (state->is_ticking()) {
            return refuse(std::format("plot '{}' was not ticking, and this build made it an entity plot",
                                      where.name));
        }
        if (saved.drill) {
            if (!state->is_drill()) {
                return refuse(std::format("plot '{}' was mining, and this build made it something else",
                                          where.name));
            }
            state->set_produced(saved.produced);
        } else if (state->is_drill()) {
            return refuse(std::format("plot '{}' was not mining, and this build made it a drill",
                                      where.name));
        }
    }

    // The mirrored flag is a running count: the plots were placed one by one above, so it is recounted
    // here rather than trusted to have been kept.
    layer->recount_mirrored();

    // --- TASK: how far each task block's chain had got ---------------------------------------------
    // Optional: an old save (or one with no task block) has none, and every plot starts at 0
    // (docs/GAME_DESIGN.md section 1.52). A chunk that is there must name task plots, one record each; a
    // count past the chain this build gives the content is clamped, with a warning - the designer changed
    // the tasks, which is not a reason to lose the whole mine.
    if (const t2d::save::Chunk* task_chunk = file.find(game_save_chunk::kTasks); task_chunk != nullptr) {
        // Version 1 is the old shape (plot index + completed count); version 2 adds the live rate state
        // - held seconds and the window's deliveries as remaining seconds plus amount; version 3 adds the
        // current step's stable id. All are read; a save written against version 1 comes back with no
        // hold and an empty window, which is what it meant then (docs/SAVE.md, docs/GAME_DESIGN.md
        // section 1.55).
        if (task_chunk->version != 1 && task_chunk->version != 2 &&
            task_chunk->version != kTasksChunkVersion) {
            return refuse(std::format("the TASK chunk is at version {}, and this build reads versions 1, 2 and {}",
                                      task_chunk->version, kTasksChunkVersion));
        }
        const bool live_state = task_chunk->version >= 2;
        const bool has_task_id = task_chunk->version >= 3;
        Reader reader(task_chunk->payload);
        t2d::u32 count = 0;
        if (!reader.read_u32(count)) {
            return refuse(std::format("the TASK chunk cannot be read: {}", reader.error()));
        }
        if (count > kMaxPlots) return refuse("the TASK chunk claims more records than a save may have");
        std::vector<bool> seen(layer->plots().size(), false);
        for (t2d::u32 index = 0; index < count; ++index) {
            t2d::u32 plot_index = 0;
            t2d::u32 completed = 0;
            if (!reader.read_u32(plot_index) || !reader.read_u32(completed)) {
                return refuse(std::format("a TASK record cannot be read: {}", reader.error()));
            }
            // Version 3 names the current step: the id it was saved under, empty when the chain was
            // complete. A longer string than a task id may be is not something this game wrote.
            std::string current_id;
            if (has_task_id && !reader.read_string(current_id, types::kMaxTaskIdBytes)) {
                return refuse(std::format("a TASK record cannot be read: {}", reader.error()));
            }
            t2d::f32 held = 0.0f;
            t2d::u32 entries = 0;
            if (live_state && (!reader.read_f32(held) || !reader.read_u32(entries))) {
                return refuse(std::format("a TASK record cannot be read: {}", reader.error()));
            }
            if (static_cast<t2d::usize>(plot_index) >= layer->plots().size()) {
                return refuse(std::format("the TASK chunk names plot {}, and the save has {} plots", plot_index,
                                          layer->plots().size()));
            }
            if (seen[plot_index]) {
                return refuse(std::format("the TASK chunk names plot {} twice", plot_index));
            }
            seen[plot_index] = true;
            // The state belongs to the plot that owns the task chain: a task block being built keeps its
            // chain on the target, which the record is about (docs/SAVE.md).
            types::Tile* plot = task_owner(*layer, *layer->plots()[plot_index].get());
            if (plot == nullptr) {
                return refuse(
                    std::format("the TASK chunk names plot {}, and that plot has no tasks", plot_index));
            }
            if (live_state) {
                if (!std::isfinite(held) || held < 0.0f) {
                    return refuse(std::format("the TASK record for plot {} says {} second(s) of hold, and a "
                                              "hold is a finite time that cannot be negative",
                                              plot_index, held));
                }
                if (entries > runtime::content::kMaxTaskWindowEntries) {
                    return refuse(std::format("the TASK record for plot {} holds {} deliveries, and a window "
                                              "holds at most {}",
                                              plot_index, entries,
                                              runtime::content::kMaxTaskWindowEntries));
                }
            }
            // The window's records are read now and placed on the clock below, once the step they
            // belong to is known: a saved entry says how much life it had left, and that life does not
            // depend on the layer clock the save was written at.
            std::vector<std::pair<t2d::f32, t2d::u32>> window_entries;
            window_entries.reserve(entries);
            for (t2d::u32 slot = 0; slot < entries; ++slot) {
                t2d::f32 remaining = 0.0f;
                t2d::u32 amount = 0;
                if (!reader.read_f32(remaining) || !reader.read_u32(amount)) {
                    return refuse(std::format("a TASK window record cannot be read: {}", reader.error()));
                }
                if (!std::isfinite(remaining) || remaining <= 0.0f) {
                    return refuse(std::format("the TASK window of plot {} says {} second(s) remain, and a "
                                              "delivery has to have a finite time left",
                                              plot_index, remaining));
                }
                if (amount == 0) {
                    return refuse(
                        std::format("the TASK window of plot {} records a delivery of 0 items", plot_index));
                }
                window_entries.emplace_back(remaining, amount);
            }
            const t2d::usize total = plot->task().count();
            // A version 3 save names the current step by its stable id, so reordering the content's
            // tasks or adding steps before it does not resume the player on the wrong step. A save
            // with no id (v1/v2, or a chain that was already complete) keeps its completed count,
            // clamped to the chain the content has now, with the warning that always said so.
            if (has_task_id && !current_id.empty()) {
                const types::TileDefinition* definition = plot->definition();
                t2d::usize found = total;
                if (definition != nullptr) {
                    for (t2d::usize step = 0; step < definition->tasks.size(); ++step) {
                        if (types::task_id(definition->tasks[step]) == current_id) {
                            found = step;
                            break;
                        }
                    }
                }
                if (found < total) {
                    completed = static_cast<t2d::u32>(found);
                } else {
                    completed = static_cast<t2d::u32>(completed) > total
                                    ? static_cast<t2d::u32>(total)
                                    : completed;
                    if (report != nullptr) {
                        report->warnings.push_back(std::format(
                            "the task '{}' this save names is not in the content any more; resuming at step {}",
                            current_id, completed));
                    }
                }
            } else if (static_cast<t2d::usize>(completed) > total) {
                if (report != nullptr) {
                    report->warnings.push_back(std::format(
                        "plot '{}' at {},{} says {} task(s) are done, and this build gives it {}; the count "
                        "is clamped",
                        plot->name(registry), plot->anchor().x, plot->anchor().y, completed, total));
                }
                completed = static_cast<t2d::u32>(total);
            }
            if (!plot->set_task_completed(completed)) {
                return refuse(std::format("plot {} has no task component to restore", plot_index));
            }
            // The live state after the clamped count: a save that had just reached the hold's end must
            // settle into the completed step below, consuming its items as it would have in play.
            auto* task_data = static_cast<runtime::content::TaskData*>(
                plot->object()->instance(runtime::content::kTaskComponent));
            if (task_data == nullptr) {
                return refuse(std::format("plot {} has no task component to restore", plot_index));
            }
            // The window drops an entry once it is a whole window old (at <= now - window). On a clock
            // that starts at 0, a delivery that had "remaining" seconds left therefore sits at
            // remaining - window: from now 0 it survives exactly that long. (Putting it at -remaining
            // would place it a whole window too early and lose it on the first ticks.)
            t2d::f32 window_seconds = 0.0f;
            if (const std::optional<types::TaskStepView> step = plot->task().step(plot->task().current());
                step.has_value()) {
                window_seconds = step->window;
            }
            if (entries > 0 && window_seconds <= 0.0f) {
                return refuse(std::format("the TASK record for plot {} has a delivery window, and its "
                                          "current step is not a rate step",
                                          plot_index));
            }
            task_data->held = held;
            task_data->entries = entries;
            for (t2d::u32 slot = 0; slot < entries; ++slot) {
                task_data->recent[slot] =
                    runtime::content::TaskDelivery{window_entries[slot].first - window_seconds,
                                                   window_entries[slot].second};
            }
        }
        if (!reader.empty()) return refuse("the TASK chunk has bytes after its last record");
    }

    // With the containers and the counts back, settle each task chain once - the plot's own, or the
    // target of a task block that is still being built - so a load and a live play agree about the box.
    for (const std::unique_ptr<types::Tile>& plot : layer->plots()) {
        if (types::Tile* owner = task_owner(*layer, *plot); owner != nullptr) (void)owner->run_tasks();
    }

    // --- TUTS: how far each tutorial block's tutorial chain had got ---------------------------------
    // Optional: a save with no tutorial block has none, and a save written before tutorials existed
    // starts every tutorial at 0 (docs/GAME_DESIGN.md section 1.59, docs/SAVE.md). The program itself is
    // not in the save: it was matched from the layer rules when the plots were placed, so a record is
    // restored into the program the content has now, found by the tutorial's stable id.
    if (const t2d::save::Chunk* tutorial_chunk = file.find(game_save_chunk::kTutorials);
        tutorial_chunk != nullptr) {
        if (tutorial_chunk->version != 1u && tutorial_chunk->version != kTutorialsChunkVersion) {
            return refuse(std::format("the TUTS chunk is at version {}, and this build reads versions 1 and {}",
                                      tutorial_chunk->version, kTutorialsChunkVersion));
        }
        Reader reader(tutorial_chunk->payload);
        t2d::u32 count = 0;
        if (!reader.read_u32(count)) {
            return refuse(std::format("the TUTS chunk cannot be read: {}", reader.error()));
        }
        if (static_cast<t2d::usize>(count) > layer->plots().size()) {
            return refuse(std::format("the TUTS chunk claims {} records, and the save has {} plots", count,
                                      layer->plots().size()));
        }
        std::vector<bool> seen(layer->plots().size(), false);
        for (t2d::u32 record = 0; record < count; ++record) {
            t2d::u32 plot_index = 0;
            t2d::u32 current = 0;
            std::string tutorial_id;
            t2d::u32 latched = 0;
            t2d::u8 judging = 0;
            t2d::f32 judge_elapsed = 0.0f;
            t2d::u32 elapsed_count = 0;
            if (!reader.read_u32(plot_index) || !reader.read_u32(current) ||
                !reader.read_string(tutorial_id, runtime::content::kMaxTutorialIdBytes) ||
                !reader.read_u32(latched) || !reader.read_u8(judging) || !reader.read_f32(judge_elapsed) ||
                !reader.read_u32(elapsed_count)) {
                return refuse(std::format("a TUTS record cannot be read: {}", reader.error()));
            }
            if (elapsed_count > runtime::content::kMaxTutorialLeaves) {
                return refuse(std::format("the TUTS record for plot {} holds {} elapsed times, and a "
                                          "tutorial has at most {} leaves",
                                          plot_index, elapsed_count, runtime::content::kMaxTutorialLeaves));
            }
            std::vector<t2d::f32> elapsed;
            elapsed.reserve(elapsed_count);
            for (t2d::u32 leaf = 0; leaf < elapsed_count; ++leaf) {
                t2d::f32 seconds = 0.0f;
                if (!reader.read_f32(seconds)) {
                    return refuse(std::format("a TUTS record cannot be read: {}", reader.error()));
                }
                elapsed.push_back(seconds);
            }
            // Version 2 adds the block's dump_position variables: count, then name / kind / x / y per
            // set variable. A version 1 record has none.
            std::vector<SavedTutorialVariable> variables;
            if (tutorial_chunk->version >= 2u) {
                t2d::u32 variable_count = 0;
                if (!reader.read_u32(variable_count)) {
                    return refuse(std::format("a TUTS record cannot be read: {}", reader.error()));
                }
                if (variable_count > runtime::content::kMaxTutorialVariables) {
                    return refuse(std::format(
                        "the TUTS record for plot {} holds {} variables, and a tutorial block has at most {}",
                        plot_index, variable_count, runtime::content::kMaxTutorialVariables));
                }
                variables.reserve(variable_count);
                for (t2d::u32 variable_index = 0; variable_index < variable_count; ++variable_index) {
                    SavedTutorialVariable variable;
                    if (!reader.read_string(variable.name, runtime::content::kMaxTutorialVariableNameBytes) ||
                        !reader.read_u8(variable.kind) || !reader.read_i32(variable.x) ||
                        !reader.read_i32(variable.y)) {
                        return refuse(std::format("a TUTS record cannot be read: {}", reader.error()));
                    }
                    variables.push_back(std::move(variable));
                }
            }
            if (static_cast<t2d::usize>(plot_index) >= layer->plots().size()) {
                return refuse(std::format("the TUTS chunk names plot {}, and the save has {} plots", plot_index,
                                          layer->plots().size()));
            }
            if (seen[plot_index]) {
                return refuse(std::format("the TUTS chunk names plot {} twice", plot_index));
            }
            seen[plot_index] = true;
            if (judging > 1u) {
                return refuse(std::format("the TUTS record for plot {} says judging is {}, and it is 0 or 1",
                                          plot_index, static_cast<unsigned>(judging)));
            }
            if (!std::isfinite(judge_elapsed) || judge_elapsed < 0.0f) {
                return refuse(std::format("the TUTS record for plot {} says {} second(s) of judge time, and a "
                                          "judge time is a finite time that cannot be negative",
                                          plot_index, judge_elapsed));
            }
            for (const t2d::f32 seconds : elapsed) {
                if (!std::isfinite(seconds) || seconds < 0.0f) {
                    return refuse(std::format("the TUTS record for plot {} says {} second(s) of elapsed time, "
                                              "and an elapsed time is finite and cannot be negative",
                                              plot_index, seconds));
                }
            }
            for (t2d::usize variable_index = 0; variable_index < variables.size(); ++variable_index) {
                const SavedTutorialVariable& variable = variables[variable_index];
                if (!types::tutorial_variable_name_valid(variable.name)) {
                    return refuse(std::format(
                        "the TUTS record for plot {} names variable '{}', and a variable name is 1..{} "
                        "characters of ASCII letters, digits or '_', starting with a letter or '_'",
                        plot_index, variable.name, runtime::content::kMaxTutorialVariableNameBytes));
                }
                if (variable.kind != runtime::content::kTutorialValuePosition) {
                    return refuse(std::format(
                        "the TUTS record for plot {} says variable '{}' has kind {}, and this build reads "
                        "kind {} (position)",
                        plot_index, variable.name, static_cast<unsigned>(variable.kind),
                        static_cast<unsigned>(runtime::content::kTutorialValuePosition)));
                }
                for (t2d::usize earlier = 0; earlier < variable_index; ++earlier) {
                    if (variables[earlier].name == variable.name) {
                        return refuse(std::format("the TUTS record for plot {} names variable '{}' twice",
                                                  plot_index, variable.name));
                    }
                }
            }
            types::Tile* owner = tutorial_owner(*layer, *layer->plots()[plot_index].get());
            if (owner == nullptr || !owner->has_tutorial_program() || owner->tutorial().count() == 0) {
                if (report != nullptr) {
                    report->warnings.push_back(std::format(
                        "the TUTS record for plot {} names a plot that no longer carries a tutorial; skipped",
                        plot_index));
                }
                continue;
            }
            const types::TutorialProgram* program = owner->tutorial_program();
            const t2d::usize total = program->steps.size();
            t2d::u32 resolved = current < total ? current : static_cast<t2d::u32>(total);
            bool by_id = false;
            if (!tutorial_id.empty()) {
                for (t2d::usize step = 0; step < total; ++step) {
                    if (program->steps[step].id == tutorial_id) {
                        resolved = static_cast<t2d::u32>(step);
                        by_id = true;
                        break;
                    }
                }
                if (!by_id && report != nullptr) {
                    report->warnings.push_back(std::format(
                        "the tutorial '{}' this save names is no longer defined; resuming at step {}",
                        tutorial_id, resolved));
                }
            }
            if (current > total && !by_id && report != nullptr) {
                report->warnings.push_back(std::format(
                    "the TUTS record for plot {} says {} tutorial(s) are done, and this build gives it {}; "
                    "the count is clamped",
                    plot_index, current, total));
            }
            types::Tutorial tutorial = owner->tutorial();
            if (resolved >= total) {
                // Every tutorial is done: the chain is complete, whatever progress the record carried.
                tutorial.restore(static_cast<t2d::u32>(total), 0, false, 0.0f, {});
            } else if (by_id) {
                const t2d::usize leaves = program->steps[resolved].leaves.size();
                if (elapsed.size() == leaves) {
                    // The tutorial found by id has the same shape it was saved with: its own state comes
                    // back. A tutorial with no judge delay can never be judging, so that timer is dropped.
                    const bool has_judge = program->steps[resolved].judge > 0.0f;
                    tutorial.restore(resolved, latched, has_judge && judging != 0,
                                     has_judge ? judge_elapsed : 0.0f, elapsed);
                } else {
                    if (report != nullptr) {
                        report->warnings.push_back(std::format(
                            "the tutorial '{}' changed shape; its progress restarted", tutorial_id));
                    }
                    tutorial.restore(resolved, 0, false, 0.0f, {});
                }
            } else {
                // No id to find (the saved chain was complete but the content grew, or the id is gone):
                // resume at the resolved index with clean state (docs/SAVE.md).
                tutorial.restore(resolved, 0, false, 0.0f, {});
            }
            // The block's variables come back by name, independently of how the chain itself resolved:
            // a reordered chain keeps its variable, and a variable the content no longer declares is
            // dropped with a warning (docs/GAME_DESIGN.md section 1.60, docs/SAVE.md).
            for (const SavedTutorialVariable& variable : variables) {
                const std::optional<t2d::usize> slot = tutorial.find_variable(variable.name);
                if (!slot.has_value()) {
                    if (report != nullptr) {
                        report->warnings.push_back(std::format(
                            "the tutorial variable '{}' is no longer defined; dropped", variable.name));
                    }
                    continue;
                }
                tutorial.set_variable(*slot, runtime::content::TutorialValue{
                                                  runtime::content::kTutorialValuePosition, variable.x, variable.y});
            }
        }
        if (!reader.empty()) return refuse("the TUTS chunk has bytes after its last record");
    }

    // --- CMPT: custom component state, if this save has any -----------------------------------------
    // Applied only after every plot exists. A missing chunk is the old format (or pure built-in content)
    // and is fine. A record naming a built-in component is refused: PLOT owns those fields.
    if (const t2d::save::Chunk* component_chunk = file.find(game_save_chunk::kComponents);
        component_chunk != nullptr) {
        if (component_chunk->version != kChunkVersion) {
            return refuse(std::format("the CMPT chunk is at version {}, and this build reads version {}",
                                      component_chunk->version, kChunkVersion));
        }
        Reader reader(component_chunk->payload);
        t2d::u32 count = 0;
        if (!reader.read_u32(count)) {
            return refuse(std::format("the CMPT chunk cannot be read: {}", reader.error()));
        }
        if (count > kMaxComponentRecords) {
            return refuse("the CMPT chunk claims more component records than a save may have");
        }
        std::vector<std::pair<t2d::u32, t2d::u64>> seen;
        seen.reserve(count);
        for (t2d::u32 index = 0; index < count; ++index) {
            t2d::u32 plot_index = 0;
            t2d::u64 type_id = 0;
            t2d::u32 version = 0;
            t2d::u32 size = 0;
            if (!reader.read_u32(plot_index) || !reader.read_u64(type_id) || !reader.read_u32(version) ||
                !reader.read_u32(size)) {
                return refuse(std::format("a CMPT record cannot be read: {}", reader.error()));
            }
            if (plot_index >= layer->plots().size()) {
                return refuse(std::format("the CMPT chunk names plot {}, and the save has {} plots",
                                          plot_index, layer->plots().size()));
            }
            if (size == 0 || size > kMaxComponentBytes) {
                return refuse("a CMPT record has an unusable state size");
            }
            types::Tile* plot = layer->plots()[plot_index].get();
            // The component lives on the plot itself, or - for a system building - on the target it will
            // become: TASK and CMPT name the plot by index whatever the owner is (docs/SAVE.md).
            types::Tile* owner = plot;
            const runtime::ObjectData* object = owner->object();
            const runtime::ComponentType* type =
                object != nullptr ? object->archetype().type(type_id) : nullptr;
            if (type == nullptr && plot->is_sys_building()) {
                if (types::Tile* target = layer->build_target(*plot); target != nullptr) {
                    owner = target;
                    object = target->object();
                    type = object != nullptr ? object->archetype().type(type_id) : nullptr;
                }
            }
            if (type == nullptr) {
                return refuse(std::format("plot {} carries component type {}, which this build does not have",
                                          plot_index, type_id));
            }
            if (runtime::content::is_builtin_component(type_id)) {
                return refuse(std::format("the CMPT chunk names built-in component {}; PLOT owns that state",
                                          type_id));
            }
            if (type->version() != version) {
                return refuse(std::format("component type {} is version {}, and the save says {}", type_id,
                                          type->version(), version));
            }
            if (!type->has_load()) {
                return refuse(std::format("component type {} has no load callback in this build", type_id));
            }
            for (const auto& [saved_plot, saved_type] : seen) {
                if (saved_plot == plot_index && saved_type == type_id) {
                    return refuse(std::format("the CMPT chunk names plot {} component {} twice", plot_index,
                                              type_id));
                }
            }
            seen.emplace_back(plot_index, type_id);
            std::vector<t2d::u8> bytes;
            if (!reader.read_bytes(size, bytes)) {
                return refuse(std::format("a CMPT state record cannot be read: {}", reader.error()));
            }
            void* data = const_cast<void*>(owner->instance(type_id));
            if (data == nullptr) {
                return refuse(std::format("plot {} has no data for component {}", plot_index, type_id));
            }
            if (type->load_instance(owner->shared(type_id), data, bytes.data(), size) != size) {
                return refuse(
                    std::format("plot {} component {} refused its saved state", plot_index, type_id));
            }
        }
        if (!reader.empty()) return refuse("the CMPT chunk has bytes after its last record");
    }

    // --- UNLK: which buildings the save had unlocked -----------------------------------------------
    BuildingUnlocks unlocks;
    unlocks.reset(registry, definitions);
    if (!unlocks.apply_saved(ConstSpan<const t2d::u8>(unlocks_chunk->payload), remap)) {
        return refuse("the UNLK chunk cannot be read");
    }

    // --- RSCH: which research nodes the save had studied -------------------------------------------
    // The chunk is optional: a save written before the technology tree existed has none, and comes back
    // with nothing researched (docs/GAME_DESIGN.md section 1.50). A chunk that is there but cannot be
    // read refuses the load like every other one.
    ResearchState research;
    research.reset(registry, definitions);
    if (const t2d::save::Chunk* research_chunk = file.find(game_save_chunk::kResearch);
        research_chunk != nullptr) {
        if (research_chunk->version != kChunkVersion) {
            return refuse(std::format("the RSCH chunk is at version {}, and this build reads version {}",
                                      research_chunk->version, kChunkVersion));
        }
        if (!research.apply_saved(ConstSpan<const t2d::u8>(research_chunk->payload), remap)) {
            return refuse("the RSCH chunk cannot be read");
        }
    }

    // --- ENTT again: the drops, adopted rather than dropped in, so a pile keeps its order and place ---
    for (const SavedDrop& saved : saved_drops) {
        const auto kind = static_cast<ContentKind>(saved.kind);
        const ContentId current = remap.to_current(kind, saved.id);
        if (current == kNoContent) {
            return refuse(std::format("a drop names {} #{} that the save's content table cannot translate",
                                      content_kind_name(kind), saved.id));
        }
        layer->adopt(std::make_unique<types::Drop>(kind, current, t2d::Vec2{saved.x, saved.y},
                                                   static_cast<t2d::usize>(saved.count)));
    }

    // Every sweep was restored as its plot was rebuilt - the BUIL records were paired with the PLOT
    // records before the layer existed (docs/SAVE.md), so there is nothing left to apply here.

    auto world = std::make_unique<MineWorld>(world_seed, world_shape);
    world->install_layer(std::move(layer), std::move(build_report));

    GameSaveData data;
    data.session = session;
    data.world = std::move(world);
    data.unlocks = std::move(unlocks);
    data.research = std::move(research);
    data.world_seconds = world_seconds;
    data.camera_center = camera_center;
    data.camera_zoom = camera_zoom;
    data.plots = saved_plots.size();
    data.entities = saved_drops.size();
    if (report != nullptr) {
        report->ok = true;
        report->plots = data.plots;
        report->entities = data.entities;
    }
    return std::optional<GameSaveData>(std::move(data));
}

} // namespace mine

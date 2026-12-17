#include <mine/world.h>

#include <mine/registry.h>
#include <mine/runtime/content/content_ids.h>
#include <mine/types/sys_building.h>
#include <mine/types/tile_runtime.h>

#include <t2d/core/log.h>

#include <cmath>
#include <format>

namespace mine {
namespace {

/// Every registered content entry that occupies cells, in registration order: what the debug
/// generators lay out. Nothing is named here - the registry is what says which content exists.
[[nodiscard]] std::vector<PlacedContent> registered_plots(const ContentRegistry& registry, LayerShape shape) {
    std::vector<PlacedContent> entries;
    for (usize kind_index = 0; kind_index < kContentKindCount; ++kind_index) {
        const auto kind = static_cast<ContentKind>(kind_index);
        if (!types::kind_is_a_tile(kind)) continue;
        for (const ContentEntry& entry : registry.entries(kind)) {
            PlacedContent placed;
            placed.kind = entry.kind;
            placed.name = entry.name;
            // One entry per tile layer, in registration order, wrapping at the layer count: an
            // arbitrary but deterministic choice, made so a stack of kinds can be told apart on screen.
            placed.layer = shape.tile_layers > 0
                               ? static_cast<i32>(entries.size() % static_cast<usize>(shape.tile_layers))
                               : 0;
            entries.push_back(std::move(placed));
        }
    }
    return entries;
}

/// The ore a drill standing on \p rig_layer at \p cell would mine: the topmost plot that is ore on a
/// tile layer below it, or nullptr. Ore is on a layer under the drill because a plot occupies cells and
/// one cell holds one plot per tile layer - which is what tile layers are for (docs/GAME_DESIGN.md
/// sections 1.12, 1.26).
[[nodiscard]] const types::Tile* ore_under(const MineLayer& layer, i32 rig_layer, GridPos cell) {
    for (i32 tile_layer = rig_layer - 1; tile_layer >= 0; --tile_layer) {
        const types::Tile* plot = layer.plot_at(tile_layer, cell);
        if (plot != nullptr && plot->is_ore()) return plot;
    }
    return nullptr;
}

/// How a placement is named in a message: kind, name, the cells it covers and the tile layer.
[[nodiscard]] std::string describe(const PlacedContent& where, const t2d::TileRect& cells) {
    return std::format("{} '{}' at {},{} {}x{} on tile layer {}", content_kind_name(where.kind), where.name,
                       cells.x, cells.y, cells.width, cells.height, where.layer);
}

/// Attaches a placement's tutorial chain (a map's place_block tutorial:: sub-object) to the plot that
/// is to run it: the program is built once and the state starts at the first tutorial. A plot with no
/// tutorial component still stands - the chain is reported and dropped (docs/GAME_DESIGN.md section
/// 1.59).
void attach_tutorial(types::Tile& plot, const PlacedContent& where, i32 layer_index,
                     const t2d::TileRect& cells, const ContentRegistry& registry, LayerBuildReport* report) {
    if (!where.tutorial.has_value()) return;
    if (!plot.has_tutorial()) {
        if (report != nullptr) {
            report->refuse(std::format("layer {}: {} was given a tutorial, and it has no tutorial sub-object",
                                       layer_index, describe(where, cells)));
        }
        return;
    }
    // The registry resolves a container leaf's item name to its ContentId (a leaf whose item this
    // content does not register stays item_id 0 and can never look anything up).
    plot.set_tutorial_program(types::build_tutorial_program(*where.tutorial, &registry));
    if (plot.tutorial_program() != nullptr) plot.tutorial().restore(0, 0, false, 0.0f, {});
}

/// The layer's container probe for the tutorial system (docs/GAME_DESIGN.md section 1.61): the
/// topmost plot at (x, y) among the tile layers that carries a container says how many of item it
/// holds. A plot with no container does not hide one below it; when no container covers the cell,
/// or the cell is off the map, the answer is false.
bool tutorial_container_count(void* context, i32 x, i32 y, u32 item, u32* out_count) {
    if (out_count != nullptr) *out_count = 0;
    if (context == nullptr) return false;
    const MineLayer& layer = *static_cast<const MineLayer*>(context);
    const GridPos cell{x, y};
    if (!layer.inside(cell)) return false;
    for (i32 tile_layer = layer.layer_count() - 1; tile_layer >= 0; --tile_layer) {
        const types::Tile* plot = layer.plot_at(tile_layer, cell);
        if (plot == nullptr || !plot->has_container()) continue;
        const usize stock = plot->container().count_of(ContentKind::Item, item);
        if (out_count != nullptr) {
            *out_count = stock > static_cast<usize>(0xFFFFFFFFu) ? 0xFFFFFFFFu : static_cast<u32>(stock);
        }
        return true;
    }
    return false;
}

/// The cells a placement covers: the size it names itself when it names one, and the footprint its
/// content definition declares otherwise. place() and can_place() both go through here, so what a caller
/// is told before placing and what placing then does cannot disagree (world.h, types/tile_definition.h).
struct Footprint {
    i32 width = 1;
    i32 height = 1;
};

[[nodiscard]] Footprint footprint_of(const PlacedContent& where, const types::TileDefinition* definition) {
    Footprint footprint;
    footprint.width = where.width > 0 ? where.width : (definition != nullptr ? definition->width : 1);
    footprint.height = where.height > 0 ? where.height : (definition != nullptr ? definition->height : 1);
    return footprint;
}

/// What the checks a placement makes before a plot exists produce: the definition its entry gave (or
/// null when a mod registered the content without a file), its footprint, the cells it covers and the
/// id the registry handed out. place() and place_sys_building() both ask through here, so a plot put
/// down directly and a system building that will become it cannot disagree about what fits where.
struct AcceptedPlacement {
    const types::TileDefinition* definition = nullptr;
    Footprint footprint{};
    t2d::TileRect cells{};
    ContentId id = kNoContent;
};

[[nodiscard]] std::optional<AcceptedPlacement> accept_placement(const MineLayer& layer,
                                                                const ContentRegistry& registry,
                                                                const ContentDefinitions& definitions,
                                                                const PlacedContent& where,
                                                                LayerBuildReport* report) {
    const auto refuse = [&](std::string message) -> std::optional<AcceptedPlacement> {
        if (report != nullptr) report->refuse(std::move(message));
        return std::nullopt;
    };
    if (!types::kind_is_a_tile(where.kind)) {
        return refuse(std::format("layer {}: a {} is not something that occupies cells", layer.index(),
                                  content_kind_name(where.kind)));
    }
    const types::TileDefinition* definition = definitions.find_tile(where.kind, where.name);
    // The footprint the placement asked for, or the one its entry declares when it did not say: what
    // every check, the grid write and the report are about (world.h, types/tile_definition.h).
    const Footprint footprint = footprint_of(where, definition);
    const t2d::TileRect cells = types::footprint(where.anchor, footprint.width, footprint.height);
    if (where.layer < 0 || where.layer >= layer.layer_count()) {
        return refuse(std::format("layer {}: {} names tile layer {}, and this layer has {}", layer.index(),
                                  describe(where, cells), where.layer, layer.layer_count()));
    }
    if (cells.x < 0 || cells.y < 0 || cells.right() > static_cast<i32>(layer.width()) ||
        cells.bottom() > static_cast<i32>(layer.height())) {
        return refuse(std::format("layer {}: {} does not fit a {}x{} map", layer.index(), describe(where, cells),
                                  layer.width(), layer.height()));
    }
    const ContentId id = registry.find(where.kind, where.name);
    if (id == kNoContent) {
        return refuse(std::format("layer {}: no {} named '{}' is registered", layer.index(),
                                  content_kind_name(where.kind), where.name));
    }
    return AcceptedPlacement{definition, footprint, cells, id};
}

/// A drill took its turn: the Drill table accounts for the span and says how many drops it threw. The
/// angle comes from the drill's own dice (updated once per drop by the table), so two layers built from
/// the same data throw into the same places and a drill's turns never move the layer's own stream.
void mine_drill(MineLayer& layer, types::Tile& drill, f32 elapsed_seconds) {
    const usize produced = drill.drill_tick(elapsed_seconds);
    if (produced == 0) return;
    const runtime::content::DrillJob job = drill.job();
    if (job.drop_id == runtime::content::kNoContentId) return;
    constexpr f32 kTau = 6.283185307179586f;
    constexpr u64 kUnit = 1ull << 24u;
    // The table advanced the drill's stream once per drop while it counted them; the final state is the
    // one to continue from. Each drop gets its own angle, exactly as if it had been thrown alone.
    u64 rng = drill.drill_rng();
    for (usize index = 0; index < produced; ++index) {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        const f32 angle = static_cast<f32>((rng >> 40u) & (kUnit - 1u)) / static_cast<f32>(kUnit) * kTau;
        const t2d::Vec2 where{
            t2d::clamp(static_cast<f32>(drill.anchor().x) + 0.5f + std::cos(angle), 0.0f,
                       static_cast<f32>(layer.width())),
            t2d::clamp(static_cast<f32>(drill.anchor().y) + 0.5f + std::sin(angle), 0.0f,
                       static_cast<f32>(layer.height())),
        };
        (void)layer.drop(ContentKind::Item, job.drop_id, where);
    }
}

} // namespace

u64 layer_seed(u64 world_seed, i32 index) {
    // The world's seed mixed with the layer index, then finalised the way splitmix64 does: a mine whose
    // layers differed by one has to give streams that are not related to each other.
    u64 mixed = world_seed ^ (0x9E3779B97F4A7C15ull * (static_cast<u64>(static_cast<u32>(index)) + 1u));
    mixed += 0x9E3779B97F4A7C15ull;
    mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ull;
    mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
    return mixed ^ (mixed >> 31);
}

LayerGenerator empty_layer_generator(LayerShape shape) {
    return [shape](u64 seed, i32 index) {
        (void)seed;
        LayerSpec spec;
        spec.index = index;
        spec.shape = shape;
        return spec;
    };
}

LayerGenerator debug_band_generator(const ContentRegistry& registry, LayerShape shape) {
    return [&registry, shape](u64 seed, i32 index) {
        (void)seed;
        LayerSpec spec;
        spec.index = index;
        spec.shape = shape;
        const std::vector<PlacedContent> entries = registered_plots(registry, shape);
        if (entries.empty() || shape.height == 0) return spec;
        for (u32 y = 0; y < shape.height; ++y) {
            const usize band = std::min(entries.size() - 1, static_cast<usize>(y) * entries.size() / shape.height);
            for (u32 x = 0; x < shape.width; ++x) {
                PlacedContent where = entries[band];
                where.anchor = GridPos{static_cast<i32>(x), static_cast<i32>(y)};
                spec.content.push_back(std::move(where));
            }
        }
        return spec;
    };
}

LayerGenerator debug_scatter_generator(const ContentRegistry& registry, LayerShape shape, u32 percent) {
    return [&registry, shape, percent](u64 seed, i32 index) {
        LayerSpec spec;
        spec.index = index;
        spec.shape = shape;
        const std::vector<PlacedContent> entries = registered_plots(registry, shape);
        if (entries.empty()) return spec;
        // The layer's own dice, from the pair the generator is handed: the same (seed, index) gives the
        // same layer back, and two layers of one mine are not the same map.
        t2d::Rng rng(layer_seed(seed, index));
        const u32 chance = std::min(percent, 100u);
        for (u32 y = 0; y < shape.height; ++y) {
            for (u32 x = 0; x < shape.width; ++x) {
                if (rng.next_bounded(100) >= chance) continue;
                PlacedContent where = entries[rng.next_bounded(static_cast<u32>(entries.size()))];
                where.anchor = GridPos{static_cast<i32>(x), static_cast<i32>(y)};
                spec.content.push_back(std::move(where));
            }
        }
        return spec;
    };
}

usize lay_out_drops(MineLayer& layer, const ContentRegistry& registry,
                     const ContentDefinitions& definitions) {
    const ConstSpan<ContentEntry> drops = registry.entries(ContentKind::Drop);
    if (drops.empty()) return 0;
    // Evenly spaced across the middle of the layer, alternating slightly above and below the middle row -
    // and deliberately not on whole cells, because a drop's position is a point rather than a cell.
    const f32 middle = static_cast<f32>(layer.height()) * 0.5f;
    usize placed = 0;
    for (usize index = 0; index < drops.size(); ++index) {
        const f32 across = (static_cast<f32>(index) + 1.0f) / (static_cast<f32>(drops.size()) + 1.0f);
        const t2d::Vec2 where{static_cast<f32>(layer.width()) * across,
                              middle + (index % 2 == 0 ? 0.25f : -0.25f)};
        // Built through the definer when the load read one - the road a plot takes through make_tile -
        // and as a plain drop when the content was registered without a file behind it.
        if (const types::DropDefinition* definition = definitions.find_drop(drops[index].name);
            definition != nullptr) {
            layer.adopt(types::make_drop(*definition, drops[index].id, where));
        } else {
            layer.adopt(std::make_unique<types::Drop>(drops[index].kind, drops[index].id, where));
        }
        ++placed;
    }
    return placed;
}

void MineLayer::configure_drill(types::Tile& drill, const ContentRegistry& registry,
                                const ContentDefinitions& definitions, LayerBuildReport* report) {
    const auto refuse = [&](std::string message) {
        if (report != nullptr) report->refuse(std::move(message));
    };
    const std::string at = std::format("{},{}", drill.anchor().x, drill.anchor().y);
    const std::string what = std::format("the drill '{}' at {}", drill.name(registry), at);
    if (drill.dig_power() <= 0.0f) {
        refuse(std::format("layer {}: {} says nothing about its dig_power, so there is no rate to mine at",
                           index_, what));
        return;
    }
    const types::Tile* ore = ore_under(*this, drill.layer(), drill.anchor());
    if (ore == nullptr) {
        refuse(std::format("layer {}: {} has no ore under it (a drill mines what is on a tile layer below "
                           "the one it stands on)",
                           index_, what));
        return;
    }
    const std::string ore_name = ore->name(registry);
    const types::TileDefinition* definition = definitions.find_tile(ore->kind(), ore_name);
    if (definition == nullptr) {
        refuse(std::format("layer {}: the ore '{}' under {} was registered without a file, so nothing says "
                           "how hard it is or what it drops",
                           index_, ore_name, what));
        return;
    }
    if (definition->hardness <= 0.0f) {
        refuse(std::format("layer {}: the ore '{}' under {} says nothing about its hardness", index_,
                           ore_name, what));
        return;
    }
    if (definition->drop.empty()) {
        refuse(std::format("layer {}: the ore '{}' under {} says nothing about what it drops", index_,
                           ore_name, what));
        return;
    }
    // What it drops is an **item** (docs/GAME_DESIGN.md sections 1.23, 1.25): the thing that lands on the
    // ground is **made out of that item** - same name, same picture, same id - rather than declared a
    // second time in a table of its own. A drop:: table is not what says what a thing is; the item is.
    const ContentId drop = registry.find(ContentKind::Item, definition->drop);
    if (drop == kNoContent) {
        refuse(std::format("layer {}: the ore '{}' under {} drops '{}', and no item named '{}' is registered",
                           index_, ore_name, what, definition->drop, definition->drop));
        return;
    }
    runtime::content::DrillJob job{};
    job.ore_kind = static_cast<u32>(ore->kind());
    job.ore_id = ore->id();
    job.drop_id = drop;
    job.hardness = definition->hardness;
    // The rule the designer asked for: the ore's hardness over the drill's power, in seconds per drop
    // (docs/GAME_DESIGN.md section 1.26).
    job.period_seconds = definition->hardness / drill.dig_power();
    drill.set_job(job);
    T2D_INFO("world: the drill '{}' at {} mines ore '{}' (hardness {:.2f} / power {:.2f} = {:.2f}s per drop "
             "of '{}')",
             drill.name(registry), at, ore_name, definition->hardness, drill.dig_power(),
             drill.job().period_seconds, definition->drop);
}

usize lay_out_drills(MineLayer& layer, const ContentRegistry& registry,
                     const ContentDefinitions& definitions) {
    const ConstSpan<ContentEntry> drills = registry.entries(ContentKind::Drill);
    // A drill stands above what it mines, so the top tile layer is where this fill puts it - and a layer
    // with only one tile layer has no room for both (docs/GAME_DESIGN.md section 1.26).
    const i32 rig_layer = layer.layer_count() - 1;
    if (drills.empty() || rig_layer < 1) return 0;
    usize placed = 0;
    usize next_drill = 0;
    for (i32 y = 0; y < static_cast<i32>(layer.height()) && next_drill < drills.size(); ++y) {
        for (i32 x = 0; x < static_cast<i32>(layer.width()) && next_drill < drills.size(); ++x) {
            const GridPos cell{x, y};
            if (layer.plot_at(rig_layer, cell) != nullptr) continue;   // something is already on top
            if (ore_under(layer, rig_layer, cell) == nullptr) continue;
            PlacedContent where;
            where.kind = ContentKind::Drill;
            where.name = drills[next_drill].name;
            where.layer = rig_layer;
            where.anchor = cell;
            // The fill's own report: a drill it cannot place is logged with the reason, never silent.
            LayerBuildReport report;
            if (layer.place(registry, definitions, where, &report) != nullptr) ++placed;
            for (const std::string& error : report.errors) T2D_WARN("world: {}", error);
            ++next_drill;
        }
    }
    return placed;
}

// ----------------------------------------------------------------------- the layer ---

void LayerBuildReport::refuse(std::string message) {
    ++refused;
    if (errors.size() >= kMaxErrors) return;
    if (std::find(errors.begin(), errors.end(), message) != errors.end()) return;
    errors.push_back(std::move(message));
}

MineLayer::MineLayer(i32 index, LayerShape shape, u64 seed)
    : index_(index), shape_(shape), seed_(seed), rng_(seed),
      cells_(shape.width, shape.height, shape.tile_layers),
      // The index is over the map: what a radius query is bounded by, and what its root rectangle is.
      // A position outside it is still kept - it is just not found by a query that does not cover it
      // (quadtree.h).
      entity_index_(t2d::Aabb2::from_top_left(t2d::Vec2{0.0f, 0.0f},
                                              t2d::Vec2{static_cast<f32>(cells_.width()),
                                                        static_cast<f32>(cells_.height())})) {
    shape_.width = cells_.width();
    shape_.height = cells_.height();
    shape_.tile_layers = cells_.layer_count();
    // The layer hears its own builds: the internal listener collects build.completed into the tutorial
    // inbox, which tick_tutorials hands to the tutorial system (docs/GAME_DESIGN.md section 1.60).
    events_->submit(kBuildCompletedEvent, &MineLayer::on_build_completed_trigger, this);
}

MineLayer::~MineLayer() {
    // The table (the whole game's, in the game) outlives the layer: a trigger naming a layer that is
    // gone must not stay in it.
    if (events_) events_->remove_context(this);
}

types::Tile* MineLayer::place(const ContentRegistry& registry, const ContentDefinitions& definitions,
                              const PlacedContent& where, LayerBuildReport* report) {
    const auto refuse = [&](std::string message) -> types::Tile* {
        if (report != nullptr) report->refuse(std::move(message));
        return nullptr;
    };
    const std::optional<AcceptedPlacement> accepted =
        accept_placement(*this, registry, definitions, where, report);
    if (!accepted.has_value()) return nullptr;
    // A plot is built out of its definition. Content with none - a name a mod registered through the C
    // ABI, with no file behind it - is a plot with no picture and nothing to turn around, not a plot
    // that cannot be placed.
    types::TileDefinition fallback;
    fallback.kind = where.kind;
    fallback.name = where.name;
    const types::TileDefinition* definition =
        accepted->definition != nullptr ? accepted->definition : &fallback;
    const t2d::TileRect& cells = accepted->cells;
    const ContentId id = accepted->id;
    std::unique_ptr<types::Tile> plot = types::make_tile(definitions, *definition, registry, id, where.layer,
                                                        where.anchor, cells.width, cells.height);
    if (plot == nullptr) {
        return refuse(std::format("layer {}: {} cannot be built into a plot", index_, describe(where, cells)));
    }

    // Overlap is a question about one tile layer: a machine and the floor under it are on two layers,
    // and both are wanted. The check goes through the chunk index, so it costs what is near the plot
    // rather than what the layer holds.
    const types::Tile* clash = nullptr;
    for_each_plot_in(cells, [&](const types::Tile& other) {
        if (clash != nullptr || other.layer() != plot->layer()) return;
        if (other.overlaps(*plot)) clash = &other;
    });
    if (clash != nullptr) {
        return refuse(std::format("layer {}: {} overlaps {} '{}' at {},{}", index_, describe(where, cells),
                                  content_kind_name(clash->kind()), clash->name(registry), clash->anchor().x,
                                  clash->anchor().y));
    }

    // The dice, rolled once, here, while the map is being built (docs/GAME_DESIGN.md section 1.14). A
    // plot whose content may not be turned around never touches the generator.
    plot->randomise_mirror(rng_);
    const bool mirrored = plot->mirrored();
    const bool ticking = plot->is_ticking();
    if (mirrored) ++mirrored_;

    // The cells: every cell of the footprint points at the content, so the grid alone answers "what is
    // here" for a save, a routing query and a renderer's cull without walking the plots.
    for (i32 y = cells.y; y < cells.bottom(); ++y) {
        for (i32 x = cells.x; x < cells.right(); ++x) {
            cells_.set(where.layer, GridPos{x, y}, ContentRef{where.kind, id, false});
        }
    }
    const usize serial = plots_.size();
    if (ticking) ticking_.push_back(plot.get());
    // A plot is placed *into* a layer, and what it does while it runs happens in that layer: a drill
    // making a drop is the first thing that needs to know which one (types/tile.h, types/drill.h).
    plot->owner_ = this;
    plots_.push_back(std::move(plot));
    index_plot(serial);
    // A plot with a task chain is kept in its own list: its windows and holds are measured by the tick
    // pass against the layer's clock, though it does not count as a plot that ran
    // (docs/GAME_DESIGN.md section 1.54).
    if (plots_[serial]->has_task()) task_plots_.push_back(plots_[serial].get());

    // A drill is told what it stands on here, while the layer is built: this is the one moment the
    // registry (names to ids) and the definitions (the designer's numbers) are both in hand, and a drill
    // with nothing to mine is then a **reported** refusal instead of a machine that does nothing forever
    // (docs/GAME_DESIGN.md section 1.26).
    if (plots_[serial]->is_drill()) configure_drill(*plots_[serial], registry, definitions, report);

    // The tutorial sub-object, when the map data gave one: the chain is attached to the plot and starts at
    // its first tutorial with clean state (docs/GAME_DESIGN.md section 1.59).
    attach_tutorial(*plots_[serial], where, index_, cells, registry, report);

    if (report != nullptr) {
        ++report->placed;
        report->cells += static_cast<usize>(cells.width) * static_cast<usize>(cells.height);
        if (ticking) ++report->ticking;
        if (mirrored) ++report->mirrored;
    }
    return plots_[serial].get();
}

types::Tile* MineLayer::place_sys_building(const ContentRegistry& registry, const ContentDefinitions& definitions,
                                           const PlacedContent& where, f32 seconds, LayerBuildReport* report) {
    const auto refuse = [&](std::string message) -> types::Tile* {
        if (report != nullptr) report->refuse(std::move(message));
        return nullptr;
    };
    const std::optional<AcceptedPlacement> accepted =
        accept_placement(*this, registry, definitions, where, report);
    if (!accepted.has_value()) return nullptr;
    const t2d::TileRect& cells = accepted->cells;
    // The one thing this API adds to a placement is how long the build takes: a span that is not a
    // finite, non-negative number of seconds is refused before anything exists to time.
    if (!std::isfinite(seconds) || seconds < 0.0f) {
        return refuse(std::format("layer {}: {} names a build time of {} second(s), and a build takes a finite "
                                  "time that cannot be negative",
                                  index_, describe(where, cells), seconds));
    }
    types::TileDefinition fallback;
    fallback.kind = where.kind;
    fallback.name = where.name;
    const types::TileDefinition* definition =
        accepted->definition != nullptr ? accepted->definition : &fallback;
    // The target exists from the moment it is placed - it is the thing being built - but it does not
    // stand on the map yet. A save names it through the system building's PLOT record, and a load
    // builds the same pair back (docs/GAME_DESIGN.md section 1.57).
    std::unique_ptr<types::Tile> target = types::make_tile(definitions, *definition, registry, accepted->id,
                                                            where.layer, where.anchor, cells.width, cells.height);
    if (target == nullptr) {
        return refuse(std::format("layer {}: {} cannot be built into a plot", index_, describe(where, cells)));
    }
    // The overlap check is place()'s, on the target's footprint: the cells that will be occupied are
    // the cells that are checked.
    const types::Tile* clash = nullptr;
    for_each_plot_in(cells, [&](const types::Tile& other) {
        if (clash != nullptr || other.layer() != where.layer) return;
        if (other.overlaps(*target)) clash = &other;
    });
    if (clash != nullptr) {
        return refuse(std::format("layer {}: {} overlaps {} '{}' at {},{}", index_, describe(where, cells),
                                  content_kind_name(clash->kind()), clash->name(registry), clash->anchor().x,
                                  clash->anchor().y));
    }
    // The dice, rolled once: the plot that will stand here gets the roll the plot placed directly would
    // have had, and the system building wears its mirroring while it stands in for it.
    target->randomise_mirror(rng_);
    const bool mirrored = target->mirrored();
    // A drill is told what it stands on now, not when the sweep ends: the ore it will mine is part of
    // what it is, and a drill that found nothing is refused into the report the same way.
    if (target->is_drill()) configure_drill(*target, registry, definitions, report);
    // The tutorial chain hangs on the target the system building will become, not on the system building
    // itself: a tutorial starts once the plot is there (docs/GAME_DESIGN.md sections 1.57 and 1.59).
    attach_tutorial(*target, where, index_, cells, registry, report);

    const std::shared_ptr<const types::TileRuntimeLibrary> library = definitions.runtime(registry);
    const std::shared_ptr<const types::RuntimeTileDefinition> runtime_definition =
        library != nullptr ? library->sys_building() : nullptr;
    if (runtime_definition == nullptr || runtime_definition->archetype == nullptr) {
        return refuse(std::format("layer {}: {} cannot be built into a system building", index_,
                                  describe(where, cells)));
    }
    auto sys = std::make_unique<types::Tile>(library, runtime_definition, types::kSysBuildingContentId,
                                             where.layer, where.anchor, cells.width, cells.height);
    auto* sys_data = static_cast<runtime::content::SysBuildingData*>(
        const_cast<void*>(sys->instance(runtime::content::kSysBuildingComponent)));
    if (sys_data == nullptr) {
        return refuse(std::format("layer {}: {} cannot be built into a system building", index_,
                                  describe(where, cells)));
    }
    *sys_data =
        runtime::content::SysBuildingData{static_cast<u32>(where.kind), accepted->id, 0.0f, seconds};
    sys->set_mirrored(mirrored);
    if (mirrored) ++mirrored_;
    // The cells point at the system building until the sweep ends: the layer draws what is actually
    // there, and a save writes the system building's own record (docs/GAME_DESIGN.md section 1.57).
    for (i32 y = cells.y; y < cells.bottom(); ++y) {
        for (i32 x = cells.x; x < cells.right(); ++x) {
            cells_.set(where.layer, GridPos{x, y},
                       ContentRef{types::kSysBuildingKind, types::kSysBuildingContentId, false});
        }
    }
    const usize serial = plots_.size();
    sys->owner_ = this;
    plots_.push_back(std::move(sys));
    index_plot(serial);
    types::Tile* placed = plots_[serial].get();
    sys_buildings_.push_back(placed);
    build_targets_[placed] = PendingBuild{serial, std::move(target)};
    if (report != nullptr) {
        ++report->placed;
        report->cells += static_cast<usize>(cells.width) * static_cast<usize>(cells.height);
        if (mirrored) ++report->mirrored;
    }
    // A zero-second build is finished the moment it exists, by the same two steps the tick would take:
    // fire, then replace. The caller is handed the target, because that is what is on the map.
    if (seconds == 0.0f) {
        fire_build_completed(*placed);
        finish_sys_building(placed);
        return plots_[serial].get();
    }
    return placed;
}

const types::Tile* MineLayer::build_target(const types::Tile& plot) const {
    const auto found = build_targets_.find(&plot);
    return found != build_targets_.end() ? found->second.target.get() : nullptr;
}

types::Tile* MineLayer::build_target(const types::Tile& plot) {
    return const_cast<types::Tile*>(static_cast<const MineLayer&>(*this).build_target(plot));
}

void MineLayer::use_events(std::shared_ptr<EventTable> events) {
    if (events_) events_->remove_context(this);
    events_ = events != nullptr ? std::move(events) : std::make_shared<EventTable>();
    events_->submit(kBuildCompletedEvent, &MineLayer::on_build_completed_trigger, this);
    // Events the old table collected are not part of the new one's tutorial batch.
    tutorial_builds_.clear();
}

void MineLayer::fire_build_completed(types::Tile& plot) {
    const types::Tile* target = build_target(plot);
    if (target == nullptr) return;
    const types::TileDefinition* definition = target->definition();
    const std::string_view name =
        definition != nullptr ? std::string_view(definition->name) : std::string_view{};
    (void)events_->fire(kBuildCompletedEvent, name, plot.anchor());
}

void MineLayer::on_build_completed_trigger(void* context, std::string_view info, GridPos position) {
    if (context == nullptr) return;
    static_cast<MineLayer*>(context)->on_build_completed_event(info, position);
}

void MineLayer::on_build_completed_event(std::string_view info, GridPos position) {
    // The kind comes from the layer's own pending build: while the event fires the system building is
    // still on the cells and its target is in build_targets_ (docs/GAME_DESIGN.md section 1.57). An
    // event fired directly on the table has no such target, so it stays unkinded - it matches only a
    // build detector written without a kind.
    std::string kind;
    bool ambiguous = false;
    for (const auto& [building, pending] : build_targets_) {
        if (building == nullptr || building->anchor() != position) continue;
        const types::Tile* target = pending.target.get();
        const types::TileDefinition* definition = target != nullptr ? target->definition() : nullptr;
        if (definition == nullptr || std::string_view(definition->name) != info) continue;
        const std::string_view resolved = content_kind_name(definition->kind);
        if (kind.empty()) {
            kind = std::string(resolved);
        } else if (kind != resolved) {
            ambiguous = true;
            break;
        }
    }
    if (ambiguous) kind.clear();
    tutorial_builds_.push_back(PendingTutorialBuild{std::string(info), std::move(kind), position});
}

void MineLayer::finish_sys_building(types::Tile* plot) {
    if (plot == nullptr) return;
    const auto found = build_targets_.find(plot);
    if (found == build_targets_.end()) return;
    const usize serial = found->second.serial;
    std::unique_ptr<types::Tile> target = std::move(found->second.target);
    build_targets_.erase(found);
    std::erase(sys_buildings_, plot);
    // The target takes the system building's place: same serial, same anchor and footprint, same
    // mirroring - so the chunk index still names it, a save still writes it under the same plot index,
    // and every caller that held the cells finds it (docs/GAME_DESIGN.md section 1.57).
    target->owner_ = this;
    target->set_mirrored(plot->mirrored());
    plots_[serial] = std::move(target);
    types::Tile& placed = *plots_[serial];
    for (i32 y = placed.cells().y; y < placed.cells().bottom(); ++y) {
        for (i32 x = placed.cells().x; x < placed.cells().right(); ++x) {
            cells_.set(placed.layer(), GridPos{x, y}, ContentRef{placed.kind(), placed.id(), false});
        }
    }
    // It joins the lists it belongs in now: a drill starts running, a task block starts measuring.
    if (placed.is_ticking()) ticking_.push_back(&placed);
    if (placed.has_task()) task_plots_.push_back(&placed);
}

namespace {

/// Fills the container a placement starts with. The data names items the way a content file does, so the
/// names are resolved **here**, against the registry in force: a name that is not in it is a refusal in the
/// report and the rest of the placement stands (docs/GAME_DESIGN.md section 1.33). A plot asked to hold
/// something that has no container is refused too - the data and the content disagree about what it is.
void fill_container(types::Tile& plot, const PlacedContent& where, const ContentRegistry& registry,
                    LayerBuildReport* report) {
    const std::string at = std::format("{} '{}' at {},{}", content_kind_name(where.kind), where.name,
                                       where.anchor.x, where.anchor.y);
    if (!plot.has_container()) {
        if (report != nullptr) {
            report->refuse(std::format("{} was placed holding something, and it has no container sub-object", at));
        }
        return;
    }
    types::Container container = plot.container();
    for (const ContentStack& stack : where.holds) {
        const ContentId id = registry.find(ContentKind::Item, stack.name);
        if (id == kNoContent) {
            if (report != nullptr) {
                report->refuse(std::format("{} holds '{}', which is not a registered item", at, stack.name));
            }
            continue;
        }
        const usize wanted = static_cast<usize>(stack.count);
        const usize added = container.add(ContentKind::Item, id, wanted);
        // What a placement starts with came in at the layer's clock, and a rate window counts every way
        // its item got into the container - not only a drag (docs/GAME_DESIGN.md section 1.53).
        if (added > 0) plot.note_delivery(ContentKind::Item, id, added);
        if (added < wanted && report != nullptr) {
            // The content and the data disagree about how much fits: a container's capacity comes from the
            // definition, and a placement that asks for more is refused rather than silently trimmed.
            report->refuse(std::format("{} holds {} '{}' and its container has room for {}", at, wanted, stack.name,
                                       added));
        }
    }
}

} // namespace

i32 MineLayer::first_free_layer(GridPos cell) const {
    for (i32 layer = 0; layer < shape_.tile_layers; ++layer) {
        if (plot_at(layer, cell) == nullptr) return layer;
    }
    return shape_.tile_layers;
}

bool MineLayer::can_place(const ContentDefinitions& definitions, const PlacedContent& where,
                          std::string* why) const {
    const auto no = [&](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };
    if (where.layer < 0 || where.layer >= shape_.tile_layers) {
        return no(std::format("tile layer {}, and this layer has {}", where.layer, shape_.tile_layers));
    }
    // The same footprint place() will use: a placement that says no size takes its entry's, so a 2x1
    // asks about both of its cells here and not just the one it is anchored at.
    const Footprint footprint = footprint_of(where, definitions.find_tile(where.kind, where.name));
    for (i32 y = 0; y < footprint.height; ++y) {
        for (i32 x = 0; x < footprint.width; ++x) {
            const GridPos cell{where.anchor.x + x, where.anchor.y + y};
            if (cell.x < 0 || cell.y < 0 || cell.x >= static_cast<i32>(shape_.width) ||
                cell.y >= static_cast<i32>(shape_.height)) {
                return no(std::format("at {},{} and this layer is {}x{}", cell.x, cell.y, shape_.width,
                                      shape_.height));
            }
            if (plot_at(where.layer, cell) != nullptr) {
                return no(std::format("at {},{} on tile layer {}, and something is already there", cell.x, cell.y,
                                      where.layer));
            }
        }
    }
    // Content that has to stand on something: a drill mines what is under it, so it has to have something
    // under it. The rule is the map's - a lower tile layer of the same cell has to hold an ore - and it is
    // the example the designer gave for this query (docs/GAME_DESIGN.md section 1.34).
    if (where.kind == ContentKind::Drill) {
        bool on_ore = false;
        for (i32 layer = 0; layer < where.layer && !on_ore; ++layer) {
            const types::Tile* under = plot_at(layer, where.anchor);
            on_ore = under != nullptr && under->kind() == ContentKind::Ore;
        }
        if (!on_ore) {
            return no(std::format("at {},{} and there is no ore under it on tile layers 0..{}", where.anchor.x,
                                  where.anchor.y, where.layer - 1));
        }
    }
    return true;
}
void MineLayer::build(const LayerSpec& spec, const ContentRegistry& registry,
                      const ContentDefinitions& definitions, LayerBuildReport* report) {
    for (const PlacedContent& where : spec.content) {
        // The layer's own conditions, asked before anything is placed: a placement the map cannot hold is
        // refused with the reason rather than half made (docs/GAME_DESIGN.md section 1.34). What place()
        // already refuses on its own - a cell something is on, content the registry does not have - stays
        // its own refusal, so the reason a report gives is the one it always gave.
        if (where.kind == ContentKind::Drill) {
            std::string why;
            if (!can_place(definitions, where, &why)) {
                if (report != nullptr) report->refuse(std::format("drill '{}': {}", where.name, why));
                continue;
            }
        }
        types::Tile* plot = place(registry, definitions, where, report);
        if (plot == nullptr) continue;
        if (!where.holds.empty()) fill_container(*plot, where, registry, report);
        // A placement's starting stock is **delivered** too: a task block that starts with the items its
        // first task asks for has already made that progress, not progress that appears on the next
        // click (docs/GAME_DESIGN.md section 1.52).
        (void)plot->run_tasks();
    }
}

void MineLayer::index_plot(usize serial) {
    const t2d::TileRect& cells = plots_[serial]->cells();
    const auto key = static_cast<u32>(serial);
    for (i32 cy = chunk_of(cells.y); cy <= chunk_of(cells.bottom() - 1); ++cy) {
        for (i32 cx = chunk_of(cells.x); cx <= chunk_of(cells.right() - 1); ++cx) {
            chunks_[chunk_key(cx, cy)].push_back(key);
        }
    }
}

usize MineLayer::refresh() {
    usize ran = 0;
    for (const std::unique_ptr<types::Tile>& plot : plots_) {
        if (plot->refresh()) ++ran;
    }
    return ran;
}

usize MineLayer::tick(f32 delta_seconds) {
    // The layer's clock first: a task window is measured in seconds that passed, whether or not any
    // plot took a turn this frame (docs/GAME_DESIGN.md section 1.53). A negative span is a caller's
    // mistake; the clock never runs backwards.
    clock_ += delta_seconds > 0.0f ? delta_seconds : 0.0f;
    usize ran = 0;
    for (types::Tile* plot : ticking_) {
        const std::optional<f32> accounted = plot->advance(delta_seconds);
        if (!accounted.has_value()) continue;
        ++ran;
        // A drill's turn is its content: the Ticker says a turn came, the Drill table turns the whole
        // span into drops, and the layer puts them on the ground. A drill with no job produces none.
        if (plot->is_drill()) mine_drill(*this, *plot, *accounted);
    }
    // Task chains get the frame's time even though they are not "running": a rate window is measured
    // in seconds and a hold is how long its condition kept holding. They are deliberately **not**
    // counted in what this returns - a task block is scenery, not a plot that took a turn
    // (docs/GAME_DESIGN.md section 1.54). A plot still going up is not something the player has yet.
    for (types::Tile* plot : task_plots_) {
        plot->task_tick(delta_seconds);
        (void)plot->run_tasks();
    }

    // A system building is the one plot whose "doing" is the sweep itself: hand it the frame, and the
    // tick it finishes - fire the completed event while it still stands on its cells, then replace it
    // in place with the target it was building (docs/GAME_DESIGN.md section 1.57). Walk a copy: a
    // trigger may place another system building (or one may finish), and a list that grew under the
    // walk would be a dangling read. What is added this frame waits for the next. Not counted in what
    // this returns - a build animating is time passing, not a plot taking a turn.
    const std::vector<types::Tile*> building = sys_buildings_;
    for (types::Tile* plot : building) {
        if (std::find(sys_buildings_.begin(), sys_buildings_.end(), plot) == sys_buildings_.end()) continue;
        if (!plot->sys_building().advance(delta_seconds)) continue;
        fire_build_completed(*plot);
        if (std::find(sys_buildings_.begin(), sys_buildings_.end(), plot) != sys_buildings_.end()) {
            finish_sys_building(plot);
        }
    }

    // The entities are walked and each one decides for itself: a cadence belongs to the thing that owns
    // it, and an entity that says "not me" costs one branch rather than a list the layer would have to
    // keep in step with what it said (types/entity.h). The count is taken before the walk, so an entity
    // that spawns another during its turn does not have that one run in the same tick.
    const usize count = entities_.size();
    for (usize index = 0; index < count; ++index) {
        types::Entity* entity = entities_[index].get();
        if (entity->alive() && entity->advance(delta_seconds)) ++ran;
    }
    sweep_destroyed();
    return ran;
}

usize MineLayer::tick_tutorials(const types::TutorialInput& input, f32 delta_seconds) {
    // The tutorial system is its own pass: it reads the frame's keyboard input, not the layer's cadence,
    // and it is not part of tick() - a tutorial block is scenery watching the player (docs/GAME_DESIGN.md
    // section 1.59). Each plot with a program is advanced at most one step per call by its own tick.
    // The layer's collected build.completed events are this call's batch, handed to every tutorial
    // block; the inbox is emptied afterwards whether or not anything consumed it (section 1.60).
    std::vector<types::TutorialBuildEvent> builds;
    builds.reserve(tutorial_builds_.size());
    for (const PendingTutorialBuild& pending : tutorial_builds_) {
        builds.push_back(types::TutorialBuildEvent{pending.content, pending.kind, pending.at.x, pending.at.y});
    }
    types::TutorialInput frame_input = input;
    frame_input.builds = builds.empty() ? nullptr : builds.data();
    frame_input.build_count = static_cast<u32>(builds.size());
    // The container probe: the layer answers what sits in the topmost container at the cell a
    // container leaf's target variable names (docs/GAME_DESIGN.md section 1.61). The probe lives on
    // this stack frame and is only handed to this call.
    types::TutorialContainerProbe containers{this, &tutorial_container_count};
    frame_input.containers = &containers;
    usize events = 0;
    for (const std::unique_ptr<types::Tile>& plot : plots_) {
        if (!plot->has_tutorial_program()) continue;
        types::Tutorial tutorial = plot->tutorial();
        if (!tutorial.valid() || tutorial.count() == 0 || tutorial.complete()) continue;
        const std::string before_id(tutorial.id());
        const types::TutorialTick result = tutorial.tick(frame_input, delta_seconds);
        switch (result) {
        case types::TutorialTick::None: break;
        case types::TutorialTick::Advanced:
            ++events;
            T2D_INFO("world: tutorial '{}' completed", before_id);
            if (tutorial.complete()) T2D_INFO("world: all tutorials completed");
            break;
        case types::TutorialTick::Retried:
            ++events;
            T2D_INFO("world: tutorial '{}' failed; retrying", before_id);
            break;
        case types::TutorialTick::Branched:
            ++events;
            T2D_INFO("world: tutorial '{}' failed; branching to '{}'", before_id, tutorial.id());
            break;
        case types::TutorialTick::Failed:
            ++events;
            T2D_INFO("world: tutorial '{}' failed", before_id);
            break;
        case types::TutorialTick::ReadError:
            ++events;
            T2D_INFO("world: tutorial '{}' read error; branching to '{}'", before_id, tutorial.id());
            break;
        }
    }
    tutorial_builds_.clear();
    return events;
}

// ----------------------------------------------------------------------- entities ---

types::Entity& MineLayer::adopt(std::unique_ptr<types::Entity> entity) {
    entity->layer_ = this;
    entity->serial_ = next_serial_++;
    entity->alive_ = true;
    types::Entity* raw = entity.get();
    entities_.push_back(std::move(entity));
    entity_index_.insert(raw->serial_, raw->position_, raw);
    return *raw;
}

types::Entity* MineLayer::spawn(ContentKind kind, ContentId id, t2d::Vec2 position) {
    // An entity no save can name is not something a layer should hold: the id is what a save stores,
    // and kNoContent is what "there is no content here" is spelled as (registry.h).
    if (id == kNoContent) return nullptr;
    return &adopt(std::make_unique<types::Entity>(kind, id, position));
}

bool MineLayer::destroy(types::Entity& entity) {
    if (!entity.alive() || entity.layer_ != this) return false;
    // Out of the index at once, so a query in the same tick cannot find it; out of the storage at the
    // end of the pass, because whoever is walking the entities right now is holding this one.
    entity.alive_ = false;
    entity_index_.remove(entity.serial_, entity.position_);
    destroyed_.push_back(&entity);
    return true;
}

bool MineLayer::interact(types::Entity& a, types::Entity& b) {
    if (!a.alive() || !b.alive()) return false;
    // Both sides are asked, and neither is privileged: an interaction is between two things, and the
    // default (do nothing, say so) costs one call each (types/entity.h).
    const bool first = a.on_interact(b);
    const bool second = b.on_interact(a);
    return first || second;
}

types::Drop& MineLayer::drop(ContentKind kind, ContentId id, t2d::Vec2 position, usize count) {
    auto made = std::make_unique<types::Drop>(kind, id, position, count);
    types::Drop* raw = made.get();
    (void)adopt(std::move(made));
    // Every drop is a chance to grow a pile: what it lands next to absorbs it and answers for both, which
    // is why what comes back is not necessarily what went in (docs/GAME_DESIGN.md section 1.43).
    if (types::Drop* pile = merge_drop(*raw); pile != nullptr) return *pile;
    return *raw;
}

types::Drop* MineLayer::merge_drop(types::Drop& piece) {
    if (!piece.alive() || piece.layer() != this) return nullptr;
    // The nearest **live** drop of the same item within the radius: what a pile is made of. Nothing else
    // is a candidate - another item, another kind, a dead drop, or the piece itself (section 1.43).
    types::Drop* nearest = nullptr;
    f32 best_distance = 0.0f;
    constexpr f32 kRadiusSquared = kDropMergeRadius * kDropMergeRadius;
    for_each_entity_within(piece.position(), kDropMergeRadius, [&](types::Entity& entity) {
        if (&entity == &piece || !entity.alive()) return;
        auto* other = dynamic_cast<types::Drop*>(&entity);
        if (other == nullptr || other->kind() != piece.kind() || other->id() != piece.id()) return;
        // "Within" the radius, not "closer than": the squared distance answers the same question without a
        // square root, so the boundary itself is a case the data can be exactly on.
        const f32 distance = t2d::length_squared(other->position() - piece.position());
        if (distance > kRadiusSquared) return;
        // The nearest wins, and a tie goes to the lower serial: two drops placed at the same distance
        // merge the same way twice, the rule a grab follows (pointer_drag.h).
        if (nearest != nullptr && (distance > best_distance ||
                                   (distance == best_distance && other->serial() >= nearest->serial()))) {
            return;
        }
        nearest = other;
        best_distance = distance;
    });
    if (nearest == nullptr) return nullptr;
    // The pile that stays does not move: what is added to it comes to it.
    nearest->add(piece.count());
    (void)destroy(piece);
    return nearest;
}

std::vector<types::Entity*> MineLayer::entities_within(t2d::Vec2 center, f32 radius) const {
    std::vector<types::Entity*> found;
    for_each_entity_within(center, radius, [&](types::Entity& entity) { found.push_back(&entity); });
    // The tree visits in its own order; a caller that acts on the answer (a pointer action, a save, a
    // test) gets spawn order instead, so the same question gives the same answer twice.
    std::sort(found.begin(), found.end(), [](const types::Entity* left, const types::Entity* right) {
        return left->serial() < right->serial();
    });
    return found;
}

usize MineLayer::auto_updating_count() const {
    usize count = 0;
    for (const std::unique_ptr<types::Entity>& entity : entities_) {
        if (entity->auto_update()) ++count;
    }
    return count;
}

void MineLayer::reindex(types::Entity& entity, t2d::Vec2 before) {
    entity_index_.move(entity.serial_, before, entity.position_);
}

void MineLayer::sweep_destroyed() {
    if (destroyed_.empty()) return;
    destroyed_.clear();
    std::erase_if(entities_, [](const std::unique_ptr<types::Entity>& entity) { return !entity->alive(); });
}

const types::Tile* MineLayer::plot_at(i32 layer, GridPos cell) const {
    if (!inside(cell)) return nullptr;
    const types::Tile* found = nullptr;
    for_each_plot_in(t2d::TileRect{cell.x, cell.y, 1, 1}, [&](const types::Tile& plot) {
        if (found != nullptr || plot.layer() != layer) return;
        found = &plot;
    });
    return found;
}

types::Tile* MineLayer::plot_at(i32 layer, GridPos cell) {
    // The same walk as the const one, and the same reason for it: a plot is found through the chunk
    // index, so a 3x3 answers for all nine of its cells. The plots are held by pointer, so handing one
    // back as mutable changes nothing about the layer itself.
    return const_cast<types::Tile*>(std::as_const(*this).plot_at(layer, cell));
}

const types::Tile* MineLayer::top_plot_at(GridPos cell) const {
    for (i32 layer = layer_count() - 1; layer >= 0; --layer) {
        if (const types::Tile* plot = plot_at(layer, cell); plot != nullptr) return plot;
    }
    return nullptr;
}

bool MineLayer::blocks(i32 layer_mask, GridPos cell) const {
    if (!inside(cell)) return true;
    for (i32 layer = 0; layer < layer_count(); ++layer) {
        if ((layer_mask & (1 << layer)) == 0) continue;
        if (!cells_.at(layer, cell).empty()) return true;
    }
    return false;
}

void MineLayer::recount_mirrored() {
    mirrored_ = 0;
    for (const std::unique_ptr<types::Tile>& plot : plots_) {
        if (plot->mirrored()) ++mirrored_;
    }
}

std::string MineLayer::dump_text(const ContentRegistry& registry) const {
    std::string text = std::format("layer {}: {}x{}, {} tile layer(s), seed {:016x}\n", index_, width(), height(),
                                   layer_count(), seed_);
    text += std::format("  {} plot(s), {} of them ticking, {} mirrored, {} cell(s) filled of {} ({} KiB)\n",
                        plots_.size(), ticking_.size(), mirrored_, cells_.filled(), cells_.cell_count(),
                        cell_bytes() / 1024);
    text += std::format("  {} entity(ies), {} of them updating themselves\n", entities_.size(),
                        auto_updating_count());
    for (const std::unique_ptr<types::Entity>& entity : entities_) {
        // A pile says how many it carries, right after where it lies: the one thing about a drop that the
        // rest of the line does not say (types/drop.h, docs/GAME_DESIGN.md section 1.43).
        const auto* drop = dynamic_cast<const types::Drop*>(entity.get());
        const std::string pile =
            drop != nullptr && drop->count() > 1 ? std::format(" x{}", drop->count()) : std::string{};
        text += std::format("  [e{}] {} #{} '{}' at {:.2f},{:.2f}{}{}\n", entity->serial(),
                            content_kind_name(entity->kind()), entity->id(), entity->name(registry),
                            entity->position().x, entity->position().y, pile,
                            entity->auto_update()
                                ? (entity->period_seconds() > 0.0f
                                       ? std::format(" every {:.3f}s", entity->period_seconds())
                                       : std::string(" every tick"))
                                : std::string(" not updated by the layer"));
    }
    for (usize serial = 0; serial < plots_.size(); ++serial) {
        const types::Tile& plot = *plots_[serial];
        text += std::format("  [{}] {} #{} '{}' at {},{} {}x{} on tile layer {}{}{}{}\n", serial,
                            content_kind_name(plot.kind()), plot.id(), plot.name(registry), plot.anchor().x,
                            plot.anchor().y, plot.width(), plot.height(), plot.layer(),
                            plot.is_ticking() ? " ticking" : "", plot.mirrored() ? " mirrored" : "",
                            plot.dirty() ? " dirty" : "");
        // A drill is the one plot whose *job* is part of what it is: what it mines, how long a drop
        // takes, and how many it has thrown - which is what a bug report about production needs.
        if (plot.is_drill()) {
            const runtime::content::DrillJob job = plot.job();
            if (plot.ready()) {
                const ContentEntry* ore =
                    registry.find(static_cast<ContentKind>(job.ore_kind), job.ore_id);
                const ContentEntry* drop = registry.find(ContentKind::Item, job.drop_id);
                text += std::format("        mines ore '{}' every {:.3f}s -> drop '{}', {} thrown\n",
                                    ore != nullptr ? ore->name : std::format("#{}", job.ore_id),
                                    job.period_seconds,
                                    drop != nullptr ? drop->name : std::format("#{}", job.drop_id),
                                    plot.produced());
            } else {
                text += std::format("        idle: no ore under it, or nothing that says how hard it is\n");
            }
        }
    }
    return text;
}

// ----------------------------------------------------------------------- the world ---

MineWorld::MineWorld(u64 seed, LayerShape shape) : seed_(seed), shape_(shape) {}

MineWorld::MineWorld() : shape_(LayerShape{1, 1, 1}) {}

const MineLayer& MineWorld::enter(i32 index, const ContentRegistry& registry,
                                  const ContentDefinitions& definitions) {
    build_report_ = LayerBuildReport{};
    LayerSpec spec;
    if (generator_) spec = generator_(seed_, index);
    if (spec.index != index) {
        build_report_.refuse(
            std::format("the generator answered for layer {} when layer {} was asked for", spec.index, index));
    }
    // The description's shape is what the layer is; a description that does not say (a generator that
    // only knows the content) falls back to the world's shape.
    LayerShape shape = spec.shape;
    if (shape.width == 0) shape.width = shape_.width;
    if (shape.height == 0) shape.height = shape_.height;
    if (shape.tile_layers <= 0) shape.tile_layers = shape_.tile_layers;
    layer_ = std::make_unique<MineLayer>(index, shape, layer_seed(seed_, index));
    // The layer fires on the mine's event table: a trigger submitted on the world hears what building in
    // the layer finishes, and survives entering another layer (docs/GAME_DESIGN.md section 1.57).
    layer_->use_events(events_);
    // What the description itself could not do comes first: it is about the data, and everything the
    // build says after it is about what that cost.
    for (const std::string& problem : spec.problems) build_report_.refuse(problem);
    layer_->build(spec, registry, definitions, &build_report_);
    return *layer_;
}

void MineWorld::install_layer(std::unique_ptr<MineLayer> layer, LayerBuildReport report) {
    // No generator, no build: the layer a save brings is the layer, and the report says what building it
    // cost when it was first built (mine/game_save.h). It fires on this mine's event table from now on,
    // the way a layer entered here does.
    if (layer != nullptr) layer->use_events(events_);
    layer_ = std::move(layer);
    build_report_ = std::move(report);
}

void MineWorld::use_events(std::shared_ptr<EventTable> events) {
    events_ = events != nullptr ? std::move(events) : std::make_shared<EventTable>();
    // A layer already on the map hears the new table at once: the game hands in the whole game's table
    // after building or loading the world, with the layer already entered (or installed from a save).
    if (layer_ != nullptr) layer_->use_events(events_);
}

usize MineWorld::refresh() { return layer_ != nullptr ? layer_->refresh() : 0; }

usize MineWorld::tick(f32 delta_seconds) { return layer_ != nullptr ? layer_->tick(delta_seconds) : 0; }

bool MineWorld::blocks(i32 layer_mask, GridPos cell) const {
    return layer_ == nullptr || layer_->blocks(layer_mask, cell);
}

} // namespace mine

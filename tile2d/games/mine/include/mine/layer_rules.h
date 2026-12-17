// Mine - the story's layers, described in data.
//
// The designer describes a mine's layers in the same .ecfg files every other piece of content comes
// from: one entry per layer under "layer::", and below it what the layer is made of.
//
//     layer::
//         entrance::                        # the layer's name; the registry knows it by this
//             size::                        # how big the layer is - every field is optional
//                 width:64                  # cells, 1..4096; absent: the world's shape
//                 height:48
//                 tile_layers:2             # 1..32; absent: the world's shape
//             floor::                       # the floor creator
//                 layer:0                   # which tile layer it lays the floor on (default 0)
//                 full_flash:"dirt"         # every cell of that tile layer becomes this floor
//             scatter::                     # scatter generators, one entry each
//                 copper::                  #   what a message about it calls it
//                     kind:"ore"            #   what it places: a content kind
//                     content:"copper"      #   and the name the registry knows it by
//                     layer:1               #   which tile layer it scatters on (default 0)
//                     density:0.01          #   the average fraction of eligible cells that gets one
//                     min:8                 #   never fewer, where the map allows (default 0)
//                     max:20                #   never more (absent: as many as fit)
//                     floor:"dirt"          #   only cells whose floor is this (absent: any free cell)
//             place_block::                 # placed blocks: one entry each, at a cell it names itself
//                 start::                   #   what a message about it calls it
//                     kind:"warehouse"      #   what it places: a content kind
//                     content:"stone"       #   and the name the registry knows it by
//                     layer:0               #   which tile layer it sits on (default 0)
//                     x:4                   #   the cell it sits on: its column ...
//                     y:8                   #   ... and its row
//                     subobject::           #   the sub-objects it is created with; either or both
//                         container::       #     a container sub-object ...
//                             items:["stone",100,"chunk",5]   # ... with these slots: name, count, name, count
//                         tutorial::        #     a tutorial chain for a task block: tutorials in order,
//                             ...           #     each with id, description, detector and judge/retry/on_fail
//
// A layer's **creators run in a fixed order**, whatever order the file writes them in: the floor
// creator first, then the scatters in file order. That is what lets a scatter ask what the floor of a
// cell is, and it is why nothing lands on a cell of its own tile layer that the same description
// already holds - including the floor, when the two are on one tile layer.
//
// A place_block **places one plot at the cell it names**, whatever stands there: a fixed position is what
// the data is for (a starting warehouse, a machine the designer put somewhere), so nothing about it is
// random. It runs **after the floor creator and before the scatters**, so the cell it claims is not
// available to a scatter - the same "one plot per cell per tile layer" rule the rest of the build follows.
//
// What it holds is described under the engine's own word for a plot's parts: a **sub-object**. Today the
// only one is container::, and its items: is a flat array of name, count, name, count. An odd number of
// entries, a count that is not a whole number, or a sub-object the engine does not know is refused while
// the file is read; a name the registry does not hold is a problem in the build report, because a file
// cannot know what a mod adds later.
//
// A scatter **places one plot per cell**: a cell is either ore or not, which is what "single ore" means
// (types/tile.h), and it is why the count is a count of cells.
//
// **The order the data declares the layers in is the story's order**: layer 0 is the first entry, layer
// 1 the second, and so on. That is the same order the registry hands out Layer ids in (registry.h), so
// the nth story layer is also the content id n+1 - and a save, which stores ids plus the name table they
// were handed out with, keeps pointing at the same layer when the entries are reordered.
//
// The generator here is the story half of the interface world.h fixes: (seed, index) in, a layer
// description out. Story mode ignores the seed - the same mine for every world, which is what "pre-set"
// means - and reads the designer's data; endless mode derives the layer from the pair instead
// (docs/GAME_DESIGN.md section 4). Both produce the same LayerSpec, so nothing downstream knows which.
//
// A layer entry's own fields belong to the designer and are ignored here, the way every other content
// entry's fields are (types/tile_definition.h). The fields inside the tables the **engine** defines -
// size::, floor:: - are the engine's, so a key it does not know is refused with a message rather than
// ignored: "widht:40" is a layer that is not the size its author thinks it is.
#pragma once

#include <mine/registry.h>
#include <mine/session.h>
#include <mine/world.h>

#include <t2d/core/ecfg.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mine {

/// One block a layer places at a fixed cell, what it starts holding, and the tutorial chain it starts
/// with.
struct BlockRule {
    std::string name;                ///< what a message about it calls it
    ContentKind kind = ContentKind::Structure;
    std::string content;             ///< the name the registry knows it by
    i32 layer = 0;                   ///< the tile layer it sits on
    GridPos at{};                    ///< the cell it sits on
    std::vector<ContentStack> holds; ///< container slots, in the order the file writes them
    /// The tutorial chain of a tutorial:: sub-object, in the order the file writes the tutorials. Absent
    /// for a block that does not declare one - the plot then has the tutorial component but no chain and
    /// shows no tutorial (docs/GAME_DESIGN.md section 1.59).
    std::optional<types::TutorialRule> tutorial;
};

/// One rule of a layer's floor creator: what it paints.
///
/// A rule paints cells, and **the last rule to paint a cell is what that cell ends up being**, so rules
/// compose the way a designer reads them: fill everything with rock, then stamp something into it. One
/// cell ends up with one floor plot, which is also what keeps two rules from overlapping each other into
/// a refusal.
struct FloorRule {
    /// What the rule does. The list grows with the designer's rules; a rule name the engine does not
    /// know is refused while the file is read, never ignored.
    enum class Kind : u8 { FullFlash };

    Kind kind = Kind::FullFlash;
    /// full_flash: the "floor::" entry every cell of the creator's tile layer becomes.
    std::string floor;
};

/// The floor creator of one layer: which tile layer it works on, and the rules it applies in file order.
struct FloorCreator {
    /// The tile layer the floor is laid on. 0 is the ground; a map with more tile layers can put its
    /// floor somewhere else. A tile layer this map does not have is refused when the layer is built
    /// (world.h says why), because only then is the map's size known.
    i32 layer = 0;
    /// The rules, in the order the file writes them. Empty when the layer has no floor:: table - which
    /// is a layer with no floor, not an error.
    std::vector<FloorRule> rules;
};

/// One scatter generator: what it puts down, where, how much, and what it may sit on.
struct ScatterRule {
    /// The "scatter::" entry's key: what a message about this generator calls it.
    std::string name;
    /// What it places: a content kind, and the name the registry knows it by. The kind is data - it is
    /// what a save stores - so one scatter can put down an ore and another a structure, and neither is
    /// a special case here.
    ContentKind kind = ContentKind::Ore;
    std::string content;
    /// The tile layer it scatters on. Usually the one above the floor: one cell of one tile layer holds
    /// one plot, so a scatter on the floor's own tile layer finds every cell taken.
    i32 layer = 0;
    /// Never fewer than this **where the map allows**: a floor restriction that leaves three eligible
    /// cells wins over a min of eight, because a restriction is a rule and a minimum is a wish. What
    /// that costs is said out loud (LayerSpec::problems), not swallowed.
    u32 min = 0;
    /// Never more than this. Not written means "as many as fit".
    std::optional<u32> max;
    /// The average fraction of the eligible cells that gets one: every eligible cell is taken with this
    /// probability, so the count varies around density x cells and min/max bound that. 0 with a min of
    /// n is "exactly n of them, anywhere".
    t2d::f64 density = 0.0;
    /// Only cells whose floor - on the floor creator's tile layer - is this "floor::" entry are
    /// eligible. Empty means every free cell. A restriction under a layer with no floor creator is
    /// refused while the file is read: it could never match anything.
    std::string floor;
};

/// One layer the story describes.
struct LayerRule {
    /// The "layer::" entry's name: what the registry knows the layer by, and what a save stores.
    std::string name;
    /// The size of the layer's map. Zero means "the world's shape decides" - the session's or the
    /// command line's - which is the same fallback a generator that does not describe a shape gets.
    u32 width = 0;
    u32 height = 0;
    i32 tile_layers = 0;
    /// The floor creator. A layer whose data has no floor:: table has no floor - and that is a layer:
    /// an empty one is what a session enters before the rules exist (world.h).
    FloorCreator floor;
    /// The blocks placed at a fixed cell. They go down after the floor creator and before the scatters, so
    /// a scatter does not take the cell one of them claims.
    std::vector<BlockRule> blocks;
    /// The scatter generators, in the order the file writes them. They run after the floor creator.
    std::vector<ScatterRule> scatter;
};

/// Every layer the story data describes, in the order it declares them.
class LayerRules {
public:
    /// Adds \p rule unless a layer of that name is already there: the first declaration keeps the name,
    /// the way the registry keeps the first owner of a content name. Keeping the two in step is what
    /// makes the nth story layer the content id n+1.
    void add(LayerRule rule);
    /// The layer at \p index in the story's order, or nullptr when the story is shorter than that: a
    /// mine can be walked past the end of what the designer wrote, and what is there is an empty layer.
    [[nodiscard]] const LayerRule* at(usize index) const;
    [[nodiscard]] const LayerRule* find(std::string_view name) const;
    [[nodiscard]] usize size() const { return rules_.size(); }
    [[nodiscard]] bool empty() const { return rules_.empty(); }
    /// Every layer, in the story's order.
    [[nodiscard]] ConstSpan<LayerRule> rules() const;

private:
    std::vector<LayerRule> rules_;
};

/// Reads one "layer::" entry. \p name is the entry's key. Returns nothing and fills \p error when a
/// field the engine reads is there but is not what it has to be - a size that is not a size is refused
/// rather than read as "no size", because the two are different layers.
[[nodiscard]] std::optional<LayerRule> read_layer_rule(std::string_view name, const t2d::EcfgValue& entry,
                                                       std::string* error = nullptr);

/// How deep into a mine something is, as a player counts it: which layer (the first is 1, not 0 - a player
/// counts from one) and how many layers there are, or 0 for "nothing says".
struct LayerDepth {
    u32 number = 1;   ///< the layer, counted from 1
    /// How many layers the story has, or 0 when nothing says how many: an endless mine has no end, and a
    /// layer the story does not describe is not one it can count to. A HUD that shows "3/7" shows "3"
    /// alone in those cases rather than inventing a total.
    u32 total = 0;
};

/// The depth of layer \p index in \p rules, for a HUD (app.cpp). A negative index is the first layer:
/// nothing can be entered before it.
[[nodiscard]] LayerDepth layer_depth(const LayerRules& rules, i32 index);

/// The depth to show a player who is in a \p mode mine: **only a story has a total to count to**. An
/// endless mine's layers are pushed out of (seed, layer) and the sandbox is a single layer tool, so both
/// are shown the layer alone however many layers the story data happens to describe - the game's own
/// content ships a first layer, and an endless mine must not claim to be one layer deep because of it
/// (docs/GAME_DESIGN.md section 1.20).
[[nodiscard]] LayerDepth layer_depth_for(Mode mode, const LayerRules& rules, i32 index);

/// Reads one "scatter::" entry, the way read_layer_rule reads a "layer::" one. \p layer_name is the
/// layer it belongs to, for messages. The checks that need the layer's other tables - a tile layer this
/// map does not have, a floor restriction under a layer with no floor creator - are made by
/// read_layer_rule, once everything is read, so the order the file writes the tables in does not matter.
/// Reads one entry of a layer's "place_block::" table. Fails with the reason the file is not a placement.
[[nodiscard]] std::optional<BlockRule> read_block_rule(std::string_view layer_name, const t2d::EcfgValue& entry,
                                                       std::string* error);

[[nodiscard]] std::optional<ScatterRule> read_scatter_rule(std::string_view layer_name,
                                                           const t2d::EcfgValue& entry,
                                                           std::string* error = nullptr);

/// Every layer \p document describes, in file order. A "layer::" entry the engine cannot read is
/// reported in \p errors and skipped, so one bad layer does not hide the ones after it.
[[nodiscard]] std::vector<LayerRule> layer_rules(const t2d::EcfgDocument& document,
                                                 std::vector<std::string>* errors = nullptr);

/// The story mode generator: layer \p index is the \p index'th layer the data declares, and \p fallback
/// is the shape a layer that does not state one gets (the shape the world was given). A layer the story
/// does not describe is an empty layer of the fallback shape, so a caller can ask at() first and say so
/// rather than show a mine that is empty for a reason nobody can see.
///
/// The rules must outlive the generator and every world it is installed in, exactly like the registry a
/// debug generator reads (world.h).
[[nodiscard]] LayerGenerator story_layer_generator(const LayerRules& rules, LayerShape fallback);

} // namespace mine

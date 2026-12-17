// Mine - the system building: the intermediate plot a placement becomes while it is being built.
//
// It is not content. It has no entry in the content registry, no pack names it and it has no
// ContentKind of its own: it is identified in memory by a reserved id that the registry never hands out
// (kSysBuildingContentId), and its tile type and component are compiled in (docs/GAME_DESIGN.md
// section 1.57). A placement of any size first exists as one of these, plays the build animation, fires
// kBuildCompletedEvent with the target's name and anchor, and is then replaced in place - same serial,
// same cells - by the plot it was building.
#pragma once

#include <mine/content_grid.h>
#include <mine/runtime/content/components.h>

#include <string_view>

namespace mine::types {

using t2d::f32;

/// The kind and id a system building answers to while it stands in for its target. The id is one below
/// kMaxContentId, which no registry content can be given: the memory model of "not content" that does
/// not touch the content tables or the save format.
inline constexpr ContentKind kSysBuildingKind = ContentKind::Structure;
inline constexpr ContentId kSysBuildingContentId = kMaxContentId - 1u;
inline constexpr std::string_view kSysBuildingName = "sys_building";

/// A view over a plot's system-building state: what it is building and how far the sweep has got.
/// target/elapsed/seconds are read straight from the data block; progress/finished/advance go through
/// the component's function table (the same shape as types/task.h's Task view).
class SysBuilding {
public:
    SysBuilding(void* data, const runtime::content::SysBuildingFunctions* functions)
        : data_(data), functions_(functions) {}

    [[nodiscard]] bool valid() const { return data_ != nullptr && functions_ != nullptr; }
    /// The kind of the plot this one will become.
    [[nodiscard]] ContentKind target_kind() const {
        return data_ != nullptr ? static_cast<ContentKind>(raw()->target_kind) : ContentKind::Count;
    }
    /// The registry id of the plot this one will become.
    [[nodiscard]] ContentId target_id() const { return data_ != nullptr ? raw()->target_id : kNoContent; }
    /// Seconds of building accounted for so far.
    [[nodiscard]] f32 elapsed() const { return data_ != nullptr ? raw()->elapsed : 0.0f; }
    /// Seconds the build takes.
    [[nodiscard]] f32 seconds() const { return data_ != nullptr ? raw()->seconds : 0.0f; }
    /// 0..1; complete (1) when the build takes no time at all.
    [[nodiscard]] f32 progress() const {
        return functions_ != nullptr ? functions_->progress(nullptr, data_) : 0.0f;
    }
    [[nodiscard]] bool finished() const {
        return functions_ != nullptr && functions_->finished(nullptr, data_) != 0;
    }
    /// Accounts for \p delta_seconds of building; returns whether the build is now finished.
    bool advance(f32 delta_seconds) {
        return functions_ != nullptr && functions_->advance(nullptr, data_, delta_seconds) != 0;
    }
    void set_elapsed(f32 seconds) {
        if (data_ != nullptr) static_cast<runtime::content::SysBuildingData*>(data_)->elapsed =
                                seconds > 0.0f ? seconds : 0.0f;
    }

private:
    [[nodiscard]] const runtime::content::SysBuildingData* raw() const {
        return static_cast<const runtime::content::SysBuildingData*>(data_);
    }

    void* data_ = nullptr;
    const runtime::content::SysBuildingFunctions* functions_ = nullptr;
};

} // namespace mine::types

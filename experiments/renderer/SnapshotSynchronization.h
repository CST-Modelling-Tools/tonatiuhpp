#pragma once
#include "SceneSnapshot.h"
#include <string>

namespace visualization {

// Only authored occurrences. URL and shape type are hints for correspondence,
// not persistent IDs: IDs and child rows belong to one snapshot generation.
struct OccurrenceHint {
    OccurrenceId id;
    std::string url, shapeType;
};
inline bool pickable(const SceneSnapshot& scene,OccurrenceId id)
{
    const auto* i=scene.find(id);
    return i && i->selectable && scene.appearances()[i->appearance].rgba[3]>0;
}
inline std::optional<OccurrenceId> remapSelection(
    const SceneSnapshot& oldScene,const std::vector<OccurrenceHint>& oldHints,
    const SceneSnapshot& nextScene,const std::vector<OccurrenceHint>& nextHints,
    std::optional<OccurrenceId> selected)
{
    if (!selected || !pickable(oldScene,*selected)) return std::nullopt;
    const OccurrenceHint* old=nullptr;
    for (const auto& hint:oldHints)
        if (hint.id==*selected) {
            if (old) return std::nullopt;
            old=&hint;
        }
    if (!old || old->url.empty() || old->shapeType.empty()) return std::nullopt;
    // Refuse ambiguous URLs even when the previous row or ID still exists.
    unsigned oldCount=0;
    for (const auto& hint:oldHints)
        if (hint.url==old->url && ++oldCount>1) return std::nullopt;
    const OccurrenceHint* match=nullptr;
    for (const auto& hint:nextHints)
        if (hint.url==old->url) {
            if (match) return std::nullopt;
            match=&hint;
        }
    if (!match || match->shapeType!=old->shapeType || !pickable(nextScene,match->id))
        return std::nullopt;
    return match->id;
}

} // namespace visualization

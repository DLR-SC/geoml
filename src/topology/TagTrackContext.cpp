#include "topology/TagTrackContext.h"

#include <utility>

namespace geoml {
namespace internal {

void TagTrackContext::prune_expired()
{
    bool erased_any = true;
    while (erased_any) {
        erased_any = false;
        for (auto it = m_tracks.begin(); it != m_tracks.end(); ) {
            if (it->first.expired() || it->second.empty()) {
                it = m_tracks.erase(it);
                erased_any = true;
            }
            else {
                ++it;
            }
        }
    }
}

void TagTrackContext::apply_track_list(Shape& target, std::vector<TagTrack> const& tracks)
{
    for (auto const& tag_track : tracks) {
        if (tag_track.m_remainingSteps > 0) {
            target.add_meta_tag_to_subshapes(tag_track.m_criterion, tag_track.m_tag);
        }
    }
}

void TagTrackContext::add_tag_track(Shape const& target, TagTrack const& track)
{
    prune_expired();
    if (!target.m_data) {
        return;
    }

    auto it = m_tracks.find(target.m_data);
    if (it == m_tracks.end()) {
        m_tracks.emplace(ShapeKey(target.m_data), std::vector<TagTrack>{track});
    }
    else {
        it->second.push_back(track);
    }
}

std::vector<TagTrack> TagTrackContext::get_tag_tracks(Shape const& target) const
{
    if (!target.m_data) {
        return {};
    }

    auto const it = m_tracks.find(target.m_data);
    if (it == m_tracks.end()) {
        return {};
    }
    return it->second;
}

void TagTrackContext::apply_tag_tracks(Shape& target)
{
    prune_expired();
    if (!target.m_data) {
        return;
    }

    auto const it = m_tracks.find(target.m_data);
    if (it == m_tracks.end()) {
        return;
    }

    // Snapshot the track vector so predicates cannot invalidate iterators.
    auto const tracks = it->second;
    apply_track_list(target, tracks);
}

void TagTrackContext::propagate(Shape& result, std::vector<Shape> const& inputs)
{
    prune_expired();
    if (!result.m_data) {
        return;
    }

    // Collect tag tracks from top-level operation inputs in input order,
    // matching the legacy Operation::merge_and_apply_tag_tracks() baseline.
    std::vector<TagTrack> merged_tracks;
    for (auto const& input : inputs) {
        if (!input.m_data) {
            continue;
        }
        auto const it = m_tracks.find(input.m_data);
        if (it != m_tracks.end()) {
            merged_tracks.insert(merged_tracks.end(), it->second.begin(), it->second.end());
        }
    }

    if (merged_tracks.empty()) {
        return;
    }

    // Apply collected tracks to the operation result before decrementing lifetimes.
    apply_track_list(result, merged_tracks);

    // Drop worn-out tracks (m_remainingSteps <= 1) and decrement remaining steps.
    std::vector<TagTrack> next_tracks;
    next_tracks.reserve(merged_tracks.size());
    for (auto& track : merged_tracks) {
        if (track.m_remainingSteps > 1) {
            --track.m_remainingSteps;
            next_tracks.push_back(std::move(track));
        }
    }

    prune_expired();
    auto const existing = m_tracks.find(result.m_data);
    if (next_tracks.empty()) {
        if (existing != m_tracks.end()) {
            m_tracks.erase(existing);
        }
    }
    else if (existing != m_tracks.end()) {
        existing->second = std::move(next_tracks);
    }
    else {
        m_tracks.emplace(ShapeKey(result.m_data), std::move(next_tracks));
    }
}

} // namespace internal
} // namespace geoml

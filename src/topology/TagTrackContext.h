#pragma once

#include "geoml/naming_choosing/Shape.h"

#include <map>
#include <memory>
#include <vector>

namespace geoml {
namespace internal {

/**
 * Internal owner of TagTrack registrations associated with Shape::Data instances.
 *
 * Keys are non-owning `std::weak_ptr<Shape::Data>` handles ordered via
 * `std::owner_less<void>` so lookup never extends shape lifetimes and works
 * heterogeneously with `std::shared_ptr<Shape::Data>`.
 */
class TagTrackContext
{
public:
    void add_tag_track(Shape const& target, TagTrack const& track);

    std::vector<TagTrack> get_tag_tracks(Shape const& target) const;

    void apply_tag_tracks(Shape& target);

    void propagate(Shape& result, std::vector<Shape> const& inputs);

private:
    using ShapeKey = std::weak_ptr<Shape::Data>;

    void prune_expired();
    static void apply_track_list(Shape& target, std::vector<TagTrack> const& tracks);

    std::map<ShapeKey, std::vector<TagTrack>, std::owner_less<void>> m_tracks;
};

} // namespace internal
} // namespace geoml

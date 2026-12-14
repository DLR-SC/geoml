#pragma once

#include "geoml/exports.h"
#include "geoml/naming_choosing/Shape.h"

#include <memory>
#include <vector>

namespace geoml {

namespace internal {
class TagTrackContext;
} // namespace internal

template <typename Derived>
class Operation;

/**
 * Explicit facade owning TagTrack registrations for modeling operations.
 *
 * Tracks are associated with shapes via non-owning weak references to their
 * internal `Shape::Data` storage. Shapes never hold an owning reference to a
 * `ModelingContext` or to any `TagTrack`.
 *
 * Ownership and lifetime guarantees:
 * - When a track's predicate does not capture the target `Shape`, the context's
 *   weak lookup key does not extend the shape's lifetime; expired entries are
 *   lazily pruned on subsequent context operations.
 * - When a track's predicate captures a `Shape` (including the shape used as
 *   the lookup key), no ownership cycle is formed because `Shape` never owns
 *   the context. However, the captured `Shape` stays alive as long as the track
 *   remains stored in this context (lazy pruning alone cannot release that
 *   entry). Destroying or move-assigning over the `ModelingContext` releases
 *   all stored tracks and every reference captured by their predicates.
 *
 * A `ModelingContext` is movable, non-copyable, and not thread-safe for
 * concurrent access.
 */
class ModelingContext
{
public:
    /** Create an empty modeling context with no registered tag tracks. */
    GEOML_API_EXPORT ModelingContext();

    /** Release all registered tag tracks and any references captured by their predicates. */
    GEOML_API_EXPORT ~ModelingContext();

    ModelingContext(ModelingContext const&) = delete;
    ModelingContext& operator=(ModelingContext const&) = delete;

    /** Move-construct a modeling context, transferring ownership of all registered tag tracks. */
    GEOML_API_EXPORT ModelingContext(ModelingContext&&) noexcept;

    /** Move-assign a modeling context, releasing any tracks previously owned by this instance. */
    GEOML_API_EXPORT ModelingContext& operator=(ModelingContext&&) noexcept;

    /**
     * Register a tag track on `target` without applying it immediately.
     *
     * Call `apply_tag_tracks(target)` to apply registered tracks to `target`,
     * or pass this context to a modeling operation to propagate and apply them
     * to the operation result.
     *
     * @param target Shape with which the tag track is associated.
     * @param track Tag track definition to store in this context.
     */
    GEOML_API_EXPORT void add_tag_track(Shape const& target, TagTrack const& track);

    /**
     * Return a copy of all tag tracks currently associated with `target` in this context.
     *
     * @param target Shape whose registered tag tracks are queried.
     * @return Vector of registered tag tracks in registration order, or empty if none exist.
     */
    GEOML_API_EXPORT std::vector<TagTrack> get_tag_tracks(Shape const& target) const;

    /**
     * Apply all active tag tracks (`m_remainingSteps > 0`) associated with `target`
     * to `target` and its subshapes in registration order.
     *
     * Applying tracks explicitly does not decrement `m_remainingSteps`.
     *
     * @param target Shape to evaluate and tag.
     */
    GEOML_API_EXPORT void apply_tag_tracks(Shape& target);

private:
    template <typename Derived>
    friend class Operation;

    GEOML_API_EXPORT void propagate_tag_tracks(Shape& result,
                                               std::vector<Shape> const& inputs);

    std::unique_ptr<internal::TagTrackContext> m_track_context;
};

} // namespace geoml

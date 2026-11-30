#include "geoml/modeling/ModelingContext.h"
#include "topology/TagTrackContext.h"

#include <utility>

namespace geoml {

ModelingContext::ModelingContext()
    : m_track_context(std::make_unique<internal::TagTrackContext>())
{}

ModelingContext::~ModelingContext() = default;

ModelingContext::ModelingContext(ModelingContext&&) noexcept = default;

ModelingContext& ModelingContext::operator=(ModelingContext&&) noexcept = default;

void ModelingContext::add_tag_track(Shape const& target, TagTrack const& track)
{
    if (!m_track_context) {
        m_track_context = std::make_unique<internal::TagTrackContext>();
    }
    m_track_context->add_tag_track(target, track);
}

std::vector<TagTrack> ModelingContext::get_tag_tracks(Shape const& target) const
{
    if (!m_track_context) {
        return {};
    }
    return m_track_context->get_tag_tracks(target);
}

void ModelingContext::apply_tag_tracks(Shape& target)
{
    if (!m_track_context) {
        return;
    }
    m_track_context->apply_tag_tracks(target);
}

void ModelingContext::propagate_tag_tracks(Shape& result, std::vector<Shape> const& inputs)
{
    if (!m_track_context) {
        return;
    }
    m_track_context->propagate(result, inputs);
}

} // namespace geoml

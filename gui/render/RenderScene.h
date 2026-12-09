#pragma once
// Render: what the ray marching renderer draws. SDF solids are ray marched; BRep shapes are rasterized from
// their triangulation (crisp edges) and cast shadows through coarse distance grids, so both kinds share
// one lighting model: soft shadows, ambient occlusion, glossy reflections.

#include "sdf/SdfGrid.h"

#include <memory>
#include <vector>

namespace gui
{

struct RenderColor
{
    float r = 0.7f, g = 0.7f, b = 0.7f;
};

struct RenderSdfItem
{
    int objectId = -1;
    sdf::NodePtr node;
    RenderColor color;
};

struct RenderMeshItem
{
    int objectId = -1;
    std::shared_ptr<sdf::TriangleMesh const> mesh; // with vertex normals
    sdf::GridPtr caster;                           // coarse distance grid for shadows, may be null
    RenderColor color;
};

struct RenderScene
{
    std::vector<RenderSdfItem> sdfs;
    std::vector<RenderMeshItem> meshes;

    /// The box of everything; empty for an empty scene.
    sdf::Box3 bounds() const
    {
        sdf::Box3 b;
        for (auto const& s : sdfs) {
            b.add(s.node->bounds());
        }
        for (auto const& m : meshes) {
            b.add(m.mesh->bounds());
        }
        return b;
    }
    bool empty() const { return sdfs.empty() && meshes.empty(); }
};

/// How the renderer draws the scene.
struct RenderSettings
{
    enum class Mode
    {
        Studio, // materials, soft shadows, reflections
        Clay,   // matte white: reads the shape
        XRay,   // material thickness along the view rays: shows the inside of SDF solids
        Field   // the signed distance on the section plane, with iso-lines; the solids in clay
    };
    enum class Material
    {
        PolishedMetal,
        BrushedMetal,
        Ceramic,
        Plastic
    };

    Mode mode = Mode::Studio;
    Material material = Material::BrushedMetal;

    // section: removes everything on the positive side of a plane normal to an axis
    bool cut = false;
    int cutAxis = 0;          // 0 x, 1 y, 2 z
    double cutPosition = 0.5; // 0..1 across the scene box
    bool cutFlip = false;

    double sunAzimuth = 35;   // degrees, around z
    double sunElevation = 50; // degrees above the ground
    double exposure = 1.0;

    // the surfaces of SDF solids are drawn at this distance (offset > 0: outside): equidistant surfaces
    double offset = 0.0;
    // the distance between the iso-lines of the distance field mode (0: automatic)
    double isoStep = 0.0;
    bool ground = true;
    int maxSamples = 256;
};

} // namespace gui

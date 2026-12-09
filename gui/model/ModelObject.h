#pragma once
// Model: an object of the document. It remembers the operation and arguments that created it
// (its recipe), so it can be recomputed whenever an argument or an input object changes.

#include "model/Value.h"
#include "sdf/Sdf.h"

#include <geoml/curves/BlendCurve.h>
#include <geoml/naming_choosing/Shape.h>
#include <geoml/surfaces/BlendSurface.h>
#include <geoml/transformations/Transform.h>

#include <Geom_Curve.hxx>
#include <Geom_Surface.hxx>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace gui
{

enum class ObjectKind
{
    None,
    Shape,
    Curve,
    Surface,
    Point,
    Vector,
    PointList,
    PointGrid,
    Transform,
    Predicate,
    BlendCurveConnection,
    BlendSurfaceConnection,
    Scalar,
    Number,
    Sdf
};

/// The result of an operation. Query results (booleans, counts, ...) are kept as text; numbers that can be
/// wired into numeric parameters (sliders, math) are doubles; SDF solids are node trees.
using Payload = std::variant<std::monostate, geoml::Shape, Handle(Geom_Curve), Handle(Geom_Surface), gp_Pnt, gp_Vec,
                             PointList, PointGrid, std::shared_ptr<geoml::Transform>,
                             std::shared_ptr<geoml::ShapePredicate>, std::shared_ptr<geoml::BlendCurveConnection>,
                             std::shared_ptr<geoml::BlendSurfaceConnection>, std::string, double, sdf::NodePtr>;

ObjectKind kindOf(Payload const& payload);
std::string kindName(ObjectKind kind);

struct Color
{
    double r = 0.2, g = 0.45, b = 0.75;
};

struct ModelObject
{
    int id = -1;
    std::string name;

    // the recipe
    std::string operationId;
    std::vector<Value> arguments;

    // the evaluated result
    Payload result;
    std::string error;

    // the result as a geoml::Shape, for every kind that has a geometric shape (shapes, curves, surfaces, points,
    // connections). Sub-shape references and the 3D view both use it, so they agree on sub-shape indices.
    std::optional<geoml::Shape> shape;

    bool visible = true;
    Color color;

    // the position of the object's node in the node editor; set when the user moves it
    bool hasNodePosition = false;
    double nodeX = 0.0, nodeY = 0.0;

    ObjectKind kind() const { return kindOf(result); }
    bool ok() const { return error.empty(); }
    /// Is the object drawn in the 3D view (a shape, or an SDF through its preview mesh)? Only these have a
    /// visibility switch.
    bool displayable() const { return shape.has_value() || std::holds_alternative<sdf::NodePtr>(result); }
};

} // namespace gui

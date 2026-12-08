// geoml/primitives/modeling.hpp, geoml/boolean_ops/modeling.hpp and the Shape class

#include "operations/Operations.h"

#include <geoml/boolean_ops/modeling.hpp>
#include <geoml/primitives/modeling.hpp>

#include <BRepBuilderAPI_MakeVertex.hxx>

namespace gui
{

void registerShapeOperations(OperationRegistry& r)
{
    // ---- primitives

    addOperation(
        r, "Primitives", "create_box", "Shape create_box(double dx, double dy, double dz)",
        "Creates a box with one corner in the origin.",
        {
            param::real("dx", 2, "Size in x", 1e-6, 1e6),
            param::real("dy", 1, "Size in y", 1e-6, 1e6),
            param::real("dz", 1, "Size in z", 1e-6, 1e6),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::create_box(a.real("dx"), a.real("dy"), a.real("dz"));
        });

    addOperation(
        r, "Primitives", "create_cylinder", "Shape create_cylinder(double radius, double height)",
        "Creates a cylinder around the z-axis, starting in the origin.",
        {
            param::real("radius", 0.5, "Radius", 1e-6, 1e6),
            param::real("height", 2, "Height", 1e-6, 1e6),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::create_cylinder(a.real("radius"), a.real("height"));
        });

    addOperation(
        r, "Primitives", "point", "gp_Pnt(x, y, z)", "A point, e.g. to look at or to revolve.",
        {param::point("point", gp_Pnt(0, 0, 0), "x y z")},
        [](Arguments const& a) -> OperationResult { return a.point("point"); });

    addOperation(
        r, "Primitives", "points", "std::vector<gp_Pnt>", "A list of points, e.g. to look at interpolation input.",
        {param::pointList("points", {gp_Pnt(0, 0, 0), gp_Pnt(1, 1, 0)}, "One point per line: x y z")},
        [](Arguments const& a) -> OperationResult { return a.pointList("points"); });

    // ---- boolean operations

    addOperation(
        r, "Boolean operations", "boolean_subtract",
        "Shape boolean_subtract(Shape const& shape, Shape const& cutting_tool)   (operator-)",
        "Subtracts the cutting tool from the shape. The result keeps the shape history.",
        {
            param::ref("shape", "The shape to cut"),
            param::ref("cutting_tool", "The tool"),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::boolean_subtract(a.shape("shape"), a.shape("cutting_tool"));
        },
        {"shape", "cutting_tool"});

    addOperation(
        r, "Boolean operations", "boolean_union",
        "Shape boolean_union(Shape const& shape_1, Shape const& shape_2)   (operator+)",
        "Fuses two shapes. The result keeps the shape history.",
        {
            param::ref("shape_1", "First shape"),
            param::ref("shape_2", "Second shape"),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::boolean_union(a.shape("shape_1"), a.shape("shape_2"));
        },
        {"shape_1", "shape_2"});
}

} // namespace gui

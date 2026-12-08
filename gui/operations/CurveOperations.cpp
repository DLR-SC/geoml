// geoml/curves/curves.h and geoml/geom_topo_conversions/geom_topo_conversions.h

#include "operations/Operations.h"

#include <geoml/curves/curves.h>
#include <geoml/geom_topo_conversions/geom_topo_conversions.h>

namespace gui
{

void registerCurveOperations(OperationRegistry& r)
{
    addOperation(
        r, "Curves", "nurbs_curve",
        "Handle(Geom_BSplineCurve) nurbs_curve(control_points, weights, knots, multiplicities, degree, periodic)",
        "Creates a NURBS curve from its control points, weights, knots and knot multiplicities.\n"
        "For a non-periodic curve: number of control points = sum(multiplicities) - degree - 1.",
        {
            param::pointList("control_points", {gp_Pnt(0, 0, 0), gp_Pnt(1, 2, 0), gp_Pnt(3, 2, 0), gp_Pnt(4, 0, 0)},
                             "One control point per line: x y z"),
            param::realList("weights", {1, 1, 1, 1}, "One weight per control point"),
            param::realList("knots", {0, 1}, "Distinct knot values, increasing"),
            param::intList("multiplicities", {4, 4}, "Multiplicity of each knot"),
            param::integer("degree", 3, "Polynomial degree", 1, 25),
            param::boolean("periodic", false, "Periodic curve"),
        },
        [](Arguments const& a) -> OperationResult {
            return Handle(Geom_Curve)(geoml::nurbs_curve(a.pointList("control_points"), a.realList("weights"),
                                                         a.realList("knots"), a.intList("multiplicities"),
                                                         a.integer("degree"), a.boolean("periodic")));
        });

    addOperation(
        r, "Curves", "interpolate_points_to_b_spline_curve",
        "Handle(Geom_BSplineCurve) interpolate_points_to_b_spline_curve(points, degree, continuousIfClosed, parameters)",
        "Interpolates the points by a B-spline curve.\n"
        "Leave 'parameters' empty to let geoml choose the curve parameters of the points.",
        {
            param::pointList("points", {gp_Pnt(0, 0, 0), gp_Pnt(1, 1, 0), gp_Pnt(2, 0, 0.5), gp_Pnt(3, 1, 1)},
                             "One point per line: x y z"),
            param::integer("degree", 3, "Maximum degree", 1, 25),
            param::boolean("continuousIfClosed", false, "Join continuously if the first and last point coincide"),
            param::realList("parameters", {}, "Optional curve parameter of each point"),
        },
        [](Arguments const& a) -> OperationResult {
            return Handle(Geom_Curve)(geoml::interpolate_points_to_b_spline_curve(
                a.pointList("points"), a.integer("degree"), a.boolean("continuousIfClosed"), a.realList("parameters")));
        });

    addOperation(
        r, "Conversions", "CurveToEdge", "TopoDS_Edge CurveToEdge(const Handle(Geom_Curve)& curve)",
        "Converts a curve into an edge.",
        {param::ref("curve", "A curve or an edge", TopAbs_EDGE)},
        [](Arguments const& a) -> OperationResult { return geoml::Shape(geoml::CurveToEdge(a.curve("curve"))); },
        {"curve"});

    addOperation(
        r, "Conversions", "EdgeToCurve", "Handle(Geom_Curve) EdgeToCurve(TopoDS_Edge const& edge)",
        "Returns the curve of an edge.",
        {param::ref("edge", "An edge (pick one in the 3D view)", TopAbs_EDGE)},
        [](Arguments const& a) -> OperationResult { return geoml::EdgeToCurve(a.edge("edge")); });

    addOperation(
        r, "Conversions", "SurfaceToFace", "TopoDS_Face SurfaceToFace(const Handle(Geom_Surface)& surface, Standard_Real tolDegEd)",
        "Converts a surface into a face.",
        {
            param::ref("surface", "A surface or a face", TopAbs_FACE),
            param::real("tolDegEd", 1e-6, "Tolerance for degenerated edges", 0, 1),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::SurfaceToFace(a.surface("surface"), a.real("tolDegEd")));
        },
        {"surface"});
}

} // namespace gui

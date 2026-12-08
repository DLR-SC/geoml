// geoml/surfaces/surfaces.h

#include "operations/Operations.h"

#include <geoml/surfaces/surfaces.h>

namespace gui
{

void registerSurfaceOperations(OperationRegistry& r)
{
    addOperation(
        r, "Surfaces", "interpolate_curve_network",
        "Handle(Geom_BSplineSurface) interpolate_curve_network(ucurves, vcurves, tolerance)",
        "Interpolates a network of curves by a B-spline surface (Gordon method).\n"
        "The u-curves and v-curves must intersect each other within the tolerance.",
        {
            param::refList("ucurves", "Curves (or edges) in u-direction", TopAbs_EDGE),
            param::refList("vcurves", "Curves (or edges) in v-direction, intersecting the u-curves", TopAbs_EDGE),
            param::real("tolerance", 1e-4, "Intersection tolerance", 0, 10),
        },
        [](Arguments const& a) -> OperationResult {
            return Handle(Geom_Surface)(
                geoml::interpolate_curve_network(a.curves("ucurves"), a.curves("vcurves"), a.real("tolerance")));
        });

    addOperation(
        r, "Surfaces", "interpolate_curves",
        "Handle(Geom_BSplineSurface) interpolate_curves(curves, max_degree, join_continuously)",
        "Interpolates (skins) the curves by a B-spline surface in v-direction.",
        {
            param::refList("curves", "The section curves (or edges), in order", TopAbs_EDGE),
            param::integer("max_degree", 3, "Maximum degree in v-direction", 1, 25),
            param::boolean("join_continuously", false, "Join continuously if the first and last curve coincide"),
        },
        [](Arguments const& a) -> OperationResult {
            return Handle(Geom_Surface)(geoml::interpolate_curves(a.curves("curves"),
                                                                  static_cast<unsigned int>(a.integer("max_degree")),
                                                                  a.boolean("join_continuously")));
        });

    addOperation(
        r, "Surfaces", "revolving_shape",
        "TopoDS_Shape revolving_shape(profile_shape, start_point_rotation_axis, rotation_axis_direction, angle)",
        "Revolves a profile (point, curve or surface) around an axis.",
        {
            param::ref("profile_shape", "The profile to revolve"),
            param::point("start_point_rotation_axis", gp_Pnt(0, 0, 0), "A point on the rotation axis"),
            param::vector("rotation_axis_direction", gp_Vec(0, 0, 1), "The axis direction"),
            param::real("angle", 2 * M_PI, "Rotation angle in radians", 0, 2 * M_PI, true),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::revolving_shape(a.shape("profile_shape").shape(),
                                                       a.point("start_point_rotation_axis"),
                                                       a.vector("rotation_axis_direction"), a.real("angle")));
        },
        {"profile_shape"});

    addOperation(
        r, "Surfaces", "nurbs_surface",
        "Handle(Geom_BSplineSurface) nurbs_surface(control_points, weights, U_knots, V_knots, U_mults, V_mults, "
        "U_degree, V_degree, U_periodic, V_periodic)",
        "Creates a NURBS surface from a control point net.\n"
        "control_points: one row (U index) per line, the points of a row separated by ';'.",
        {
            param::pointGrid("control_points",
                             "0 0 0; 0 1 0.5; 0 2 0\n1 0 0.5; 1 1 1.5; 1 2 0.5\n2 0 0; 2 1 0.5; 2 2 0",
                             "Rows separated by new lines, points by ';'"),
            param::realGrid("weights", "1 1 1\n1 1 1\n1 1 1", "One weight per control point"),
            param::realList("U_knots", {0, 1}, "Distinct knots in U"),
            param::realList("V_knots", {0, 1}, "Distinct knots in V"),
            param::intList("U_mults", {3, 3}, "Knot multiplicities in U"),
            param::intList("V_mults", {3, 3}, "Knot multiplicities in V"),
            param::integer("U_degree", 2, "Degree in U", 1, 25),
            param::integer("V_degree", 2, "Degree in V", 1, 25),
            param::boolean("U_periodic", false, "Periodic in U"),
            param::boolean("V_periodic", false, "Periodic in V"),
        },
        [](Arguments const& a) -> OperationResult {
            return Handle(Geom_Surface)(geoml::nurbs_surface(
                a.pointGrid("control_points"), a.realGrid("weights"), a.realList("U_knots"), a.realList("V_knots"),
                a.intList("U_mults"), a.intList("V_mults"), a.integer("U_degree"), a.integer("V_degree"),
                a.boolean("U_periodic"), a.boolean("V_periodic")));
        });

    std::vector<ParamSpec> corners = {
        param::point("p_1", gp_Pnt(0, 0, 0), "First corner"),
        param::point("p_2", gp_Pnt(1, 0, 0), "Second corner"),
        param::point("p_3", gp_Pnt(1, 1, 0.3), "Third corner"),
        param::point("p_4", gp_Pnt(0, 1, 0), "Fourth corner"),
    };

    addOperation(
        r, "Surfaces", "create_surface",
        "Handle(Geom_Surface) create_surface(p_1, p_2, p_3, p_4)",
        "Creates a surface from 4 corner points, ordered anti-clockwise.", corners,
        [](Arguments const& a) -> OperationResult {
            return geoml::create_surface(a.point("p_1"), a.point("p_2"), a.point("p_3"), a.point("p_4"));
        });

    addOperation(
        r, "Surfaces", "create_face", "TopoDS_Face create_face(p_1, p_2, p_3, p_4)",
        "Creates a face from 4 corner points, ordered anti-clockwise.", corners,
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::create_face(a.point("p_1"), a.point("p_2"), a.point("p_3"), a.point("p_4")));
        });
}

} // namespace gui

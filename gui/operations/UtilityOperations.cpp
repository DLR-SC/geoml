// geoml/utilities/utilities.h

#include "operations/Operations.h"

#include <geoml/utilities/utilities.h>

namespace gui
{

void registerUtilityOperations(OperationRegistry& r)
{
    char const* cat = "Utilities";

    addOperation(
        r, cat, "make_fillet", "Shape make_fillet(Shape const& solid, Shape const& edges, Standard_Real radius)",
        "Rounds edges of a solid. 'edges' can be a picked edge or a compound of edges, e.g. from select_subshapes.",
        {
            param::ref("solid", "The solid"),
            param::ref("edges", "The edges to round (pick one, or use select_subshapes)", TopAbs_EDGE),
            param::real("radius", 0.1, "Fillet radius", 1e-6, 100, true),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::make_fillet(a.shape("solid"), a.shape("edges"), a.real("radius"));
        },
        {"solid"});

    addOperation(
        r, cat, "extract_control_points_surface",
        "Array2d<gp_Pnt> extract_control_points_surface(const Handle(Geom_BSplineSurface)& b_spline_surface)",
        "The control points of a B-spline surface (or of the surface of a face).",
        {param::ref("b_spline_surface", "A B-spline surface or face", TopAbs_FACE)},
        [](Arguments const& a) -> OperationResult {
            return geoml::extract_control_points_surface(a.bsplineSurface("b_spline_surface"));
        });

    addOperation(
        r, cat, "extract_control_point_vector_in_U_direction",
        "std::vector<gp_Pnt> extract_control_point_vector_in_U_direction(b_spline_surface, int j)",
        "The control points of a B-spline surface along U, at V-index j (0-based).",
        {param::ref("b_spline_surface", "A B-spline surface or face", TopAbs_FACE),
         param::integer("j", 0, "V-index, 0-based", 0, 10000)},
        [](Arguments const& a) -> OperationResult {
            return geoml::extract_control_point_vector_in_U_direction(a.bsplineSurface("b_spline_surface"),
                                                                       a.integer("j"));
        });

    addOperation(
        r, cat, "extract_control_point_vector_in_V_direction",
        "std::vector<gp_Pnt> extract_control_point_vector_in_V_direction(b_spline_surface, int i)",
        "The control points of a B-spline surface along V, at U-index i (0-based).",
        {param::ref("b_spline_surface", "A B-spline surface or face", TopAbs_FACE),
         param::integer("i", 0, "U-index, 0-based", 0, 10000)},
        [](Arguments const& a) -> OperationResult {
            return geoml::extract_control_point_vector_in_V_direction(a.bsplineSurface("b_spline_surface"),
                                                                       a.integer("i"));
        });
}

} // namespace gui

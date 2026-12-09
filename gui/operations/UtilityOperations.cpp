// geoml/utilities/utilities.h

#include "operations/Operations.h"

#include <geoml/utilities/utilities.h>

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <ShapeAnalysis_FreeBounds.hxx>
#include <ShapeFix_Solid.hxx>
#include <BRep_Tool.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_HSequenceOfShape.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopoDS.hxx>

#include <stdexcept>

namespace
{

// closes the planar boundary loops of a surface with planar faces, sews everything and makes a solid
TopoDS_Shape makeSolid(TopoDS_Shape const& shape, double tolerance)
{
    BRepBuilderAPI_Sewing sewing(tolerance);
    sewing.Add(shape);
    // the free edges: on one face only, and not a seam of it
    TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
    Handle(TopTools_HSequenceOfShape) freeEdges = new TopTools_HSequenceOfShape;
    for (int i = 1; i <= edgeFaces.Extent(); ++i) {
        TopoDS_Edge edge = TopoDS::Edge(edgeFaces.FindKey(i));
        TopTools_ListOfShape const& faces = edgeFaces(i);
        if (faces.Extent() == 1 && !BRep_Tool::IsClosed(edge, TopoDS::Face(faces.First())) &&
            !BRep_Tool::Degenerated(edge)) {
            freeEdges->Append(edge);
        }
    }
    Handle(TopTools_HSequenceOfShape) wires;
    ShapeAnalysis_FreeBounds::ConnectEdgesToWires(freeEdges, tolerance, false, wires);
    int caps = 0;
    for (int i = 1; !wires.IsNull() && i <= wires->Length(); ++i) {
        BRepBuilderAPI_MakeFace face(TopoDS::Wire(wires->Value(i)), true);
        if (!face.IsDone()) {
            throw std::runtime_error("an open end is not planar: it cannot be capped");
        }
        sewing.Add(face.Face());
        ++caps;
    }
    sewing.Perform();
    TopoDS_Shape sewn = sewing.SewedShape();
    BRepBuilderAPI_MakeSolid solid;
    int shells = 0;
    for (TopExp_Explorer e(sewn, TopAbs_SHELL); e.More(); e.Next()) {
        solid.Add(TopoDS::Shell(e.Current()));
        ++shells;
    }
    if (shells == 0) {
        throw std::runtime_error("sewing gave no shell (" + std::to_string(caps) + " caps, shape type " +
                                 std::to_string(int(sewn.ShapeType())) + ")");
    }
    ShapeFix_Solid fix(solid.Solid());
    fix.Perform();
    TopoDS_Shape result = fix.Solid();
    return result;
}

} // namespace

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
        r, cat, "make_solid (cap planar ends)", "TopoDS_Solid make_solid(Shape const& surfaces, double tolerance)",
        "Closes the open, planar ends of a surface (e.g. a loft through closed sections) with planar faces, sews "
        "the faces and makes an oriented solid.",
        {
            param::ref("surfaces", "A face or shell with planar open ends"),
            param::real("tolerance", 1e-4, "Sewing tolerance", 1e-9, 1),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(makeSolid(TopoDS_Shape(a.shape("surfaces")), a.real("tolerance")));
        },
        {"surfaces"});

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

#include "controller/Examples.h"

#include "model/Document.h"

#include <BRep_Tool.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>

#include <cmath>
#include <functional>
#include <stdexcept>

namespace gui
{

namespace
{

// the 1-based index of the edge of an object whose midpoint is closest to point
int edgeNear(Document const& doc, int id, gp_Pnt const& point)
{
    ModelObject const* object = doc.object(id);
    if (!object || !object->shape) {
        throw std::runtime_error("example: object " + std::to_string(id) + " has no shape");
    }
    TopTools_IndexedMapOfShape map;
    TopExp::MapShapes(object->shape->shape(), TopAbs_EDGE, map);
    int best = -1;
    double bestDistance = 1e100;
    for (int i = 1; i <= map.Extent(); ++i) {
        double f, l;
        Handle(Geom_Curve) c = BRep_Tool::Curve(TopoDS::Edge(map(i)), f, l);
        if (c.IsNull()) {
            continue;
        }
        double d = c->Value(0.5 * (f + l)).Distance(point);
        if (d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

ObjectRef edgeRef(Document const& doc, int id, gp_Pnt const& point)
{
    return ObjectRef{id, TopAbs_EDGE, edgeNear(doc, id, point)};
}

// lofts a patch through four copies of a profile, shifted along y; returns the surface id
int patch(Document& doc, std::string const& name, std::vector<std::pair<double, std::function<double(double)>>> profile)
{
    RefList sections;
    for (int i = 0; i < 4; ++i) {
        double y = i;
        PointList points;
        for (auto const& [x, z] : profile) {
            points.push_back(gp_Pnt(x, y, z(y)));
        }
        int section = doc.addObject("Curves/interpolate_points_to_b_spline_curve", {points, 2, false, RealList{}},
                                    name + " section " + std::to_string(i + 1));
        doc.setVisible(section, false);
        sections.push_back(ObjectRef{section});
    }
    return doc.addObject("Surfaces/interpolate_curves", {sections, 3, false}, name);
}

int lowerPatch(Document& doc)
{
    return patch(doc, "lower patch",
                 {{0.0, [](double) { return 0.0; }},
                  {1.0, [](double) { return 0.35; }},
                  {2.0, [](double y) { return 0.2 + 0.15 * std::sin(y); }}});
}

int upperPatch(Document& doc)
{
    return patch(doc, "upper patch",
                 {{4.0, [](double y) { return 1.5 - 0.1 * y; }},
                  {5.0, [](double) { return 1.9; }},
                  {6.0, [](double) { return 1.7; }}});
}

std::vector<Value> connectionArgs(ObjectRef face, ObjectRef edge, int continuity)
{
    return {face, edge, continuity, true, 1.0, 1.0};
}

int blendSurfacePlayground(Document& doc)
{
    int lower = lowerPatch(doc);
    int upper = upperPatch(doc);
    std::vector<Value> args = connectionArgs(ObjectRef{lower}, edgeRef(doc, lower, gp_Pnt(2.0, 1.5, 0.3)), 2);
    auto end = connectionArgs(ObjectRef{upper}, edgeRef(doc, upper, gp_Pnt(4.0, 1.5, 1.35)), 2);
    args.insert(args.end(), end.begin(), end.end());
    args.push_back(21);
    return doc.addObject("Blending/blend_surface (all parameters)", args, "blend surface");
}

int blendSurfaceConnections(Document& doc)
{
    int lower = lowerPatch(doc);
    int upper = upperPatch(doc);
    int start = doc.addObject("Blending/BlendSurfaceConnection",
                              connectionArgs(ObjectRef{lower}, edgeRef(doc, lower, gp_Pnt(2.0, 1.5, 0.3)), 1),
                              "start connection");
    int end = doc.addObject("Blending/BlendSurfaceConnection",
                            connectionArgs(ObjectRef{upper}, edgeRef(doc, upper, gp_Pnt(4.0, 1.5, 1.35)), 2),
                            "end connection");
    int surface = doc.addObject("Blending/BlendSurface", {ObjectRef{start}, ObjectRef{end}, 21}, "blend (BlendSurface)");
    doc.setColor(surface, Color{0.45, 0.75, 0.5});
    doc.addObject("Utilities/extract_control_points_surface", {ObjectRef{surface}}, "blend control points");
    return start;
}

int blendCurvePlayground(Document& doc)
{
    int a = doc.addObject("Curves/interpolate_points_to_b_spline_curve",
                          {PointList{gp_Pnt(0, 0, 0), gp_Pnt(1, 0, 0), gp_Pnt(2, 1, 0)}, 2, false, RealList{}},
                          "start curve");
    int b = doc.addObject("Curves/interpolate_points_to_b_spline_curve",
                          {PointList{gp_Pnt(4, 3, 0), gp_Pnt(5, 4, 0), gp_Pnt(6, 4, 0)}, 2, false, RealList{}},
                          "end curve");
    std::vector<Value> args = {ObjectRef{a}, gp_Pnt(2, 1, 0), 1, true, 1.0, 1.0,
                               ObjectRef{b}, gp_Pnt(4, 3, 0), 1, true, 1.0, 1.0};
    return doc.addObject("Blending/blend_curve (all parameters)", args, "blend curve");
}

int modelingWithHistory(Document& doc)
{
    int box = doc.addObject("Primitives/create_box", {2.0, 1.0, 1.0}, "box");
    int cylinder = doc.addObject("Primitives/create_cylinder", {0.3, 2.0}, "cylinder");
    int moved = doc.addObject("Transformations/translate (shape)", {ObjectRef{cylinder}, gp_Vec(1, 0.5, -0.5), 1.0},
                              "drill");
    int cut = doc.addObject("Boolean operations/boolean_subtract", {ObjectRef{box}, ObjectRef{moved}}, "box with hole");

    // round one edge of the box
    int filleted = doc.addObject("Utilities/make_fillet",
                                 {ObjectRef{cut}, edgeRef(doc, cut, gp_Pnt(2.0, 0.5, 1.0)), 0.2}, "filleted");

    // choose the faces of the hole: faces that descend from the drill
    int isFace = doc.addObject("Predicates/is_face", {}, "is_face");
    int fromDrill = doc.addObject("Predicates/is_descendent_of_subshape_in", {ObjectRef{moved}, 1000000},
                                  "is_descendent_of_subshape_in drill");
    int both = doc.addObject("Predicates/operator&& (and)", {ObjectRef{isFace}, ObjectRef{fromDrill}}, "hole faces?");
    int hole = doc.addObject("Shape (naming & choosing)/select_subshapes",
                             {ObjectRef{filleted}, ObjectRef{both}, 1000000}, "hole faces");
    doc.setColor(hole, Color{0.85, 0.2, 0.2});
    return hole;
}

int curveNetwork(Document& doc)
{
    RefList u, v;
    for (int i = 0; i < 3; ++i) {
        double y = i;
        int c = doc.addObject("Curves/interpolate_points_to_b_spline_curve",
                              {PointList{gp_Pnt(0, y, 0), gp_Pnt(1, y, 0.4 + 0.2 * i), gp_Pnt(2, y, 0)}, 2, false,
                               RealList{}},
                              "u-curve " + std::to_string(i + 1));
        u.push_back(ObjectRef{c});
    }
    for (int j = 0; j < 3; ++j) {
        double x = j;
        PointList pts;
        for (int i = 0; i < 3; ++i) {
            pts.push_back(gp_Pnt(x, i, j == 1 ? 0.4 + 0.2 * i : 0.0));
        }
        int c = doc.addObject("Curves/interpolate_points_to_b_spline_curve", {pts, 2, false, RealList{}},
                              "v-curve " + std::to_string(j + 1));
        v.push_back(ObjectRef{c});
    }
    return doc.addObject("Surfaces/interpolate_curve_network", {u, v, 1e-4}, "Gordon surface");
}

} // namespace

QStringList exampleNames()
{
    return {
        QObject::tr("Blend surface playground (all parameters)"),
        QObject::tr("Blend surface with BlendSurfaceConnection objects"),
        QObject::tr("Blend curve playground"),
        QObject::tr("Modeling with history, predicates and fillet"),
        QObject::tr("Curve network (Gordon surface)"),
    };
}

int buildExample(Document& document, int index)
{
    document.clear();
    switch (index) {
    case 0: return blendSurfacePlayground(document);
    case 1: return blendSurfaceConnections(document);
    case 2: return blendCurvePlayground(document);
    case 3: return modelingWithHistory(document);
    case 4: return curveNetwork(document);
    default: return -1;
    }
}

} // namespace gui

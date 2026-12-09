#include "controller/Examples.h"

#include "model/Document.h"

#include <BRep_Tool.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Vec2d.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>

#include <algorithm>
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

// ---- fan with three swept, serrated blades

// blade outline in polar coordinates over the normalized radius rho in [0, 1] (hub to tip), in degrees:
// the leading edge sweeps forward and curls back at the tip (rounded corner), the trailing edge sweeps back
double bladeLeadingDeg(double rho) { return 28.0 + 32.0 * rho - 20.0 * std::pow(rho, 6); }
double bladeTrailingDeg(double rho) { return -24.0 - 24.0 * rho + 6.0 * std::pow(rho, 6); }

constexpr double fanHubRadius = 0.3;
constexpr double fanBladeRoot = 0.24; // inside the hub
constexpr double fanBladeTip = 1.0;

double fanRho(double r) { return (r - fanBladeRoot) / (fanBladeTip - fanBladeRoot); }

// a point of the blade at radius r and chord fraction t (0: leading edge, 1: trailing edge)
gp_Pnt bladePoint(double r, double t)
{
    double rho = fanRho(r);
    double le = bladeLeadingDeg(rho) * M_PI / 180.0;
    double te = bladeTrailingDeg(rho) * M_PI / 180.0;
    double theta = le + t * (te - le);
    double chord = r * (le - te);
    double pitch = std::tan((32.0 - 14.0 * rho) * M_PI / 180.0); // steeper near the hub
    double z = (0.5 - t) * chord * pitch                          // pitch: leading edge in front
               + 0.09 * chord * std::sin(M_PI * t)                // camber
               + 0.10 * std::pow(rho, 3);                         // the outer blade bends forward
    return gp_Pnt(r * std::cos(theta), r * std::sin(theta), z);
}

int fan(Document& doc)
{
    Color const bladeColor{0.07, 0.07, 0.08};
    Color const hubColor{0.30, 0.30, 0.33};

    // one blade: a loft through chordwise sections at increasing radius
    RefList sections;
    int const nSections = 7;
    for (int i = 0; i < nSections; ++i) {
        double r = fanBladeRoot + (fanBladeTip - fanBladeRoot) * i / (nSections - 1);
        PointList points;
        for (int j = 0; j <= 8; ++j) {
            points.push_back(bladePoint(r, j / 8.0));
        }
        int section = doc.addObject("Curves/interpolate_points_to_b_spline_curve", {points, 3, false, RealList{}},
                                    "blade section " + std::to_string(i + 1));
        doc.setVisible(section, false);
        sections.push_back(ObjectRef{section});
    }
    int blade = doc.addObject("Surfaces/interpolate_curves", {sections, 3, false}, "blade");

    // serrated trailing edge: bite scallops out of it with axial cylinders; neighbouring scallops meet in
    // pointed teeth
    double const notchRadius = 0.085;
    double const notchRadii[] = {0.50, 0.66, 0.82};
    int const nNotches = 3;
    for (int k = 0; k < nNotches; ++k) {
        double r = notchRadii[k];
        // center just behind the trailing edge
        double theta = bladeTrailingDeg(fanRho(r)) * M_PI / 180.0 - 0.2 * notchRadius / r;
        int cylinder = doc.addObject("Primitives/create_cylinder", {notchRadius, 1.0},
                                     "notch cutter " + std::to_string(k + 1));
        int cutter = doc.addObject("Transformations/translate (shape)",
                                   {ObjectRef{cylinder}, gp_Vec(r * std::cos(theta), r * std::sin(theta), -0.5), 1.0},
                                   "notch tool " + std::to_string(k + 1));
        blade = doc.addObject("Boolean operations/boolean_subtract", {ObjectRef{blade}, ObjectRef{cutter}},
                              k == nNotches - 1 ? "serrated blade" : "blade notched " + std::to_string(k + 1));
    }

    // three blades
    int rotation = doc.addObject("Transformations/Transform (rotation)", {gp_Pnt(0, 0, 0), gp_Vec(0, 0, 1), 120.0},
                                 "rotation by 120 deg");
    int blades = doc.addObject("Transformations/repeat_shape", {ObjectRef{blade}, ObjectRef{rotation}, 3}, "blades");
    doc.setColor(blades, bladeColor);

    // hub: a cylinder with a recessed, rounded front and a center boss
    double const hubFront = 0.15;
    int body = doc.addObject("Primitives/create_cylinder", {fanHubRadius, 0.42}, "hub cylinder");
    body = doc.addObject("Transformations/translate (shape)", {ObjectRef{body}, gp_Vec(0, 0, hubFront - 0.42), 1.0},
                         "hub body");
    int recessTool = doc.addObject("Primitives/create_cylinder", {0.21, 0.2}, "recess cylinder");
    recessTool = doc.addObject("Transformations/translate (shape)",
                               {ObjectRef{recessTool}, gp_Vec(0, 0, hubFront - 0.06), 1.0}, "recess tool");
    int recessed = doc.addObject("Boolean operations/boolean_subtract", {ObjectRef{body}, ObjectRef{recessTool}},
                                 "hub with recess");
    int rounded = doc.addObject("Utilities/make_fillet",
                                {ObjectRef{recessed}, edgeRef(doc, recessed, gp_Pnt(-fanHubRadius, 0, hubFront)), 0.05},
                                "rounded hub");
    int boss = doc.addObject("Primitives/create_cylinder", {0.08, 0.1}, "boss cylinder");
    boss = doc.addObject("Transformations/translate (shape)", {ObjectRef{boss}, gp_Vec(0, 0, hubFront - 0.07), 1.0},
                         "boss");
    int hub = doc.addObject("Boolean operations/boolean_union", {ObjectRef{rounded}, ObjectRef{boss}}, "hub");
    doc.setColor(hub, hubColor);
    return -1; // nothing selected: show the fan without highlight
}

// ---- node graphs: the documentation examples of history predicates, and a parametric tree driven by sliders

ObjectRef R(int id)
{
    return ObjectRef{id};
}

constexpr int unlimited = 1000000;

// select_subshapes(shape, predicate) followed by unique_element
int selectUnique(Document& doc, int shape, int predicate, std::string const& name)
{
    int all = doc.addObject("Shape (naming & choosing)/select_subshapes", {R(shape), R(predicate), unlimited},
                            name + " (selection)");
    doc.setVisible(all, false);
    int one = doc.addObject("Shape (naming & choosing)/unique_element", {R(all)}, name);
    doc.setVisible(one, false);
    return one;
}

int andOf(Document& doc, int l, int r, std::string const& name)
{
    return doc.addObject("Predicates/operator&& (and)", {R(l), R(r)}, name);
}

// docs/examples/selection_cases_example.cpp: L = (case_1 && selection_1) || (case_2 && selection_2)
//
// A box B, moved along the front upper edge X of a box by d, is subtracted from the box. Modelling intention:
//   case 1, B cuts X:         fillet the edges of the notch on the front face
//   case 2, B does not cut X: fillet X
// The slider d moves B; the history predicate decides the case on every change.
int selectionCases(Document& doc)
{
    int d = doc.addObject("Params/Number slider", {4.0, -3.0, 13.0}, "d (position of B)");

    int box = doc.addObject("Primitives/create_box", {10.0, 6.0, 4.0}, "box");
    int isFront = doc.addObject("Predicates/is_face_at", {1, 0.0, 1e-6}, "is_face_at y = 0");
    int isTop = doc.addObject("Predicates/is_face_at", {2, 4.0, 1e-6}, "is_face_at z = 4");
    int front = selectUnique(doc, box, isFront, "front");
    int top = selectUnique(doc, box, isTop, "top");
    int isEdge = doc.addObject("Predicates/is_edge", {}, "is_edge");
    int ofFront = doc.addObject("Predicates/is_subshape_of", {R(front)}, "is_subshape_of front");
    int ofTop = doc.addObject("Predicates/is_subshape_of", {R(top)}, "is_subshape_of top");
    int xPredicate = andOf(doc, isEdge, andOf(doc, ofFront, ofTop, "of front and top"), "edge of front and top");
    int x = selectUnique(doc, box, xPredicate, "X (front upper edge)");

    // B = box(2, 2, 2) at (d, -1, 3)
    int b0 = doc.addObject("Primitives/create_box", {2.0, 2.0, 2.0}, "B (2 x 2 x 2)");
    int b1 = doc.addObject("Transformations/translate (shape)", {R(b0), gp_Vec(0, -1, 3), 1.0}, "B lifted");
    int b = doc.addObject("Transformations/translate (shape)", {R(b1), gp_Vec(1, 0, 0), R(d)}, "B");
    int result = doc.addObject("Boolean operations/boolean_subtract", {R(box), R(b)}, "box - B");

    // the cases, with a history predicate: B cuts X if the result has a modified descendent of X
    int modifiedX = doc.addObject("Predicates/is_modified_descendent_of", {R(x), unlimited},
                                  "is_modified_descendent_of X");
    int case1 = doc.addObject("Shape (naming & choosing)/has_subshape_that", {R(result), R(modifiedX)},
                              "case 1: B cuts X");

    // selection 1: the edges shared by the front face and the faces from B
    int isFace = doc.addObject("Predicates/is_face", {}, "is_face");
    int fromFront = doc.addObject("Predicates/is_descendent_of", {R(front), unlimited}, "is_descendent_of front");
    int frontNow = selectUnique(doc, result, andOf(doc, isFace, fromFront, "face from front"), "front now");
    int fromB = doc.addObject("Predicates/is_descendent_of_subshape_in", {R(b), unlimited},
                              "is_descendent_of_subshape_in B");
    int facesFromB = doc.addObject("Shape (naming & choosing)/select_subshapes",
                                   {R(result), R(andOf(doc, isFace, fromB, "face from B")), unlimited}, "faces from B");
    doc.setVisible(facesFromB, false);
    int ofFrontNow = doc.addObject("Predicates/is_subshape_of", {R(frontNow)}, "is_subshape_of front now");
    int ofFacesFromB = doc.addObject("Predicates/is_subshape_of", {R(facesFromB)}, "is_subshape_of faces from B");
    int selection1 = andOf(doc, isEdge, andOf(doc, ofFrontNow, ofFacesFromB, "of front now and B"),
                           "selection 1: notch edges");

    // selection 2: the edge X itself
    int fromX = doc.addObject("Predicates/is_descendent_of", {R(x), unlimited}, "is_descendent_of X");
    int selection2 = andOf(doc, isEdge, fromX, "selection 2: X");

    int criterion = doc.addObject("Predicates/select_case (two cases)", {R(case1), R(selection1), R(selection2)},
                                  "L (selection criterion)");
    int edges = doc.addObject("Shape (naming & choosing)/select_subshapes", {R(result), R(criterion), unlimited},
                              "edges to fillet");
    doc.setVisible(edges, false);
    int part = doc.addObject("Utilities/make_fillet", {R(result), R(edges), 0.3}, "part");
    doc.setColor(part, Color{0.95, 0.55, 0.10});
    return d;
}

// docs/examples/shape_history_example.cpp: drill a hole through a box and cut away a corner. History predicates
// find the faces of the result that come from the top face of the box, from the drill or from the corner tool.
int shapeHistory(Document& doc)
{
    int radius = doc.addObject("Params/Number slider", {2.0, 0.5, 4.0}, "drill radius");
    int size = doc.addObject("Params/Number slider", {3.0, 0.5, 6.0}, "corner size");

    int box = doc.addObject("Primitives/create_box", {10.0, 10.0, 10.0}, "box");
    int cylinder = doc.addObject("Primitives/create_cylinder", {R(radius), 12.0}, "cylinder");
    int drill = doc.addObject("Transformations/translate (shape)", {R(cylinder), gp_Vec(5, 5, -1), 1.0}, "drill");

    // the sub-shapes to follow through the modelling operations
    int atTop = doc.addObject("Predicates/is_face_at", {2, 10.0, 1e-6}, "is_face_at z = 10");
    int top = selectUnique(doc, box, atTop, "top");
    int cylindrical = doc.addObject("Predicates/is_cylindrical_face", {}, "is_cylindrical_face");
    int wall = selectUnique(doc, drill, cylindrical, "drill wall");

    // step 1: drill the hole
    int drilled = doc.addObject("Boolean operations/boolean_subtract", {R(box), R(drill)}, "drilled");
    int isFace = doc.addObject("Predicates/is_face", {}, "is_face");
    int fromTop = doc.addObject("Predicates/is_descendent_of", {R(top), unlimited}, "is_descendent_of top");
    int faceFromTop = andOf(doc, isFace, fromTop, "face from top");
    int drilledTop = selectUnique(doc, drilled, faceFromTop, "drilled top");
    doc.addObject("Shape (naming & choosing)/is_modified_descendent_of", {R(drilledTop), R(top), unlimited},
                  "top was modified?");

    // step 2: cut away a corner of size s at (11 - s, 11 - s, 11 - s)
    int corner0 = doc.addObject("Primitives/create_box", {R(size), R(size), R(size)}, "corner box");
    int offset = doc.addObject("Math/a - b", {11.0, R(size)}, "11 - corner size");
    int corner = doc.addObject("Transformations/translate (shape)", {R(corner0), gp_Vec(1, 1, 1), R(offset)},
                               "corner tool");
    int result = doc.addObject("Boolean operations/boolean_subtract", {R(drilled), R(corner)}, "result");
    doc.setVisible(result, false);

    // history predicates follow the history over both steps
    int fromDrill = doc.addObject("Predicates/is_descendent_of_subshape_in", {R(drill), unlimited},
                                  "is_descendent_of_subshape_in drill");
    int fromCorner = doc.addObject("Predicates/is_descendent_of_subshape_in", {R(corner), unlimited},
                                   "is_descendent_of_subshape_in corner");
    int fromTools = doc.addObject("Predicates/operator|| (or)", {R(fromDrill), R(fromCorner)}, "from a tool");
    int toolFaces = doc.addObject("Shape (naming & choosing)/select_subshapes",
                                  {R(result), R(andOf(doc, isFace, fromTools, "face from a tool")), unlimited},
                                  "faces from the tools");
    doc.setColor(toolFaces, Color{0.55, 0.57, 0.62});
    int notFromTools = doc.addObject("Predicates/operator! (not)", {R(fromTools)}, "not from a tool");
    int boxFaces = doc.addObject("Shape (naming & choosing)/select_subshapes",
                                 {R(result), R(andOf(doc, isFace, notFromTools, "face only from the box")), unlimited},
                                 "faces only from the box");
    doc.setColor(boxFaces, Color{0.20, 0.45, 0.75});
    doc.addObject("Shape (naming & choosing)/size", {R(boxFaces)}, "number of box faces");

    int resultTop = selectUnique(doc, result, faceFromTop, "result top");
    int isEdge = doc.addObject("Predicates/is_edge", {}, "is_edge");
    int topEdges = doc.addObject("Shape (naming & choosing)/select_subshapes", {R(resultTop), R(isEdge), unlimited},
                                 "edges of the top face");
    doc.setColor(topEdges, Color{0.95, 0.55, 0.10});
    doc.setVisible(wall, false);
    return radius;
}

// a tree: a trunk and two rings of tilted branches, every dimension a slider
int parametricTree(Document& doc)
{
    int height = doc.addObject("Params/Number slider", {4.0, 1.0, 8.0}, "trunk height");
    int radius = doc.addObject("Params/Number slider", {0.25, 0.05, 0.8}, "trunk radius");
    int angle = doc.addObject("Params/Number slider", {40.0, 0.0, 85.0}, "branch angle");
    int count = doc.addObject("Params/Integer slider", {5, 1, 12}, "branches per ring");
    int ratio = doc.addObject("Params/Number slider", {0.55, 0.2, 0.9}, "branch / trunk ratio");

    int trunk = doc.addObject("Primitives/create_cylinder", {R(radius), R(height)}, "trunk");
    doc.setColor(trunk, Color{0.45, 0.30, 0.18});

    int length = doc.addObject("Math/a * b", {R(height), R(ratio)}, "branch length");
    int thickness = doc.addObject("Math/a * b", {R(radius), R(ratio)}, "branch radius");
    int branch = doc.addObject("Primitives/create_cylinder", {R(thickness), R(length)}, "branch");
    int tilt = doc.addObject("Transformations/Transform (rotation)", {gp_Pnt(0, 0, 0), gp_Vec(1, 0, 0), R(angle)},
                             "tilt");
    int tilted = doc.addObject("Transformations/apply to shape", {R(tilt), R(branch)}, "tilted branch");

    int step = doc.addObject("Math/a / b", {360.0, R(count)}, "angle between branches");
    int spin = doc.addObject("Transformations/Transform (rotation)", {gp_Pnt(0, 0, 0), gp_Vec(0, 0, 1), R(step)},
                             "spin");

    // upper ring at 90 % of the trunk
    int upperHeight = doc.addObject("Math/a * b", {R(height), 0.9}, "upper ring height");
    int upper = doc.addObject("Transformations/translate (shape)", {R(tilted), gp_Vec(0, 0, 1), R(upperHeight)},
                              "upper branch");
    int upperRing = doc.addObject("Transformations/repeat_shape", {R(upper), R(spin), R(count)}, "upper ring");

    // lower ring at 55 %, turned by half a step and with longer branches
    int halfStep = doc.addObject("Math/a / b", {R(step), 2.0}, "half step");
    int turn = doc.addObject("Transformations/Transform (rotation)", {gp_Pnt(0, 0, 0), gp_Vec(0, 0, 1), R(halfStep)},
                             "half turn");
    int longer = doc.addObject("Transformations/Transform (scaling)", {gp_Pnt(0, 0, 0), 1.35}, "longer");
    int lower0 = doc.addObject("Transformations/apply to shape", {R(longer), R(tilted)}, "longer branch");
    int lower1 = doc.addObject("Transformations/apply to shape", {R(turn), R(lower0)}, "turned branch");
    int lowerHeight = doc.addObject("Math/a * b", {R(height), 0.55}, "lower ring height");
    int lower = doc.addObject("Transformations/translate (shape)", {R(lower1), gp_Vec(0, 0, 1), R(lowerHeight)},
                              "lower branch");
    int lowerRing = doc.addObject("Transformations/repeat_shape", {R(lower), R(spin), R(count)}, "lower ring");

    for (int id : {upperRing, lowerRing}) {
        doc.setColor(id, Color{0.30, 0.60, 0.25});
    }
    for (int id : {branch, tilted, lower0}) {
        doc.setVisible(id, false);
    }
    return angle;
}

// ---- an airliner: fair lofts through smooth families of sections

// a section of a lifting surface: leading edge point, chord, thickness and camber ratios, twist (pitch, nose up)
// and bank angle (0: section in the x-z plane as in a wing, 90: in the x-y plane as in a fin)
struct LiftingSection
{
    gp_Pnt leadingEdge;
    double chord;
    double thickness;
    double camber;
    double twistDeg;
    double bankDeg;
};

// a NACA 4-digit-like profile with a closed trailing edge, from the trailing edge over the upper side to the
// leading edge and back over the lower side; cosine spacing clusters the points at the nose
PointList airfoilPoints(LiftingSection const& s, int perSide = 14)
{
    double tau = s.twistDeg * M_PI / 180.0, phi = s.bankDeg * M_PI / 180.0;
    gp_Vec chordDir(std::cos(tau), 0, -std::sin(tau));
    gp_Vec upDir(std::sin(tau), 0, std::cos(tau));
    auto bank = [phi](gp_Vec const& v) {
        return gp_Vec(v.X(), v.Y() * std::cos(phi) - v.Z() * std::sin(phi), v.Y() * std::sin(phi) + v.Z() * std::cos(phi));
    };
    chordDir = bank(chordDir);
    upDir = bank(upDir);

    auto thickness = [&](double x) {
        return 5.0 * s.thickness *
               (0.2969 * std::sqrt(x) - 0.1260 * x - 0.3516 * x * x + 0.2843 * x * x * x - 0.1036 * x * x * x * x);
    };
    auto camber = [&](double x) {
        double m = s.camber, p = 0.4;
        return x < p ? m / (p * p) * (2 * p * x - x * x) : m / ((1 - p) * (1 - p)) * (1 - 2 * p + 2 * p * x - x * x);
    };
    PointList points;
    auto add = [&](double x, double y) { points.push_back(s.leadingEdge.Translated(chordDir * (x * s.chord) + upDir * (y * s.chord))); };
    for (int i = 0; i <= perSide; ++i) { // upper side, trailing edge to leading edge
        double x = 0.5 * (1 + std::cos(M_PI * i / perSide));
        add(x, camber(x) + thickness(x));
    }
    for (int i = perSide - 1; i >= 0; --i) { // lower side, leading edge to trailing edge
        double x = 0.5 * (1 + std::cos(M_PI * i / perSide));
        add(x, camber(x) - thickness(x));
    }
    points.back() = points.front(); // a sharp, closed trailing edge
    return points;
}

// lofts a surface through section curves; the section curves are hidden
int loft(Document& doc, std::string const& name, std::vector<PointList> const& sections, int degree = 3,
         bool closedSections = false)
{
    RefList curves;
    for (size_t i = 0; i < sections.size(); ++i) {
        int c = doc.addObject("Curves/interpolate_points_to_b_spline_curve",
                              {sections[i], 3, closedSections, RealList{}}, name + " section " + std::to_string(i + 1));
        doc.setVisible(c, false);
        curves.push_back(ObjectRef{c});
    }
    return doc.addObject("Surfaces/interpolate_curves", {curves, degree, false}, name);
}

int liftingSurface(Document& doc, std::string const& name, std::vector<LiftingSection> const& sections, int degree = 3)
{
    std::vector<PointList> points;
    for (auto const& s : sections) {
        points.push_back(airfoilPoints(s));
    }
    return loft(doc, name, points, degree);
}

double smoothRamp(double u, double width)
{
    return 0.5 * (u + std::sqrt(u * u + width * width)) - 0.5 * width;
}

double smoothStep(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// fuselage: elliptic sections with a drooping, blunt nose and an upswept tail cone
constexpr double fuselageRadius = 2.0;
constexpr double noseLength = 6.5;
constexpr double tailStart = 23.5;
constexpr double fuselageLength = 37.6;

PointList fuselageSection(double x, int n = 28)
{
    double R = fuselageRadius;
    double w, zt, zb;
    if (x <= noseLength) {
        double s = x / noseLength;
        double f = std::sqrt(1 - (1 - s) * (1 - s)); // an elliptic nose
        double tip = -0.55;
        double fTop = std::pow(f, 1.25); // the cockpit side is longer: a more pointed upper nose
        w = R * f;
        zt = tip + (R - tip) * fTop;
        zb = tip - (R + tip) * f;
    }
    else if (x <= tailStart) {
        w = R, zt = R, zb = -R;
    }
    else {
        double t = (x - tailStart) / (fuselageLength - tailStart);
        w = R * (1 - 0.86 * std::pow(t, 1.6));
        zt = R - (R - 1.55) * std::pow(t, 2.2);
        zb = -R + 3.05 * std::pow(t, 1.35);
    }
    double zc = 0.5 * (zt + zb), h = 0.5 * (zt - zb);
    PointList points;
    for (int k = 0; k <= n; ++k) {
        double a = M_PI + 2 * M_PI * k / n; // start at the bottom: the seam of the closed sections is underneath
        // slightly flattened sides (superellipse) look like a pressurized cabin with a floor
        double c = std::cos(a), sn = std::sin(a);
        double e = 2.3;
        double sc = std::copysign(std::pow(std::abs(c), 2.0 / e), c);
        double ss = std::copysign(std::pow(std::abs(sn), 2.0 / e), sn);
        points.push_back(gp_Pnt(x, w * ss, zc + h * sc));
    }
    points.back() = points.front();
    return points;
}

// the main wing with a Yehudi (unswept inner trailing edge), washout and a blended winglet
std::vector<LiftingSection> wingSections()
{
    double x0 = 13.0, y0 = 0.9, z0 = -1.25;
    double sweep0 = 27.0, dihedral = 5.0;
    double s1 = 16.4;                     // end of the straight wing along the span line
    double arcRadius = 1.0, phi1 = 78.0;  // the winglet bends up on an arc
    double arcLength = arcRadius * (phi1 - dihedral) * M_PI / 180.0;
    double sEnd = s1 + arcLength + 1.5;

    auto mainChord = [&](double s) {
        double xle = x0 + std::tan(sweep0 * M_PI / 180) * s;
        double xte = x0 + 7.0 + 0.0875 * s + 0.157 * smoothRamp(s - 6.3, 1.5);
        return xte - xle;
    };
    double c1 = mainChord(s1);
    double dc1 = (mainChord(s1 + 1e-4) - mainChord(s1 - 1e-4)) / 2e-4;
    double L = sEnd - s1;
    double a = (0.62 - c1 - dc1 * L) / (L * L);

    std::vector<double> stations = {0.0, 1.3, 2.8, 4.4, 6.0, 7.7, 9.5, 11.3, 13.1, 14.8, s1};
    for (double f : {0.25, 0.5, 0.75, 1.0}) {
        stations.push_back(s1 + f * arcLength);
    }
    for (double f : {0.5, 1.0, 1.5}) {
        stations.push_back(s1 + arcLength + f);
    }

    std::vector<LiftingSection> sections;
    for (double s : stations) {
        // span line in the y-z plane: straight with dihedral, then an arc up into the winglet
        double phi, y, z;
        double d0 = dihedral * M_PI / 180;
        if (s <= s1) {
            phi = dihedral;
            y = y0 + s * std::cos(d0);
            z = z0 + s * std::sin(d0);
        }
        else {
            double ya = y0 + s1 * std::cos(d0), za = z0 + s1 * std::sin(d0);
            double cy = ya - arcRadius * std::sin(d0), cz = za + arcRadius * std::cos(d0);
            double arc = std::min(s - s1, arcLength);
            double p = d0 + arc / arcRadius;
            y = cy + arcRadius * std::sin(p);
            z = cz - arcRadius * std::cos(p);
            phi = p * 180 / M_PI;
            if (s - s1 > arcLength) {
                y += (s - s1 - arcLength) * std::cos(p);
                z += (s - s1 - arcLength) * std::sin(p);
            }
        }
        // leading edge: the sweep grows in the winglet (integrated in small steps)
        double xle = x0;
        int steps = 200;
        for (int i = 0; i < steps; ++i) {
            double si = (i + 0.5) * s / steps;
            double sweep = sweep0 + 20.0 * smoothStep((si - s1) / L);
            xle += std::tan(sweep * M_PI / 180) * s / steps;
        }
        double chord = s <= s1 ? mainChord(s) : c1 + dc1 * (s - s1) + a * (s - s1) * (s - s1);
        double eta = std::min(s / s1, 1.0);
        double w = s <= s1 ? 0.0 : (s - s1) / L;
        double thickness = 0.155 - 0.045 * eta - 0.02 * w;
        double camber = 0.022 - 0.008 * eta - 0.012 * w;
        double twist = 2.5 - 5.0 * eta;
        sections.push_back({gp_Pnt(xle, y, z), chord, thickness, camber, twist, phi});
    }
    return sections;
}

std::vector<LiftingSection> horizontalTailSections()
{
    std::vector<LiftingSection> sections;
    for (int i = 0; i <= 6; ++i) {
        double s = 6.2 * i / 6.0;
        double d = 6.0 * M_PI / 180;
        double chord = 3.7 - (3.7 - 1.25) * s / 6.2;
        sections.push_back({gp_Pnt(32.0 + std::tan(32 * M_PI / 180) * s, 0.3 + s * std::cos(d), 0.75 + s * std::sin(d)),
                            chord, 0.10, 0.0, 0.0, 6.0});
    }
    return sections;
}

std::vector<LiftingSection> verticalTailSections()
{
    std::vector<LiftingSection> sections;
    for (double s : {0.0, 0.4, 0.9, 1.5, 2.3, 3.2, 4.2, 5.3, 6.5}) {
        // a dorsal fillet: the leading edge reaches forward at the root
        double dorsal = 2.2 * std::exp(-s / 0.75);
        double xle = 28.8 + std::tan(40 * M_PI / 180) * s - dorsal;
        double xte = 34.8 + std::tan(21 * M_PI / 180) * s - 0.15 * dorsal;
        sections.push_back({gp_Pnt(xle, 0, 1.0 + s), xte - xle, 0.11, 0.0, 0.0, 90.0});
    }
    return sections;
}

// a profile in the plane through the engine axis, as (axial, radial) pairs, as a curve in 3D
PointList revolveProfile(gp_Pnt const& front, std::vector<std::pair<double, double>> const& ar)
{
    PointList points;
    for (auto const& [a, r] : ar) {
        points.push_back(gp_Pnt(front.X() + a, front.Y(), front.Z() + r));
    }
    return points;
}

int airliner(Document& doc)
{
    Color white{0.93, 0.94, 0.96}, grey{0.72, 0.75, 0.79}, blue{0.10, 0.25, 0.55}, dark{0.25, 0.27, 0.30};

    // parameters
    int wingShift = doc.addObject("Params/Number slider", {0.0, -3.0, 3.0}, "wing position (x)");
    int finScale = doc.addObject("Params/Number slider", {1.0, 0.7, 1.3}, "fin size");

    // fuselage
    std::vector<PointList> stations;
    for (double x : {0.002, 0.08, 0.3, 0.65, 1.15, 1.9, 2.8, 3.9, 5.2, 6.5, 10.0, 15.0, 20.0, 23.5, 26.0, 28.5, 31.0,
                     33.5, 35.8, 37.6}) {
        stations.push_back(fuselageSection(x));
    }
    int fuselage = loft(doc, "fuselage", stations, 3, true);
    doc.setColor(fuselage, white);

    // wing group (right side): wing, pylon, nacelle, exhaust cone, spinner
    int wing = liftingSurface(doc, "wing", wingSections());
    doc.setColor(wing, grey);

    gp_Pnt engine(11.3, 5.9, -2.4);
    int nacelleProfile = doc.addObject(
        "Curves/interpolate_points_to_b_spline_curve",
        {revolveProfile(engine, {{4.8, 0.66}, {4.2, 0.82}, {3.4, 0.98}, {2.4, 1.06}, {1.4, 1.07}, {0.6, 1.01},
                                 {0.18, 0.91}, {0.0, 0.8}, {0.14, 0.70}, {0.6, 0.68}, {1.5, 0.70}, {2.7, 0.70},
                                 {3.8, 0.67}, {4.8, 0.66}}),
         3, false, RealList{}},
        "nacelle profile");
    int nacelle = doc.addObject("Surfaces/revolving_shape", {R(nacelleProfile), engine, gp_Vec(1, 0, 0), 2 * M_PI},
                                "nacelle");
    doc.setColor(nacelle, blue);
    int coneProfile = doc.addObject(
        "Curves/interpolate_points_to_b_spline_curve",
        {revolveProfile(engine, {{4.0, 0.52}, {4.8, 0.46}, {5.5, 0.30}, {6.0, 0.0}}), 3, false, RealList{}},
        "exhaust cone profile");
    int cone = doc.addObject("Surfaces/revolving_shape", {R(coneProfile), engine, gp_Vec(1, 0, 0), 2 * M_PI},
                             "exhaust cone");
    doc.setColor(cone, dark);
    int spinnerProfile = doc.addObject(
        "Curves/interpolate_points_to_b_spline_curve",
        {revolveProfile(engine, {{0.45, 0.0}, {0.62, 0.3}, {0.95, 0.52}, {1.4, 0.62}, {1.8, 0.64}}), 3, false,
         RealList{}},
        "spinner profile");
    int spinner = doc.addObject("Surfaces/revolving_shape", {R(spinnerProfile), engine, gp_Vec(1, 0, 0), 2 * M_PI},
                                "spinner");
    doc.setColor(spinner, dark);

    std::vector<LiftingSection> pylon;
    for (double t : {0.0, 0.5, 1.0}) {
        double z = -1.55 + 0.75 * t;
        double xle = engine.X() + 1.2 + 3.4 * t * t;
        double xte = engine.X() + 5.0 + 0.4 * t;
        pylon.push_back({gp_Pnt(xle, engine.Y(), z), xte - xle, 0.12, 0.0, 0.0, 90.0});
    }
    int pylonSurface = liftingSurface(doc, "pylon", pylon, 2);
    doc.setColor(pylonSurface, grey);

    // move the wing group along the fuselage, then mirror it to the left side
    int mirror = doc.addObject("Transformations/Transform (mirror)", {gp_Pnt(0, 0, 0), gp_Vec(0, 1, 0)}, "mirror y");
    for (int part : {wing, pylonSurface, nacelle, cone, spinner}) {
        std::string name = doc.object(part)->name;
        Color color = doc.object(part)->color;
        int moved = doc.addObject("Transformations/translate (shape)", {R(part), gp_Vec(1, 0, 0), R(wingShift)},
                                  name + " (right)");
        doc.setColor(moved, color);
        int left = doc.addObject("Transformations/apply to shape", {R(mirror), R(moved)}, name + " (left)");
        doc.setColor(left, color);
        doc.setVisible(moved, true);
    }

    // tail
    int stabilizer = liftingSurface(doc, "horizontal tail", horizontalTailSections());
    doc.setColor(stabilizer, grey);
    int stabilizerLeft = doc.addObject("Transformations/apply to shape", {R(mirror), R(stabilizer)},
                                       "horizontal tail (left)");
    doc.setColor(stabilizerLeft, grey);
    doc.setVisible(stabilizer, true);

    int fin = liftingSurface(doc, "vertical tail", verticalTailSections());
    int finScaling = doc.addObject("Transformations/Transform (scaling)", {gp_Pnt(34.8, 0, 1.0), R(finScale)},
                                   "fin scaling");
    int scaledFin = doc.addObject("Transformations/apply to shape", {R(finScaling), R(fin)}, "fin");
    doc.setVisible(fin, false);
    doc.setColor(scaledFin, blue);
    return wingShift;
}

// ---- a cooled high-pressure turbine blade: BRep airfoil (geoml loft) + SDF cooling structure
//
// Coordinates in mm: z radial (span), x axial, y tangential. The airfoil is designed in a chord frame (u along
// the chord from the stacking point, v across it) and turned by the stagger angle, which grows linearly with
// the span (the twist). The cooling features are designed in the same, untwisted chord frame and are turned
// and twisted by the SDF operations "rotate" and "twist" at the same rate: they follow the BRep airfoil.
namespace turbine
{
constexpr double chord = 34.0;
constexpr double thicknessRatio = 0.30; // maximum thickness / chord
constexpr double stackT = 0.45;         // stacking point at 45 % chord on the camber line
constexpr double stagger0 = -32.0;      // stagger at the root, degrees around z
constexpr double twistRate = -0.30;     // degrees per mm of span
constexpr double span = 50.0;
constexpr double cavityBottom = 1.5, cavityTop = 46.5, tipPocketDepth = 1.3;

// camber line: a cubic with an inlet angle of 37 deg and an outlet angle of -27 deg (relative to the chord)
double camber(double t)
{
    return chord * (0.75 * t - 1.0 * t * t + 0.25 * t * t * t);
}
double camberSlope(double t)
{
    return 0.75 - 2.0 * t + 0.75 * t * t;
}
double halfThickness(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    double naca = 0.2969 * std::sqrt(t) - 0.1260 * t - 0.3516 * t * t + 0.2843 * t * t * t - 0.1036 * t * t * t * t;
    return chord * (5.0 * thicknessRatio * naca + 0.011 * t);
}

// a point of the chord frame relative to the stacking point
gp_Pnt2d chordFrame(double x, double y)
{
    return gp_Pnt2d(x - stackT * chord, y - camber(stackT));
}
// the point at chord fraction t, at a fraction s of the half thickness (+1 suction side, -1 pressure side)
gp_Pnt2d surfacePoint(double t, double s)
{
    double slope = camberSlope(t), n = std::sqrt(1 + slope * slope);
    double h = s * halfThickness(t);
    return chordFrame(t * chord - h * slope / n, camber(t) + h / n);
}

PointList section(double z)
{
    double g = (stagger0 + twistRate * z) * M_PI / 180.0;
    PointList points;
    auto add = [&](gp_Pnt2d const& p) {
        points.push_back(gp_Pnt(p.X() * std::cos(g) - p.Y() * std::sin(g), p.X() * std::sin(g) + p.Y() * std::cos(g), z));
    };
    int n = 30;
    // around the rounded trailing edge, over the suction side to the leading edge and back over the pressure side
    double te = halfThickness(1.0), slope = camberSlope(1.0), m = std::sqrt(1 + slope * slope);
    add(chordFrame(chord + 0.8 * te / m, camber(1.0) + 0.8 * te * slope / m));
    for (int i = 0; i <= n; ++i) {
        add(surfacePoint(0.5 * (1 + std::cos(M_PI * i / n)), 1.0));
    }
    for (int i = n - 1; i >= 0; --i) {
        add(surfacePoint(0.5 * (1 + std::cos(M_PI * i / n)), -1.0));
    }
    points.push_back(points.front());
    return points;
}

gp_Pnt P(gp_Pnt2d const& p, double z)
{
    return gp_Pnt(p.X(), p.Y(), z);
}
gp_Pnt C(double t, double z) // on the camber line
{
    return P(chordFrame(t * chord, camber(t)), z);
}
} // namespace turbine

int cooledTurbineBlade(Document& doc)
{
    using namespace turbine;
    Color metal{0.80, 0.74, 0.62};
    gp_Pnt O(0, 0, 0);
    gp_Vec Z(0, 0, 1);
    auto sdf = [&](std::string const& op, std::vector<Value> args, std::string const& name) {
        int id = doc.addObject("SDF " + op, std::move(args), name);
        doc.setVisible(id, false);
        return id;
    };

    // parameters
    int wall = doc.addObject("Params/Number slider", {1.0, 0.6, 1.6}, "wall thickness (mm)");
    int pinRadius = doc.addObject("Params/Number slider", {0.65, 0.35, 0.9}, "pin fin radius (mm)");
    int holeRadius = doc.addObject("Params/Number slider", {0.32, 0.2, 0.5}, "film hole radius (mm)");
    int filletRadius = doc.addObject("Params/Number slider", {1.6, 0.0, 3.0}, "platform fillet (mm)");

    // ---- BRep: the airfoil, lofted through twisted sections with geoml, capped to a solid
    std::vector<PointList> stations;
    for (double z : {-3.0, 6.0, 15.0, 24.0, 33.0, 42.0, span}) {
        stations.push_back(section(z));
    }
    int airfoilSurface = loft(doc, "airfoil surface", stations, 3, true);
    doc.setVisible(airfoilSurface, false);
    int airfoil = doc.addObject("Utilities/make_solid (cap planar ends)", {R(airfoilSurface), 1e-4}, "airfoil (BRep)");
    doc.setColor(airfoil, metal);
    doc.setVisible(airfoil, false);

    // ---- BRep: the platform, a box
    int platformBox = doc.addObject("Primitives/create_box", {44.0, 34.0, 4.0}, "platform box");
    doc.setVisible(platformBox, false);
    int platform = doc.addObject("Transformations/translate (shape)", {R(platformBox), gp_Vec(-22, -17, -4), 1.0},
                                 "platform (BRep)");
    doc.setVisible(platform, false);

    // ---- BRep to SDF
    int airfoilSdf = sdf("conversions/from shape (BRep to SDF)", {R(airfoil), 220, 0.0}, "airfoil (SDF)");
    int platformSdf = sdf("conversions/from shape (BRep to SDF)", {R(platform), 96, 0.0}, "platform (SDF)");

    // ---- SDF: a fir-tree root, extruded along the axial direction
    RefList rootParts;
    rootParts.push_back(R(sdf("primitives/box", {gp_Pnt(0, 0, -13.5), gp_Vec(34, 7.5, 19), 0.8}, "root core")));
    double lobeZ[] = {-7.5, -12.5, -17.5}, lobeY[] = {5.6, 4.6, 3.6}, lobeR[] = {2.0, 1.8, 1.6};
    for (int i = 0; i < 3; ++i) {
        int lobe = sdf("primitives/capsule",
                       {gp_Pnt(-17, lobeY[i], lobeZ[i]), gp_Pnt(17, lobeY[i], lobeZ[i]), lobeR[i]},
                       "root lobe " + std::to_string(i + 1));
        rootParts.push_back(R(sdf("transformations & patterns/mirror copy", {R(lobe), O, gp_Vec(0, 1, 0)},
                                  "root lobes " + std::to_string(i + 1))));
    }
    int root = sdf("operations/union", {rootParts, 0.9}, "fir-tree root");

    // the solid body: smooth unions are fillets
    int body = sdf("operations/union", {RefList{R(airfoilSdf), R(platformSdf)}, R(filletRadius)},
                   "airfoil + platform (filleted)");
    body = sdf("operations/union", {RefList{R(body), R(root)}, 0.8}, "blade body");

    // ---- the cooling cavity: the airfoil, offset inwards by the wall thickness, between hub and tip cap
    int minusWall = doc.addObject("Math/a * b", {R(wall), -1.0}, "-wall");
    doc.setVisible(minusWall, false);
    int inner = sdf("operations/offset", {R(airfoilSdf), R(minusWall)}, "airfoil inside the walls");
    int below = sdf("primitives/half_space", {gp_Pnt(0, 0, cavityTop), Z}, "below the tip cap");
    int above = sdf("primitives/half_space", {gp_Pnt(0, 0, cavityBottom), -Z}, "above the hub");
    int cavity = sdf("operations/intersection", {RefList{R(inner), R(below), R(above)}, 0.6}, "cavity");

    // everything below is designed in the untwisted chord frame and then follows the airfoil
    auto follow = [&](int id, std::string const& name) {
        int turned = sdf("transformations & patterns/rotate", {R(id), O, Z, stagger0}, name + " (staggered)");
        return sdf("transformations & patterns/twist", {R(turned), O, Z, twistRate}, name);
    };
    double vBig = 30.0; // across the whole airfoil: the cavity trims it

    // ribs: a three-pass serpentine between the leading edge passage and the trailing edge pin bank
    struct Rib
    {
        double t, z0, z1;
    };
    RefList inserts;
    int k = 0;
    for (Rib rib : {Rib{0.22, -5, 60}, Rib{0.38, -5, cavityTop - 3.5}, Rib{0.53, cavityBottom + 4.0, 60},
                    Rib{0.68, -5, 60}}) {
        gp_Pnt c = C(rib.t, 0.5 * (rib.z0 + rib.z1));
        double angle = std::atan(camberSlope(rib.t)) * 180 / M_PI + 90; // across the camber line
        int box = sdf("primitives/box", {c, gp_Vec(1.1, vBig, rib.z1 - rib.z0), 0.0}, "rib " + std::to_string(++k));
        inserts.push_back(R(sdf("transformations & patterns/rotate", {R(box), c, Z, angle - 90},
                                "rib " + std::to_string(k) + " (across the camber line)")));
    }

    // a gyroid lattice fills the leading edge passage: impingement cooling and stiffness
    int gyroid = sdf("primitives/gyroid lattice", {2.6, 0.32, true, O}, "gyroid lattice");
    gp_Pnt2d le0 = chordFrame(-4, 0), le1 = chordFrame(0.22 * chord, 0);
    int leRegion = sdf("primitives/box",
                       {gp_Pnt(0.5 * (le0.X() + le1.X()), 0, 25), gp_Vec(le1.X() - le0.X(), vBig, 60), 0.0},
                       "leading edge passage region");
    inserts.push_back(R(sdf("operations/intersection", {RefList{R(gyroid), R(leRegion)}, 0.0}, "leading edge gyroid")));

    // a staggered pin fin bank in the trailing edge passage, from wall to wall
    double pinStep = 2.6;
    for (int column = 0; column < 3; ++column) {
        double t = 0.73 + 0.06 * column;
        double z0 = cavityBottom + 1.0 + (column % 2) * 0.5 * pinStep;
        gp_Pnt c = C(t, z0);
        int pin = sdf("primitives/cylinder",
                      {gp_Pnt(c.X(), c.Y() - 10, z0), gp_Pnt(c.X(), c.Y() + 10, z0), R(pinRadius)},
                      "pin " + std::to_string(column + 1));
        inserts.push_back(R(sdf("transformations & patterns/linear array", {R(pin), 17, gp_Vec(0, 0, pinStep)},
                                "pin column " + std::to_string(column + 1))));
    }
    int insertsDesign = sdf("operations/union", {inserts, 0.35}, "ribs, gyroid and pins (chord frame)");
    int insertsBlade = follow(insertsDesign, "ribs, gyroid and pins");

    // turbulators: angled trip strips on the pressure and suction walls of the serpentine passages
    RefList trips;
    double tripT[] = {0.30, 0.455, 0.605};
    for (int i = 0; i < 3; ++i) {
        gp_Pnt c = C(tripT[i], cavityBottom + 2.5);
        int strip = sdf("primitives/box", {c, gp_Vec(5.5, vBig, 0.55), 0.1}, "trip strip " + std::to_string(i + 1));
        strip = sdf("transformations & patterns/rotate", {R(strip), c, gp_Vec(0, 1, 0), i % 2 ? -45.0 : 45.0},
                    "angled trip strip " + std::to_string(i + 1));
        trips.push_back(R(sdf("transformations & patterns/linear array", {R(strip), 14, gp_Vec(0, 0, 3.0)},
                              "trip strips " + std::to_string(i + 1))));
    }
    int tripsDesign = sdf("operations/union", {trips, 0.0}, "trip strips (chord frame)");
    int tripsBlade = follow(tripsDesign, "trip strips");
    int core = sdf("operations/offset", {R(cavity), -0.6}, "cavity core");
    int nearWall = sdf("operations/difference", {R(cavity), RefList{R(core)}, 0.0}, "near the cavity walls");
    int turbulators = sdf("operations/intersection", {RefList{R(tripsBlade), R(nearWall)}, 0.15}, "turbulators");

    // coolant feeds from the bottom of the root into the passages
    RefList feeds;
    double feedT[] = {0.10, 0.30, 0.76};
    for (int i = 0; i < 3; ++i) {
        gp_Pnt top = C(feedT[i], cavityBottom + 1.0);
        double g = stagger0 * M_PI / 180;
        gp_Pnt topGlobal(top.X() * std::cos(g) - top.Y() * std::sin(g), top.X() * std::sin(g) + top.Y() * std::cos(g),
                         top.Z());
        feeds.push_back(R(sdf("primitives/capsule",
                              {gp_Pnt(0.75 * topGlobal.X(), 0, -24), topGlobal, i == 1 ? 1.5 : 1.2},
                              "coolant feed " + std::to_string(i + 1))));
    }
    int feed = sdf("operations/union", {feeds, 0.0}, "coolant feeds");

    int coolant = sdf("operations/difference", {R(cavity), RefList{R(insertsBlade), R(turbulators)}, 0.25},
                      "coolant passages");
    coolant = sdf("operations/union", {RefList{R(coolant), R(feed)}, 0.8}, "coolant passages and feeds");

    // ---- holes: showerhead and film cooling rows, trailing edge slots, tip dust holes
    RefList holes;
    auto hole = [&](gp_Pnt2d inside, gp_Vec2d out, double z0, double radialTilt, int count, double step,
                    std::string const& name) {
        out.Normalize();
        gp_Pnt a = P(inside, z0), b(a.X() + 8 * out.X(), a.Y() + 8 * out.Y(), z0 + radialTilt * 8);
        int h = sdf("primitives/cylinder", {a, b, R(holeRadius)}, name + " hole");
        holes.push_back(R(sdf("transformations & patterns/linear array", {R(h), count, gp_Vec(0, 0, step)}, name)));
    };
    // the showerhead: three rows around the stagnation line, tilted towards the tip
    gp_Vec2d leOut(-1.0, -camberSlope(0.0));
    for (int row = -1; row <= 1; ++row) {
        gp_Vec2d d = leOut.Rotated(row * 0.65);
        hole(chordFrame(2.2, camber(2.2 / chord)), d, cavityBottom + 1.5 + 0.7 * (row + 1), 0.45, 17, 2.5,
             "showerhead row " + std::to_string(row + 2));
    }
    // film rows on the pressure side and the suction side, blowing downstream at a shallow angle
    auto filmRow = [&](double t, double side, std::string const& name) {
        double slope = camberSlope(t), n = std::sqrt(1 + slope * slope);
        gp_Vec2d tangent(1 / n, slope / n), normal(-slope / n, 1 / n);
        gp_Vec2d out = normal * side * 0.55 + tangent * 0.85;
        hole(chordFrame(t * chord, camber(t)), out, cavityBottom + 2.0, 0.0, 15, 2.9, name);
    };
    filmRow(0.30, -1, "pressure side film row");
    filmRow(0.46, -1, "pressure side film row 2");
    filmRow(0.14, 1, "suction side film row");

    // trailing edge slots: the pin bank passage exits along the camber line
    {
        double t = 0.92;
        gp_Pnt c = C(t, cavityBottom + 1.5);
        int slot = sdf("primitives/box", {c, gp_Vec(7.0, 0.8, 1.3), 0.25}, "trailing edge slot");
        slot = sdf("transformations & patterns/rotate", {R(slot), c, Z, std::atan(camberSlope(t)) * 180 / M_PI},
                   "trailing edge slot (along the camber line)");
        holes.push_back(R(sdf("transformations & patterns/linear array", {R(slot), 17, gp_Vec(0, 0, 2.6)},
                              "trailing edge slots")));
    }
    // dust holes through the tip cap, at the ends of the serpentine
    for (double t : {0.10, 0.61}) {
        gp_Pnt c = C(t, 0);
        holes.push_back(R(sdf("primitives/cylinder",
                              {gp_Pnt(c.X(), c.Y(), cavityTop - 1), gp_Pnt(c.X(), c.Y(), span + 1), 0.55},
                              "tip dust hole")));
    }
    int holesDesign = sdf("operations/union", {holes, 0.0}, "holes (chord frame)");
    int holesBlade = follow(holesDesign, "cooling holes");

    // the squealer tip: a pocket in the tip, inside a thin rim
    int rim = sdf("operations/offset", {R(airfoilSdf), -0.9}, "inside the squealer rim");
    int tipTop = sdf("primitives/half_space", {gp_Pnt(0, 0, span - tipPocketDepth), -Z}, "above the tip floor");
    int pocket = sdf("operations/intersection", {RefList{R(rim), R(tipTop)}, 0.3}, "squealer pocket");

    int blade = doc.addObject("SDF operations/difference",
                              {R(body), RefList{R(coolant), R(holesBlade), R(pocket)}, 0.12},
                              "cooled turbine blade");
    doc.setColor(blade, metal);
    return wall;
}

// ---- BRep and SDF mixed: a lightweight bracket
//
// BRep does what it is good at: exact primitives, the freeform surface (a geoml loft) and the bolt cylinders.
// SDF does what is hard in BRep: trimming with the freeform surface with a rounded edge, a constant wall with a
// gyroid infill, fillets between everything (smooth unions) and robust booleans. Every SDF operation takes BRep
// shapes directly; "from shape" chooses how a shape becomes a distance field.
int mixedBracket(Document& doc)
{
    Color steel{0.62, 0.66, 0.72};
    gp_Pnt O(0, 0, 0);
    auto sdf = [&](std::string const& op, std::vector<Value> args, std::string const& name) {
        int id = doc.addObject("SDF " + op, std::move(args), name);
        doc.setVisible(id, false);
        return id;
    };
    auto hide = [&](int id) {
        doc.setVisible(id, false);
        return id;
    };

    int wall = doc.addObject("Params/Number slider", {2.0, 0.8, 5.0}, "wall thickness");
    int cell = doc.addObject("Params/Number slider", {9.0, 5.0, 16.0}, "gyroid cell size");
    int crest = doc.addObject("Params/Number slider", {12.0, 0.0, 20.0}, "top surface crest height");
    int fillet = doc.addObject("Params/Number slider", {4.0, 0.0, 8.0}, "boss fillet");

    // ---- BRep: the block
    int box = hide(doc.addObject("Primitives/create_box", {90.0, 56.0, 40.0}, "block box"));
    int block = hide(doc.addObject("Transformations/translate (shape)", {R(box), gp_Vec(-45, -28, 0), 1.0}, "block (BRep)"));

    // ---- BRep: a freeform top surface, a geoml loft through three section curves; the middle one is raised by
    // the crest slider (a translated copy), so the surface is a parametric saddle
    auto sectionCurve = [&](double y, double z0, std::string const& name) {
        PointList points;
        for (int i = 0; i <= 8; ++i) {
            double x = -55 + 110.0 * i / 8;
            points.push_back(gp_Pnt(x, y, z0 + 6.0 * std::cos(M_PI * x / 55.0)));
        }
        return hide(doc.addObject("Curves/interpolate_points_to_b_spline_curve", {points, 3, false, RealList{}}, name));
    };
    int s0 = sectionCurve(-40, 22, "top section front");
    int s1base = sectionCurve(0, 18, "top section middle (base)");
    int s1 = hide(doc.addObject("Transformations/translate (shape)", {R(s1base), gp_Vec(0, 0, 1), R(crest)},
                                "top section middle"));
    int s2 = sectionCurve(40, 22, "top section back");
    int top = doc.addObject("Surfaces/interpolate_curves", {RefList{R(s0), R(s1), R(s2)}, 2, false}, "top surface (BRep)");
    doc.setColor(top, Color{0.30, 0.55, 0.85});

    // ---- BRep to SDF: the block is a solid; the open top surface trims: the side below it (mode 3)
    int blockSdf = sdf("conversions/from shape (BRep to SDF)", {R(block), 64, 0.0, 1}, "block (SDF)");
    int below = sdf("conversions/from shape (BRep to SDF)", {R(top), 160, 0.0, 3}, "below the top surface (SDF)");
    doc.setVisible(top, true);
    int body = sdf("operations/intersection", {RefList{R(blockSdf), R(below)}, 3.0}, "body (trimmed, rounded edge)");

    // ---- SDF: a constant wall with a gyroid infill
    int skin = sdf("operations/shell", {R(body), R(wall), -1}, "skin");
    int gyroid = sdf("primitives/gyroid lattice", {R(cell), 0.9, true, O}, "gyroid");
    int core = sdf("operations/offset", {R(body), -1.0}, "inside the skin");
    int infill = sdf("operations/intersection", {RefList{R(gyroid), R(core)}, 0.0}, "infill");
    int light = sdf("operations/union", {RefList{R(skin), R(infill)}, 0.8}, "skin + infill");

    // ---- BRep bosses and bolt holes, used by SDF operations directly (each a BRep cylinder): solid material
    // inside the infill around the bolts, filleted into the lattice
    int bossCylinder = hide(doc.addObject("Primitives/create_cylinder", {9.0, 16.0}, "boss cylinder"));
    int boss = hide(doc.addObject("Transformations/translate (shape)", {R(bossCylinder), gp_Vec(-32, -18, 0), 1.0},
                                  "boss (BRep)"));
    int bosses = sdf("transformations & patterns/mirror copy", {R(boss), O, gp_Vec(1, 0, 0)}, "bosses left/right");
    bosses = sdf("transformations & patterns/mirror copy", {R(bosses), O, gp_Vec(0, 1, 0)}, "bosses");
    int withBosses = sdf("operations/union", {RefList{R(light), R(bosses)}, R(fillet)}, "with bosses (filleted)");
    int boltCylinder = hide(doc.addObject("Primitives/create_cylinder", {4.2, 80.0}, "bolt cylinder"));
    int bolt = hide(doc.addObject("Transformations/translate (shape)", {R(boltCylinder), gp_Vec(-32, -18, -10), 1.0},
                                  "bolt hole (BRep)"));
    int bolts = sdf("transformations & patterns/mirror copy", {R(bolt), O, gp_Vec(1, 0, 0)}, "bolt holes left/right");
    bolts = sdf("transformations & patterns/mirror copy", {R(bolts), O, gp_Vec(0, 1, 0)}, "bolt holes");
    // a slot milled across the bottom: a BRep box
    int slotBox = hide(doc.addObject("Primitives/create_box", {100.0, 14.0, 9.0}, "slot box"));
    int slot = hide(doc.addObject("Transformations/translate (shape)", {R(slotBox), gp_Vec(-50, -7, -1), 1.0},
                                  "bottom slot (BRep)"));
    int bracket = doc.addObject("SDF operations/difference", {R(withBosses), RefList{R(bolts), R(slot)}, 0.6},
                                "lightweight bracket");
    doc.setColor(bracket, steel);
    doc.setVisible(top, false);
    return crest;
}

// ---- parametric BRep + SDF with history predicates: a mould insert with conformal cooling
//
// The plastic part (a rounded cup, BRep) is subtracted from a steel block. Conformal cooling channels must run
// at a constant distance c from the cavity, and only from the cavity: the faces of the insert that descend from
// the part, not the faces of the block. A history predicate selects them by their origin, not by index or
// position, so the selection holds when the part changes (its fillet, its size) and the boolean numbers the
// faces differently. The SDF of these faces gives the distance to the cavity; the channels are the band where it
// is c, cut into rings by slabs.
int mouldInsert(Document& doc)
{
    Color steel{0.70, 0.71, 0.74};
    gp_Pnt O(0, 0, 0);
    auto sdf = [&](std::string const& op, std::vector<Value> args, std::string const& name) {
        int id = doc.addObject("SDF " + op, std::move(args), name);
        doc.setVisible(id, false);
        return id;
    };
    auto hide = [&](int id) {
        doc.setVisible(id, false);
        return id;
    };

    int fillet = doc.addObject("Params/Number slider", {6.0, 1.0, 9.0}, "part fillet radius");
    int distance = doc.addObject("Params/Number slider", {8.0, 5.0, 12.0}, "cooling distance c");
    int radius = doc.addObject("Params/Number slider", {2.2, 1.2, 3.0}, "channel radius");

    // ---- BRep: the part, a box with all edges rounded (the edges chosen by a predicate, not by index)
    int partBox = hide(doc.addObject("Primitives/create_box", {56.0, 38.0, 34.0}, "part box"));
    int isEdge = doc.addObject("Predicates/is_edge", {}, "is_edge");
    int edges = hide(doc.addObject("Shape (naming & choosing)/select_subshapes", {R(partBox), R(isEdge), unlimited},
                                   "all edges of the part box"));
    int rounded = hide(doc.addObject("Utilities/make_fillet", {R(partBox), R(edges), R(fillet)}, "rounded part"));
    // the part sticks out of the block by 12: the cavity is 22 deep, its opening rim is straight
    int part = doc.addObject("Transformations/translate (shape)", {R(rounded), gp_Vec(-28, -19, 23), 1.0}, "part (BRep)");
    doc.setColor(part, Color{0.90, 0.45, 0.15});
    doc.setVisible(part, false);

    // ---- BRep: the insert, the block minus the part
    int blockBox = hide(doc.addObject("Primitives/create_box", {96.0, 78.0, 45.0}, "block box"));
    int block = hide(doc.addObject("Transformations/translate (shape)", {R(blockBox), gp_Vec(-48, -39, 0), 1.0}, "block"));
    int insert = doc.addObject("Boolean operations/boolean_subtract", {R(block), R(part)}, "insert (BRep)");
    doc.setColor(insert, steel);

    // ---- history predicate: the cavity faces are the faces of the insert that descend from the part
    int isFace = doc.addObject("Predicates/is_face", {}, "is_face");
    int fromPart = doc.addObject("Predicates/is_descendent_of_subshape_in", {R(part), unlimited},
                                 "is_descendent_of_subshape_in part");
    int cavityFace = andOf(doc, isFace, fromPart, "cavity face?");
    int cavity = doc.addObject("Shape (naming & choosing)/select_subshapes", {R(insert), R(cavityFace), unlimited},
                               "cavity faces");
    doc.setColor(cavity, Color{0.85, 0.20, 0.20});
    doc.addObject("Shape (naming & choosing)/size", {R(cavity)}, "number of cavity faces");

    // ---- SDF: the distance to the cavity faces. An open surface as a wall of thickness 2c is |distance| - c:
    // zero at distance c, where the channels run
    int twoC = hide(doc.addObject("Math/a * b", {R(distance), 2.0}, "2 c"));
    int atC = sdf("conversions/from shape (BRep to SDF)", {R(cavity), 160, R(twoC), 2}, "distance to the cavity - c");
    doc.setVisible(cavity, true);
    int twoR = hide(doc.addObject("Math/a * b", {R(radius), 2.0}, "2 r"));
    int band = sdf("operations/shell", {R(atC), R(twoR), 0}, "band at distance c");

    // rings: the band cut by horizontal slabs along the cavity walls
    int slab = sdf("primitives/box", {gp_Pnt(0, 0, 27.0), gp_Vec(200, 200, 0.01), 0.0}, "slab");
    int thick = sdf("operations/offset", {R(slab), R(radius)}, "slab (2 r thick)");
    int slabs = sdf("transformations & patterns/linear array", {R(thick), 3, gp_Vec(0, 0, 6.0)}, "slabs");
    int insertSdf = sdf("conversions/from shape (BRep to SDF)", {R(insert), 160, 0.0, 1}, "insert (SDF)");
    int rings = sdf("operations/intersection", {RefList{R(band), R(slabs)}, 1.2}, "cooling rings");

    // feeds: two drillings from the bottom into the rings, at the end of the cavity, at distance c
    int feedX = hide(doc.addObject("Math/a + b", {R(distance), 28.0}, "feed x (cavity half length + c)"));
    int feedA = hide(doc.addObject("Params/Point XYZ", {R(feedX), 0.0, -1.0}, "feed bottom"));
    int feedB = hide(doc.addObject("Params/Point XYZ", {R(feedX), 0.0, 39.0}, "feed top"));
    int feed = sdf("primitives/cylinder", {R(feedA), R(feedB), R(radius)}, "feed");
    int feeds = sdf("transformations & patterns/mirror copy", {R(feed), O, gp_Vec(1, 0, 0)}, "feeds");
    int channels = sdf("operations/union", {RefList{R(rings), R(feeds)}, 1.0}, "cooling channels");

    int cooled = doc.addObject("SDF operations/difference", {R(insertSdf), RefList{R(channels)}, 0.4},
                               "insert with conformal cooling");
    doc.setColor(cooled, steel);

    // ---- back to BRep, with history: the B-rep of the SDF insert. Its faces descend from the faces of the
    // shapes the grids were made from, so the history predicate works on SDF faces too. Both the moulding
    // surface and the channel walls descend from the part (the channels were made from the distance to the
    // cavity); the tag of the object a face comes from tells them apart.
    int brep = doc.addObject("SDF conversions/to B-rep (faces by origin)", {R(cooled), 140}, "insert B-rep (SDF faces)");
    doc.setColor(brep, steel);
    doc.setVisible(brep, false);
    doc.setVisible(cooled, true);
    int fromInsert = doc.addObject("Predicates/has_tag", {std::string("sdf: insert (BRep)")}, "has_tag sdf: insert (BRep)");
    int moulding = doc.addObject("Shape (naming & choosing)/select_subshapes",
                                 {R(brep), R(andOf(doc, cavityFace, fromInsert, "moulding face?")), unlimited},
                                 "moulding surface (SDF faces)");
    doc.setColor(moulding, Color{0.85, 0.20, 0.20});
    doc.setVisible(moulding, false);
    int notInsert = doc.addObject("Predicates/operator! (not)", {R(fromInsert)}, "not from the insert");
    int walls = doc.addObject("Shape (naming & choosing)/select_subshapes",
                              {R(brep), R(andOf(doc, cavityFace, notInsert, "channel wall?")), unlimited},
                              "cooling channel walls (SDF faces)");
    doc.setColor(walls, Color{0.15, 0.45, 0.90});
    doc.setVisible(walls, false);
    doc.addObject("Shape (naming & choosing)/size", {R(moulding)}, "number of moulding faces");
    doc.addObject("Shape (naming & choosing)/size", {R(walls)}, "number of channel wall faces");

    doc.setVisible(insert, false);
    doc.setVisible(cavity, true);
    return fillet;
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
        QObject::tr("Fan with serrated blades"),
        QObject::tr("Node graph: selection cases with history predicates (docs)"),
        QObject::tr("Node graph: shape history, drill and corner (docs)"),
        QObject::tr("Node graph: parametric tree"),
        QObject::tr("Airliner (fair lofted surfaces)"),
        QObject::tr("Cooled turbine blade (BRep + SDF, rendered)"),
        QObject::tr("Lightweight bracket (BRep and SDF mixed)"),
        QObject::tr("Mould insert with conformal cooling (BRep + SDF, history predicates)"),
    };
}

std::optional<gp_Dir> exampleViewDirection(int index)
{
    if (index == 5) {
        return gp_Dir(0.35, -0.45, 1.0); // the fan from the front, slightly from the side
    }
    if (index == 6) {
        return gp_Dir(0.45, -1.0, 0.75); // the front face with the notch or the rounded edge X
    }
    if (index == 9) {
        return gp_Dir(-0.75, -1.0, 0.55); // the airliner from the front left, slightly from above
    }
    if (index == 10) {
        return gp_Dir(-0.3, -1.0, 0.35); // the blade from the pressure side
    }
    if (index == 8) {
        return gp_Dir(1.0, -1.0, 0.35); // the tree from the side
    }
    if (index == 11) {
        return gp_Dir(-0.6, -1.0, 0.8); // the bracket from the front left, from above
    }
    if (index == 12) {
        return gp_Dir(1.0, -0.7, 0.8); // into the cavity and onto the section through the rings
    }
    return std::nullopt;
}

std::optional<RenderSettings> exampleRenderSettings(int index)
{
    if (index == 10) {
        // a section through the blade (the pressure side removed) shows the cooling passages
        RenderSettings settings;
        settings.material = RenderSettings::Material::BrushedMetal;
        settings.cut = true;
        settings.cutAxis = 1;
        settings.cutPosition = 0.52;
        settings.cutFlip = true;
        return settings;
    }
    if (index == 11 || index == 12) {
        // a section through the middle shows the gyroid infill, or the cavity and the cooling rings
        RenderSettings settings;
        settings.material = index == 11 ? RenderSettings::Material::Ceramic : RenderSettings::Material::BrushedMetal;
        settings.cut = true;
        settings.cutAxis = index == 11 ? 1 : 0;
        settings.cutPosition = 0.5;
        settings.cutFlip = true;
        return settings;
    }
    return std::nullopt;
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
    case 5: return fan(document);
    case 6: return selectionCases(document);
    case 7: return shapeHistory(document);
    case 8: return parametricTree(document);
    case 9: return airliner(document);
    case 10: return cooledTurbineBlade(document);
    case 11: return mixedBracket(document);
    case 12: return mouldInsert(document);
    default: return -1;
    }
}

} // namespace gui

#include "controller/Examples.h"

#include "model/Document.h"

#include <BRep_Tool.hxx>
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
    if (index == 8) {
        return gp_Dir(1.0, -1.0, 0.35); // the tree from the side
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
    default: return -1;
    }
}

} // namespace gui

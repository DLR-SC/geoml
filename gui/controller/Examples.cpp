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
    };
}

std::optional<gp_Dir> exampleViewDirection(int index)
{
    if (index == 5) {
        return gp_Dir(0.35, -0.45, 1.0); // the fan from the front, slightly from the side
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
    default: return -1;
    }
}

} // namespace gui

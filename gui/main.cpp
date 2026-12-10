// geoml-gui: an interactive application to experiment with the geoml API.
//
// Architecture (MVC):
//   model/       the document of objects, each created by a geoml operation (its recipe), and the
//                operation registry that exposes the geoml API (operations/)
//   view/        Qt widgets: 3D viewer, object list, operation browser, parameter editor, properties
//   controller/  wires views and model: creating/editing objects, picking, keeping the 3D view in sync

#include "controller/AppController.h"
#include "controller/Examples.h"
#include "model/Document.h"
#include "operations/Operations.h"
#include "sdf/SdfBrep.h"
#include "sdf/SdfGrid.h"
#include "view/MainWindow.h"
#include "view/NodeEditor.h"
#include "view/OccViewer.h"
#include "view/PropertiesView.h"
#include "view/RenderView.h"

#include <cstdio>
#include <geoml/geoml.h>

#include <QApplication>
#include <QDockWidget>
#include <QGraphicsView>
#include <QMouseEvent>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QTextStream>

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepGProp.hxx>
#include <geoml/primitives/modeling.hpp>
#include <gp_Pln.hxx>

#include <map>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopExp_Explorer.hxx>
#include <QStringList>
#include <QTime>
#include <QTimer>

#include <memory>

namespace
{

// Checks the operations and examples without showing a window. Returns the number of failures.
int selfTest(gui::OperationRegistry const& registry, QString const& reportFile)
{
    QFile file(reportFile);
    file.open(QIODevice::WriteOnly | QIODevice::Text);
    QTextStream out(&file);
    int failures = 0;
    auto check = [&](bool ok, QString const& what) {
        out << (ok ? "ok    " : "FAIL  ") << what << '\n';
        failures += ok ? 0 : 1;
    };

    // every operation without object references must evaluate with its default arguments
    gui::Document doc(registry);
    int withRefs = 0;
    for (auto const* spec : registry.all()) {
        bool hasRef = false;
        std::vector<gui::Value> args;
        for (auto const& p : spec->params) {
            hasRef |= p.type == gui::ParamType::Ref || p.type == gui::ParamType::RefList;
            args.push_back(p.defaultValue);
        }
        if (hasRef) {
            ++withRefs;
            continue;
        }
        int id = doc.addObject(spec->id, args);
        auto const* o = doc.object(id);
        check(o->ok(), QString::fromStdString(spec->id + (o->ok() ? "" : ": " + o->error)));
    }
    out << registry.all().size() << " operations, " << withRefs << " of them take object references" << '\n';

    // every operation with object references, bound to a fixture of suitable objects
    {
        using gui::ObjectRef;
        using gui::RefList;
        gui::Document fx(registry);
        int blendSurface = gui::buildExample(fx, 0); // lower patch, upper patch, blend
        {
            // the open blend surface converted to an SDF: a thin wall on the surface, positive elsewhere (the
            // winding number of an open surface is no sign: it gave noisy shards)
            TopoDS_Shape s = fx.object(blendSurface)->shape->shape();
            sdf::GridPtr g = sdf::gridFromShape(s, 200);
            sdf::Box3 b = g->box();
            int negative = 0, total = 0;
            for (int i = 0; i < 16; ++i)
                for (int j = 0; j < 16; ++j)
                    for (int k = 0; k < 16; ++k, ++total) {
                        sdf::V3 p = b.lo + sdf::V3((i + 0.5) / 16 * (b.hi.x - b.lo.x), (j + 0.5) / 16 * (b.hi.y - b.lo.y),
                                                   (k + 0.5) / 16 * (b.hi.z - b.lo.z));
                        negative += g->eval(p) < 0;
                    }
            TopoDS_Face face = TopoDS::Face(TopExp_Explorer(s, TopAbs_FACE).Current());
            double u0, u1, v0, v1;
            BRep_Tool::Surface(face)->Bounds(u0, u1, v0, v1);
            gp_Pnt on = BRep_Tool::Surface(face)->Value(0.5 * (u0 + u1), 0.5 * (v0 + v1));
            check(!sdf::isClosedShape(s) && g->eval(sdf::V3(on.X(), on.Y(), on.Z())) < 0 && negative < total / 20,
                  QString("sdf: the open blend surface becomes a thin wall (%1 of %2 samples inside)")
                      .arg(negative)
                      .arg(total));
        }
        int lower = -1, upper = -1;
        for (int row = 0; row < fx.count(); ++row) {
            if (fx.at(row).name == "lower patch") lower = fx.at(row).id;
            if (fx.at(row).name == "upper patch") upper = fx.at(row).id;
        }
        auto blendArgs = fx.object(blendSurface)->arguments;
        ObjectRef lowerEdge = std::get<ObjectRef>(blendArgs[1]);
        ObjectRef upperEdge = std::get<ObjectRef>(blendArgs[7]);

        auto curveThrough = [&](gui::PointList pts) {
            return ObjectRef{fx.addObject("Curves/interpolate_points_to_b_spline_curve", {pts, 2, false, gui::RealList{}})};
        };
        RefList ucurves, vcurves;
        for (int i = 0; i < 3; ++i) {
            ucurves.push_back(curveThrough({gp_Pnt(0, i, 0), gp_Pnt(1, i, 0.4 + 0.2 * i), gp_Pnt(2, i, 0)}));
        }
        for (int j = 0; j < 3; ++j) {
            gui::PointList pts;
            for (int i = 0; i < 3; ++i) {
                pts.push_back(gp_Pnt(j, i, j == 1 ? 0.4 + 0.2 * i : 0.0));
            }
            vcurves.push_back(curveThrough(pts));
        }
        ObjectRef curveA = curveThrough({gp_Pnt(0, 0, 0), gp_Pnt(1, 0, 0), gp_Pnt(2, 1, 0)});
        ObjectRef curveB = curveThrough({gp_Pnt(4, 3, 0), gp_Pnt(5, 4, 0), gp_Pnt(6, 4, 0)});
        ObjectRef box{fx.addObject("Primitives/create_box", {2.0, 1.0, 1.0})};
        RefList pointRefs{ObjectRef{fx.addObject("Params/Point XYZ", {0.0, 0.0, 0.0})},
                          ObjectRef{fx.addObject("Params/Point XYZ", {1.0, 2.0, 3.0})}};
        ObjectRef cylinder{fx.addObject("Primitives/create_cylinder", {0.3, 2.0})};
        ObjectRef boxEdge{box.objectId, TopAbs_EDGE, 1};
        ObjectRef boxFace{box.objectId, TopAbs_FACE, 1};
        ObjectRef transform{fx.addObject("Transformations/Transform (translation)", {gp_Vec(0, 0, 3)})};
        ObjectRef predicate{fx.addObject("Predicates/is_face", {})};
        ObjectRef isSolid{fx.addObject("Predicates/is_solid", {})};
        ObjectRef singleSolid{fx.addObject("Shape (naming & choosing)/select_subshapes", {box, isSolid, 1000000})};
        ObjectRef curveConnA{fx.addObject("Blending/BlendCurveConnection",
                                          {curveA, gp_Pnt(2, 1, 0), 1, true, 1.0, 1.0})};
        ObjectRef curveConnB{fx.addObject("Blending/BlendCurveConnection",
                                          {curveB, gp_Pnt(4, 3, 0), 1, true, 1.0, 1.0})};
        ObjectRef surfConnA{fx.addObject("Blending/BlendSurfaceConnection",
                                         {ObjectRef{lower}, lowerEdge, 2, true, 1.0, 1.0})};
        ObjectRef surfConnB{fx.addObject("Blending/BlendSurfaceConnection",
                                         {ObjectRef{upper}, upperEdge, 1, true, 1.0, 1.0})};
        ObjectRef sdfSphere{fx.addObject("SDF primitives/sphere", {gp_Pnt(1, 0.5, 0.5), 0.7})};

        auto bind = [&](gui::OperationSpec const& spec, gui::ParamSpec const& p) -> gui::Value {
            std::string const& n = p.name;
            std::string const& cat = spec.category;
            bool curveBlend = spec.name.find("urve") != std::string::npos;
            if (cat.rfind("SDF", 0) == 0) {
                // an SDF solid and a BRep solid: the operations mix both
                if (p.type == gui::ParamType::RefList) return RefList{sdfSphere, cylinder};
                return n == "shape" ? box : sdfSphere;
            }
            if (p.type == gui::ParamType::RefList) {
                if (n == "points") return pointRefs;
                return n == "vcurves" ? vcurves : ucurves;
            }
            if (cat == "Transformations" && (n == "transform" || n == "trans" || n == "a" || n == "b" || n == "other")) {
                return transform;
            }
            if (n == "predicate" || n == "criterion" || n == "l" || n == "r" || n == "pred" ||
                n == "selection_1" || n == "selection_2") return predicate;
            if (n == "start" || n == "start_edge") return curveBlend ? (n == "start" ? curveConnA : curveA) : (n == "start" ? surfConnA : lowerEdge);
            if (n == "end" || n == "end_edge") return curveBlend ? (n == "end" ? curveConnB : curveB) : (n == "end" ? surfConnB : upperEdge);
            if (n == "start_face") return ObjectRef{lower};
            if (n == "end_face") return ObjectRef{upper};
            if (n == "face" || n == "surface" || n == "b_spline_surface") return ObjectRef{lower};
            if (n == "edge") return cat == "Blending" ? (curveBlend ? curveA : lowerEdge) : boxEdge;
            if (n == "edges") return boxEdge;
            if (n == "curve" || n == "profile_shape") return curveA;
            if (n == "cutting_tool" || n == "shape_2") return cylinder;
            if (spec.name == "unique_element" && n == "shape") return singleSolid;
            if (n == "other") return boxFace;
            return box; // shape, shape_1, solid, origin
        };

        for (auto const* spec : registry.all()) {
            std::vector<gui::Value> args;
            bool hasRef = false;
            for (auto const& p : spec->params) {
                bool isRef = p.type == gui::ParamType::Ref || p.type == gui::ParamType::RefList;
                hasRef |= isRef;
                args.push_back(isRef ? bind(*spec, p) : p.defaultValue);
            }
            if (!hasRef) {
                continue;
            }
            int id = fx.addObject(spec->id, args);
            auto const* o = fx.object(id);
            std::string result;
            if (auto text = std::get_if<std::string>(&o->result)) {
                result = " = " + *text;
            }
            check(o->ok(), QString::fromStdString(spec->id + (o->ok() ? result : ": " + o->error)));
        }
    }

    // every example must build without errors
    for (int i = 0; i < gui::exampleNames().size(); ++i) {
        gui::Document ex(registry);
        gui::buildExample(ex, i);
        for (int row = 0; row < ex.count(); ++row) {
            auto const& o = ex.at(row);
            check(o.ok(), gui::exampleNames()[i] + " / " + QString::fromStdString(o.name + (o.ok() ? "" : ": " + o.error)));
        }
    }

    // the modeling example finds the faces of the hole through the shape history
    {
        gui::Document ex(registry);
        int hole = gui::buildExample(ex, 3);
        int faces = 0;
        if (ex.object(hole)->shape) {
            for (TopExp_Explorer it(ex.object(hole)->shape->shape(), TopAbs_FACE); it.More(); it.Next()) {
                ++faces;
            }
        }
        check(faces > 0, QString("hole faces selects %1 face(s) of the filleted box").arg(faces));
    }

    // changing beta recomputes the blend surface
    gui::Document ex(registry);
    int blend = gui::buildExample(ex, 0);
    // a point in the middle of the blend face
    auto middle = [&]() {
        TopoDS_Face face = TopoDS::Face(ex.object(blend)->shape->shape());
        return BRep_Tool::Surface(face)->Value(0.5, 0.5);
    };
    auto args = ex.object(blend)->arguments;
    gp_Pnt before = middle();
    args[4] = 2.0; // start_beta
    ex.setArguments(blend, args);
    check(ex.object(blend)->ok() && middle().Distance(before) > 1e-3,
          "changing start_beta recomputes and changes the blend surface");

    // changing an input recomputes its dependents
    int lowerPatch = -1;
    for (int row = 0; row < ex.count(); ++row) {
        if (ex.at(row).name == "lower patch") {
            lowerPatch = ex.at(row).id;
        }
    }
    auto deps = ex.dependents(ex.at(0).id);
    check(deps.count(lowerPatch) && deps.count(blend), "a section curve's dependents include the patch and the blend");
    auto sectionArgs = ex.at(0).arguments;
    auto blendShapeBefore = ex.object(blend)->shape->shape().TShape();
    ex.setArguments(ex.at(0).id, sectionArgs);
    check(ex.object(blend)->shape->shape().TShape() != blendShapeBefore, "editing a section curve recomputes the blend");

    // ---- visual programming: wires, sliders, reordering and the node editor
    {
        using gui::ObjectRef;
        gui::Document g(registry);
        auto cylinderVolume = [&](int id) {
            GProp_GProps props;
            BRepGProp::VolumeProperties(g.object(id)->shape->shape(), props);
            return props.Mass();
        };
        int slider = g.addObject("Primitives/create_box", {1.0, 1.0, 1.0}, "a box");
        slider = g.addObject("Params/Number slider", {0.5, 0.1, 2.0}, "radius");
        int cylinder = g.addObject("Primitives/create_cylinder", {ObjectRef{slider}, 1.0}, "cylinder");
        double before = cylinderVolume(cylinder);
        g.setArguments(slider, {1.0, 0.1, 2.0});
        check(g.object(cylinder)->ok() && std::abs(cylinderVolume(cylinder) - 4 * before) < 1e-6,
              "a slider wired into a radius recomputes the cylinder");
        g.setArguments(slider, {5.0, 0.1, 2.0});
        check(std::get<double>(g.object(slider)->result) == 2.0, "a number slider clamps to its range");

        // wiring into an older object reorders the document
        int older = g.addObject("Primitives/create_box", {1.0, 1.0, 1.0}, "older box");
        int number = g.addObject("Params/Number slider", {3.0, 0.0, 10.0}, "dx");
        std::string error = g.connect(older, 0, number);
        check(error.empty() && g.rowOf(number) < g.rowOf(older) && g.dependents(number).count(older),
              QString("connecting a newer slider into an older box reorders them (%1)").arg(error.c_str()));

        int sum = g.addObject("Math/a + b", {1.0, 2.0}, "sum");
        int product = g.addObject("Math/a * b", {ObjectRef{sum}, 2.0}, "product");
        check(std::get<double>(g.object(product)->result) == 6.0, "math nodes compute (1 + 2) * 2 = 6");
        check(!g.connect(sum, 0, product).empty(), "a connection that would create a cycle is refused");
        check(!g.connect(cylinder, 0, older).empty(), "a shape cannot be wired into a number");
        check(g.connect(cylinder, 0, product).empty() && g.object(cylinder)->ok(), "rewiring the radius to a math node");
        g.disconnect(cylinder, 0);
        check(std::holds_alternative<double>(g.object(cylinder)->arguments[0]),
              "disconnecting a number gives it its default value back");

        int union_ = g.addObject("Boolean operations/boolean_union", {ObjectRef{}, ObjectRef{}}, "union");
        check(!g.object(union_)->ok(), "a new node without inputs waits for them");
        check(g.connect(union_, 0, older).empty() && g.connect(union_, 1, cylinder).empty() && g.object(union_)->ok(),
              "wiring two shapes into a boolean union");

        // the node editor shows one node per object and one wire per reference
        gui::NodeEditor editor(g);
        int wires = 0;
        for (int row = 0; row < g.count(); ++row) {
            for (auto const& a : g.at(row).arguments) {
                wires += static_cast<int>(gui::Document::sources(a).size());
            }
        }
        check(editor.nodeCount() == g.count() && editor.wireCount() == wires,
              QString("node editor: %1 nodes, %2 wires").arg(editor.nodeCount()).arg(editor.wireCount()));
        g.disconnect(union_, 1);
        check(editor.wireCount() == wires - 1, "node editor: disconnecting removes the wire");
        g.removeObject(older);
        check(editor.nodeCount() == g.count(), "node editor: removing objects removes their nodes");

        // wiring with the mouse: drag from the slider's output to the cylinder's radius, then drag it away again
        {
            gui::Document m(registry);
            int s = m.addObject("Params/Number slider", {0.7, 0.1, 2.0}, "slider");
            int c = m.addObject("Primitives/create_cylinder", {0.3, 1.0}, "cylinder");
            gui::NodeEditor nodes(m);
            QObject::connect(&nodes, &gui::NodeEditor::connectRequested, [&](int t, int p, int src) { m.connect(t, p, src); });
            QObject::connect(&nodes, &gui::NodeEditor::disconnectRequested,
                             [&](int t, int p, int src) { m.disconnect(t, p, src); });
            nodes.setAttribute(Qt::WA_DontShowOnScreen);
            nodes.resize(1200, 700);
            nodes.show();
            nodes.arrange();
            nodes.fitAll();
            auto view = nodes.findChild<QGraphicsView*>();
            auto at = [&](int id, int param) { return view->mapFromScene(nodes.portScenePos(id, param)); };
            auto mouse = [&](QEvent::Type type, QPoint pos, Qt::MouseButtons buttons) {
                QMouseEvent e(type, pos, view->viewport()->mapToGlobal(pos), Qt::LeftButton, buttons, Qt::NoModifier);
                QApplication::sendEvent(view->viewport(), &e);
            };
            QPoint from = at(s, -1), to = at(c, 0);
            mouse(QEvent::MouseButtonPress, from, Qt::LeftButton);
            mouse(QEvent::MouseMove, (from + to) / 2, Qt::LeftButton);
            mouse(QEvent::MouseMove, to, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, to, Qt::NoButton);
            bool wired = gui::isWired(registry.find("Primitives/create_cylinder")->params[0], m.object(c)->arguments[0]);
            check(wired && nodes.wireCount() == 1, "mouse: dragging from an output to an input wires them");
            QPoint away = to + QPoint(-150, 120);
            mouse(QEvent::MouseButtonPress, to, Qt::LeftButton);
            mouse(QEvent::MouseMove, away, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, away, Qt::NoButton);
            check(!gui::isWired(registry.find("Primitives/create_cylinder")->params[0], m.object(c)->arguments[0]) &&
                      nodes.wireCount() == 0,
                  "mouse: dragging a wire off an input disconnects it");
        }

        gui::Document ex(registry);
        gui::NodeEditor exEditor(ex);
        gui::buildExample(ex, 5);
        exEditor.arrange();
        check(exEditor.nodeCount() == ex.count(), QString("node editor shows the %1 objects of the fan").arg(ex.count()));
    }

    // the mould insert: the cavity faces come from the history, the cooling rings follow them at distance c
    {
        gui::Document ex(registry);
        int fillet = gui::buildExample(ex, 12);
        auto byName = [&](std::string const& name) {
            for (int row = 0; row < ex.count(); ++row) {
                if (ex.at(row).name == name) return ex.at(row).id;
            }
            return -1;
        };
        auto faceCount = [&]() {
            int n = 0;
            if (auto const* o = ex.object(byName("cavity faces")); o && o->shape) {
                for (TopExp_Explorer it(o->shape->shape(), TopAbs_FACE); it.More(); it.Next()) ++n;
            }
            return n;
        };
        auto eval = [&](double x, double y, double z) {
            auto const* o = ex.object(byName("insert with conformal cooling"));
            return o && o->ok() ? std::get<sdf::NodePtr>(o->result)->eval(sdf::V3(x, y, z)) : -1e9;
        };
        // c = 8: a ring at y = 19 + 8, z = 27; steel between the rings and next to the cavity
        bool ring = eval(0, 27, 27) > 0 && eval(0, 27, 30) < 0 && eval(0, 22, 27) < 0;
        int n1 = faceCount();
        auto countFaces = [&](std::string const& name) {
            int n = 0;
            if (auto const* o = ex.object(byName(name)); o && o->shape) {
                for (TopExp_Explorer it(o->shape->shape(), TopAbs_FACE); it.More(); it.Next()) ++n;
            }
            return n;
        };
        int all = countFaces("insert B-rep (SDF faces)"), moulding = countFaces("moulding surface (SDF faces)"),
            walls = countFaces("cooling channel walls (SDF faces)");
        check(moulding > 0 && walls > 0 && moulding + walls < all,
              QString("mould insert B-rep: %1 SDF faces, %2 of the moulding surface and %3 channel walls by history")
                  .arg(all)
                  .arg(moulding)
                  .arg(walls));
        ex.setArguments(fillet, {2.0, 1.0, 9.0});
        int n2 = faceCount();
        bool ring2 = eval(0, 27, 27) > 0 && eval(0, 27, 30) < 0;
        ex.setArguments(byName("cooling distance c"), {11.0, 5.0, 12.0});
        bool moved = eval(0, 30, 27) > 0 && eval(0, 27, 27) < 0;
        check(ring && n1 > 5 && n2 == n1 && ring2 && moved,
              QString("mould insert: %1 cavity faces by history, rings at distance c, follow fillet and c").arg(n1));
    }

    // the selection cases example of the documentation: the slider d switches between the two cases
    {
        gui::Document ex(registry);
        int d = gui::buildExample(ex, 6);
        auto byName = [&](std::string const& name) {
            for (int row = 0; row < ex.count(); ++row) {
                if (ex.at(row).name == name) return ex.at(row).id;
            }
            return -1;
        };
        auto edgeCount = [&]() {
            int n = 0;
            if (auto const* o = ex.object(byName("edges to fillet")); o && o->shape) {
                for (TopExp_Explorer it(o->shape->shape(), TopAbs_EDGE); it.More(); it.Next()) ++n;
            }
            return n;
        };
        auto caseText = [&]() {
            auto const* o = ex.object(byName("case 1: B cuts X"));
            return o && o->ok() ? std::get<std::string>(o->result) : std::string("error");
        };
        int n1 = edgeCount();
        std::string c1 = caseText();
        bool ok1 = ex.object(byName("part"))->ok();
        ex.setArguments(d, {12.0, -3.0, 13.0});
        int n2 = edgeCount();
        std::string c2 = caseText();
        bool ok2 = ex.object(byName("part"))->ok();
        check(c1 == "true" && n1 == 3 && ok1, QString("d = 4: case 1 (%1), %2 notch edges filleted").arg(c1.c_str()).arg(n1));
        check(c2 == "false" && n2 == 1 && ok2, QString("d = 12: case 2 (%1), %2 edge (X) filleted").arg(c2.c_str()).arg(n2));
    }

    // the shape history example of the documentation
    {
        gui::Document ex(registry);
        gui::buildExample(ex, 7);
        auto value = [&](std::string const& name) -> std::string {
            for (int row = 0; row < ex.count(); ++row) {
                auto const& o = ex.at(row);
                if (o.name == name && o.ok()) {
                    if (auto d = std::get_if<double>(&o.result)) return QString::number(*d).toStdString();
                    if (auto t = std::get_if<std::string>(&o.result)) return *t;
                }
            }
            return "error";
        };
        check(value("top was modified?") == "true", "history: the drilled top is a modified descendent of the top");
        check(value("number of box faces") == "6",
              QString("history: 6 faces come only from the box (%1)").arg(value("number of box faces").c_str()));
    }

    // SDF modelling: distances, BRep to SDF conversion (winding number signs), meshing, GLSL
    {
        using namespace sdf;
        auto approx = [](double a, double b, double tol) { return std::fabs(a - b) <= tol; };
        NodePtr ball = sphere(V3(0, 0, 0), 1.0);
        check(approx(ball->eval(V3(2, 0, 0)), 1.0, 1e-12) && approx(ball->eval(V3()), -1.0, 1e-12), "sdf: sphere distances");
        NodePtr blob = unite({ball, sphere(V3(1.5, 0, 0), 1.0)}, 0.5);
        check(blob->eval(V3(0.75, 0.75, 0)) < 0 && unite({ball, sphere(V3(1.5, 0, 0), 1.0)})->eval(V3(0.75, 0.75, 0)) > 0,
              "sdf: smooth union fills the crease");
        NodePtr hollow = shell(ball, 0.2);
        check(hollow->eval(V3()) > 0.7 && hollow->eval(V3(0.9, 0, 0)) < 0, "sdf: an inward shell is hollow");
        NodePtr row = linearArray(sphere(V3(0, 0, 0), 0.3), 5, V3(1, 0, 0));
        check(approx(row->eval(V3(4, 0, 0)), -0.3, 1e-9) && approx(row->eval(V3(5, 0, 0)), 0.7, 1e-9) &&
                  approx(row->eval(V3(2.5, 0, 0)), 0.2, 1e-9),
              "sdf: linear array");
        NodePtr ring = polarArray(sphere(V3(2, 0, 0), 0.3), 6, V3(), V3(0, 0, 1));
        check(approx(ring->eval(V3(2 * std::cos(M_PI / 3 * 4), 2 * std::sin(M_PI / 3 * 4), 0)), -0.3, 1e-9),
              "sdf: polar array");
        NodePtr turned = rotate(box(V3(1, 0, 0), V3(1, 1, 1)), V3(), V3(0, 0, 1), M_PI / 2);
        check(approx(turned->eval(V3(0, 1, 0)), -0.5, 1e-9), "sdf: rotation");

        // a BRep box (2 x 1 x 1) as a distance grid
        geoml::Shape brepBox = geoml::create_box(2, 1, 1);
        GridPtr g = gridFromShape(brepBox.shape(), 64);
        double h = g->spacing();
        check(approx(g->eval(V3(1, 0.5, 0.5)), -0.5, 0.5 * h) && approx(g->eval(V3(3, 0.5, 0.5)), 1.0, 0.5 * h) &&
                  approx(g->eval(V3(1, 0.5, 1.2)), 0.2, 0.5 * h) && g->eval(V3(1.9, 0.9, 0.9)) < 0,
              QString("sdf: BRep box to grid (h = %1, center %2)").arg(h).arg(g->eval(V3(1, 0.5, 0.5))));
        // outside the grid the distance must not overestimate, or ray marching steps into the solid
        bool lowerBound = true;
        for (int i = 0; i < 200; ++i) {
            V3 p(-6 + 0.07 * i, 7 * std::sin(0.37 * i), 5 * std::cos(0.23 * i));
            V3 q = vmin(vmax(p, V3(0, 0, 0)), V3(2, 1, 1));
            lowerBound = lowerBound && g->eval(p) <= length(p - q) + h && g->eval(p) > 0;
        }
        check(lowerBound, "sdf: outside a grid the distance is a lower bound");
        check(gridFromShape(brepBox.shape(), 64) == g, "sdf: converting the same shape again uses the cache");
        int wrongSigns = 0;
        NodePtr exactBox = box(V3(1, 0.5, 0.5), V3(2, 1, 1));
        for (int i = 0; i < 2000; ++i) {
            V3 p(-0.5 + 3.0 * ((i * 37) % 101) / 100.0, -0.5 + 2.0 * ((i * 53) % 103) / 102.0,
                 -0.5 + 2.0 * ((i * 71) % 107) / 106.0);
            double exact = exactBox->eval(p);
            if (std::fabs(exact) > 1.5 * h && (exact < 0) != (g->eval(p) < 0)) {
                ++wrongSigns;
            }
        }
        check(wrongSigns == 0, QString("sdf: winding number signs of the box grid (%1 wrong)").arg(wrongSigns));

        // an open surface with a thickness
        GridPtr wall = gridFromShape(BRepBuilderAPI_MakeFace(gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 0, 1, 0, 1).Face(),
                                     32, 0.1);
        check(approx(wall->eval(V3(0.5, 0.5, 0)), -0.05, 0.03) && wall->eval(V3(0.5, 0.5, 0.2)) > 0,
              "sdf: an open surface with a thickness");
        TopoDS_Face square = BRepBuilderAPI_MakeFace(gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 0, 1, 0, 1).Face();
        GridPtr autoWall = gridFromShape(square, 40);
        check(!isClosedShape(square) && isClosedShape(geoml::create_box(1, 1, 1).shape()) &&
                  autoWall->eval(V3(0.5, 0.5, 0)) < 0 && autoWall->eval(V3(0.5, 0.5, 0.1)) > 0 &&
                  autoWall->eval(V3(0.5, 0.5, -0.1)) > 0,
              "sdf: an open surface without a thickness becomes a thin wall");
        GridPtr side = gridFromShape(square, 40, 0, SurfaceMode::Side);
        check(side->eval(V3(0.5, 0.5, -0.2)) < 0 && side->eval(V3(0.5, 0.5, 0.2)) > 0 &&
                  approx(side->eval(V3(0.5, 0.5, -0.2)), -0.2, 0.05),
              "sdf: the side behind an open surface");

        // B-rep of SDF solids: faces by origin, shared edges, vertices
        SdfBrep cube = brepOf(box(V3(), V3(2, 2, 2), 0.0), Box3::around(V3(), V3(1, 1, 1)), 40);
        check(cube.faces.size() == 6 && cube.edgeCount == 12 && cube.vertexCount == 8 &&
                  cube.shape.ShapeType() == TopAbs_SOLID,
              QString("sdf B-rep: a box has 6 faces, %1 edges, %2 vertices, a solid")
                  .arg(cube.edgeCount)
                  .arg(cube.vertexCount));
        {
            TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
            TopExp::MapShapesAndAncestors(cube.shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
            bool twoFaces = edgeFaces.Extent() == 12;
            for (int i = 1; i <= edgeFaces.Extent(); ++i) {
                twoFaces = twoFaces && edgeFaces(i).Extent() == 2;
            }
            check(twoFaces, "sdf B-rep: every edge of the box bounds two faces");
        }
        NodePtr fused = unite({box(V3(), V3(2, 2, 2), 0.0), sphere(V3(0, 0, 1.2), 0.5)}, 0.3);
        SdfBrep blobBrep = brepOf(fused, fused->bounds(), 60);
        int fillets = 0;
        for (auto const& o : blobBrep.origins) {
            fillets += o.b.leaf != nullptr;
        }
        check(fillets == 1 && blobBrep.faces.size() == 8,
              QString("sdf B-rep: a smooth union has a fillet face (%1 faces, %2 fillets)")
                  .arg(blobBrep.faces.size())
                  .arg(fillets));

        // meshing a sphere: area 4 pi r^2, closed, outward
        TriangleMesh m = meshNode(*ball, ball->bounds(), 48);
        double area = 0, outward = 0;
        std::map<std::pair<int, int>, int> edges;
        for (auto const& t : m.triangles) {
            V3 n = cross(m.vertices[t[1]] - m.vertices[t[0]], m.vertices[t[2]] - m.vertices[t[0]]);
            area += 0.5 * length(n);
            outward += dot(n, (m.vertices[t[0]] + m.vertices[t[1]] + m.vertices[t[2]]) / 3.0);
            for (int e = 0; e < 3; ++e) {
                edges[{t[e], t[(e + 1) % 3]}]++;
            }
        }
        int unpaired = 0;
        for (auto const& [e, count] : edges) {
            if (count != 1 || edges.count({e.second, e.first}) == 0) {
                ++unpaired;
            }
        }
        check(approx(area, 4 * M_PI, 0.03 * 4 * M_PI) && unpaired == 0 && outward > 0,
              QString("sdf: meshing a sphere (%1 triangles, area %2, %3 open edges)")
                  .arg(m.triangles.size()).arg(area).arg(unpaired));
        GridPtr back = gridFromShape(meshToShape(m), 40);
        check(approx(back->eval(V3()), -1.0, 0.05), QString("sdf: a mesh converts back to a grid (%1)").arg(back->eval(V3())));

        // through the operations, as in the GUI: SDF box + SDF sphere, union, to mesh
        {
            gui::Document d(registry);
            int b = d.addObject("SDF primitives/box", {gp_Pnt(0, 0, 0), gp_Vec(2, 1, 1), 0.1});
            int s = d.addObject("SDF primitives/sphere", {gp_Pnt(1, 0, 0), 0.8});
            int u = d.addObject("SDF operations/union", {gui::RefList{gui::ObjectRef{b}, gui::ObjectRef{s}}, 0.0});
            int me = d.addObject("SDF conversions/to mesh (SDF to triangles)", {gui::ObjectRef{u}, 160});
            auto const* o = d.object(me);
            bool isShape = o && o->error.empty() && std::holds_alternative<geoml::Shape>(o->result) &&
                           o->displayable() && d.object(u)->displayable() && !d.object(u)->visible;
            check(isShape, QString("sdf: union of an SDF box and sphere to mesh, the union hidden (%1)")
                               .arg(QString::fromStdString(o ? o->error : "no object")));
            // selecting a mesh or an SDF B-rep shows its properties (faces without surfaces)
            int br = d.addObject("SDF conversions/to B-rep (faces by origin)", {gui::ObjectRef{u}, 40});
            gui::PropertiesView properties(d);
            properties.showObject(me);
            bool meshShown = properties.toPlainText().contains("a triangle mesh");
            properties.showObject(br);
            bool brepShown = properties.toPlainText().contains("Volume");
            check(meshShown && brepShown, "sdf: the properties of a mesh and of an SDF B-rep (no surfaces)");
        }

        // GLSL: one function per node, shared subtrees once, numbers in the parameter array
        Codegen cg;
        NodePtr shared = sphere(V3(0, 0, 1), 0.5);
        std::string fn = cg.function(unite({shared, translate(shared, V3(1, 0, 0)), gridNode(g)}, 0.1));
        check(cg.code().find("float " + fn + "(vec3 p)") != std::string::npos && cg.grids().size() == 1 &&
                  nodeCount(unite({shared, translate(shared, V3(1, 0, 0))})) == 3 && cg.params().size() > 10,
              QString("sdf: GLSL code generation (%1 parameters)").arg(cg.params().size()));
    }

    out << (failures == 0 ? "ALL PASSED" : QString::number(failures) + " FAILURES") << '\n';
    return failures;
}

} // namespace

int main(int argc, char* argv[])
{
    // the render view needs desktop OpenGL 3.3 (Qt would otherwise pick ANGLE on some systems)
    QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QApplication::setApplicationName("geoml GUI");

    geoml::init();

    gui::OperationRegistry registry;
    gui::registerAllOperations(registry);

    int test = app.arguments().indexOf("--self-test");
    if (test >= 0 && test + 1 < app.arguments().size()) {
        return selfTest(registry, app.arguments()[test + 1]) == 0 ? 0 : 1;
    }
    gui::Document document(registry);
    gui::MainWindow window(document, gui::exampleNames());
    gui::AppController controller(document, window);

    window.show();

    // start with the blend surface playground, or the example given on the command line
    int example = 0;
    QStringList args = app.arguments();
    int pos = args.indexOf("--example");
    if (pos >= 0 && pos + 1 < args.size()) {
        example = args[pos + 1].toInt();
    }
    if (!args.contains("--empty")) {
        controller.loadExample(example);
    }
    // --show "name;name": show only these objects (for checking intermediate results of examples)
    int showArg = args.indexOf("--show");
    if (showArg >= 0 && showArg + 1 < args.size()) {
        QStringList names = args[showArg + 1].split(';');
        for (int row = 0; row < document.count(); ++row) {
            auto const& o = document.at(row);
            document.setVisible(o.id, names.contains(QString::fromStdString(o.name)));
        }
    }

    // --print-errors: list the objects whose evaluation failed (for checking examples)
    if (args.contains("--print-errors")) {
        for (int row = 0; row < document.count(); ++row) {
            auto const& o = document.at(row);
            if (!o.error.empty()) {
                std::fprintf(stderr, "error: %s: %s\n", o.name.c_str(), o.error.c_str());
            }
        }
        std::fflush(stderr);
    }
    if (args.contains("--control-nets")) {
        controller.setControlNetsVisible(true);
    }

    // --hide-docks: only the 3D view (for pictures)
    if (args.contains("--hide-docks")) {
        for (auto dock : window.findChildren<QDockWidget*>()) {
            dock->hide();
        }
    }

    // --view-dir x,y,z: look at the scene from this direction (towards the origin)
    int dir = args.indexOf("--view-dir");
    if (dir >= 0 && dir + 1 < args.size()) {
        QStringList xyz = args[dir + 1].split(',');
        if (xyz.size() == 3) {
            double x = xyz[0].toDouble(), y = xyz[1].toDouble(), z = xyz[2].toDouble();
            QTimer::singleShot(300, &window, [&window, x, y, z]() {
                window.viewer()->view()->SetProj(x, y, z);
                window.viewer()->fitAll();
            });
        }
    }

    // --render: show the render view; --samples n: how many samples a screenshot of it waits for
    if (args.contains("--render")) {
        window.showRenderView(true);
    }
    else if (args.contains("--model-view")) {
        window.showRenderView(false);
    }
    // --render-options mode=xray|clay|studio|field,offset=d,lines=step,cut=x|y|z|off[:position[:flip]],material=0..3,sun=azimuth:elevation
    // --render-dir x,y,z: look at the render scene from this direction
    int optionsArg = args.indexOf("--render-options");
    int renderDirArg = args.indexOf("--render-dir");
    QString options = optionsArg >= 0 && optionsArg + 1 < args.size() ? args[optionsArg + 1] : QString();
    QString renderDir = renderDirArg >= 0 && renderDirArg + 1 < args.size() ? args[renderDirArg + 1] : QString();
    if (!options.isEmpty() || !renderDir.isEmpty()) {
        QTimer::singleShot(1000, &window, [&window, options, renderDir]() {
            gui::RenderView* view = window.renderView();
            gui::RenderSettings s = view->canvas()->settings();
            for (QString const& option : options.split(',', Qt::SkipEmptyParts)) {
                QString key = option.section('=', 0, 0), value = option.section('=', 1);
                QStringList parts = value.split(':');
                if (key == "mode") {
                    s.mode = value == "xray"    ? gui::RenderSettings::Mode::XRay
                             : value == "clay"  ? gui::RenderSettings::Mode::Clay
                             : value == "field" ? gui::RenderSettings::Mode::Field
                                                : gui::RenderSettings::Mode::Studio;
                }
                else if (key == "offset") {
                    s.offset = value.toDouble();
                }
                else if (key == "lines") {
                    s.isoStep = value.toDouble();
                }
                else if (key == "cut") {
                    s.cut = parts[0] != "off";
                    s.cutAxis = parts[0] == "x" ? 0 : parts[0] == "y" ? 1 : 2;
                    if (parts.size() > 1) {
                        s.cutPosition = parts[1].toDouble();
                    }
                    s.cutFlip = parts.size() > 2 && parts[2] == "flip";
                }
                else if (key == "material") {
                    s.material = static_cast<gui::RenderSettings::Material>(value.toInt());
                }
                else if (key == "sun" && parts.size() == 2) {
                    s.sunAzimuth = parts[0].toDouble();
                    s.sunElevation = parts[1].toDouble();
                }
            }
            view->setSettings(s);
            QStringList xyz = renderDir.split(',');
            if (xyz.size() == 3) {
                view->canvas()->setViewDirection(sdf::V3(xyz[0].toDouble(), xyz[1].toDouble(), xyz[2].toDouble()));
                view->canvas()->fitAll();
            }
        });
    }
    int samplesArg = args.indexOf("--samples");
    int samples = samplesArg >= 0 && samplesArg + 1 < args.size() ? args[samplesArg + 1].toInt() : 64;

    // --screenshot <file>: save a picture of the window once it has settled, then quit (used for docs and checks)
    int shot = args.indexOf("--screenshot");
    if (shot >= 0 && shot + 1 < args.size() && window.isRenderViewShown()) {
        QString file = args[shot + 1];
        auto timer = new QTimer(&window);
        auto started = std::make_shared<QTime>(QTime::currentTime());
        QObject::connect(timer, &QTimer::timeout, &window, [&window, file, samples, started]() {
            int done = window.renderView()->canvas()->sampleCount();
            if (started->msecsTo(QTime::currentTime()) < 1500 ||
                (done < samples && started->msecsTo(QTime::currentTime()) < 180000)) {
                return;
            }
            window.grab().save(file);
            window.renderView()->canvas()->grabFramebuffer().save(file + ".render.png");
            QApplication::quit();
        });
        timer->start(200);
    }
    else if (shot >= 0 && shot + 1 < args.size()) {
        QString file = args[shot + 1];
        QTimer::singleShot(2500, &window, [&window, file]() {
            // the OpenGL view is a native child window that a window grab does not capture:
            // paint the view's own dump into its place
            QPixmap picture = window.grab();
            QString viewFile = file + ".view.png";
            if (window.viewer()->saveImage(viewFile)) {
                QPainter painter(&picture);
                QRect target(window.viewer()->mapTo(&window, QPoint(0, 0)), window.viewer()->size());
                painter.drawImage(target, QImage(viewFile));
                painter.end();
                QFile::remove(viewFile);
            }
            picture.save(file);
            QApplication::quit();
        });
    }

    return app.exec();
}

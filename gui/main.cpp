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
#include "view/MainWindow.h"
#include "view/OccViewer.h"

#include <geoml/geoml.h>

#include <QApplication>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QTextStream>

#include <BRep_Tool.hxx>
#include <TopoDS.hxx>
#include <TopExp_Explorer.hxx>
#include <QStringList>
#include <QTimer>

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

        auto bind = [&](gui::OperationSpec const& spec, gui::ParamSpec const& p) -> gui::Value {
            std::string const& n = p.name;
            std::string const& cat = spec.category;
            bool curveBlend = spec.name.find("urve") != std::string::npos;
            if (p.type == gui::ParamType::RefList) {
                return n == "vcurves" ? vcurves : ucurves;
            }
            if (cat == "Transformations" && (n == "transform" || n == "trans" || n == "a" || n == "b" || n == "other")) {
                return transform;
            }
            if (n == "predicate" || n == "criterion" || n == "l" || n == "r" || n == "pred") return predicate;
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

    out << (failures == 0 ? "ALL PASSED" : QString::number(failures) + " FAILURES") << '\n';
    return failures;
}

} // namespace

int main(int argc, char* argv[])
{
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
    if (args.contains("--control-nets")) {
        controller.setControlNetsVisible(true);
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

    // --screenshot <file>: save a picture of the window once it has settled, then quit (used for docs and checks)
    int shot = args.indexOf("--screenshot");
    if (shot >= 0 && shot + 1 < args.size()) {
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

#include "controller/RenderController.h"

#include "model/Document.h"
#include "view/RenderView.h"

#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <TopExp_Explorer.hxx>

#include <QTimer>

namespace gui
{

RenderController::RenderController(Document const& document, RenderView* view, QObject* parent)
    : QObject(parent)
    , m_document(document)
    , m_view(view)
{
    for (auto signal : {&Document::objectAdded, &Document::objectChanged, &Document::objectAppearanceChanged,
                        &Document::objectRemoved}) {
        connect(&document, signal, this, [this](int) { scheduleRebuild(); });
    }
    connect(&document, &Document::reordered, this, &RenderController::scheduleRebuild);
}

void RenderController::scheduleRebuild()
{
    m_dirty = true;
    if (m_pending || !m_view->isVisible()) {
        return;
    }
    m_pending = true;
    QTimer::singleShot(0, this, [this]() {
        if (m_pending) {
            rebuild();
        }
    });
}

void RenderController::viewShown()
{
    if (m_dirty) {
        rebuild();
    }
}

void RenderController::rebuild()
{
    m_pending = false;
    m_dirty = false;
    m_view->canvas()->setScene(buildScene(m_document, &m_meshes, &m_meshShapes));
}

RenderScene RenderController::buildScene(Document const& document, std::map<int, RenderMeshItem>* cache,
                                         std::map<int, TopoDS_Shape>* cachedShapes)
{
    RenderScene scene;
    std::map<int, RenderMeshItem> used;
    std::map<int, TopoDS_Shape> usedShapes;
    for (int row = 0; row < document.count(); ++row) {
        ModelObject const& o = document.at(row);
        if (!o.visible || !o.ok()) {
            continue;
        }
        RenderColor color{float(o.color.r), float(o.color.g), float(o.color.b)};
        if (auto node = std::get_if<sdf::NodePtr>(&o.result)) {
            sdf::NodePtr n = *node;
            sdf::Box3 b = n->bounds();
            if (b.isEmpty()) {
                continue;
            }
            if (b.isInfinite()) {
                // unbounded solids (lattices, half-spaces) are shown inside a box
                sdf::Box3 clip = b.intersected(sdf::Box3::around(sdf::V3(), sdf::V3(5, 5, 5)));
                if (clip.isEmpty()) {
                    continue;
                }
                n = sdf::intersect({n, sdf::box(clip.center(), clip.size(), 0)});
            }
            scene.sdfs.push_back({o.id, n, color});
            continue;
        }
        if (!o.shape || o.shape->is_null() || !TopExp_Explorer(o.shape->shape(), TopAbs_FACE).More()) {
            continue;
        }
        TopoDS_Shape const& shape = o.shape->shape();
        if (cache && cachedShapes) {
            auto it = cache->find(o.id);
            auto st = cachedShapes->find(o.id);
            if (it != cache->end() && st != cachedShapes->end() && st->second.IsEqual(shape)) {
                RenderMeshItem item = it->second;
                item.color = color;
                scene.meshes.push_back(item);
                used[o.id] = item;
                usedShapes[o.id] = shape;
                continue;
            }
        }
        Bnd_Box box;
        BRepBndLib::Add(shape, box, false);
        if (box.IsVoid()) {
            continue;
        }
        double x0, y0, z0, x1, y1, z1;
        box.Get(x0, y0, z0, x1, y1, z1);
        double diagonal = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0) + (z1 - z0) * (z1 - z0));
        auto mesh = std::make_shared<sdf::TriangleMesh>(sdf::triangulate(shape, 0.0015 * diagonal, true));
        if (mesh->empty()) {
            continue;
        }
        RenderMeshItem item;
        item.objectId = o.id;
        item.mesh = mesh;
        item.color = color;
        try {
            // a coarse wall around the surface: enough for shadows and occlusion, works for open surfaces
            int resolution = 72;
            item.caster = sdf::gridFromMesh(*mesh, resolution, 0.75 * diagonal / resolution);
        }
        catch (std::exception const&) {
        }
        scene.meshes.push_back(item);
        used[o.id] = item;
        usedShapes[o.id] = shape;
    }
    if (cache && cachedShapes) {
        *cache = std::move(used);
        *cachedShapes = std::move(usedShapes);
    }
    return scene;
}

} // namespace gui

#pragma once
// Controller: keeps the render view in sync with the document. Visible SDF solids are ray marched; visible
// shapes with faces are triangulated, and get a coarse distance grid so that they cast shadows.

#include "render/RenderScene.h"

#include <TopoDS_Shape.hxx>

#include <QObject>

#include <map>

namespace gui
{

class Document;
class RenderView;

class RenderController : public QObject
{
    Q_OBJECT

public:
    RenderController(Document const& document, RenderView* view, QObject* parent = nullptr);

    /// Rebuilds the render scene now.
    void rebuild();
    /// Rebuilds soon (changes come in bursts), or when the view is shown next.
    void scheduleRebuild();
    /// The view became visible: catch up with the changes made while it was hidden.
    void viewShown();

    /// The scene the document describes.
    static RenderScene buildScene(Document const& document, std::map<int, RenderMeshItem>* cache = nullptr,
                                  std::map<int, TopoDS_Shape>* cachedShapes = nullptr);

private:
    Document const& m_document;
    RenderView* m_view;
    bool m_pending = false;
    bool m_dirty = true;
    std::map<int, RenderMeshItem> m_meshes;
    std::map<int, TopoDS_Shape> m_meshShapes;
};

} // namespace gui

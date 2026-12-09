#pragma once
// Controller: keeps the 3D view in sync with the document and translates clicks in the view
// into object selections or sub-shape picks.

#include "model/Value.h"
#include "sdf/Sdf.h"

#include <AIS_InteractiveObject.hxx>
#include <TopoDS_Shape.hxx>
#include <TopAbs_ShapeEnum.hxx>

#include <QObject>

#include <map>
#include <vector>

namespace gui
{

class Document;
class OccViewer;

class ViewerController : public QObject
{
    Q_OBJECT

public:
    ViewerController(Document const& document, OccViewer* viewer, QObject* parent = nullptr);

    void setControlNetsVisible(bool on);
    void setFaceEdgesVisible(bool on);

    /// Highlights an object in the view (or nothing for -1).
    void highlight(int objectId);

    /// Lets the user click a sub-shape of the given type; reports it with subShapePicked.
    void beginPick(TopAbs_ShapeEnum type);
    void endPick();
    bool isPicking() const { return m_picking; }

    void fitAll();
    void redisplayAll();

signals:
    void objectClicked(int objectId); // -1 if the click hit nothing
    void subShapePicked(gui::ObjectRef const& ref);

private:
    void display(int id);
    void erase(int id);
    void onViewerSelection();
    void activate(Handle(AIS_InteractiveObject) const& object);
    int objectIdOf(Handle(AIS_InteractiveObject) const& object) const;
    /// SDF solids are shown as meshes (surface nets), cached per object as long as the solid does not change.
    TopoDS_Shape sdfPreview(int id, sdf::NodePtr const& node);
    static constexpr int previewResolution = 110;
    std::map<int, std::pair<sdf::NodePtr, TopoDS_Shape>> m_sdfPreviews;

    Document const& m_document;
    OccViewer* m_viewer;

    struct Presentation
    {
        Handle(AIS_InteractiveObject) main;   // selectable
        std::vector<Handle(AIS_InteractiveObject)> extras; // control nets, not selectable
    };
    std::map<int, Presentation> m_presentations;

    bool m_controlNets = false;
    bool m_faceEdges = true;
    bool m_picking = false;
    TopAbs_ShapeEnum m_pickType = TopAbs_SHAPE;
    bool m_fitPending = true;
    bool m_ignoreSelection = false;
};

} // namespace gui

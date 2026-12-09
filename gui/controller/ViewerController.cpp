#include "controller/ViewerController.h"

#include "model/Document.h"
#include "sdf/SdfGrid.h"
#include "view/OccViewer.h"

#include <AIS_Shape.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BezierCurve.hxx>
#include <Geom_BezierSurface.hxx>
#include <Prs3d_LineAspect.hxx>
#include <Prs3d_PointAspect.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <StdSelect_BRepOwner.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>

namespace gui
{

namespace
{

Quantity_Color toColor(Color const& c)
{
    return Quantity_Color(c.r, c.g, c.b, Quantity_TOC_RGB);
}

// adds the poles and the control polygon / net to a compound
class NetBuilder
{
public:
    NetBuilder() { m_builder.MakeCompound(m_compound); }

    void addPolyline(std::vector<gp_Pnt> const& points)
    {
        for (auto const& p : points) {
            m_builder.Add(m_compound, BRepBuilderAPI_MakeVertex(p).Vertex());
        }
        for (size_t i = 0; i + 1 < points.size(); ++i) {
            if (points[i].Distance(points[i + 1]) > 1e-9) {
                m_builder.Add(m_compound, BRepBuilderAPI_MakeEdge(points[i], points[i + 1]).Edge());
            }
        }
        m_empty = m_empty && points.empty();
    }

    void addGrid(TColgp_Array2OfPnt const& poles)
    {
        for (int i = poles.LowerRow(); i <= poles.UpperRow(); ++i) {
            std::vector<gp_Pnt> row;
            for (int j = poles.LowerCol(); j <= poles.UpperCol(); ++j) {
                row.push_back(poles(i, j));
            }
            addPolyline(row);
        }
        for (int j = poles.LowerCol(); j <= poles.UpperCol(); ++j) {
            std::vector<gp_Pnt> col;
            for (int i = poles.LowerRow(); i <= poles.UpperRow(); ++i) {
                col.push_back(poles(i, j));
            }
            // vertices were added with the rows already; only add the lines
            for (size_t k = 0; k + 1 < col.size(); ++k) {
                if (col[k].Distance(col[k + 1]) > 1e-9) {
                    m_builder.Add(m_compound, BRepBuilderAPI_MakeEdge(col[k], col[k + 1]).Edge());
                }
            }
        }
    }

    void addCurve(Handle(Geom_Curve) const& curve)
    {
        Handle(Geom_Curve) basis = curve;
        if (auto bspline = Handle(Geom_BSplineCurve)::DownCast(basis)) {
            std::vector<gp_Pnt> poles;
            for (int i = 1; i <= bspline->NbPoles(); ++i) {
                poles.push_back(bspline->Pole(i));
            }
            addPolyline(poles);
        }
        else if (auto bezier = Handle(Geom_BezierCurve)::DownCast(basis)) {
            std::vector<gp_Pnt> poles;
            for (int i = 1; i <= bezier->NbPoles(); ++i) {
                poles.push_back(bezier->Pole(i));
            }
            addPolyline(poles);
        }
    }

    void addSurface(Handle(Geom_Surface) const& surface)
    {
        if (auto bspline = Handle(Geom_BSplineSurface)::DownCast(surface)) {
            addGrid(bspline->Poles());
            m_empty = false;
        }
        else if (auto bezier = Handle(Geom_BezierSurface)::DownCast(surface)) {
            TColgp_Array2OfPnt poles(1, bezier->NbUPoles(), 1, bezier->NbVPoles());
            bezier->Poles(poles);
            addGrid(poles);
            m_empty = false;
        }
    }

    void addShape(TopoDS_Shape const& shape)
    {
        int faces = 0;
        for (TopExp_Explorer e(shape, TopAbs_FACE); e.More() && faces < 50; e.Next(), ++faces) {
            addSurface(BRep_Tool::Surface(TopoDS::Face(e.Current())));
        }
        if (faces == 0) {
            int edges = 0;
            for (TopExp_Explorer e(shape, TopAbs_EDGE); e.More() && edges < 200; e.Next(), ++edges) {
                double f, l;
                Handle(Geom_Curve) c = BRep_Tool::Curve(TopoDS::Edge(e.Current()), f, l);
                if (!c.IsNull()) {
                    addCurve(c);
                }
            }
        }
    }

    bool empty() const { return m_empty; }
    TopoDS_Compound const& compound() const { return m_compound; }

private:
    BRep_Builder m_builder;
    TopoDS_Compound m_compound;
    bool m_empty = true;
};

bool hasFaces(TopoDS_Shape const& shape)
{
    return TopExp_Explorer(shape, TopAbs_FACE).More();
}

} // namespace

ViewerController::ViewerController(Document const& document, OccViewer* viewer, QObject* parent)
    : QObject(parent)
    , m_document(document)
    , m_viewer(viewer)
{
    connect(&document, &Document::objectAdded, this, [this](int id) { display(id); });
    connect(&document, &Document::objectChanged, this, [this](int id) { display(id); });
    connect(&document, &Document::objectAppearanceChanged, this, [this](int id) { display(id); });
    connect(&document, &Document::objectAboutToBeRemoved, this, [this](int id, int) { erase(id); });
    connect(viewer, &OccViewer::selectionChanged, this, &ViewerController::onViewerSelection);
}

void ViewerController::erase(int id)
{
    auto it = m_presentations.find(id);
    if (it == m_presentations.end()) {
        return;
    }
    auto const& ctx = m_viewer->context();
    if (!it->second.main.IsNull()) {
        ctx->Remove(it->second.main, false);
    }
    for (auto const& extra : it->second.extras) {
        ctx->Remove(extra, false);
    }
    m_presentations.erase(it);
    m_viewer->requestRedraw();
}

void ViewerController::display(int id)
{
    erase(id);
    ModelObject const* object = m_document.object(id);
    if (!object || !object->ok() || !object->visible) {
        m_viewer->requestRedraw();
        return;
    }
    TopoDS_Shape shape;
    if (auto node = std::get_if<sdf::NodePtr>(&object->result)) {
        shape = sdfPreview(id, *node);
    }
    else if (object->shape && !object->shape->is_null()) {
        shape = object->shape->shape();
    }
    if (shape.IsNull()) {
        m_viewer->requestRedraw();
        return;
    }

    auto const& ctx = m_viewer->context();
    Quantity_Color color = toColor(object->color);

    Presentation presentation;
    Handle(AIS_Shape) ais = new AIS_Shape(shape);
    // sub-shapes chosen from another shape lie on top of it: draw them slightly in front
    OperationSpec const* spec = m_document.registry().find(object->operationId);
    if (spec && spec->category == "Shape (naming & choosing)") {
        Handle(Prs3d_ShadingAspect) shading = new Prs3d_ShadingAspect();
        shading->Aspect()->SetPolygonOffsets(Aspect_POM_Fill, -1.0f, -4.0f);
        ais->Attributes()->SetShadingAspect(shading);
    }
    ais->SetColor(color);
    ais->Attributes()->SetFaceBoundaryDraw(m_faceEdges);
    ais->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(Quantity_NOC_GRAY20, Aspect_TOL_SOLID, 1.0));
    ais->Attributes()->SetPointAspect(new Prs3d_PointAspect(Aspect_TOM_BALL, color, 3.0));
    if (!hasFaces(shape)) {
        ais->SetWidth(3.0);
    }
    // a connection is shown as its edge: make it stand out
    if (object->kind() == ObjectKind::BlendSurfaceConnection || object->kind() == ObjectKind::BlendCurveConnection) {
        ais->SetWidth(5.0);
    }
    ctx->Display(ais, AIS_Shaded, 0, false);
    activate(ais);
    presentation.main = ais;

    // control nets of curves and surfaces, and the net of point grids
    bool showNet = m_controlNets || object->kind() == ObjectKind::PointGrid;
    if (showNet) {
        NetBuilder net;
        if (auto c = std::get_if<Handle(Geom_Curve)>(&object->result)) {
            net.addCurve(*c);
        }
        else if (auto s = std::get_if<Handle(Geom_Surface)>(&object->result)) {
            net.addSurface(*s);
        }
        else if (auto g = std::get_if<PointGrid>(&object->result)) {
            TColgp_Array2OfPnt poles(1, g->rowLength(), 1, g->colLength());
            for (int i = 0; i < g->rowLength(); ++i) {
                for (int j = 0; j < g->colLength(); ++j) {
                    poles(i + 1, j + 1) = g->at(i, j);
                }
            }
            net.addGrid(poles);
        }
        else if (object->kind() == ObjectKind::Shape) {
            net.addShape(shape);
        }
        if (!net.empty()) {
            Handle(AIS_Shape) netAis = new AIS_Shape(net.compound());
            Quantity_Color netColor(0.85, 0.35, 0.05, Quantity_TOC_RGB);
            netAis->SetColor(netColor);
            netAis->SetWidth(1.5);
            netAis->Attributes()->SetPointAspect(new Prs3d_PointAspect(Aspect_TOM_O_POINT, netColor, 1.5));
            ctx->Display(netAis, AIS_WireFrame, -1, false);
            ctx->Deactivate(netAis);
            presentation.extras.push_back(netAis);
        }
    }

    m_presentations[id] = presentation;

    if (m_fitPending) {
        m_fitPending = false;
        m_viewer->fitAll();
    }
    m_viewer->requestRedraw();
}

TopoDS_Shape ViewerController::sdfPreview(int id, sdf::NodePtr const& node)
{
    auto it = m_sdfPreviews.find(id);
    if (it != m_sdfPreviews.end() && it->second.first == node) {
        return it->second.second;
    }
    TopoDS_Shape shape;
    sdf::Box3 box = node->bounds();
    if (!box.isInfinite() && !box.isEmpty()) {
        try {
            shape = sdf::meshToShape(sdf::meshNode(*node, box, previewResolution));
        }
        catch (std::exception const&) {
        }
    }
    m_sdfPreviews[id] = {node, shape};
    return shape;
}

void ViewerController::redisplayAll()
{
    for (int row = 0; row < m_document.count(); ++row) {
        display(m_document.at(row).id);
    }
}

void ViewerController::setControlNetsVisible(bool on)
{
    m_controlNets = on;
    redisplayAll();
}

void ViewerController::setFaceEdgesVisible(bool on)
{
    m_faceEdges = on;
    redisplayAll();
}

void ViewerController::fitAll()
{
    m_viewer->fitAll();
}

void ViewerController::activate(Handle(AIS_InteractiveObject) const& object)
{
    auto const& ctx = m_viewer->context();
    ctx->Deactivate(object);
    ctx->Activate(object, m_picking ? AIS_Shape::SelectionMode(m_pickType) : 0);
}

void ViewerController::beginPick(TopAbs_ShapeEnum type)
{
    m_picking = true;
    m_pickType = type;
    m_ignoreSelection = true;
    m_viewer->context()->ClearSelected(false);
    m_ignoreSelection = false;
    for (auto const& [id, p] : m_presentations) {
        activate(p.main);
    }
    m_viewer->requestRedraw();
}

void ViewerController::endPick()
{
    if (!m_picking) {
        return;
    }
    m_picking = false;
    m_viewer->context()->ClearSelected(false);
    for (auto const& [id, p] : m_presentations) {
        activate(p.main);
    }
    m_viewer->requestRedraw();
}

int ViewerController::objectIdOf(Handle(AIS_InteractiveObject) const& object) const
{
    for (auto const& [id, p] : m_presentations) {
        if (p.main == object) {
            return id;
        }
    }
    return -1;
}

void ViewerController::highlight(int objectId)
{
    if (m_picking) {
        return;
    }
    auto const& ctx = m_viewer->context();
    m_ignoreSelection = true;
    ctx->ClearSelected(false);
    auto it = m_presentations.find(objectId);
    if (it != m_presentations.end() && !it->second.main.IsNull()) {
        ctx->AddOrRemoveSelected(it->second.main, false);
    }
    m_ignoreSelection = false;
    m_viewer->requestRedraw();
}

void ViewerController::onViewerSelection()
{
    if (m_ignoreSelection) {
        return;
    }
    auto const& ctx = m_viewer->context();
    ctx->InitSelected();
    if (!ctx->MoreSelected()) {
        if (!m_picking) {
            emit objectClicked(-1);
        }
        return;
    }

    int id = objectIdOf(ctx->SelectedInteractive());
    if (!m_picking) {
        emit objectClicked(id);
        return;
    }

    ModelObject const* object = m_document.object(id);
    // an SDF object is shown through a preview mesh and has no sub-shapes: a pick references the whole object
    if (object && std::holds_alternative<sdf::NodePtr>(object->result)) {
        emit subShapePicked(ObjectRef{id});
        return;
    }
    if (!object || !object->shape || !ctx->HasSelectedShape()) {
        return;
    }
    ObjectRef ref{id};
    if (m_pickType != TopAbs_SHAPE) {
        TopTools_IndexedMapOfShape map;
        TopExp::MapShapes(object->shape->shape(), m_pickType, map);
        int index = map.FindIndex(ctx->SelectedShape());
        if (index <= 0) {
            return;
        }
        // a face that is the whole object is referenced as the object itself
        if (map.Extent() == 1 && object->shape->shape().ShapeType() == m_pickType) {
            ref = ObjectRef{id};
        }
        else {
            ref = ObjectRef{id, m_pickType, index};
        }
    }
    emit subShapePicked(ref);
}

} // namespace gui

#include "controller/AppController.h"

#include "controller/Examples.h"
#include "controller/RenderController.h"
#include "controller/ViewerController.h"
#include "model/Document.h"
#include "view/MainWindow.h"
#include "view/NodeEditor.h"
#include "view/ObjectListModel.h"
#include "view/OccViewer.h"
#include "view/OperationBrowser.h"
#include "view/ParameterEditor.h"
#include "view/PropertiesView.h"
#include "view/RenderView.h"

#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>

#include <QFileDialog>
#include <QTimer>
#include <QMessageBox>

namespace gui
{

AppController::AppController(Document& document, MainWindow& window, QObject* parent)
    : QObject(parent)
    , m_document(document)
    , m_window(window)
{
    m_viewer = new ViewerController(document, window.viewer(), this);
    m_render = new RenderController(document, window.renderView(), this);
    connect(&window, &MainWindow::renderViewShown, m_render, &RenderController::viewShown);
    connect(window.renderView(), &RenderView::matchModelViewRequested, this, &AppController::matchRenderView);
    connect(window.renderView(), &RenderView::saveImageRequested, this, &AppController::saveImage);
    connect(window.renderView()->canvas(), &RenderCanvas::errorChanged, this, [this](QString const& error) {
        if (!error.isEmpty()) {
            m_window.log(tr("Render view: %1").arg(error), true);
        }
    });
    ParameterEditor* editor = window.parameterEditor();
    ObjectListModel* list = window.objectListModel();

    // creating and editing objects
    connect(window.operationBrowser(), &OperationBrowser::operationActivated, this, [this, editor](QString const& id) {
        cancelPick();
        editor->editNew(m_document.registry().find(id.toStdString()));
        m_window.showHint(tr("Fill in the parameters and press Create."));
    });
    connect(editor, &ParameterEditor::createRequested, this, &AppController::createObject);
    connect(editor, &ParameterEditor::applyRequested, this, &AppController::applyArguments);
    connect(editor, &ParameterEditor::pickRequested, this, &AppController::startPick);

    // selection: list <-> 3D view <-> editor
    connect(&window, &MainWindow::objectSelected, this, &AppController::selectObject);
    connect(m_viewer, &ViewerController::objectClicked, this, [this](int id) {
        if (id >= 0) {
            m_window.selectObject(id);
        }
    });
    connect(m_viewer, &ViewerController::subShapePicked, this, &AppController::finishPick);

    // edits in the object list
    connect(list, &ObjectListModel::renameRequested, this,
            [this](int id, QString const& name) { m_document.rename(id, name.toStdString()); });
    connect(list, &ObjectListModel::visibilityToggleRequested, this,
            [this](int id, bool visible) { m_document.setVisible(id, visible); });

    // keep the views up to date when the document changes
    auto refreshChoices = [editor]() { editor->refreshObjectChoices(); };
    connect(&document, &Document::objectAdded, this, refreshChoices);
    connect(&document, &Document::objectRemoved, this, [this, editor](int id) {
        if (editor->objectId() == id) {
            editor->clearEditor();
        }
        if (m_window.propertiesView()->objectId() == id) {
            m_window.propertiesView()->showObject(-1);
        }
        editor->refreshObjectChoices();
    });
    connect(&document, &Document::objectAppearanceChanged, this, refreshChoices);
    connect(&document, &Document::objectChanged, this, [this](int id) {
        if (m_window.propertiesView()->objectId() == id) {
            m_window.propertiesView()->showObject(id);
        }
    });
    connect(&document, &Document::message, &window, &MainWindow::log);

    // menus
    connect(&window, &MainWindow::newDocumentRequested, this, [this, editor]() {
        cancelPick();
        editor->clearEditor();
        m_document.clear();
    });
    connect(&window, &MainWindow::exampleRequested, this, &AppController::loadExample);
    connect(&window, &MainWindow::deleteRequested, this, &AppController::deleteSelected);
    connect(&window, &MainWindow::exportBrepRequested, this, &AppController::exportBrep);
    connect(&window, &MainWindow::saveImageRequested, this, &AppController::saveImage);
    connect(&window, &MainWindow::fitAllRequested, m_viewer, &ViewerController::fitAll);
    connect(&window, &MainWindow::projectionRequested, window.viewer(), &OccViewer::setProjection);
    connect(&window, &MainWindow::controlNetsToggled, m_viewer, &ViewerController::setControlNetsVisible);
    connect(&window, &MainWindow::edgesToggled, m_viewer, &ViewerController::setFaceEdgesVisible);
    connect(&window, &MainWindow::cancelRequested, this, &AppController::cancelPick);

    setupNodeEditor();
}

void AppController::setupNodeEditor()
{
    NodeEditor* nodes = m_window.nodeEditor();
    connect(nodes, &NodeEditor::nodeSelected, this, [this](int id) { m_window.selectObject(id); });
    connect(nodes, &NodeEditor::nodeActivated, this, [this](int id) { m_window.selectObject(id); });
    connect(nodes, &NodeEditor::connectRequested, this, &AppController::connectNodes);
    connect(nodes, &NodeEditor::disconnectRequested, this, [this](int target, int param, int source) {
        m_document.disconnect(target, param, source);
        afterArgumentsChanged(target, true);
    });
    connect(nodes, &NodeEditor::createRequested, this, &AppController::createNode);
    connect(nodes, &NodeEditor::deleteRequested, this, &AppController::deleteObject);
    connect(nodes, &NodeEditor::renameRequested, this,
            [this](int id, QString const& name) { m_document.rename(id, name.toStdString()); });
    connect(nodes, &NodeEditor::visibilityToggleRequested, this,
            [this](int id, bool visible) { m_document.setVisible(id, visible); });
    connect(nodes, &NodeEditor::argumentEdited, this, [this](int id, int param, Value const& value) {
        ModelObject const* object = m_document.object(id);
        if (!object || param < 0 || param >= static_cast<int>(object->arguments.size())) {
            return;
        }
        auto arguments = object->arguments;
        arguments[param] = value;
        m_document.setArguments(id, arguments);
        afterArgumentsChanged(id, false);
    });
    connect(nodes, &NodeEditor::nodeMoved, this,
            [this](int id, double x, double y) { m_document.setNodePosition(id, x, y); });
    connect(nodes, &NodeEditor::hint, &m_window, &MainWindow::showHint);
}

void AppController::afterArgumentsChanged(int objectId, bool wiresChanged)
{
    ParameterEditor* editor = m_window.parameterEditor();
    if (editor->objectId() != objectId) {
        return;
    }
    if (wiresChanged) {
        editor->editObject(objectId); // wired fields look different
    }
    else {
        editor->reloadValues();
    }
}

void AppController::connectNodes(int targetId, int paramIndex, int sourceId)
{
    std::string error = m_document.connect(targetId, paramIndex, sourceId);
    if (!error.empty()) {
        m_window.log(tr("Cannot connect: %1").arg(QString::fromStdString(error)), true);
        m_window.showHint(tr("Cannot connect: %1").arg(QString::fromStdString(error)));
        return;
    }
    ModelObject const* target = m_document.object(targetId);
    ModelObject const* source = m_document.object(sourceId);
    OperationSpec const* spec = m_document.registry().find(target->operationId);
    m_window.showHint(tr("Connected %1 to %2.%3")
                          .arg(QString::fromStdString(source->name), QString::fromStdString(target->name),
                               QString::fromStdString(spec->params[paramIndex].name)));
    afterArgumentsChanged(targetId, true);
}

void AppController::createNode(QString const& operationId, int sourceId)
{
    OperationSpec const* spec = m_document.registry().find(operationId.toStdString());
    if (!spec) {
        return;
    }
    std::vector<Value> defaults;
    for (auto const& p : spec->params) {
        defaults.push_back(p.defaultValue);
    }
    int id = m_document.addObject(spec->id, defaults);

    // dropped from an output: wire it into the first input that takes it, preferring empty ones
    if (sourceId >= 0) {
        ModelObject const* object = m_document.object(id);
        int best = -1;
        for (size_t i = 0; i < spec->params.size(); ++i) {
            if (!m_document.checkConnection(id, static_cast<int>(i), sourceId).empty()) {
                continue;
            }
            Value const& v = object->arguments[i];
            bool empty = (std::holds_alternative<ObjectRef>(v) && !std::get<ObjectRef>(v).isValid()) ||
                         (std::holds_alternative<RefList>(v) && std::get<RefList>(v).empty());
            if (best < 0 || empty) {
                best = static_cast<int>(i);
                if (empty) {
                    break;
                }
            }
        }
        if (best >= 0) {
            m_document.connect(id, best, sourceId);
        }
    }
    m_window.selectObject(id);
}


void AppController::createObject(QString const& operationId, std::vector<Value> const& values)
{
    cancelPick();
    try {
        int id = m_document.addObject(operationId.toStdString(), values);
        ModelObject const* object = m_document.object(id);
        if (object && object->ok()) {
            m_window.log(tr("Created %1").arg(QString::fromStdString(object->name)));
        }
        m_window.selectObject(id);
    }
    catch (std::exception const& e) {
        m_window.log(QString::fromStdString(e.what()), true);
    }
}

void AppController::applyArguments(int objectId, std::vector<Value> const& values)
{
    m_document.setArguments(objectId, values);
}

void AppController::selectObject(int objectId)
{
    cancelPick();
    m_window.parameterEditor()->editObject(objectId);
    m_window.propertiesView()->showObject(objectId);
    m_window.nodeEditor()->selectNode(objectId);
    m_viewer->highlight(objectId);
}

void AppController::startPick(int paramIndex, int shapeType)
{
    m_pickParam = paramIndex;
    auto type = static_cast<TopAbs_ShapeEnum>(shapeType);
    m_viewer->beginPick(type);
    QString what = type == TopAbs_SHAPE ? tr("an object") : tr("a %1").arg(QString::fromStdString(shapeTypeName(type)).toLower());
    m_window.showHint(tr("Pick mode: click %1 in the 3D view (Esc cancels).").arg(what));
    m_window.viewer()->setFocus();
}

void AppController::finishPick(ObjectRef const& ref)
{
    if (m_pickParam < 0) {
        return;
    }
    int param = m_pickParam;
    m_pickParam = -1;
    m_viewer->endPick();
    m_window.showHint(tr("Picked %1").arg(QString::fromStdString(m_document.describe(ref))));
    m_window.parameterEditor()->setPickedRef(param, ref);
}

void AppController::cancelPick()
{
    if (m_pickParam >= 0 || m_viewer->isPicking()) {
        m_pickParam = -1;
        m_viewer->endPick();
        m_window.showHint(tr("Picking cancelled."));
    }
}

void AppController::deleteSelected()
{
    deleteObject(m_window.selectedObjectId());
}

void AppController::deleteObject(int id)
{
    ModelObject const* object = m_document.object(id);
    if (!object) {
        return;
    }
    auto deps = m_document.dependents(id);
    if (!deps.empty()) {
        auto answer = QMessageBox::question(
            &m_window, tr("Delete object"),
            tr("%1 other object(s) depend on '%2' and will be deleted too. Continue?")
                .arg(deps.size())
                .arg(QString::fromStdString(object->name)));
        if (answer != QMessageBox::Yes) {
            return;
        }
    }
    m_document.removeObject(id);
}

void AppController::loadExample(int index)
{
    cancelPick();
    m_window.parameterEditor()->clearEditor();
    try {
        int select = buildExample(m_document, index);
        m_window.log(tr("Loaded example: %1").arg(exampleNames().value(index)));
        // fit once the window layout has settled
        auto direction = exampleViewDirection(index);
        m_window.nodeEditor()->arrange();
        QTimer::singleShot(150, m_viewer, [this, direction]() {
            m_window.nodeEditor()->fitAll();
            if (direction) {
                m_window.viewer()->view()->SetProj(direction->X(), direction->Y(), direction->Z());
            }
            m_viewer->fitAll();
            matchRenderView();
        });
        auto render = exampleRenderSettings(index);
        m_window.renderView()->setSettings(render.value_or(RenderSettings()));
        if (render) {
            m_window.showRenderView(true);
        }
        m_render->scheduleRebuild();
        if (select >= 0) {
            m_window.selectObject(select);
        }
    }
    catch (std::exception const& e) {
        m_window.log(tr("Example failed: %1").arg(QString::fromStdString(e.what())), true);
    }
}

void AppController::setControlNetsVisible(bool on)
{
    m_viewer->setControlNetsVisible(on);
}

void AppController::exportBrep()
{
    QString fileName =
        QFileDialog::getSaveFileName(&m_window, tr("Export visible shapes"), QString(), tr("BREP files (*.brep)"));
    if (fileName.isEmpty()) {
        return;
    }
    TopoDS_Compound compound;
    BRep_Builder builder;
    builder.MakeCompound(compound);
    for (int row = 0; row < m_document.count(); ++row) {
        ModelObject const& o = m_document.at(row);
        if (o.ok() && o.visible && o.shape && !o.shape->is_null()) {
            builder.Add(compound, o.shape->shape());
        }
    }
    if (BRepTools::Write(compound, fileName.toLocal8Bit().constData())) {
        m_window.log(tr("Exported %1").arg(fileName));
    }
    else {
        m_window.log(tr("Could not write %1").arg(fileName), true);
    }
}

void AppController::matchRenderView()
{
    double x = 0, y = 0, z = 1;
    m_window.viewer()->view()->Proj(x, y, z);
    m_window.renderView()->canvas()->setViewDirection(sdf::V3(x, y, z));
}

void AppController::saveImage()
{
    QString fileName =
        QFileDialog::getSaveFileName(&m_window, tr("Save view as image"), QString(), tr("Images (*.png *.jpg *.bmp)"));
    if (fileName.isEmpty()) {
        return;
    }
    bool saved = m_window.isRenderViewShown() ? m_window.renderView()->canvas()->grabFramebuffer().save(fileName)
                                              : m_window.viewer()->saveImage(fileName);
    if (saved) {
        m_window.log(tr("Saved %1").arg(fileName));
    }
    else {
        m_window.log(tr("Could not save %1").arg(fileName), true);
    }
}

} // namespace gui

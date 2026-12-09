#include "view/MainWindow.h"

#include "model/Document.h"
#include "view/NodeEditor.h"
#include "view/ObjectListModel.h"
#include "view/OccViewer.h"
#include "view/OperationBrowser.h"
#include "view/ParameterEditor.h"
#include "view/PropertiesView.h"
#include "view/RenderView.h"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableView>
#include <QTime>
#include <QTimer>
#include <QToolBar>

namespace gui
{

MainWindow::MainWindow(Document const& document, QStringList const& exampleNames, QWidget* parent)
    : QMainWindow(parent)
    , m_document(document)
{
    setWindowTitle(tr("geoml GUI"));
    resize(1600, 1000);
    setDockNestingEnabled(true);

    // center: the OpenCASCADE view for modeling, the ray marching view for mixed BRep / SDF rendering
    m_views = new QTabWidget(this);
    m_views->setDocumentMode(true);
    m_viewer = new OccViewer(m_views);
    m_renderView = new RenderView(m_views);
    m_views->addTab(m_viewer, tr("3D view (OpenCASCADE)"));
    m_views->addTab(m_renderView, tr("Render (ray marching, BRep + SDF)"));
    setCentralWidget(m_views);
    connect(m_views, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1) {
            emit renderViewShown();
        }
    });

    // left: operations and objects
    m_browser = new OperationBrowser(document.registry(), this);
    auto browserDock = new QDockWidget(tr("Operations (geoml API)"), this);
    browserDock->setObjectName("operations");
    browserDock->setWidget(m_browser);
    addDockWidget(Qt::LeftDockWidgetArea, browserDock);

    m_objectModel = new ObjectListModel(document, this);
    m_objectList = new QTableView(this);
    m_objectList->setModel(m_objectModel);
    m_objectList->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_objectList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_objectList->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::DoubleClicked);
    m_objectList->verticalHeader()->hide();
    m_objectList->verticalHeader()->setDefaultSectionSize(22);
    m_objectList->horizontalHeader()->setStretchLastSection(true);
    m_objectList->setColumnWidth(ObjectListModel::NameColumn, 190);
    m_objectList->setColumnWidth(ObjectListModel::KindColumn, 80);
    m_objectList->setColumnWidth(ObjectListModel::OperationColumn, 150);
    m_objectList->setAlternatingRowColors(true);
    auto objectsDock = new QDockWidget(tr("Objects"), this);
    objectsDock->setObjectName("objects");
    objectsDock->setWidget(m_objectList);
    addDockWidget(Qt::LeftDockWidgetArea, objectsDock);
    splitDockWidget(browserDock, objectsDock, Qt::Vertical);

    // right: parameters and properties
    m_editor = new ParameterEditor(document, this);
    auto editorDock = new QDockWidget(tr("Parameters"), this);
    editorDock->setObjectName("parameters");
    editorDock->setWidget(m_editor);
    addDockWidget(Qt::RightDockWidgetArea, editorDock);

    m_properties = new PropertiesView(document, this);
    auto propertiesDock = new QDockWidget(tr("Properties"), this);
    propertiesDock->setObjectName("properties");
    propertiesDock->setWidget(m_properties);
    addDockWidget(Qt::RightDockWidgetArea, propertiesDock);
    splitDockWidget(editorDock, propertiesDock, Qt::Vertical);

    // bottom: the node editor for visual programming, and the log
    m_nodeEditor = new NodeEditor(document, this);
    auto nodesDock = new QDockWidget(tr("Node editor (visual programming)"), this);
    nodesDock->setObjectName("nodes");
    nodesDock->setWidget(m_nodeEditor);
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    addDockWidget(Qt::BottomDockWidgetArea, nodesDock);

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    auto logDock = new QDockWidget(tr("Log"), this);
    logDock->setObjectName("log");
    logDock->setWidget(m_log);
    addDockWidget(Qt::RightDockWidgetArea, logDock);
    tabifyDockWidget(propertiesDock, logDock);
    propertiesDock->raise();

    resizeDocks({browserDock, editorDock}, {420, 480}, Qt::Horizontal);
    resizeDocks({browserDock, objectsDock}, {450, 400}, Qt::Vertical);
    resizeDocks({editorDock, propertiesDock}, {560, 300}, Qt::Vertical);
    // the bottom dock gets its height once the window is laid out
    QTimer::singleShot(0, this, [this, nodesDock]() { resizeDocks({nodesDock}, {height() * 9 / 20}, Qt::Vertical); });

    createMenus(exampleNames);
    for (auto dock : {browserDock, objectsDock, editorDock, propertiesDock, nodesDock, logDock}) {
        menuBar()->actions().at(2)->menu()->addAction(dock->toggleViewAction());
    }

    connect(m_objectList->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](QModelIndex const& current) {
                if (!m_resetting) {
                    emit objectSelected(m_objectModel->idAt(current.row()));
                }
            });
    // the document reorders its objects when the node editor wires an object into an older one: keep the selection
    connect(m_objectModel, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        m_restoreSelection = selectedObjectId();
        m_resetting = true;
    });
    connect(m_objectModel, &QAbstractItemModel::modelReset, this, [this]() {
        m_resetting = false;
        QModelIndex index = m_objectModel->indexOfId(m_restoreSelection);
        if (index.isValid()) {
            QSignalBlocker block(m_objectList->selectionModel());
            m_objectList->setCurrentIndex(index);
        }
    });

    statusBar()->showMessage(tr("Left mouse: rotate, middle mouse / Shift+left: pan, wheel: zoom, click: select"));
}

void MainWindow::createMenus(QStringList const& exampleNames)
{
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New"), this, &MainWindow::newDocumentRequested, QKeySequence::New);
    file->addAction(tr("Export visible shapes to &BREP..."), this, &MainWindow::exportBrepRequested);
    file->addAction(tr("Save view as &image..."), this, &MainWindow::saveImageRequested);
    file->addSeparator();
    file->addAction(tr("&Quit"), qApp, &QApplication::quit, QKeySequence::Quit);

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(tr("&Delete object"), this, &MainWindow::deleteRequested, QKeySequence::Delete);

    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->addAction(tr("&Fit all"), this, &MainWindow::fitAllRequested, QKeySequence(Qt::Key_F));
    QMenu* projections = view->addMenu(tr("&Projection"));
    struct Proj
    {
        QString name;
        V3d_TypeOfOrientation orientation;
    };
    for (auto const& p : {Proj{tr("Isometric"), V3d_XposYnegZpos}, Proj{tr("Top (+Z)"), V3d_Zpos},
                          Proj{tr("Front (-Y)"), V3d_Yneg}, Proj{tr("Side (+X)"), V3d_Xpos}}) {
        V3d_TypeOfOrientation o = p.orientation;
        projections->addAction(p.name, this, [this, o]() { emit projectionRequested(o); });
    }
    QAction* nets = view->addAction(tr("Show &control nets"));
    nets->setCheckable(true);
    nets->setShortcut(QKeySequence(Qt::Key_C));
    connect(nets, &QAction::toggled, this, &MainWindow::controlNetsToggled);
    QAction* edges = view->addAction(tr("Show face &edges"));
    edges->setCheckable(true);
    edges->setChecked(true);
    connect(edges, &QAction::toggled, this, &MainWindow::edgesToggled);
    view->addSeparator();

    QMenu* examples = menuBar()->addMenu(tr("E&xamples"));
    for (int i = 0; i < exampleNames.size(); ++i) {
        examples->addAction(exampleNames[i], this, [this, i]() { emit exampleRequested(i); });
    }

    QMenu* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&How to use"), this, [this]() {
        QMessageBox::information(
            this, tr("How to use the geoml GUI"),
            tr("<p><b>Create objects:</b> double click an operation on the left, fill in the parameters on the "
               "right and press <i>Create</i>.</p>"
               "<p><b>Edit objects:</b> select an object in the list. Its parameters appear on the right; with "
               "<i>Live update</i> every change recomputes the object and everything that depends on it.</p>"
               "<p><b>References:</b> parameters that take an object can also refer to a sub-shape (vertex, edge, "
               "face, ...). Press <i>Pick</i> and click it in the 3D view. Esc cancels picking.</p>"
               "<p><b>3D view:</b> left mouse rotates, middle mouse or Shift+left pans, the wheel zooms, a click "
               "selects. F fits all, C toggles control nets.</p>"
               "<p><b>Node editor:</b> every object is a node. Drag from an output (right) to an input (left) "
               "to connect, drag a connected input away to disconnect, double-click the canvas to add a node. "
               "Number sliders, toggles and math nodes can be wired into number, point and true/false "
               "parameters; dragging a slider recomputes everything downstream.</p>"
               "<p><b>Examples</b> builds ready-made documents, e.g. a blend surface playground or the "
               "history-predicate examples of the documentation.</p>"));
    });
}

void MainWindow::log(QString const& text, bool isError)
{
    QString line = QTime::currentTime().toString("HH:mm:ss  ") + text;
    if (isError) {
        m_log->appendHtml("<span style='color:#c00000'>" + line.toHtmlEscaped() + "</span>");
        statusBar()->showMessage(text, 10000); // the log may be hidden behind the properties
    }
    else {
        m_log->appendPlainText(line);
    }
}

void MainWindow::showHint(QString const& text)
{
    statusBar()->showMessage(text);
}

int MainWindow::selectedObjectId() const
{
    QModelIndex current = m_objectList->currentIndex();
    return current.isValid() ? m_objectModel->idAt(current.row()) : -1;
}

void MainWindow::selectObject(int id)
{
    QModelIndex index = m_objectModel->indexOfId(id);
    if (index.isValid()) {
        m_objectList->setCurrentIndex(index);
        m_objectList->scrollTo(index);
    }
    else {
        m_objectList->clearSelection();
        m_objectList->setCurrentIndex(QModelIndex());
    }
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        emit cancelRequested();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::showRenderView(bool on)
{
    m_views->setCurrentIndex(on ? 1 : 0);
}

bool MainWindow::isRenderViewShown() const
{
    return m_views->currentIndex() == 1;
}

} // namespace gui

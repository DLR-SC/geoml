#include "view/MainWindow.h"

#include "model/Document.h"
#include "view/ObjectListModel.h"
#include "view/OccViewer.h"
#include "view/OperationBrowser.h"
#include "view/ParameterEditor.h"
#include "view/PropertiesView.h"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QTableView>
#include <QTime>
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

    m_viewer = new OccViewer(this);
    setCentralWidget(m_viewer);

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

    // bottom: log
    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    auto logDock = new QDockWidget(tr("Log"), this);
    logDock->setObjectName("log");
    logDock->setWidget(m_log);
    addDockWidget(Qt::BottomDockWidgetArea, logDock);

    resizeDocks({browserDock, editorDock}, {420, 480}, Qt::Horizontal);
    resizeDocks({browserDock, objectsDock}, {450, 400}, Qt::Vertical);
    resizeDocks({editorDock, propertiesDock}, {560, 300}, Qt::Vertical);
    resizeDocks({logDock}, {110}, Qt::Vertical);

    createMenus(exampleNames);
    for (auto dock : {browserDock, objectsDock, editorDock, propertiesDock, logDock}) {
        menuBar()->actions().at(2)->menu()->addAction(dock->toggleViewAction());
    }

    connect(m_objectList->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](QModelIndex const& current) { emit objectSelected(m_objectModel->idAt(current.row())); });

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
               "<p><b>Examples</b> builds ready-made documents, e.g. a blend surface playground.</p>"));
    });
}

void MainWindow::log(QString const& text, bool isError)
{
    QString line = QTime::currentTime().toString("HH:mm:ss  ") + text;
    if (isError) {
        m_log->appendHtml("<span style='color:#c00000'>" + line.toHtmlEscaped() + "</span>");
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

} // namespace gui

#pragma once
// View: the main window. It arranges the views and turns menu actions into signals;
// it does not change the document itself.

#include <V3d_TypeOfOrientation.hxx>

#include <QMainWindow>
#include <QStringList>

class QAction;
class QPlainTextEdit;
class QTableView;
class QTabWidget;

namespace gui
{

class Document;
class OccViewer;
class ObjectListModel;
class OperationBrowser;
class ParameterEditor;
class PropertiesView;

class NodeEditor;
class RenderView;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(Document const& document, QStringList const& exampleNames, QWidget* parent = nullptr);

    OccViewer* viewer() const { return m_viewer; }
    QTableView* objectList() const { return m_objectList; }
    ObjectListModel* objectListModel() const { return m_objectModel; }
    OperationBrowser* operationBrowser() const { return m_browser; }
    ParameterEditor* parameterEditor() const { return m_editor; }
    PropertiesView* propertiesView() const { return m_properties; }
    NodeEditor* nodeEditor() const { return m_nodeEditor; }
    RenderView* renderView() const { return m_renderView; }

    /// Shows the ray marching render view (true) or the OpenCASCADE 3D view (false).
    void showRenderView(bool on);
    bool isRenderViewShown() const;

    void log(QString const& text, bool isError = false);
    void showHint(QString const& text);

    /// The id of the object selected in the object list, or -1.
    int selectedObjectId() const;
    void selectObject(int id);

signals:
    void newDocumentRequested();
    void exampleRequested(int index);
    void exportBrepRequested();
    void saveImageRequested();
    void deleteRequested();
    void fitAllRequested();
    void projectionRequested(V3d_TypeOfOrientation orientation);
    void controlNetsToggled(bool on);
    void edgesToggled(bool on);
    void cancelRequested();
    void objectSelected(int id);
    void renderViewShown();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void createMenus(QStringList const& exampleNames);

    Document const& m_document;
    OccViewer* m_viewer;
    QTableView* m_objectList;
    ObjectListModel* m_objectModel;
    OperationBrowser* m_browser;
    ParameterEditor* m_editor;
    PropertiesView* m_properties;
    NodeEditor* m_nodeEditor;
    RenderView* m_renderView;
    QTabWidget* m_views;
    int m_restoreSelection = -1;
    bool m_resetting = false;
    QPlainTextEdit* m_log;
};

} // namespace gui

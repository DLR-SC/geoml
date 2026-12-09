#pragma once
// Controller: turns user intents from the views (create, edit, select, pick, delete, ...)
// into changes of the document, and keeps the views focused on the current object.

#include "model/Value.h"

#include <QObject>

#include <vector>

namespace gui
{

class Document;
class MainWindow;
class ViewerController;
class RenderController;

class AppController : public QObject
{
    Q_OBJECT

public:
    AppController(Document& document, MainWindow& window, QObject* parent = nullptr);

    void loadExample(int index);
    void setControlNetsVisible(bool on);

private:
    void createObject(QString const& operationId, std::vector<Value> const& values);
    void applyArguments(int objectId, std::vector<Value> const& values);
    void selectObject(int objectId);
    void startPick(int paramIndex, int shapeType);
    void finishPick(ObjectRef const& ref);
    void cancelPick();
    void deleteSelected();
    void deleteObject(int id);

    // node editor
    void setupNodeEditor();
    void connectNodes(int targetId, int paramIndex, int sourceId);
    void createNode(QString const& operationId, int sourceId);
    void afterArgumentsChanged(int objectId, bool wiresChanged);
    void exportBrep();
    void saveImage();
    void matchRenderView();

    Document& m_document;
    MainWindow& m_window;
    ViewerController* m_viewer;
    RenderController* m_render;
    int m_pickParam = -1;
    bool m_selecting = false;
};

} // namespace gui

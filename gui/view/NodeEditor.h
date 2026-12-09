#pragma once
// View: a node editor for visual programming, in the style of Grasshopper. Every object of the document is a
// node; its parameters are inputs on the left, its result is the output on the right. Wires show where
// object references and wired values (numbers, points, ...) come from. Dragging a wire from an output to an
// input connects them; sliders and toggles on parameter nodes change the model live.
//
// The editor only reads the document. Every change is a signal that the controller turns into a document edit.

#include "model/Value.h"

#include <QPointF>
#include <QWidget>

#include <map>
#include <vector>

class QGraphicsScene;
class QLabel;

namespace gui
{

class Document;
class NodeItem;
class NodeView;

class NodeEditor : public QWidget
{
    Q_OBJECT

public:
    explicit NodeEditor(Document const& document, QWidget* parent = nullptr);
    ~NodeEditor() override;

    Document const& document() const { return m_document; }
    QGraphicsScene* scene() const { return m_scene; }
    NodeView* view() const { return m_view; }

    /// Selects the node of an object (or none for -1) without emitting nodeSelected.
    void selectNode(int id);
    /// Lays out all nodes in columns from inputs (left) to results (right).
    void arrange();
    void fitAll();
    /// Opens the operation search to add a node at a scene position; with sourceId >= 0 the new node is wired
    /// to that object's output.
    void showAddNodePopup(QPointF const& scenePos, int sourceId = -1);

    int nodeCount() const { return static_cast<int>(m_nodes.size()); }
    NodeItem* node(int id) const;
    int wireCount() const;
    /// The scene position of an input port (paramIndex >= 0) or of the output (-1) of a node; for tests.
    QPointF portScenePos(int id, int paramIndex) const;

signals:
    void nodeSelected(int id);
    void nodeActivated(int id);
    void connectRequested(int targetId, int paramIndex, int sourceId);
    void disconnectRequested(int targetId, int paramIndex, int sourceId);
    void createRequested(QString const& operationId, int sourceId);
    void deleteRequested(int id);
    void renameRequested(int id, QString const& name);
    void visibilityToggleRequested(int id, bool visible);
    void argumentEdited(int id, int paramIndex, gui::Value const& value);
    void nodeMoved(int id, double x, double y);
    void hint(QString const& text);

private:
    friend class NodeItem;
    friend class NodeView;

    void onObjectAdded(int id);
    void onObjectRemoved(int id);
    void onObjectChanged(int id);
    void onAppearanceChanged(int id);
    void rebuildWires(int targetId);
    void removeWires(int id);
    void placeNew(NodeItem* node);
    void onSelectionChanged();
    void nodeMovedByUser(NodeItem* node);

    Document const& m_document;
    QGraphicsScene* m_scene;
    NodeView* m_view;
    std::map<int, NodeItem*> m_nodes;
    bool m_syncing = false;
    bool m_hasPending = false; // the next added object is placed at m_pendingPos
    QPointF m_pendingPos;
};

} // namespace gui

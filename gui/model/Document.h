#pragma once
// Model: the document, an ordered list of objects created by operations.
// Changing an object's arguments recomputes it and every object that depends on it.

#include "model/ModelObject.h"
#include "model/Operation.h"

#include <QObject>
#include <QString>

#include <memory>
#include <set>
#include <vector>

namespace gui
{

class Document : public QObject
{
    Q_OBJECT

public:
    explicit Document(OperationRegistry const& registry, QObject* parent = nullptr);

    OperationRegistry const& registry() const { return m_registry; }

    /// Creates and evaluates a new object. Returns its id. A failing evaluation still creates
    /// the object, with its error set, so the user can fix the arguments.
    int addObject(std::string const& operationId, std::vector<Value> const& arguments, std::string name = {});

    /// Replaces the arguments of an object and recomputes it and its dependents.
    void setArguments(int id, std::vector<Value> const& arguments);

    /// Wires the result of object sourceId into parameter paramIndex of object targetId (appends to reference
    /// lists). Objects are reordered if needed, so that every object comes after its inputs. Returns an error
    /// message if the connection is not possible (incompatible types, or a cycle), else an empty string.
    std::string connect(int targetId, int paramIndex, int sourceId);
    /// Can sourceId be wired into parameter paramIndex of targetId? Empty if yes, else the reason.
    std::string checkConnection(int targetId, int paramIndex, int sourceId) const;
    /// Removes the wire from sourceId (or all wires if sourceId < 0) into parameter paramIndex of targetId.
    /// A value parameter gets its default value back.
    void disconnect(int targetId, int paramIndex, int sourceId = -1);
    /// The ids of the objects wired into an argument.
    static std::vector<int> sources(Value const& value);

    /// Remembers where the node of an object is in the node editor.
    void setNodePosition(int id, double x, double y);

    /// Removes an object and every object that depends on it.
    void removeObject(int id);
    void clear();

    void rename(int id, std::string const& name);
    void setVisible(int id, bool visible);
    void setColor(int id, Color const& color);

    int count() const { return static_cast<int>(m_objects.size()); }
    ModelObject const& at(int row) const { return *m_objects.at(row); }
    ModelObject const* object(int id) const;
    int rowOf(int id) const;

    /// The objects that use the given object as an argument, directly or indirectly.
    std::set<int> dependents(int id) const;

    // reference resolution, used by the operations; they throw std::runtime_error on failure
    ModelObject const& referenced(ObjectRef const& ref) const;
    Payload const& payload(ObjectRef const& ref) const;   // whole objects only
    geoml::Shape shape(ObjectRef const& ref) const;       // whole objects and sub-shapes

    std::string describe(ObjectRef const& ref) const;
    /// A short text for an argument value, e.g. "0.5", "(1, 0, 0)" or the name of a referenced object.
    std::string describeValue(ParamSpec const& param, Value const& value) const;

signals:
    void objectAboutToBeAdded(int row);
    void objectAdded(int id);
    void objectAboutToBeRemoved(int id, int row);
    void objectRemoved(int id);
    void objectChanged(int id);         // the result or the arguments changed
    void objectAppearanceChanged(int id); // name, visibility or color changed
    void message(QString const& text, bool isError);
    void aboutToReorder(); // the order of the objects (rows) is about to change
    void reordered();

private:
    ModelObject* mutableObject(int id);
    void evaluate(ModelObject& object);
    void recomputeDependents(int id);
    void sortTopologically();
    static bool references(Value const& value, std::set<int> const& ids);

    OperationRegistry const& m_registry;
    std::vector<std::unique_ptr<ModelObject>> m_objects;
    int m_nextId = 1;
    int m_colorIndex = 0;
};

} // namespace gui

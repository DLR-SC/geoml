#include "model/Document.h"

#include <geoml/geom_topo_conversions/geom_topo_conversions.h>
#include <geoml/predicates/predicate_functions.h>

#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRep_Builder.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Compound.hxx>

#include <algorithm>
#include <stdexcept>

namespace gui
{

namespace
{

// colors for new objects, roughly a categorical palette that reads well on a light background
Color const palette[] = {
    {0.20, 0.45, 0.75}, {0.95, 0.55, 0.10}, {0.30, 0.65, 0.35}, {0.75, 0.30, 0.55},
    {0.55, 0.45, 0.80}, {0.85, 0.35, 0.30}, {0.25, 0.65, 0.70}, {0.70, 0.60, 0.25},
};

TopoDS_Shape points_compound(PointList const& points)
{
    TopoDS_Compound compound;
    BRep_Builder builder;
    builder.MakeCompound(compound);
    for (auto const& p : points) {
        builder.Add(compound, BRepBuilderAPI_MakeVertex(p).Vertex());
    }
    return compound;
}

// the shape an evaluated payload is displayed as, and that sub-shape references index into
std::optional<geoml::Shape> shape_of(Payload const& payload)
{
    switch (kindOf(payload)) {
    case ObjectKind::Shape:
        return std::get<geoml::Shape>(payload);
    case ObjectKind::Curve:
        return geoml::Shape(geoml::CurveToEdge(std::get<Handle(Geom_Curve)>(payload)));
    case ObjectKind::Surface:
        return geoml::Shape(geoml::SurfaceToFace(std::get<Handle(Geom_Surface)>(payload), Precision::Confusion()));
    case ObjectKind::Point:
        return geoml::Shape(BRepBuilderAPI_MakeVertex(std::get<gp_Pnt>(payload)).Vertex());
    case ObjectKind::PointList:
        return geoml::Shape(points_compound(std::get<PointList>(payload)));
    case ObjectKind::PointGrid: {
        auto const& grid = std::get<PointGrid>(payload);
        PointList points;
        for (int i = 0; i < grid.rowLength(); ++i) {
            for (int j = 0; j < grid.colLength(); ++j) {
                points.push_back(grid.at(i, j));
            }
        }
        return geoml::Shape(points_compound(points));
    }
    default:
        return std::nullopt;
    }
}

} // namespace

Document::Document(OperationRegistry const& registry, QObject* parent)
    : QObject(parent)
    , m_registry(registry)
{
}

int Document::addObject(std::string const& operationId, std::vector<Value> const& arguments, std::string name)
{
    OperationSpec const* spec = m_registry.find(operationId);
    if (!spec) {
        throw std::runtime_error("unknown operation " + operationId);
    }

    auto object = std::make_unique<ModelObject>();
    object->id = m_nextId++;
    object->operationId = operationId;
    object->arguments = arguments;
    object->name = name.empty() ? spec->name + " " + std::to_string(object->id) : name;
    object->color = palette[m_colorIndex++ % (sizeof(palette) / sizeof(palette[0]))];

    evaluate(*object);

    int id = object->id;
    emit objectAboutToBeAdded(count());
    m_objects.push_back(std::move(object));
    emit objectAdded(id);

    // hide the inputs that the operation consumes, as a CAD system would
    ModelObject const& added = *m_objects.back();
    if (added.ok()) {
        for (auto const& consumed : spec->consumes) {
            int index = spec->paramIndex(consumed);
            if (index < 0 || index >= static_cast<int>(arguments.size())) {
                continue;
            }
            if (auto ref = std::get_if<ObjectRef>(&arguments[index]); ref && ref->isValid() && !ref->isSubShape()) {
                setVisible(ref->objectId, false);
            }
        }
    }
    return id;
}

void Document::setArguments(int id, std::vector<Value> const& arguments)
{
    ModelObject* object = mutableObject(id);
    if (!object) {
        return;
    }
    object->arguments = arguments;
    evaluate(*object);
    emit objectChanged(id);
    recomputeDependents(id);
}

void Document::removeObject(int id)
{
    std::set<int> doomed = dependents(id);
    doomed.insert(id);

    // remove the last objects first, so that rows stay valid
    for (auto it = doomed.rbegin(); it != doomed.rend(); ++it) {
        int row = rowOf(*it);
        if (row < 0) {
            continue;
        }
        emit objectAboutToBeRemoved(*it, row);
        m_objects.erase(m_objects.begin() + row);
        emit objectRemoved(*it);
    }
}

void Document::clear()
{
    while (!m_objects.empty()) {
        int id = m_objects.back()->id;
        emit objectAboutToBeRemoved(id, count() - 1);
        m_objects.pop_back();
        emit objectRemoved(id);
    }
    m_nextId = 1;
    m_colorIndex = 0;
}

void Document::rename(int id, std::string const& name)
{
    if (ModelObject* object = mutableObject(id)) {
        object->name = name;
        emit objectAppearanceChanged(id);
    }
}

void Document::setVisible(int id, bool visible)
{
    ModelObject* object = mutableObject(id);
    if (object && object->visible != visible) {
        object->visible = visible;
        emit objectAppearanceChanged(id);
    }
}

void Document::setColor(int id, Color const& color)
{
    if (ModelObject* object = mutableObject(id)) {
        object->color = color;
        emit objectAppearanceChanged(id);
    }
}

ModelObject const* Document::object(int id) const
{
    int row = rowOf(id);
    return row < 0 ? nullptr : m_objects[row].get();
}

ModelObject* Document::mutableObject(int id)
{
    int row = rowOf(id);
    return row < 0 ? nullptr : m_objects[row].get();
}

int Document::rowOf(int id) const
{
    for (size_t i = 0; i < m_objects.size(); ++i) {
        if (m_objects[i]->id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Document::references(Value const& value, std::set<int> const& ids)
{
    if (auto ref = std::get_if<ObjectRef>(&value)) {
        return ids.count(ref->objectId) > 0;
    }
    if (auto refs = std::get_if<RefList>(&value)) {
        return std::any_of(refs->begin(), refs->end(), [&](ObjectRef const& r) { return ids.count(r.objectId) > 0; });
    }
    return false;
}

std::set<int> Document::dependents(int id) const
{
    // objects can only reference objects created before them, so one pass in creation order suffices
    std::set<int> changed{id};
    std::set<int> result;
    for (auto const& object : m_objects) {
        if (object->id == id) {
            continue;
        }
        for (auto const& argument : object->arguments) {
            if (references(argument, changed)) {
                changed.insert(object->id);
                result.insert(object->id);
                break;
            }
        }
    }
    return result;
}

void Document::recomputeDependents(int id)
{
    std::set<int> deps = dependents(id);
    for (auto const& object : m_objects) {
        if (deps.count(object->id)) {
            evaluate(*object);
            emit objectChanged(object->id);
        }
    }
}

void Document::evaluate(ModelObject& object)
{
    OperationSpec const* spec = m_registry.find(object.operationId);
    object.error.clear();
    object.result = std::monostate{};
    object.shape.reset();

    try {
        if (object.arguments.size() != spec->params.size()) {
            throw std::runtime_error("wrong number of arguments");
        }
        Arguments args(*this, *spec, object.arguments);
        OperationResult result = spec->run(args);
        object.result = std::move(result.payload);
        object.shape = result.shape ? result.shape : shape_of(object.result);
    }
    catch (Standard_Failure const& e) {
        object.error = std::string("OpenCASCADE error: ") + e.DynamicType()->Name() + ": " +
                       (e.GetMessageString() ? e.GetMessageString() : "");
    }
    catch (std::exception const& e) {
        object.error = e.what();
    }
    catch (...) {
        object.error = "unknown error";
    }

    if (!object.ok()) {
        emit message(QString::fromStdString(object.name + ": " + object.error), true);
    }
}

ModelObject const& Document::referenced(ObjectRef const& ref) const
{
    if (!ref.isValid()) {
        throw std::runtime_error("no object selected");
    }
    ModelObject const* object = this->object(ref.objectId);
    if (!object) {
        throw std::runtime_error("the referenced object #" + std::to_string(ref.objectId) + " no longer exists");
    }
    if (!object->ok()) {
        throw std::runtime_error("the referenced object '" + object->name + "' has an error");
    }
    return *object;
}

Payload const& Document::payload(ObjectRef const& ref) const
{
    return referenced(ref).result;
}

geoml::Shape Document::shape(ObjectRef const& ref) const
{
    ModelObject const& object = referenced(ref);
    if (!object.shape) {
        throw std::runtime_error("'" + object.name + "' (" + kindName(object.kind()) + ") is not a shape");
    }
    geoml::Shape const& whole = *object.shape;
    if (!ref.isSubShape()) {
        return whole;
    }

    TopTools_IndexedMapOfShape map;
    TopExp::MapShapes(whole.shape(), ref.subType, map);
    if (ref.subIndex < 1 || ref.subIndex > map.Extent()) {
        throw std::runtime_error("'" + object.name + "' has no " + shapeTypeName(ref.subType) + " " +
                                 std::to_string(ref.subIndex) + " (it has " + std::to_string(map.Extent()) + ")");
    }
    TopoDS_Shape const& sub = map.FindKey(ref.subIndex);

    // return the geoml sub-shape of the object itself, so that tags and history are shared
    geoml::Shape found = whole.select_subshapes(geoml::is_same(sub));
    if (found.size() == 1) {
        return found[0];
    }
    return geoml::Shape(sub);
}

std::string Document::describe(ObjectRef const& ref) const
{
    if (!ref.isValid()) {
        return "(none)";
    }
    ModelObject const* object = this->object(ref.objectId);
    std::string name = object ? object->name : "#" + std::to_string(ref.objectId);
    if (ref.isSubShape()) {
        name += " / " + shapeTypeName(ref.subType) + " " + std::to_string(ref.subIndex);
    }
    return name;
}

} // namespace gui

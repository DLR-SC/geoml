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
#include <functional>
#include <sstream>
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
    // arguments left out (trailing) get their default values
    for (size_t i = object->arguments.size(); i < spec->params.size(); ++i) {
        object->arguments.push_back(spec->params[i].defaultValue);
    }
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

std::vector<int> Document::sources(Value const& value)
{
    std::vector<int> ids;
    if (auto ref = std::get_if<ObjectRef>(&value); ref && ref->isValid()) {
        ids.push_back(ref->objectId);
    }
    else if (auto refs = std::get_if<RefList>(&value)) {
        for (auto const& r : *refs) {
            if (r.isValid()) {
                ids.push_back(r.objectId);
            }
        }
    }
    return ids;
}

std::string Document::checkConnection(int targetId, int paramIndex, int sourceId) const
{
    ModelObject const* target = object(targetId);
    ModelObject const* source = object(sourceId);
    if (!target || !source) {
        return "unknown object";
    }
    OperationSpec const* spec = m_registry.find(target->operationId);
    if (!spec || paramIndex < 0 || paramIndex >= static_cast<int>(spec->params.size())) {
        return "unknown parameter";
    }
    ParamSpec const& p = spec->params[paramIndex];
    if (!isWireable(p.type)) {
        return "'" + p.name + "' cannot be wired";
    }
    if (sourceId == targetId || dependents(targetId).count(sourceId)) {
        return "'" + source->name + "' depends on '" + target->name + "': the connection would create a cycle";
    }
    if (source->ok() && !canConnect(p.type, source->kind())) {
        return "'" + p.name + "' does not take a " + kindName(source->kind());
    }
    return {};
}

std::string Document::connect(int targetId, int paramIndex, int sourceId)
{
    std::string error = checkConnection(targetId, paramIndex, sourceId);
    if (!error.empty()) {
        return error;
    }
    ModelObject* target = mutableObject(targetId);
    ParamSpec const& p = m_registry.find(target->operationId)->params[paramIndex];
    Value& argument = target->arguments.at(paramIndex);
    if (p.type == ParamType::RefList) {
        RefList refs;
        if (auto existing = std::get_if<RefList>(&argument)) {
            refs = *existing;
        }
        if (std::find(refs.begin(), refs.end(), ObjectRef{sourceId}) == refs.end()) {
            refs.push_back(ObjectRef{sourceId});
        }
        argument = refs;
    }
    else {
        argument = ObjectRef{sourceId};
    }

    // the target may have been created before its new input: keep every object after its inputs
    sortTopologically();
    evaluate(*target);
    emit objectChanged(targetId);
    recomputeDependents(targetId);
    return {};
}

void Document::disconnect(int targetId, int paramIndex, int sourceId)
{
    ModelObject const* target = object(targetId);
    OperationSpec const* spec = target ? m_registry.find(target->operationId) : nullptr;
    if (!spec || paramIndex < 0 || paramIndex >= static_cast<int>(target->arguments.size())) {
        return;
    }
    std::vector<Value> arguments = target->arguments;
    Value& argument = arguments[paramIndex];
    ParamSpec const& p = spec->params[paramIndex];
    if (auto refs = std::get_if<RefList>(&argument)) {
        refs->erase(std::remove_if(refs->begin(), refs->end(),
                                   [sourceId](ObjectRef const& r) { return sourceId < 0 || r.objectId == sourceId; }),
                    refs->end());
    }
    else if (p.type == ParamType::Ref) {
        argument = ObjectRef{};
    }
    else if (isWired(p, argument)) {
        argument = p.defaultValue;
    }
    setArguments(targetId, arguments);
}

void Document::setNodePosition(int id, double x, double y)
{
    if (ModelObject* o = mutableObject(id)) {
        o->hasNodePosition = true;
        o->nodeX = x;
        o->nodeY = y;
    }
}

void Document::sortTopologically()
{
    // depth first: every object after the objects it references, otherwise in the current order
    std::map<int, size_t> rows;
    for (size_t i = 0; i < m_objects.size(); ++i) {
        rows[m_objects[i]->id] = i;
    }
    std::vector<size_t> order;
    std::set<int> seen;
    std::function<void(int)> visit = [&](int id) {
        auto it = rows.find(id);
        if (it == rows.end() || !seen.insert(id).second) {
            return;
        }
        for (auto const& argument : m_objects[it->second]->arguments) {
            for (int source : sources(argument)) {
                visit(source);
            }
        }
        order.push_back(it->second);
    };
    for (auto const& o : m_objects) {
        visit(o->id);
    }

    bool same = true;
    for (size_t i = 0; i < order.size(); ++i) {
        same &= order[i] == i;
    }
    if (same) {
        return;
    }
    emit aboutToReorder();
    std::vector<std::unique_ptr<ModelObject>> sorted;
    for (size_t row : order) {
        sorted.push_back(std::move(m_objects[row]));
    }
    m_objects = std::move(sorted);
    emit reordered();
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

    // an object that waits for an input (e.g. a new node in the node editor) is not worth a log line
    if (!object.ok() && object.error.rfind("select an object", 0) != 0) {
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

std::string Document::describeValue(ParamSpec const& p, Value const& v) const
{
    switch (p.type) {
    case ParamType::Continuity:
        return std::holds_alternative<int>(v) ? continuityName(std::get<int>(v)) : "?";
    case ParamType::ShapeType:
        return std::holds_alternative<int>(v) ? shapeTypeName(static_cast<TopAbs_ShapeEnum>(std::get<int>(v))) : "?";
    default:
        break;
    }
    return std::visit(
        [&](auto const& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            std::ostringstream s;
            if constexpr (std::is_same_v<T, std::monostate>) {
                return "-";
            }
            else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, int>) {
                s << x;
                return s.str();
            }
            else if constexpr (std::is_same_v<T, bool>) {
                return x ? "true" : "false";
            }
            else if constexpr (std::is_same_v<T, std::string>) {
                return "\"" + x + "\"";
            }
            else if constexpr (std::is_same_v<T, gp_Pnt>) {
                return "(" + formatPoint(x) + ")";
            }
            else if constexpr (std::is_same_v<T, gp_Vec>) {
                return "(" + formatVector(x) + ")";
            }
            else if constexpr (std::is_same_v<T, RealList>) {
                return "[" + formatRealList(x) + "]";
            }
            else if constexpr (std::is_same_v<T, IntList>) {
                return "[" + formatIntList(x) + "]";
            }
            else if constexpr (std::is_same_v<T, PointList>) {
                return std::to_string(x.size()) + " points";
            }
            else if constexpr (std::is_same_v<T, PointGrid> || std::is_same_v<T, RealGrid>) {
                return std::to_string(x.rowLength()) + " x " + std::to_string(x.colLength()) + " grid";
            }
            else if constexpr (std::is_same_v<T, ObjectRef>) {
                // a wired value parameter shows where its value comes from
                return (isReferenceParam(p.type) ? "" : "<- ") + describe(x);
            }
            else if constexpr (std::is_same_v<T, RefList>) {
                std::string r;
                for (auto const& ref : x) {
                    r += (r.empty() ? "" : ", ") + describe(ref);
                }
                return "[" + r + "]";
            }
            else {
                return "?";
            }
        },
        v);
}

} // namespace gui

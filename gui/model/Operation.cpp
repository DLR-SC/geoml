#include "model/Operation.h"

#include "model/Document.h"
#include "sdf/SdfGrid.h"

#include <geoml/geom_topo_conversions/geom_topo_conversions.h>

#include <BRep_Tool.hxx>
#include <Precision.hxx>
#include <TopoDS.hxx>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace gui
{

bool isReferenceParam(ParamType type)
{
    return type == ParamType::Ref || type == ParamType::RefList;
}

bool isWireable(ParamType type)
{
    switch (type) {
    case ParamType::Real:
    case ParamType::Integer:
    case ParamType::Bool:
    case ParamType::Point:
    case ParamType::Vector:
    case ParamType::PointList:
    case ParamType::PointGrid:
    case ParamType::Ref:
    case ParamType::RefList:
        return true;
    default:
        return false;
    }
}

bool canConnect(ParamType type, ObjectKind kind)
{
    switch (type) {
    case ParamType::Real:
    case ParamType::Integer:
        return kind == ObjectKind::Number;
    case ParamType::Bool:
        return kind == ObjectKind::Number || kind == ObjectKind::Scalar;
    case ParamType::Point:
        return kind == ObjectKind::Point;
    case ParamType::Vector:
        return kind == ObjectKind::Vector;
    case ParamType::PointList:
        return kind == ObjectKind::PointList;
    case ParamType::PointGrid:
        return kind == ObjectKind::PointGrid;
    case ParamType::Ref:
    case ParamType::RefList:
        // objects whose evaluation failed have no kind: let them connect, their error tells what is wrong
        return kind != ObjectKind::Number && kind != ObjectKind::Scalar;
    default:
        return false;
    }
}

bool isWired(ParamSpec const& param, Value const& value)
{
    return !isReferenceParam(param.type) && std::holds_alternative<ObjectRef>(value);
}

int OperationSpec::paramIndex(std::string const& name) const
{
    for (size_t i = 0; i < params.size(); ++i) {
        if (params[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------------------------------------
// Arguments

Arguments::Arguments(Document const& document, OperationSpec const& spec, std::vector<Value> const& values)
    : m_document(document)
    , m_spec(spec)
    , m_values(values)
{
}

Value const& Arguments::value(std::string const& name) const
{
    int index = m_spec.paramIndex(name);
    if (index < 0 || index >= static_cast<int>(m_values.size())) {
        throw std::logic_error("operation " + m_spec.id + " has no parameter " + name);
    }
    return m_values[index];
}

std::string Arguments::describe(std::string const& name) const
{
    return "parameter '" + name + "'";
}

namespace
{
template <typename T>
T const& get(Value const& v, std::string const& what)
{
    if (auto p = std::get_if<T>(&v)) {
        return *p;
    }
    throw std::runtime_error(what + " has the wrong type");
}
} // namespace

Payload const* Arguments::wired(std::string const& name) const
{
    if (auto r = std::get_if<ObjectRef>(&value(name))) {
        return &m_document.payload(*r);
    }
    return nullptr;
}

namespace
{
std::string wiredError(std::string const& what, std::string const& expected, Payload const& p)
{
    return what + " is wired to a " + kindName(kindOf(p)) + ", but needs a " + expected;
}
} // namespace

double Arguments::real(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto d = std::get_if<double>(p)) {
            return *d;
        }
        throw std::runtime_error(wiredError(describe(name), "Number", *p));
    }
    Value const& v = value(name);
    if (auto i = std::get_if<int>(&v)) {
        return *i;
    }
    return get<double>(v, describe(name));
}

int Arguments::integer(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto d = std::get_if<double>(p)) {
            return static_cast<int>(std::lround(*d));
        }
        throw std::runtime_error(wiredError(describe(name), "Number", *p));
    }
    return get<int>(value(name), describe(name));
}

bool Arguments::boolean(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto d = std::get_if<double>(p)) {
            return *d != 0.0;
        }
        if (auto text = std::get_if<std::string>(p); text && (*text == "true" || *text == "false")) {
            return *text == "true";
        }
        throw std::runtime_error(wiredError(describe(name), "true/false value or a Number", *p));
    }
    return get<bool>(value(name), describe(name));
}

std::string Arguments::string(std::string const& name) const
{
    return get<std::string>(value(name), describe(name));
}

gp_Pnt Arguments::point(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto pt = std::get_if<gp_Pnt>(p)) {
            return *pt;
        }
        throw std::runtime_error(wiredError(describe(name), "Point", *p));
    }
    return get<gp_Pnt>(value(name), describe(name));
}

gp_Vec Arguments::vector(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto v = std::get_if<gp_Vec>(p)) {
            return *v;
        }
        throw std::runtime_error(wiredError(describe(name), "Vector", *p));
    }
    return get<gp_Vec>(value(name), describe(name));
}

RealList Arguments::realList(std::string const& name) const
{
    return get<RealList>(value(name), describe(name));
}

IntList Arguments::intList(std::string const& name) const
{
    return get<IntList>(value(name), describe(name));
}

PointList Arguments::pointList(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto pl = std::get_if<PointList>(p)) {
            return *pl;
        }
        throw std::runtime_error(wiredError(describe(name), "list of points", *p));
    }
    return get<PointList>(value(name), describe(name));
}

PointGrid Arguments::pointGrid(std::string const& name) const
{
    if (Payload const* p = wired(name)) {
        if (auto pg = std::get_if<PointGrid>(p)) {
            return *pg;
        }
        throw std::runtime_error(wiredError(describe(name), "point grid", *p));
    }
    return get<PointGrid>(value(name), describe(name));
}

RealGrid Arguments::realGrid(std::string const& name) const
{
    return get<RealGrid>(value(name), describe(name));
}

geoml::GContinuity Arguments::continuity(std::string const& name) const
{
    int c = integer(name);
    if (c < 0 || c > 2) {
        throw std::runtime_error(describe(name) + " must be G0, G1 or G2");
    }
    return static_cast<geoml::GContinuity>(c);
}

TopAbs_ShapeEnum Arguments::shapeType(std::string const& name) const
{
    return static_cast<TopAbs_ShapeEnum>(integer(name));
}

ObjectRef Arguments::ref(std::string const& name) const
{
    ObjectRef r = get<ObjectRef>(value(name), describe(name));
    if (!r.isValid()) {
        throw std::runtime_error("select an object for " + describe(name));
    }
    return r;
}

RefList Arguments::refList(std::string const& name) const
{
    return get<RefList>(value(name), describe(name));
}

std::vector<Payload> Arguments::payloads(std::string const& name) const
{
    std::vector<Payload> result;
    for (auto const& r : refList(name)) {
        result.push_back(m_document.payload(r));
    }
    return result;
}

geoml::Shape Arguments::shape(std::string const& name) const
{
    return m_document.shape(ref(name));
}

TopoDS_Edge Arguments::edge(std::string const& name) const
{
    TopoDS_Shape s = shape(name).shape();
    if (s.ShapeType() != TopAbs_EDGE) {
        throw std::runtime_error(describe(name) + " must be an edge, but " + m_document.describe(ref(name)) + " is a " +
                                 shapeTypeName(s.ShapeType()));
    }
    return TopoDS::Edge(s);
}

TopoDS_Face Arguments::face(std::string const& name) const
{
    TopoDS_Shape s = shape(name).shape();
    if (s.ShapeType() != TopAbs_FACE) {
        throw std::runtime_error(describe(name) + " must be a face, but " + m_document.describe(ref(name)) + " is a " +
                                 shapeTypeName(s.ShapeType()));
    }
    return TopoDS::Face(s);
}

Handle(Geom_Curve) Arguments::curve(std::string const& name) const
{
    ObjectRef r = ref(name);
    if (!r.isSubShape()) {
        if (auto c = std::get_if<Handle(Geom_Curve)>(&m_document.payload(r))) {
            return *c;
        }
    }
    // an edge: use its underlying curve
    Handle(Geom_Curve) curve = geoml::EdgeToCurve(edge(name));
    if (curve.IsNull()) {
        // edges of SDF B-reps are polylines
        throw std::runtime_error(describe(name) + " is a polyline without a curve");
    }
    return curve;
}

Handle(Geom_Surface) Arguments::surface(std::string const& name) const
{
    ObjectRef r = ref(name);
    if (!r.isSubShape()) {
        if (auto s = std::get_if<Handle(Geom_Surface)>(&m_document.payload(r))) {
            return *s;
        }
    }
    // a face: use its underlying surface
    Handle(Geom_Surface) surface = BRep_Tool::Surface(face(name));
    if (surface.IsNull()) {
        // faces of "to mesh" and of SDF B-reps are triangle meshes
        throw std::runtime_error(describe(name) + " is a triangle mesh without a surface");
    }
    return surface;
}

Handle(Geom_BSplineSurface) Arguments::bsplineSurface(std::string const& name) const
{
    Handle(Geom_BSplineSurface) s = Handle(Geom_BSplineSurface)::DownCast(surface(name));
    if (s.IsNull()) {
        throw std::runtime_error(describe(name) + " must be a B-spline surface");
    }
    return s;
}

geoml::Transform Arguments::transform(std::string const& name) const
{
    auto const& p = m_document.payload(ref(name));
    if (auto t = std::get_if<std::shared_ptr<geoml::Transform>>(&p)) {
        return **t;
    }
    throw std::runtime_error(describe(name) + " must be a Transform");
}

geoml::ShapePredicate Arguments::predicate(std::string const& name) const
{
    auto const& p = m_document.payload(ref(name));
    if (auto t = std::get_if<std::shared_ptr<geoml::ShapePredicate>>(&p)) {
        return **t;
    }
    throw std::runtime_error(describe(name) + " must be a predicate");
}

std::shared_ptr<geoml::BlendCurveConnection> Arguments::blendCurveConnection(std::string const& name) const
{
    auto const& p = m_document.payload(ref(name));
    if (auto t = std::get_if<std::shared_ptr<geoml::BlendCurveConnection>>(&p)) {
        return *t;
    }
    throw std::runtime_error(describe(name) + " must be a BlendCurveConnection");
}

std::shared_ptr<geoml::BlendSurfaceConnection> Arguments::blendSurfaceConnection(std::string const& name) const
{
    auto const& p = m_document.payload(ref(name));
    if (auto t = std::get_if<std::shared_ptr<geoml::BlendSurfaceConnection>>(&p)) {
        return *t;
    }
    throw std::runtime_error(describe(name) + " must be a BlendSurfaceConnection");
}

std::vector<Handle(Geom_Curve)> Arguments::curves(std::string const& name) const
{
    std::vector<Handle(Geom_Curve)> result;
    for (auto const& r : refList(name)) {
        if (!r.isSubShape()) {
            if (auto c = std::get_if<Handle(Geom_Curve)>(&m_document.payload(r))) {
                result.push_back(*c);
                continue;
            }
        }
        TopoDS_Shape s = m_document.shape(r).shape();
        if (s.ShapeType() != TopAbs_EDGE) {
            throw std::runtime_error(describe(name) + ": " + m_document.describe(r) + " is not a curve or an edge");
        }
        Handle(Geom_Curve) curve = geoml::EdgeToCurve(TopoDS::Edge(s));
        if (curve.IsNull()) {
            throw std::runtime_error(describe(name) + ": " + m_document.describe(r) + " is a polyline without a curve");
        }
        result.push_back(curve);
    }
    return result;
}

std::vector<geoml::Shape> Arguments::shapes(std::string const& name) const
{
    std::vector<geoml::Shape> result;
    for (auto const& r : refList(name)) {
        result.push_back(m_document.shape(r));
    }
    return result;
}

sdf::NodePtr Arguments::sdfOf(ObjectRef const& r) const
{
    if (!r.isSubShape()) {
        if (auto node = std::get_if<sdf::NodePtr>(&m_document.payload(r))) {
            return *node;
        }
    }
    geoml::Shape s = m_document.shape(r);
    return sdf::gridNode(sdf::gridFromShape(s.shape(), sdfResolution),
                         std::make_shared<SdfSource>(SdfSource{s, objectName(r)}));
}

std::string Arguments::objectName(ObjectRef const& r) const
{
    ModelObject const* o = m_document.object(r.objectId);
    return o ? o->name : std::string();
}

std::map<sdf::Node const*, std::string> Arguments::sdfNames() const
{
    std::map<sdf::Node const*, std::string> names;
    for (int row = 0; row < m_document.count(); ++row) {
        ModelObject const& o = m_document.at(row);
        if (auto node = std::get_if<sdf::NodePtr>(&o.result)) {
            names.emplace(node->get(), o.name);
        }
    }
    return names;
}

sdf::NodePtr Arguments::sdf(std::string const& name) const
{
    return sdfOf(ref(name));
}

std::vector<sdf::NodePtr> Arguments::sdfs(std::string const& name) const
{
    std::vector<sdf::NodePtr> result;
    for (auto const& r : refList(name)) {
        result.push_back(sdfOf(r));
    }
    if (result.empty()) {
        throw std::runtime_error("select an object for " + describe(name));
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------
// OperationRegistry

void OperationRegistry::add(OperationSpec spec)
{
    if (m_index.count(spec.id)) {
        throw std::logic_error("duplicate operation " + spec.id);
    }
    m_index[spec.id] = m_specs.size();
    m_specs.push_back(std::move(spec));
}

OperationSpec const* OperationRegistry::find(std::string const& id) const
{
    auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_specs[it->second];
}

std::vector<OperationSpec const*> OperationRegistry::all() const
{
    std::vector<OperationSpec const*> result;
    for (auto const& spec : m_specs) {
        result.push_back(&spec);
    }
    return result;
}

std::vector<std::string> OperationRegistry::categories() const
{
    std::vector<std::string> result;
    for (auto const& spec : m_specs) {
        if (std::find(result.begin(), result.end(), spec.category) == result.end()) {
            result.push_back(spec.category);
        }
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------
// parameter helpers

namespace param
{

ParamSpec real(std::string name, double def, std::string doc, double minimum, double maximum, bool slider)
{
    ParamSpec p{std::move(name), ParamType::Real, def, std::move(doc)};
    p.minimum = minimum;
    p.maximum = maximum;
    p.slider = slider;
    return p;
}

ParamSpec integer(std::string name, int def, std::string doc, int minimum, int maximum)
{
    ParamSpec p{std::move(name), ParamType::Integer, def, std::move(doc)};
    p.minimum = minimum;
    p.maximum = maximum;
    return p;
}

ParamSpec boolean(std::string name, bool def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::Bool, def, std::move(doc)};
}

ParamSpec string(std::string name, std::string def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::String, std::move(def), std::move(doc)};
}

ParamSpec point(std::string name, gp_Pnt def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::Point, def, std::move(doc)};
}

ParamSpec vector(std::string name, gp_Vec def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::Vector, def, std::move(doc)};
}

ParamSpec realList(std::string name, RealList def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::RealList, std::move(def), std::move(doc)};
}

ParamSpec intList(std::string name, IntList def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::IntList, std::move(def), std::move(doc)};
}

ParamSpec pointList(std::string name, PointList def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::PointList, std::move(def), std::move(doc)};
}

ParamSpec pointGrid(std::string name, std::string def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::PointGrid, parsePointGrid(def), std::move(doc)};
}

ParamSpec realGrid(std::string name, std::string def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::RealGrid, parseRealGrid(def), std::move(doc)};
}

ParamSpec continuity(std::string name, geoml::GContinuity def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::Continuity, static_cast<int>(def), std::move(doc)};
}

ParamSpec shapeType(std::string name, TopAbs_ShapeEnum def, std::string doc)
{
    return ParamSpec{std::move(name), ParamType::ShapeType, static_cast<int>(def), std::move(doc)};
}

ParamSpec ref(std::string name, std::string doc, TopAbs_ShapeEnum pickType)
{
    ParamSpec p{std::move(name), ParamType::Ref, ObjectRef{}, std::move(doc)};
    p.pickType = pickType;
    return p;
}

ParamSpec refList(std::string name, std::string doc, TopAbs_ShapeEnum pickType)
{
    ParamSpec p{std::move(name), ParamType::RefList, RefList{}, std::move(doc)};
    p.pickType = pickType;
    return p;
}

} // namespace param

} // namespace gui

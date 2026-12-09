#pragma once
// Model: the description of a geoml operation (its parameters, documentation and implementation)
// and the registry holding all of them.

#include "model/ModelObject.h"
#include "model/Value.h"

#include <geoml/Continuity.h>

#include <Geom_BSplineSurface.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace gui
{

class Document;

struct ParamSpec
{
    std::string name;
    ParamType type = ParamType::Real;
    Value defaultValue;
    std::string doc;

    // numbers: range of the spin box; with slider = true the editor also shows a slider over this range
    double minimum = -1e6;
    double maximum = 1e6;
    bool slider = false;

    // references: the sub-shape type the "Pick" button selects in the 3D view
    TopAbs_ShapeEnum pickType = TopAbs_SHAPE;
};

/// What an operation returns: the payload and, optionally, the shape to display and to resolve
/// sub-shape references against (e.g. the edge of a BlendSurfaceConnection).
struct OperationResult
{
    OperationResult() = default;
    template <typename T,
              typename = std::enable_if_t<!std::is_same_v<std::decay_t<T>, OperationResult>>>
    OperationResult(T&& p) : payload(std::forward<T>(p)) {}

    Payload payload;
    std::optional<geoml::Shape> shape;
};

class Arguments;

/// Parameters that take objects (Ref, RefList).
bool isReferenceParam(ParamType type);
/// Parameters that can be wired to the output of another object in the node editor. A wired value parameter
/// holds an ObjectRef instead of its literal value, e.g. a number parameter wired to a slider.
bool isWireable(ParamType type);
/// Whether the result of an object of this kind can be wired into a parameter of this type.
bool canConnect(ParamType type, ObjectKind kind);
/// Whether the value of a (non-reference) parameter is wired to another object.
bool isWired(ParamSpec const& param, Value const& value);

struct OperationSpec
{
    std::string id;        // unique, e.g. "surfaces/blend_surface"
    std::string category;  // e.g. "Surfaces"
    std::string name;      // display name, normally the geoml function name
    std::string signature; // the geoml C++ API this operation wraps
    std::string doc;
    std::vector<ParamSpec> params;

    // parameters whose referenced objects are hidden when the operation creates a new object
    // (e.g. the inputs of a boolean operation)
    std::vector<std::string> consumes;

    std::function<OperationResult(Arguments const&)> run;

    int paramIndex(std::string const& name) const;
};

/// Typed access to the argument values of an operation, resolving object references via the document.
/// What a distance grid of a shape was made from (sdf::Node::source): the shape with its history and the name
/// of its object.
struct SdfSource
{
    geoml::Shape shape;
    std::string name;
};

/// Every accessor throws std::runtime_error with a readable message if the argument does not fit.
class Arguments
{
public:
    Arguments(Document const& document, OperationSpec const& spec, std::vector<Value> const& values);

    double real(std::string const& name) const;
    int integer(std::string const& name) const;
    bool boolean(std::string const& name) const;
    std::string string(std::string const& name) const;
    gp_Pnt point(std::string const& name) const;
    gp_Vec vector(std::string const& name) const;
    RealList realList(std::string const& name) const;
    IntList intList(std::string const& name) const;
    PointList pointList(std::string const& name) const;
    PointGrid pointGrid(std::string const& name) const;
    RealGrid realGrid(std::string const& name) const;
    geoml::GContinuity continuity(std::string const& name) const;
    TopAbs_ShapeEnum shapeType(std::string const& name) const;

    ObjectRef ref(std::string const& name) const;
    RefList refList(std::string const& name) const;

    /// The results of the objects a reference list refers to.
    std::vector<Payload> payloads(std::string const& name) const;

    // resolved references
    geoml::Shape shape(std::string const& name) const;
    TopoDS_Edge edge(std::string const& name) const;
    TopoDS_Face face(std::string const& name) const;
    Handle(Geom_Curve) curve(std::string const& name) const;
    Handle(Geom_Surface) surface(std::string const& name) const;
    Handle(Geom_BSplineSurface) bsplineSurface(std::string const& name) const;
    geoml::Transform transform(std::string const& name) const;
    geoml::ShapePredicate predicate(std::string const& name) const;
    std::shared_ptr<geoml::BlendCurveConnection> blendCurveConnection(std::string const& name) const;
    std::shared_ptr<geoml::BlendSurfaceConnection> blendSurfaceConnection(std::string const& name) const;
    std::vector<Handle(Geom_Curve)> curves(std::string const& name) const;
    std::vector<geoml::Shape> shapes(std::string const& name) const;

    /// An SDF solid. Shapes are converted to distance grids on the fly (with sdfResolution cells along their
    /// longest side), so BRep and SDF geometry can be mixed freely.
    sdf::NodePtr sdf(std::string const& name) const;
    std::vector<sdf::NodePtr> sdfs(std::string const& name) const;
    static constexpr int sdfResolution = 160;
    /// The name of the object a reference refers to.
    std::string objectName(ObjectRef const& ref) const;
    /// The names of the objects whose results are SDF nodes, by node (to name the faces of SDF solids).
    std::map<sdf::Node const*, std::string> sdfNames() const;

private:
    Value const& value(std::string const& name) const;
    /// The result of the object a wired value parameter is connected to, or nullptr if it is not wired.
    Payload const* wired(std::string const& name) const;
    std::string describe(std::string const& name) const;
    sdf::NodePtr sdfOf(ObjectRef const& ref) const;

    Document const& m_document;
    OperationSpec const& m_spec;
    std::vector<Value> const& m_values;
};

class OperationRegistry
{
public:
    void add(OperationSpec spec);
    OperationSpec const* find(std::string const& id) const;
    std::vector<OperationSpec const*> all() const; // in registration order
    std::vector<std::string> categories() const;   // in registration order

private:
    std::vector<OperationSpec> m_specs;
    std::map<std::string, size_t> m_index;
};

// helpers to declare parameters compactly
namespace param
{
ParamSpec real(std::string name, double def, std::string doc, double minimum = -1e6, double maximum = 1e6,
               bool slider = false);
ParamSpec integer(std::string name, int def, std::string doc, int minimum = -1000000, int maximum = 1000000);
ParamSpec boolean(std::string name, bool def, std::string doc);
ParamSpec string(std::string name, std::string def, std::string doc);
ParamSpec point(std::string name, gp_Pnt def, std::string doc);
ParamSpec vector(std::string name, gp_Vec def, std::string doc);
ParamSpec realList(std::string name, RealList def, std::string doc);
ParamSpec intList(std::string name, IntList def, std::string doc);
ParamSpec pointList(std::string name, PointList def, std::string doc);
ParamSpec pointGrid(std::string name, std::string def, std::string doc);
ParamSpec realGrid(std::string name, std::string def, std::string doc);
ParamSpec continuity(std::string name, geoml::GContinuity def, std::string doc);
ParamSpec shapeType(std::string name, TopAbs_ShapeEnum def, std::string doc);
ParamSpec ref(std::string name, std::string doc, TopAbs_ShapeEnum pickType = TopAbs_SHAPE);
ParamSpec refList(std::string name, std::string doc, TopAbs_ShapeEnum pickType = TopAbs_SHAPE);
} // namespace param

} // namespace gui

// SDF modelling (gui/sdf): primitives, smooth booleans, shells, lattices, patterns, and the conversions
// between BRep shapes and SDF solids. Every solid parameter also takes shapes: they are converted to distance
// grids on the fly, so BRep and SDF geometry mix freely.

#include "operations/Operations.h"

#include "sdf/SdfBrep.h"
#include "sdf/SdfGrid.h"

#include <geoml/naming_choosing/Shape.h>
#include <topology/Operation.h>

#include <map>
#include <unordered_map>

namespace gui
{

namespace
{

sdf::V3 v3(gp_Pnt const& p)
{
    return {p.X(), p.Y(), p.Z()};
}

sdf::V3 v3(gp_Vec const& v)
{
    return {v.X(), v.Y(), v.Z()};
}

constexpr double degree = M_PI / 180.0;

// The B-rep of an SDF solid as a geoml operation: its faces get the history of where they come from. A face of
// a converted shape descends from the face of that shape it lies on (which has its own history), a fillet face
// of a smooth boolean from the faces of both sides. Every face is tagged with the name of the object it comes
// from: "sdf: <name>", fillets "sdf fillet" and "sdf fillet of: <name>" for both sides.
class SdfBrepOperation : public geoml::Operation<SdfBrepOperation>
{
public:
    SdfBrepOperation(sdf::SdfBrep brep, std::map<sdf::Node const*, std::string> names,
                     std::vector<geoml::Shape> const& inputs)
        : geoml::Operation<SdfBrepOperation>(inputs), m_brep(std::move(brep)), m_names(std::move(names))
    {
    }

    geoml::Shape perform() const { return geoml::Shape(m_brep.shape); }

    void map_subshapes(geoml::Shape& result)
    {
        std::unordered_map<void const*, size_t> index;
        for (size_t i = 0; i < m_brep.faces.size(); ++i) {
            index.emplace(m_brep.faces[i].TShape().get(), i);
        }
        visitFaces(result, [&](geoml::Shape& face) {
            auto it = index.find(face.shape().TShape().get());
            if (it == index.end()) {
                return;
            }
            sdf::Tag const& tag = m_brep.origins[it->second];
            if (tag.b.leaf) {
                face.add_meta_tag("sdf fillet");
                for (sdf::Origin const& o : {tag.a, tag.b}) {
                    face.add_meta_tag("sdf fillet of: " + nameOf(o));
                    addOrigins(face, o);
                }
            }
            else {
                face.add_meta_tag("sdf: " + nameOf(tag.a));
                addOrigins(face, tag.a);
            }
        });
    }

private:
    template <typename F>
    static void visitFaces(geoml::Shape& s, F const& f)
    {
        if (s.is_type(TopAbs_FACE)) {
            f(s);
            return;
        }
        for (geoml::Shape& child : s.direct_subshapes()) {
            visitFaces(child, f);
        }
    }

    std::string nameOf(sdf::Origin const& o) const
    {
        if (auto source = std::static_pointer_cast<SdfSource const>(o.leaf->source())) {
            return source->name;
        }
        auto it = m_names.find(o.leaf);
        return it != m_names.end() ? it->second : o.leaf->describe();
    }

    // the face of the converted shape the origin lies on, as a subshape of that shape (with its history)
    void addOrigins(geoml::Shape& face, sdf::Origin const& o)
    {
        auto source = std::static_pointer_cast<SdfSource const>(o.leaf->source());
        sdf::Grid const* grid = o.leaf->asGrid();
        if (!source || !grid || o.part < 0 || o.part >= int(grid->sourceFaces().size())) {
            return;
        }
        TopoDS_Shape const& target = grid->sourceFaces()[o.part];
        auto& faces = m_sourceFaces[source.get()];
        if (faces.empty()) {
            geoml::Shape all = source->shape.select_subshapes([](geoml::Shape const& s) { return s.is_type(TopAbs_FACE); });
            faces = all.direct_subshapes();
        }
        for (geoml::Shape const& candidate : faces) {
            if (candidate.is_same(target)) {
                add_origin(face, candidate);
                return;
            }
        }
    }

    sdf::SdfBrep m_brep;
    std::map<sdf::Node const*, std::string> m_names;
    std::map<void const*, std::vector<geoml::Shape>> m_sourceFaces;
};

} // namespace

void registerSdfOperations(OperationRegistry& r)
{
    std::string const prim = "SDF primitives";
    std::string const ops = "SDF operations";
    std::string const pattern = "SDF transformations & patterns";
    std::string const conv = "SDF conversions";
    std::string const solidDoc = "An SDF solid, or a shape (converted to a distance grid)";

    // ---- primitives

    addOperation(r, prim, "sphere", "sdf::NodePtr sdf::sphere(V3 center, double radius)", "A sphere.",
                 {param::point("center", gp_Pnt(0, 0, 0), "Center"), param::real("radius", 1, "Radius", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::sphere(v3(a.point("center")), a.real("radius"));
                 });

    addOperation(r, prim, "box", "sdf::NodePtr sdf::box(V3 center, V3 size, double rounding)",
                 "An axis-aligned box with rounded edges and corners.",
                 {param::point("center", gp_Pnt(0, 0, 0), "Center"),
                  param::vector("size", gp_Vec(2, 1, 1), "Size in x, y and z"),
                  param::real("rounding", 0.1, "Radius of the edges", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::box(v3(a.point("center")), v3(a.vector("size")), a.real("rounding"));
                 });

    addOperation(r, prim, "cylinder", "sdf::NodePtr sdf::cylinder(V3 a, V3 b, double radius)",
                 "A cylinder from point a to point b, with flat ends.",
                 {param::point("a", gp_Pnt(0, 0, 0), "Center of the first end"),
                  param::point("b", gp_Pnt(0, 0, 2), "Center of the second end"),
                  param::real("radius", 0.5, "Radius", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::cylinder(v3(a.point("a")), v3(a.point("b")), a.real("radius"));
                 });

    addOperation(r, prim, "capsule", "sdf::NodePtr sdf::capsule(V3 a, V3 b, double radius)",
                 "A cylinder from point a to point b with round ends: all points within radius of the segment.",
                 {param::point("a", gp_Pnt(0, 0, 0), "First end of the axis"),
                  param::point("b", gp_Pnt(0, 0, 2), "Second end of the axis"),
                  param::real("radius", 0.5, "Radius", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::capsule(v3(a.point("a")), v3(a.point("b")), a.real("radius"));
                 });

    addOperation(r, prim, "cone", "sdf::NodePtr sdf::cone(V3 a, V3 b, double ra, double rb)",
                 "A cone frustum from point a (radius ra) to point b (radius rb), with flat ends. A diffuser "
                 "of a shaped cooling hole, for example.",
                 {param::point("a", gp_Pnt(0, 0, 0), "Center of the first end"),
                  param::point("b", gp_Pnt(0, 0, 2), "Center of the second end"),
                  param::real("ra", 0.8, "Radius at a", 0, 1e6), param::real("rb", 0.3, "Radius at b", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::cone(v3(a.point("a")), v3(a.point("b")), a.real("ra"), a.real("rb"));
                 });

    addOperation(r, prim, "torus", "sdf::NodePtr sdf::torus(V3 center, V3 axis, double R, double r)", "A torus.",
                 {param::point("center", gp_Pnt(0, 0, 0), "Center"),
                  param::vector("axis", gp_Vec(0, 0, 1), "Axis of the ring"),
                  param::real("major_radius", 1.5, "Radius of the ring", 0, 1e6),
                  param::real("minor_radius", 0.4, "Radius of the tube", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::torus(v3(a.point("center")), v3(a.vector("axis")), a.real("major_radius"),
                                       a.real("minor_radius"));
                 });

    addOperation(r, prim, "half_space", "sdf::NodePtr sdf::halfSpace(V3 point, V3 normal)",
                 "Everything on one side of a plane (the normal points out of the solid). Intersect with it to cut "
                 "a solid.",
                 {param::point("point", gp_Pnt(0, 0, 0), "A point of the plane"),
                  param::vector("normal", gp_Vec(0, 0, 1), "Outward normal of the plane")},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::halfSpace(v3(a.point("point")), v3(a.vector("normal")));
                 });

    struct LatticeType
    {
        std::string name;
        sdf::Tpms type;
        std::string doc;
    };
    for (auto const& t : {LatticeType{"gyroid", sdf::Tpms::Gyroid,
                                      "The gyroid: a smooth, self-supporting lattice without straight lines. Walls "
                                      "of equal thickness separate two intertwined channel networks: a classic "
                                      "additively manufactured heat exchanger and cooling structure."},
                          LatticeType{"schwarz_p", sdf::Tpms::SchwarzP,
                                      "The Schwarz P (primitive) surface: cubic cells joined by round necks."},
                          LatticeType{"diamond", sdf::Tpms::Diamond,
                                      "The Schwarz D (diamond) surface: a stiff lattice with tetrahedral symmetry."}}) {
        addOperation(r, prim, t.name + " lattice",
                     "sdf::NodePtr sdf::lattice(Tpms type, double cellSize, double thickness, bool sheet, V3 origin)",
                     t.doc + " The lattice is infinite: intersect it with a solid.",
                     {param::real("cell_size", 2, "Size of a periodic cell", 1e-6, 1e6),
                      param::real("thickness", 0.3, "Wall thickness (sheet), or how much to thicken the network",
                                  -1e6, 1e6),
                      param::boolean("sheet", true, "Walls around the minimal surface (else the solid network on "
                                                    "one side of it)"),
                      param::point("origin", gp_Pnt(0, 0, 0), "Where a cell starts")},
                     [type = t.type](Arguments const& a) -> OperationResult {
                         return sdf::lattice(type, a.real("cell_size"), a.real("thickness"), a.boolean("sheet"),
                                             v3(a.point("origin")));
                     });
    }

    // ---- operations

    addOperation(r, ops, "union", "sdf::NodePtr sdf::unite(std::vector<NodePtr> solids, double smoothness)",
                 "Joins solids. With smoothness > 0 they blend with a fillet of about that size.",
                 {param::refList("solids", solidDoc), param::real("smoothness", 0, "Fillet size", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::unite(a.sdfs("solids"), a.real("smoothness"));
                 },
                 {"solids"});

    addOperation(r, ops, "intersection",
                 "sdf::NodePtr sdf::intersect(std::vector<NodePtr> solids, double smoothness)",
                 "Keeps what lies inside all solids. With smoothness > 0 the edges are rounded.",
                 {param::refList("solids", solidDoc), param::real("smoothness", 0, "Edge rounding", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::intersect(a.sdfs("solids"), a.real("smoothness"));
                 },
                 {"solids"});

    addOperation(r, ops, "difference",
                 "sdf::NodePtr sdf::subtract(NodePtr solid, std::vector<NodePtr> tools, double smoothness)",
                 "Removes the tools from the solid. With smoothness > 0 the new edges are rounded.",
                 {param::ref("solid", solidDoc), param::refList("tools", "The solids to remove (or shapes)"),
                  param::real("smoothness", 0, "Edge rounding", 0, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::subtract(a.sdf("solid"), a.sdfs("tools"), a.real("smoothness"));
                 },
                 {"solid", "tools"});

    addOperation(r, ops, "offset", "sdf::NodePtr sdf::offset(NodePtr solid, double distance)",
                 "Grows (distance > 0) or shrinks (distance < 0) a solid. Exact for every shape: an SDF offset "
                 "never fails.",
                 {param::ref("solid", solidDoc), param::real("distance", 0.1, "Offset distance", -1e6, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::offset(a.sdf("solid"), a.real("distance"));
                 },
                 {"solid"});

    addOperation(r, ops, "shell", "sdf::NodePtr sdf::shell(NodePtr solid, double thickness, ShellSide side)",
                 "Hollows a solid: a wall of the given thickness along its surface. side: -1 inside the surface, "
                 "0 centered on it, 1 outside.",
                 {param::ref("solid", solidDoc), param::real("thickness", 0.2, "Wall thickness", 0, 1e6),
                  param::integer("side", -1, "-1 inward, 0 centered, 1 outward", -1, 1)},
                 [](Arguments const& a) -> OperationResult {
                     int side = a.integer("side");
                     return sdf::shell(a.sdf("solid"), a.real("thickness"),
                                       side < 0 ? sdf::ShellSide::Inward
                                                : (side == 0 ? sdf::ShellSide::Centered : sdf::ShellSide::Outward));
                 },
                 {"solid"});

    // ---- transformations and patterns

    addOperation(r, pattern, "translate", "sdf::NodePtr sdf::translate(NodePtr solid, V3 offset)", "Moves a solid.",
                 {param::ref("solid", solidDoc), param::vector("offset", gp_Vec(1, 0, 0), "Translation")},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::translate(a.sdf("solid"), v3(a.vector("offset")));
                 },
                 {"solid"});

    addOperation(r, pattern, "rotate", "sdf::NodePtr sdf::rotate(NodePtr solid, V3 center, V3 axis, double angle)",
                 "Rotates a solid around an axis.",
                 {param::ref("solid", solidDoc), param::point("center", gp_Pnt(0, 0, 0), "A point of the axis"),
                  param::vector("axis", gp_Vec(0, 0, 1), "Direction of the axis"),
                  param::real("angle", 45, "Angle in degrees", -1e6, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::rotate(a.sdf("solid"), v3(a.point("center")), v3(a.vector("axis")),
                                        a.real("angle") * degree);
                 },
                 {"solid"});

    addOperation(r, pattern, "scale", "sdf::NodePtr sdf::scale(NodePtr solid, V3 center, double factor)",
                 "Scales a solid uniformly.",
                 {param::ref("solid", solidDoc), param::point("center", gp_Pnt(0, 0, 0), "Fixed point"),
                  param::real("factor", 1.5, "Scale factor", 1e-6, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::scale(a.sdf("solid"), v3(a.point("center")), a.real("factor"));
                 },
                 {"solid"});

    addOperation(r, pattern, "mirror copy", "sdf::NodePtr sdf::mirrorCopy(NodePtr solid, V3 point, V3 normal)",
                 "The solid and its mirror image at a plane.",
                 {param::ref("solid", solidDoc), param::point("point", gp_Pnt(0, 0, 0), "A point of the plane"),
                  param::vector("normal", gp_Vec(1, 0, 0), "Normal of the plane")},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::mirrorCopy(a.sdf("solid"), v3(a.point("point")), v3(a.vector("normal")));
                 },
                 {"solid"});

    addOperation(r, pattern, "linear array", "sdf::NodePtr sdf::linearArray(NodePtr solid, int count, V3 step)",
                 "Copies of a solid in a row: pin fins, ribs or holes. Costs the same for any count. The copies "
                 "should not overlap by more than one step.",
                 {param::ref("solid", solidDoc), param::integer("count", 5, "Number of copies", 1, 100000),
                  param::vector("step", gp_Vec(1, 0, 0), "Offset from one copy to the next")},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::linearArray(a.sdf("solid"), a.integer("count"), v3(a.vector("step")));
                 },
                 {"solid"});

    addOperation(r, pattern, "polar array",
                 "sdf::NodePtr sdf::polarArray(NodePtr solid, int count, V3 center, V3 axis)",
                 "Copies of a solid evenly around an axis. Costs the same for any count.",
                 {param::ref("solid", solidDoc), param::integer("count", 6, "Number of copies", 1, 100000),
                  param::point("center", gp_Pnt(0, 0, 0), "A point of the axis"),
                  param::vector("axis", gp_Vec(0, 0, 1), "Direction of the axis")},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::polarArray(a.sdf("solid"), a.integer("count"), v3(a.point("center")),
                                            v3(a.vector("axis")));
                 },
                 {"solid"});

    addOperation(r, pattern, "twist",
                 "sdf::NodePtr sdf::twist(NodePtr solid, V3 center, V3 axis, double degreesPerUnit)",
                 "Twists a solid around an axis: a point at height h along the axis turns by h times the rate. "
                 "Features designed in one section of a twisted blade follow the blade when twisted at its rate.",
                 {param::ref("solid", solidDoc), param::point("center", gp_Pnt(0, 0, 0), "A point of the axis"),
                  param::vector("axis", gp_Vec(0, 0, 1), "Direction of the axis"),
                  param::real("degrees_per_unit", 10, "Twist rate in degrees per unit length", -1e6, 1e6)},
                 [](Arguments const& a) -> OperationResult {
                     return sdf::twist(a.sdf("solid"), v3(a.point("center")), v3(a.vector("axis")),
                                       a.real("degrees_per_unit"));
                 },
                 {"solid"});

    // ---- conversions

    addOperation(r, conv, "from shape (BRep to SDF)",
                 "sdf::NodePtr sdf::gridNode(sdf::gridFromShape(TopoDS_Shape const& shape, int resolution, "
                 "double thickness))",
                 "Converts a BRep shape into a distance grid. Closed shapes (solids) get a signed distance; the "
                 "sign comes from the generalized winding number, so small gaps between faces do not matter. Open "
                 "surfaces (faces, open shells) have no inside: they become a wall (mode auto or 2) or the side "
                 "behind the surface, against its normal (mode 3), to trim solids with a freeform surface. Every "
                 "SDF operation also takes shapes directly (with resolution 160); use this to choose the resolution "
                 "and the mode.",
                 {param::ref("shape", "The shape to convert"),
                  param::integer("resolution", 200, "Grid cells along the longest side of the shape", 8, 1024),
                  param::real("thickness", 0, "Wall thickness (0: automatic, 1 % of the size)", 0, 1e6),
                  param::integer("mode", 0,
                                 "0 auto (closed: solid, open: wall), 1 solid, 2 wall, 3 side behind the surface", 0,
                                 3)},
                 [](Arguments const& a) -> OperationResult {
                     geoml::Shape shape = a.shape("shape");
                     return sdf::gridNode(sdf::gridFromShape(shape.shape(), a.integer("resolution"),
                                                             a.real("thickness"),
                                                             static_cast<sdf::SurfaceMode>(a.integer("mode"))),
                                          std::make_shared<SdfSource>(SdfSource{shape, a.objectName(a.ref("shape"))}));
                 },
                 {"shape"});

    addOperation(
        r, conv, "to B-rep (faces by origin)", "sdf::SdfBrep sdf::brepOf(NodePtr solid, Box3 box, int resolution)",
        "The boundary representation of an SDF solid: its surface, meshed, splits into faces by where it comes "
        "from (a primitive, a face of a converted shape, a wall of a shell, a copy of a pattern, or the fillet of "
        "a smooth boolean between two of them); where faces meet there are edges and vertices. The faces are "
        "triangulations, the edges polylines, with a real topology (shared edges, a closed shell, a solid). "
        "Faces carry history: a face of a converted shape descends from the face of that shape it lies on, so "
        "history predicates (is_descendent_of_subshape_in ...) select SDF faces; and tags: \"sdf: <object>\", "
        "fillets \"sdf fillet\" and \"sdf fillet of: <object>\" (predicate has_tag).",
        {param::ref("solid", solidDoc), param::integer("resolution", 120, "Grid cells along the longest side", 8, 400)},
        [](Arguments const& a) -> OperationResult {
            sdf::NodePtr node = a.sdf("solid");
            sdf::SdfBrep brep = sdf::brepOf(node, node->bounds(), a.integer("resolution"));
            if (brep.faces.empty()) {
                throw std::runtime_error("the solid is empty");
            }
            // the shapes the grids were made from are the inputs of the operation
            std::vector<geoml::Shape> inputs;
            std::vector<sdf::NodePtr> stack{node};
            std::map<sdf::Node const*, bool> seen;
            while (!stack.empty()) {
                sdf::NodePtr n = stack.back();
                stack.pop_back();
                if (seen[n.get()]) {
                    continue;
                }
                seen[n.get()] = true;
                if (auto source = std::static_pointer_cast<SdfSource const>(n->source())) {
                    inputs.push_back(source->shape);
                }
                for (auto const& c : n->children()) {
                    stack.push_back(c);
                }
            }
            return SdfBrepOperation(std::move(brep), a.sdfNames(), inputs).value();
        },
        {"solid"});

    addOperation(r, conv, "to mesh (SDF to triangles)",
                 "sdf::meshToShape(sdf::meshNode(Node const& solid, Box3 box, int resolution))",
                 "Converts an SDF solid into a triangle mesh (surface nets) inside its bounding box, e.g. to export "
                 "it as STL. The result is a shape with one face that only has a triangulation.",
                 {param::ref("solid", solidDoc),
                  param::integer("resolution", 160, "Grid cells along the longest side", 8, 400)},
                 [](Arguments const& a) -> OperationResult {
                     sdf::NodePtr node = a.sdf("solid");
                     sdf::TriangleMesh mesh = sdf::meshNode(*node, node->bounds(), a.integer("resolution"));
                     if (mesh.empty()) {
                         throw std::runtime_error("the solid is empty");
                     }
                     return geoml::Shape(sdf::meshToShape(mesh));
                 },
                 {"solid"});

    addOperation(r, conv, "distance at point", "double Node::eval(V3 p)",
                 "The signed distance of a point from the surface of a solid: negative inside.",
                 {param::ref("solid", solidDoc), param::point("point", gp_Pnt(0, 0, 0), "The point")},
                 [](Arguments const& a) -> OperationResult { return a.sdf("solid")->eval(v3(a.point("point"))); });
}

} // namespace gui

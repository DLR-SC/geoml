#pragma once
// SDF modelling: solids described by signed distance fields, as trees of nodes (primitives, smooth booleans,
// shells, lattices, patterns, transformations). The distance is negative inside, positive outside.
//
// A node evaluates on the CPU (meshing, queries, tests) and compiles to GLSL (the ray marching render view).
// BRep shapes enter as distance grids (see SdfGrid.h): this is how BRep and SDF geometry mix.
// The library is independent of Qt.

#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sdf
{

struct V3
{
    double x = 0, y = 0, z = 0;

    V3() = default;
    V3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

    double operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    double& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    V3 operator+(V3 const& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(V3 const& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator-() const { return {-x, -y, -z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
    V3 operator/(double s) const { return {x / s, y / s, z / s}; }
    V3& operator+=(V3 const& o) { x += o.x; y += o.y; z += o.z; return *this; }
    V3& operator-=(V3 const& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    V3& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }
};

inline double dot(V3 const& a, V3 const& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 const& a, V3 const& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(V3 const& a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 const& a) { double l = length(a); return l > 0 ? a / l : V3(0, 0, 1); }
inline V3 vmin(V3 const& a, V3 const& b) { return {std::fmin(a.x, b.x), std::fmin(a.y, b.y), std::fmin(a.z, b.z)}; }
inline V3 vmax(V3 const& a, V3 const& b) { return {std::fmax(a.x, b.x), std::fmax(a.y, b.y), std::fmax(a.z, b.z)}; }
inline V3 vabs(V3 const& a) { return {std::fabs(a.x), std::fabs(a.y), std::fabs(a.z)}; }

/// An axis-aligned box; empty if lo > hi. Unbounded solids (half-spaces, lattices) have an infinite box.
struct Box3
{
    static constexpr double inf = std::numeric_limits<double>::infinity();
    V3 lo{inf, inf, inf};
    V3 hi{-inf, -inf, -inf};

    static Box3 infinite() { Box3 b; b.lo = V3(-inf, -inf, -inf); b.hi = V3(inf, inf, inf); return b; }
    static Box3 around(V3 const& c, V3 const& halfSize) { Box3 b; b.lo = c - halfSize; b.hi = c + halfSize; return b; }

    bool isEmpty() const { return lo.x > hi.x || lo.y > hi.y || lo.z > hi.z; }
    bool isInfinite() const
    {
        return std::isinf(lo.x) || std::isinf(lo.y) || std::isinf(lo.z) || std::isinf(hi.x) || std::isinf(hi.y) ||
               std::isinf(hi.z);
    }
    void add(V3 const& p) { lo = vmin(lo, p); hi = vmax(hi, p); }
    void add(Box3 const& b) { if (!b.isEmpty()) { lo = vmin(lo, b.lo); hi = vmax(hi, b.hi); } }
    Box3 grown(double d) const { Box3 b = *this; if (!isEmpty()) { b.lo -= V3(d, d, d); b.hi += V3(d, d, d); } return b; }
    Box3 intersected(Box3 const& b) const { Box3 r; r.lo = vmax(lo, b.lo); r.hi = vmin(hi, b.hi); return r; }
    V3 center() const { return (lo + hi) * 0.5; }
    V3 size() const { return hi - lo; }
    std::array<V3, 8> corners() const
    {
        std::array<V3, 8> c;
        for (int i = 0; i < 8; ++i) {
            c[i] = V3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);
        }
        return c;
    }
};

/// A 3x3 rotation matrix (rows).
struct M3
{
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

    static M3 rotation(V3 axis, double angle);
    V3 operator*(V3 const& v) const
    {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    M3 transposed() const;
};

class Grid;
using GridPtr = std::shared_ptr<Grid const>;

class Node;
using NodePtr = std::shared_ptr<Node const>;

/// Collects the GLSL of a node tree: one function "float <name>(vec3 p)" per node (children first, shared
/// subtrees once), with every number read from a uniform array so that changing a number does not change the
/// code. Grids become 3D textures.
class Codegen
{
public:
    /// The name of the GLSL function of a node, emitting it (and its children) on first use.
    std::string function(NodePtr const& node);
    /// A GLSL expression reading a number from the parameter array.
    std::string param(double value);
    std::string vec(V3 const& v);
    /// A GLSL expression reading a rotation matrix (column-major as GLSL wants it) from the parameter array.
    std::string mat(M3 const& m);
    /// The name of the sampler of a grid.
    std::string grid(GridPtr const& grid);
    /// Appends a function definition.
    void define(std::string const& code) { m_code += code; }

    std::string const& code() const { return m_code; }
    std::vector<float> const& params() const { return m_params; }
    std::vector<GridPtr> const& grids() const { return m_grids; }

    /// The uniform array that holds the parameters, as vec4s.
    static constexpr char const* paramArray = "u_p";

private:
    std::string m_code;
    std::vector<float> m_params;
    std::vector<GridPtr> m_grids;
    std::map<Node const*, std::string> m_functions;
};

/// Where a surface point of a tree comes from: a leaf (primitive, lattice or grid), which surface of it (part:
/// the face of a converted shape; side: the inner or outer wall of a shell) and which copy of a pattern.
struct Origin
{
    Node const* leaf = nullptr;
    int part = 0;
    int side = 0;
    long long copy = 0;
    bool operator==(Origin const& o) const { return leaf == o.leaf && part == o.part && side == o.side && copy == o.copy; }
    bool operator!=(Origin const& o) const { return !(*this == o); }
    bool operator<(Origin const& o) const
    {
        if (leaf != o.leaf) return leaf < o.leaf;
        if (part != o.part) return part < o.part;
        if (side != o.side) return side < o.side;
        return copy < o.copy;
    }
};

/// The origin of the surface at a point: a, and in a smooth blend also b with the blend weight (0: only a, up
/// to 1 in the middle of the fillet).
struct Tag
{
    Origin a;
    Origin b;
    double blend = 0;
    /// Marks the copy i of a pattern.
    void addCopy(int i)
    {
        a.copy = a.copy * 1009 + i + 1;
        if (b.leaf) {
            b.copy = b.copy * 1009 + i + 1;
        }
    }
    /// Marks the inner (s = 1) or outer (0) wall of a shell.
    void addSide(int s)
    {
        a.side = a.side * 3 + s + 1;
        if (b.leaf) {
            b.side = b.side * 3 + s + 1;
        }
    }
};

class Node
{
public:
    virtual ~Node() = default;

    /// The signed distance (or a lower bound of it) at p.
    virtual double eval(V3 const& p) const = 0;
    /// A grid leaf: its grid; nullptr for other nodes.
    virtual Grid const* asGrid() const { return nullptr; }
    /// What a leaf was made from (e.g. the shape a grid was converted from), for its user; may be nullptr.
    virtual std::shared_ptr<void const> source() const { return nullptr; }
    /// eval, and where the nearest surface comes from (for faces of SDF solids).
    virtual double evalTag(V3 const& p, Tag& tag) const
    {
        tag = Tag();
        tag.a.leaf = this;
        return eval(p);
    }
    /// A box containing the solid; infinite for unbounded solids.
    virtual Box3 bounds() const = 0;
    /// Emits the body of "float <name>(vec3 p)".
    virtual void glsl(Codegen& cg, std::string const& name) const = 0;
    virtual std::vector<NodePtr> children() const { return {}; }
    /// A short description, e.g. "sphere".
    virtual std::string describe() const = 0;
    /// Whether the GLSL may skip this node far from its bounds (returning the distance to its box, a lower
    /// bound): worth it for nodes that evaluate many others.
    virtual bool cullable() const { return false; }
};

/// The outward normal at p, from the gradient (central differences).
V3 normal(Node const& node, V3 const& p, double eps);

/// The number of nodes of a tree (shared subtrees once) and its grids.
int nodeCount(NodePtr const& node);
std::vector<GridPtr> gridsOf(NodePtr const& node);

// ---- primitives
NodePtr sphere(V3 center, double radius);
/// An axis-aligned box with rounded edges (rounding <= the smallest half size).
NodePtr box(V3 center, V3 size, double rounding = 0);
NodePtr cylinder(V3 a, V3 b, double radius);
NodePtr capsule(V3 a, V3 b, double radius);
/// A cone frustum from a (radius ra) to b (radius rb), with flat caps.
NodePtr cone(V3 a, V3 b, double ra, double rb);
NodePtr torus(V3 center, V3 axis, double majorRadius, double minorRadius);
/// The half-space on the side of the plane the normal points away from.
NodePtr halfSpace(V3 point, V3 normal);

/// Triply periodic minimal surface lattices.
enum class Tpms
{
    Gyroid,
    SchwarzP,
    Diamond
};
/// sheet: walls of the given thickness around the minimal surface; else the solid network on one side,
/// thickened by thickness / 2.
NodePtr lattice(Tpms type, double cellSize, double thickness, bool sheet, V3 origin = V3());

/// A BRep shape (or mesh) converted to a distance grid.
/// source: what the grid was made from, kept for the user (see Node::source).
NodePtr gridNode(GridPtr grid, std::shared_ptr<void const> source = nullptr);

// ---- operations; smoothness > 0 blends with a fillet of about that size
NodePtr unite(std::vector<NodePtr> nodes, double smoothness = 0);
NodePtr intersect(std::vector<NodePtr> nodes, double smoothness = 0);
NodePtr subtract(NodePtr from, std::vector<NodePtr> tools, double smoothness = 0);
/// Grows (distance > 0) or shrinks (< 0) a solid.
NodePtr offset(NodePtr node, double distance);
enum class ShellSide
{
    Inward,
    Centered,
    Outward
};
/// A wall of the given thickness along the surface of a solid.
NodePtr shell(NodePtr node, double thickness, ShellSide side = ShellSide::Inward);

// ---- transformations and patterns
NodePtr translate(NodePtr node, V3 offset);
NodePtr rotate(NodePtr node, V3 center, V3 axis, double angle);
NodePtr scale(NodePtr node, V3 center, double factor);
/// The solid and its mirror image at a plane.
NodePtr mirrorCopy(NodePtr node, V3 point, V3 normal);
/// count copies, each shifted by step from the previous one.
NodePtr linearArray(NodePtr node, int count, V3 step);
/// count copies around an axis, evenly spaced over 360 degrees.
NodePtr polarArray(NodePtr node, int count, V3 center, V3 axis);
/// Twists a solid around an axis: a point at height h along the axis turns by h * degreesPerUnit.
/// Features designed in one section of a twisted blade follow the blade when twisted at the same rate.
NodePtr twist(NodePtr node, V3 center, V3 axis, double degreesPerUnit);

// ---- helpers shared with the GLSL prelude
double smoothMin(double a, double b, double k);
double smoothMax(double a, double b, double k);

/// GLSL functions the generated code uses (smooth min/max, primitive distances, lattices, grid sampling).
/// Grid sampling calls gridSample(sampler3D, vec3 uvw), which the renderer defines.
std::string glslPrelude();

/// Runs fn(begin, end) over [0, n) on all cores.
void parallelFor(int n, std::function<void(int, int)> const& fn);

} // namespace sdf

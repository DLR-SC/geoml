#include "sdf/Sdf.h"

#include "sdf/SdfGrid.h"

#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <set>
#include <thread>

namespace sdf
{

namespace
{
constexpr double twoPi = 6.28318530717958647692;

double clamp01(double v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}

// an orthonormal basis (u, w) perpendicular to the unit vector a
void basis(V3 const& a, V3& u, V3& w)
{
    V3 helper = std::fabs(a.x) < 0.9 ? V3(1, 0, 0) : V3(0, 1, 0);
    u = normalize(cross(helper, a));
    w = cross(a, u);
}

// Rodrigues: v rotated by angle around the unit axis a
V3 rotateAround(V3 const& v, V3 const& a, double angle)
{
    double c = std::cos(angle), s = std::sin(angle);
    return v * c + cross(a, v) * s + a * (dot(a, v) * (1 - c));
}

Box3 transformBox(Box3 const& b, std::function<V3(V3 const&)> const& f)
{
    if (b.isEmpty() || b.isInfinite()) {
        return b;
    }
    Box3 r;
    for (V3 const& c : b.corners()) {
        r.add(f(c));
    }
    return r;
}

// ---- primitives

double sdBox(V3 const& p, V3 const& half, double r)
{
    V3 q = vabs(p) - half + V3(r, r, r);
    return length(vmax(q, V3())) + std::fmin(std::fmax(q.x, std::fmax(q.y, q.z)), 0.0) - r;
}

double sdCylinder(V3 const& p, V3 const& a, V3 const& b, double r)
{
    V3 ba = b - a, pa = p - a;
    double baba = dot(ba, ba), paba = dot(pa, ba);
    double x = length(pa * baba - ba * paba) - r * baba;
    double y = std::fabs(paba - baba * 0.5) - baba * 0.5;
    double x2 = x * x, y2 = y * y * baba;
    double d = (std::fmax(x, y) < 0.0) ? -std::fmin(x2, y2) : ((x > 0.0 ? x2 : 0.0) + (y > 0.0 ? y2 : 0.0));
    return (d < 0 ? -1.0 : 1.0) * std::sqrt(std::fabs(d)) / baba;
}

double sdCapsule(V3 const& p, V3 const& a, V3 const& b, double r)
{
    V3 pa = p - a, ba = b - a;
    double h = clamp01(dot(pa, ba) / dot(ba, ba));
    return length(pa - ba * h) - r;
}

double sdCone(V3 const& p, V3 const& a, V3 const& b, double ra, double rb)
{
    double rba = rb - ra;
    double baba = dot(b - a, b - a);
    double papa = dot(p - a, p - a);
    double paba = dot(p - a, b - a) / baba;
    double x = std::sqrt(std::fmax(papa - paba * paba * baba, 0.0));
    double cax = std::fmax(0.0, x - (paba < 0.5 ? ra : rb));
    double cay = std::fabs(paba - 0.5) - 0.5;
    double k = rba * rba + baba;
    double f = clamp01((rba * (x - ra) + paba * baba) / k);
    double cbx = x - ra - f * rba;
    double cby = paba - f;
    double s = (cbx < 0.0 && cay < 0.0) ? -1.0 : 1.0;
    return s * std::sqrt(std::fmin(cax * cax + cay * cay * baba, cbx * cbx + cby * cby * baba));
}

double sdLattice(V3 const& p, Tpms type, double cell, double thickness, bool sheet)
{
    double k = twoPi / cell;
    V3 q = p * k;
    double sx = std::sin(q.x), sy = std::sin(q.y), sz = std::sin(q.z);
    double cx = std::cos(q.x), cy = std::cos(q.y), cz = std::cos(q.z);
    double g;
    V3 gr;
    switch (type) {
    case Tpms::Gyroid:
        g = sx * cy + sy * cz + sz * cx;
        gr = V3(cx * cy - sz * sx, cy * cz - sx * sy, cz * cx - sy * sz);
        break;
    case Tpms::SchwarzP:
        g = cx + cy + cz;
        gr = V3(-sx, -sy, -sz);
        break;
    default:
        g = sx * sy * sz + sx * cy * cz + cx * sy * cz + cx * cy * sz;
        gr = V3(cx * sy * sz + cx * cy * cz - sx * sy * cz - sx * cy * sz,
                sx * cy * sz - sx * sy * cz + cx * cy * cz - cx * sy * sz,
                sx * sy * cz - sx * cy * sz - cx * sy * sz + cx * cy * cz);
        break;
    }
    // first order distance to the level set; the floor keeps it bounded where the gradient vanishes
    double d = g / (k * std::fmax(length(gr), 0.7));
    return 0.75 * (sheet ? std::fabs(d) - 0.5 * thickness : d - 0.5 * thickness);
}

class Sphere : public Node
{
public:
    Sphere(V3 c, double r) : m_c(c), m_r(r) {}
    double eval(V3 const& p) const override { return length(p - m_c) - m_r; }
    Box3 bounds() const override { return Box3::around(m_c, V3(m_r, m_r, m_r)); }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { return length(p - " + cg.vec(m_c) + ") - " + cg.param(m_r) + "; }\n");
    }
    std::string describe() const override { return "sphere"; }

private:
    V3 m_c;
    double m_r;
};

// which surface of a cylinder or cone frustum from a to b is nearest: the side (0), the cap at a (1) or at b (2)
int capPart(V3 const& p, V3 const& a, V3 const& b, double ra, double rb)
{
    V3 axis = b - a;
    double len = length(axis);
    double t = dot(p - a, axis) / (len * len);
    double x = length((p - a) - axis * t);
    double r = ra + (rb - ra) * std::clamp(t, 0.0, 1.0);
    double side = std::fabs(x - r);
    double cap = std::fabs(t < 0.5 ? t : 1 - t) * len;
    if (x < r && cap < side) {
        return t < 0.5 ? 1 : 2;
    }
    if (x >= r && (t < 0 || t > 1)) {
        return t < 0.5 ? 1 : 2;
    }
    return 0;
}

class BoxNode : public Node
{
public:
    BoxNode(V3 c, V3 size, double r) : m_c(c), m_half(vabs(size) * 0.5)
    {
        m_r = std::clamp(r, 0.0, std::fmin(m_half.x, std::fmin(m_half.y, m_half.z)));
    }
    double eval(V3 const& p) const override { return sdBox(p - m_c, m_half, m_r); }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        // six faces: the side the point is nearest to (rounded edges split in the middle)
        tag = Tag();
        tag.a.leaf = this;
        V3 q = vabs(p - m_c) - m_half;
        int axis = q.x >= q.y && q.x >= q.z ? 0 : (q.y >= q.z ? 1 : 2);
        tag.a.part = axis * 2 + (p[axis] > m_c[axis] ? 1 : 0);
        return eval(p);
    }
    Box3 bounds() const override { return Box3::around(m_c, m_half); }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { return sdBox(p - " + cg.vec(m_c) + ", " + cg.vec(m_half) + ", " +
                  cg.param(m_r) + "); }\n");
    }
    std::string describe() const override { return "box"; }

private:
    V3 m_c, m_half;
    double m_r;
};

class Cylinder : public Node
{
public:
    Cylinder(V3 a, V3 b, double r, bool capsule) : m_a(a), m_b(b), m_r(r), m_capsule(capsule)
    {
        if (length(m_b - m_a) < 1e-12) {
            m_b = m_a + V3(0, 0, 1e-9);
        }
    }
    double eval(V3 const& p) const override
    {
        return m_capsule ? sdCapsule(p, m_a, m_b, m_r) : sdCylinder(p, m_a, m_b, m_r);
    }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        // a cylinder: the side (0) and the caps at a (1) and b (2)
        tag = Tag();
        tag.a.leaf = this;
        if (!m_capsule) {
            tag.a.part = capPart(p, m_a, m_b, m_r, m_r);
        }
        return eval(p);
    }
    Box3 bounds() const override
    {
        Box3 b;
        b.add(m_a);
        b.add(m_b);
        return b.grown(m_r);
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { return " + (m_capsule ? "sdCapsule" : "sdCylinder") + "(p, " +
                  cg.vec(m_a) + ", " + cg.vec(m_b) + ", " + cg.param(m_r) + "); }\n");
    }
    std::string describe() const override { return m_capsule ? "capsule" : "cylinder"; }

private:
    V3 m_a, m_b;
    double m_r;
    bool m_capsule;
};

class Cone : public Node
{
public:
    Cone(V3 a, V3 b, double ra, double rb) : m_a(a), m_b(b), m_ra(std::fabs(ra)), m_rb(std::fabs(rb))
    {
        if (length(m_b - m_a) < 1e-12) {
            m_b = m_a + V3(0, 0, 1e-9);
        }
    }
    double eval(V3 const& p) const override { return sdCone(p, m_a, m_b, m_ra, m_rb); }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        tag = Tag();
        tag.a.leaf = this;
        tag.a.part = capPart(p, m_a, m_b, m_ra, m_rb);
        return eval(p);
    }
    Box3 bounds() const override
    {
        Box3 b;
        b.add(m_a);
        b.add(m_b);
        return b.grown(std::fmax(m_ra, m_rb));
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { return sdCone(p, " + cg.vec(m_a) + ", " + cg.vec(m_b) + ", " +
                  cg.param(m_ra) + ", " + cg.param(m_rb) + "); }\n");
    }
    std::string describe() const override { return "cone"; }

private:
    V3 m_a, m_b;
    double m_ra, m_rb;
};

class Torus : public Node
{
public:
    Torus(V3 c, V3 axis, double R, double r) : m_c(c), m_n(normalize(axis)), m_R(R), m_r(r) {}
    double eval(V3 const& p) const override
    {
        V3 q = p - m_c;
        double h = dot(q, m_n);
        double rho = length(q - m_n * h);
        return std::sqrt((rho - m_R) * (rho - m_R) + h * h) - m_r;
    }
    Box3 bounds() const override
    {
        double e = m_R + m_r;
        return Box3::around(m_c, V3(e, e, e));
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { vec3 q = p - " + cg.vec(m_c) + "; vec3 n = " + cg.vec(m_n) +
                  "; float h = dot(q, n); return length(vec2(length(q - n * h) - " + cg.param(m_R) +
                  ", h)) - " + cg.param(m_r) + "; }\n");
    }
    std::string describe() const override { return "torus"; }

private:
    V3 m_c, m_n;
    double m_R, m_r;
};

class HalfSpace : public Node
{
public:
    HalfSpace(V3 point, V3 normal) : m_p(point), m_n(normalize(normal)) {}
    double eval(V3 const& p) const override { return dot(p - m_p, m_n); }
    Box3 bounds() const override { return Box3::infinite(); }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { return dot(p - " + cg.vec(m_p) + ", " + cg.vec(m_n) + "); }\n");
    }
    std::string describe() const override { return "half-space"; }

private:
    V3 m_p, m_n;
};

class Lattice : public Node
{
public:
    Lattice(Tpms type, double cell, double thickness, bool sheet, V3 origin)
        : m_type(type), m_cell(std::fmax(std::fabs(cell), 1e-9)), m_t(thickness), m_sheet(sheet), m_o(origin)
    {
    }
    double eval(V3 const& p) const override { return sdLattice(p - m_o, m_type, m_cell, m_t, m_sheet); }
    Box3 bounds() const override { return Box3::infinite(); }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        cg.define("float " + name + "(vec3 p) { return sdLattice(p - " + cg.vec(m_o) + ", " +
                  std::to_string(static_cast<int>(m_type)) + ", " + cg.param(m_cell) + ", " + cg.param(m_t) + ", " +
                  (m_sheet ? "true" : "false") + "); }\n");
    }
    std::string describe() const override
    {
        return m_type == Tpms::Gyroid ? "gyroid lattice" : (m_type == Tpms::SchwarzP ? "Schwarz P lattice" : "diamond lattice");
    }

private:
    Tpms m_type;
    double m_cell, m_t;
    bool m_sheet;
    V3 m_o;
};

class GridNode : public Node
{
public:
    GridNode(GridPtr grid, std::shared_ptr<void const> source) : m_grid(std::move(grid)), m_source(std::move(source)) {}
    GridPtr const& grid() const { return m_grid; }
    Grid const* asGrid() const override { return m_grid.get(); }
    std::shared_ptr<void const> source() const override { return m_source; }
    double eval(V3 const& p) const override { return m_grid->eval(p); }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        tag = Tag();
        tag.a.leaf = this;
        tag.a.part = std::max(m_grid->nearestFace(p), 0);
        return m_grid->eval(p);
    }
    Box3 bounds() const override { return m_grid->solidBounds(); }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        // texture coordinates: voxel centers sit at the grid points
        Box3 box = m_grid->box();
        V3 n(m_grid->nx(), m_grid->ny(), m_grid->nz());
        double h = m_grid->spacing();
        V3 a(1.0 / (n.x * h), 1.0 / (n.y * h), 1.0 / (n.z * h));
        V3 b(0.5 / n.x - box.lo.x * a.x, 0.5 / n.y - box.lo.y * a.y, 0.5 / n.z - box.lo.z * a.z);
        Box3 solid = m_grid->solidBounds().isEmpty() ? box : m_grid->solidBounds();
        cg.define("float " + name + "(vec3 p) { return sdGrid$S(" + cg.grid(m_grid) + ", p, " + cg.vec(box.lo) +
                  ", " + cg.vec(box.hi) + ", " + cg.vec(a) + ", " + cg.vec(b) + ", " + cg.vec(solid.lo) + ", " +
                  cg.vec(solid.hi) + "); }\n");
    }
    std::string describe() const override { return "distance grid"; }

private:
    GridPtr m_grid;
    std::shared_ptr<void const> m_source;
};

// ---- operations

enum class Op
{
    Union,
    Intersection,
    Difference
};

class Boolean : public Node
{
public:
    Boolean(Op op, std::vector<NodePtr> nodes, double k) : m_op(op), m_nodes(std::move(nodes)), m_k(std::fmax(k, 0.0))
    {
        for (auto const& n : m_nodes) {
            m_boxes.push_back(n->bounds());
        }
        // far outside the first solid of a difference or intersection the others cannot matter: its distance
        // is a lower bound there
        Box3 b = m_boxes[0];
        m_margin = (b.isInfinite() || b.isEmpty()) ? 1.0 : std::fmax(0.03 * length(b.size()), 1e-6);
        m_margin += m_k;
    }

    double eval(V3 const& p) const override
    {
        double d = m_nodes[0]->eval(p);
        for (size_t i = 1; i < m_nodes.size(); ++i) {
            if (m_op != Op::Union && d > m_margin) {
                return d;
            }
            Box3 const& b = m_boxes[i];
            bool finite = !b.isInfinite() && !b.isEmpty();
            double boxDistance = finite ? length(vmax(vmax(b.lo - p, p - b.hi), V3())) : 0.0;
            if (m_op == Op::Union && finite && boxDistance > d + m_k) {
                continue;
            }
            if (m_op == Op::Difference && finite && boxDistance > -d + m_k) {
                continue;
            }
            double e = m_nodes[i]->eval(p);
            switch (m_op) {
            case Op::Union: d = smoothMin(d, e, m_k); break;
            case Op::Intersection: d = smoothMax(d, e, m_k); break;
            case Op::Difference: d = smoothMax(d, -e, m_k); break;
            }
        }
        return d;
    }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        double d = m_nodes[0]->evalTag(p, tag);
        for (size_t i = 1; i < m_nodes.size(); ++i) {
            Box3 const& b = m_boxes[i];
            bool finite = !b.isInfinite() && !b.isEmpty();
            double boxDistance = finite ? length(vmax(vmax(b.lo - p, p - b.hi), V3())) : 0.0;
            if (m_op == Op::Union && finite && boxDistance > d + m_k) {
                continue;
            }
            if (m_op == Op::Difference && finite && boxDistance > -d + m_k) {
                continue;
            }
            Tag t;
            double e = m_nodes[i]->evalTag(p, t);
            if (m_op == Op::Difference) {
                e = -e;
            }
            // the active one: the smaller for a union, the larger otherwise
            bool takeNew = m_op == Op::Union ? e < d : e > d;
            double h = m_k > 0 ? std::fmax(m_k - std::fabs(d - e), 0.0) / m_k : 0.0;
            double result = m_op == Op::Union ? smoothMin(d, e, m_k) : smoothMax(d, e, m_k);
            if (h > 0) {
                Origin other = takeNew ? tag.a : t.a;
                if (takeNew) {
                    tag = t;
                }
                tag.b = other;
                tag.blend = h;
            }
            else if (takeNew) {
                tag = t;
            }
            d = result;
        }
        return d;
    }
    bool cullable() const override { return m_op == Op::Union; }
    Box3 bounds() const override
    {
        Box3 b = m_nodes[0]->bounds();
        for (size_t i = 1; i < m_nodes.size(); ++i) {
            Box3 c = m_nodes[i]->bounds();
            if (m_op == Op::Union) {
                b = (b.isInfinite() || c.isInfinite()) ? Box3::infinite() : (b.add(c), b);
            }
            else if (m_op == Op::Intersection) {
                b = b.intersected(c);
            }
        }
        if (m_op == Op::Union && m_k > 0) {
            b = b.grown(0.25 * m_k);
        }
        return b;
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::vector<std::string> fns;
        for (auto const& n : m_nodes) {
            fns.push_back(cg.function(n));
        }
        std::string k = cg.param(m_k);
        std::string margin = m_op == Op::Union ? std::string() : cg.param(m_margin);
        std::string body = "float " + name + "(vec3 p) { float d = " + fns[0] + "(p);";
        for (size_t i = 1; i < fns.size(); ++i) {
            if (!margin.empty()) {
                body += " if (d > " + margin + ") return d;";
            }
            switch (m_op) {
            case Op::Union: body += " d = smin(d, " + fns[i] + "(p), " + k + ");"; break;
            case Op::Intersection: body += " d = smax(d, " + fns[i] + "(p), " + k + ");"; break;
            case Op::Difference: body += " d = smax(d, -" + fns[i] + "(p), " + k + ");"; break;
            }
        }
        cg.define(body + " return d; }\n");
    }
    std::vector<NodePtr> children() const override { return m_nodes; }
    std::string describe() const override
    {
        std::string s = m_op == Op::Union ? "union" : (m_op == Op::Intersection ? "intersection" : "difference");
        return m_k > 0 ? "smooth " + s : s;
    }

private:
    Op m_op;
    std::vector<NodePtr> m_nodes;
    std::vector<Box3> m_boxes;
    double m_k;
    double m_margin;
};

class Offset : public Node
{
public:
    Offset(NodePtr n, double d) : m_n(std::move(n)), m_d(d) {}
    double eval(V3 const& p) const override { return m_n->eval(p) - m_d; }
    double evalTag(V3 const& p, Tag& tag) const override { return m_n->evalTag(p, tag) - m_d; }
    Box3 bounds() const override { return m_d > 0 ? m_n->bounds().grown(m_d) : m_n->bounds(); }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        cg.define("float " + name + "(vec3 p) { return " + f + "(p) - " + cg.param(m_d) + "; }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "offset"; }

private:
    NodePtr m_n;
    double m_d;
};

class Shell : public Node
{
public:
    Shell(NodePtr n, double t, ShellSide side) : m_n(std::move(n)), m_t(std::fabs(t)), m_side(side) {}
    double eval(V3 const& p) const override
    {
        double d = m_n->eval(p);
        switch (m_side) {
        case ShellSide::Inward: return std::fmax(d, -(d + m_t));
        case ShellSide::Centered: return std::fabs(d) - 0.5 * m_t;
        default: return std::fmax(-d, d - m_t);
        }
    }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        double d = m_n->evalTag(p, tag);
        double r;
        int inner;
        switch (m_side) {
        case ShellSide::Inward:
            r = std::fmax(d, -(d + m_t));
            inner = d < -(d + m_t);
            break;
        case ShellSide::Centered:
            r = std::fabs(d) - 0.5 * m_t;
            inner = d < 0;
            break;
        default:
            r = std::fmax(-d, d - m_t);
            inner = -d > d - m_t;
            break;
        }
        tag.addSide(inner);
        return r;
    }
    Box3 bounds() const override
    {
        switch (m_side) {
        case ShellSide::Inward: return m_n->bounds();
        case ShellSide::Centered: return m_n->bounds().grown(0.5 * m_t);
        default: return m_n->bounds().grown(m_t);
        }
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string t = cg.param(m_t);
        std::string expr;
        switch (m_side) {
        case ShellSide::Inward: expr = "max(d, -(d + " + t + "))"; break;
        case ShellSide::Centered: expr = "abs(d) - 0.5 * " + t; break;
        default: expr = "max(-d, d - " + t + ")"; break;
        }
        cg.define("float " + name + "(vec3 p) { float d = " + f + "(p); return " + expr + "; }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "shell"; }

private:
    NodePtr m_n;
    double m_t;
    ShellSide m_side;
};

class Translate : public Node
{
public:
    Translate(NodePtr n, V3 v) : m_n(std::move(n)), m_v(v) {}
    double eval(V3 const& p) const override { return m_n->eval(p - m_v); }
    double evalTag(V3 const& p, Tag& tag) const override { return m_n->evalTag(p - m_v, tag); }
    Box3 bounds() const override
    {
        return transformBox(m_n->bounds(), [this](V3 const& c) { return c + m_v; });
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        cg.define("float " + name + "(vec3 p) { return " + f + "(p - " + cg.vec(m_v) + "); }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "translation"; }

private:
    NodePtr m_n;
    V3 m_v;
};

class Rotate : public Node
{
public:
    Rotate(NodePtr n, V3 c, V3 axis, double angle) : m_n(std::move(n)), m_c(c)
    {
        m_r = M3::rotation(normalize(axis), angle);
        m_rt = m_r.transposed();
    }
    double eval(V3 const& p) const override { return m_n->eval(m_rt * (p - m_c) + m_c); }
    double evalTag(V3 const& p, Tag& tag) const override { return m_n->evalTag(m_rt * (p - m_c) + m_c, tag); }
    Box3 bounds() const override
    {
        return transformBox(m_n->bounds(), [this](V3 const& c) { return m_r * (c - m_c) + m_c; });
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string c = cg.vec(m_c);
        cg.define("float " + name + "(vec3 p) { return " + f + "(" + cg.mat(m_rt) + " * (p - " + c + ") + " + c +
                  "); }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "rotation"; }

private:
    NodePtr m_n;
    V3 m_c;
    M3 m_r, m_rt;
};

class Scale : public Node
{
public:
    Scale(NodePtr n, V3 c, double s) : m_n(std::move(n)), m_c(c), m_s(std::fabs(s) < 1e-12 ? 1e-12 : std::fabs(s)) {}
    double eval(V3 const& p) const override { return m_n->eval((p - m_c) / m_s + m_c) * m_s; }
    double evalTag(V3 const& p, Tag& tag) const override { return m_n->evalTag((p - m_c) / m_s + m_c, tag) * m_s; }
    Box3 bounds() const override
    {
        return transformBox(m_n->bounds(), [this](V3 const& c) { return (c - m_c) * m_s + m_c; });
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string c = cg.vec(m_c), s = cg.param(m_s);
        cg.define("float " + name + "(vec3 p) { return " + f + "((p - " + c + ") / " + s + " + " + c + ") * " + s +
                  "; }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "scaling"; }

private:
    NodePtr m_n;
    V3 m_c;
    double m_s;
};

class MirrorCopy : public Node
{
public:
    MirrorCopy(NodePtr n, V3 c, V3 normal) : m_n(std::move(n)), m_c(c), m_normal(normalize(normal)) {}
    V3 reflect(V3 const& p) const { return p - m_normal * (2 * dot(p - m_c, m_normal)); }
    double eval(V3 const& p) const override { return std::fmin(m_n->eval(p), m_n->eval(reflect(p))); }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        Tag t;
        double a = m_n->evalTag(p, tag), b = m_n->evalTag(reflect(p), t);
        if (b < a) {
            tag = t;
            tag.addCopy(1);
            return b;
        }
        tag.addCopy(0);
        return a;
    }
    Box3 bounds() const override
    {
        Box3 b = m_n->bounds();
        b.add(transformBox(b, [this](V3 const& c) { return reflect(c); }));
        return b;
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string c = cg.vec(m_c), n = cg.vec(m_normal);
        cg.define("float " + name + "(vec3 p) { vec3 n = " + n + "; return min(" + f + "(p), " + f +
                  "(p - n * (2.0 * dot(p - " + c + ", n)))); }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "mirror copy"; }
    bool cullable() const override { return true; }

private:
    NodePtr m_n;
    V3 m_c, m_normal;
};

class LinearArray : public Node
{
public:
    LinearArray(NodePtr n, int count, V3 step) : m_n(std::move(n)), m_count(std::max(count, 1)), m_step(step)
    {
        if (length(m_step) < 1e-12) {
            m_step = V3(1e-9, 0, 0);
        }
        Box3 b = m_n->bounds();
        m_center = b.isInfinite() || b.isEmpty() ? V3() : b.center();
    }
    double eval(V3 const& p) const override
    {
        double t = dot(p - m_center, m_step) / dot(m_step, m_step);
        double i0 = std::clamp(std::round(t), 0.0, double(m_count - 1));
        double i1 = std::clamp(t > i0 ? i0 + 1 : i0 - 1, 0.0, double(m_count - 1));
        return std::fmin(m_n->eval(p - m_step * i0), m_n->eval(p - m_step * i1));
    }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        double t = dot(p - m_center, m_step) / dot(m_step, m_step);
        double i0 = std::clamp(std::round(t), 0.0, double(m_count - 1));
        double i1 = std::clamp(t > i0 ? i0 + 1 : i0 - 1, 0.0, double(m_count - 1));
        Tag t1;
        double a = m_n->evalTag(p - m_step * i0, tag), b = m_n->evalTag(p - m_step * i1, t1);
        if (b < a) {
            tag = t1;
            tag.addCopy(int(i1));
            return b;
        }
        tag.addCopy(int(i0));
        return a;
    }
    Box3 bounds() const override
    {
        Box3 b = m_n->bounds();
        b.add(transformBox(b, [this](V3 const& c) { return c + m_step * double(m_count - 1); }));
        return b;
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string s = cg.vec(m_step), c = cg.vec(m_center), last = cg.param(m_count - 1);
        cg.define("float " + name + "(vec3 p) { vec3 s = " + s + "; float t = dot(p - " + c +
                  ", s) / dot(s, s); float i0 = clamp(floor(t + 0.5), 0.0, " + last +
                  "); float i1 = clamp(t > i0 ? i0 + 1.0 : i0 - 1.0, 0.0, " + last + "); return min(" + f +
                  "(p - s * i0), " + f + "(p - s * i1)); }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "linear array"; }
    bool cullable() const override { return true; }

private:
    NodePtr m_n;
    int m_count;
    V3 m_step, m_center;
};

class PolarArray : public Node
{
public:
    PolarArray(NodePtr n, int count, V3 c, V3 axis) : m_n(std::move(n)), m_count(std::max(count, 1)), m_c(c)
    {
        m_a = normalize(axis);
        basis(m_a, m_u, m_w);
        Box3 b = m_n->bounds();
        m_angle0 = 0;
        if (!b.isInfinite() && !b.isEmpty()) {
            V3 q = b.center() - m_c;
            if (std::fabs(dot(q, m_u)) + std::fabs(dot(q, m_w)) > 1e-12) {
                m_angle0 = std::atan2(dot(q, m_w), dot(q, m_u));
            }
        }
    }
    double eval(V3 const& p) const override
    {
        V3 q = p - m_c;
        double sector = twoPi / m_count;
        double a = std::atan2(dot(q, m_w), dot(q, m_u)) - m_angle0;
        double i0 = std::floor(a / sector);
        double d = 1e30;
        for (int j = 0; j < 2; ++j) {
            d = std::fmin(d, m_n->eval(m_c + rotateAround(q, m_a, -(i0 + j) * sector)));
        }
        return d;
    }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        V3 q = p - m_c;
        double sector = twoPi / m_count;
        double a = std::atan2(dot(q, m_w), dot(q, m_u)) - m_angle0;
        double i0 = std::floor(a / sector);
        double d = 1e30;
        for (int j = 0; j < 2; ++j) {
            Tag t;
            double e = m_n->evalTag(m_c + rotateAround(q, m_a, -(i0 + j) * sector), t);
            if (e < d) {
                d = e;
                tag = t;
                int copy = static_cast<int>(std::fmod(std::fmod(i0 + j, m_count) + m_count, m_count));
                tag.addCopy(copy);
            }
        }
        return d;
    }
    Box3 bounds() const override
    {
        Box3 b = m_n->bounds();
        if (b.isInfinite() || b.isEmpty()) {
            return b;
        }
        double hmin = 1e300, hmax = -1e300, rho = 0;
        for (V3 const& corner : b.corners()) {
            V3 q = corner - m_c;
            double h = dot(q, m_a);
            hmin = std::fmin(hmin, h);
            hmax = std::fmax(hmax, h);
            rho = std::fmax(rho, length(q - m_a * h));
        }
        Box3 r;
        r.add(m_c + m_a * hmin);
        r.add(m_c + m_a * hmax);
        return Box3{r.lo - V3(rho * std::sqrt(1 - m_a.x * m_a.x), rho * std::sqrt(1 - m_a.y * m_a.y),
                              rho * std::sqrt(1 - m_a.z * m_a.z)),
                    r.hi + V3(rho * std::sqrt(1 - m_a.x * m_a.x), rho * std::sqrt(1 - m_a.y * m_a.y),
                              rho * std::sqrt(1 - m_a.z * m_a.z))};
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string c = cg.vec(m_c), a = cg.vec(m_a), u = cg.vec(m_u), w = cg.vec(m_w);
        std::string sector = cg.param(twoPi / m_count), a0 = cg.param(m_angle0);
        cg.define("float " + name + "(vec3 p) { vec3 q = p - " + c + "; vec3 a = " + a + "; float sec = " + sector +
                  "; float i0 = floor((atan(dot(q, " + w + "), dot(q, " + u + ")) - " + a0 +
                  ") / sec); float d = 1e30; for (int j = 0; j < 2; ++j) { float ang = (i0 + float(j)) * sec; "
                  "float co = cos(ang), si = sin(ang); vec3 r = q * co - cross(a, q) * si + a * (dot(a, q) * (1.0 - co)); "
                  "d = min(d, " + f + "(" + c + " + r)); } return d; }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "polar array"; }
    bool cullable() const override { return true; }

private:
    NodePtr m_n;
    int m_count;
    V3 m_c, m_a, m_u, m_w;
    double m_angle0;
};

class Twist : public Node
{
public:
    Twist(NodePtr n, V3 c, V3 axis, double radiansPerUnit) : m_n(std::move(n)), m_c(c), m_a(normalize(axis)), m_rate(radiansPerUnit)
    {
        // the twist stretches distances by up to sqrt(1 + (rate r)^2) at radius r: scale them back
        Box3 b = m_n->bounds();
        double r = 0;
        if (!b.isInfinite() && !b.isEmpty()) {
            for (V3 const& corner : b.corners()) {
                V3 q = corner - m_c;
                r = std::fmax(r, length(q - m_a * dot(q, m_a)));
            }
        }
        m_scale = 1.0 / std::sqrt(1.0 + m_rate * m_rate * r * r);
    }
    double eval(V3 const& p) const override
    {
        V3 q = p - m_c;
        return m_n->eval(m_c + rotateAround(q, m_a, -m_rate * dot(q, m_a))) * m_scale;
    }
    double evalTag(V3 const& p, Tag& tag) const override
    {
        V3 q = p - m_c;
        return m_n->evalTag(m_c + rotateAround(q, m_a, -m_rate * dot(q, m_a)), tag) * m_scale;
    }
    Box3 bounds() const override
    {
        // the child, swept around the axis over the angles of its height range
        Box3 b = m_n->bounds();
        if (b.isInfinite() || b.isEmpty()) {
            return b;
        }
        double hmin = 1e300, hmax = -1e300;
        for (V3 const& corner : b.corners()) {
            double h = dot(corner - m_c, m_a);
            hmin = std::fmin(hmin, h);
            hmax = std::fmax(hmax, h);
        }
        Box3 r;
        for (int i = 0; i <= 16; ++i) {
            double h = hmin + (hmax - hmin) * i / 16.0;
            for (V3 const& corner : b.corners()) {
                V3 q = corner - m_c;
                r.add(m_c + rotateAround(q, m_a, m_rate * h));
            }
        }
        return r.grown(0.02 * length(r.size()));
    }
    void glsl(Codegen& cg, std::string const& name) const override
    {
        std::string f = cg.function(m_n);
        std::string c = cg.vec(m_c), a = cg.vec(m_a);
        cg.define("float " + name + "(vec3 p) { vec3 q = p - " + c + "; vec3 a = " + a + "; float ang = -" +
                  cg.param(m_rate) + " * dot(q, a); float co = cos(ang), si = sin(ang); vec3 r = q * co + cross(a, q) * si"
                  " + a * (dot(a, q) * (1.0 - co)); return " + f + "(" + c + " + r) * " + cg.param(m_scale) + "; }\n");
    }
    std::vector<NodePtr> children() const override { return {m_n}; }
    std::string describe() const override { return "twist"; }
    bool cullable() const override { return true; }

private:
    NodePtr m_n;
    V3 m_c, m_a;
    double m_rate, m_scale;
};

} // namespace

// ---------------------------------------------------------------------------------------------------------

M3 M3::rotation(V3 a, double angle)
{
    a = normalize(a);
    double c = std::cos(angle), s = std::sin(angle), t = 1 - c;
    M3 r;
    r.m[0][0] = t * a.x * a.x + c;
    r.m[0][1] = t * a.x * a.y - s * a.z;
    r.m[0][2] = t * a.x * a.z + s * a.y;
    r.m[1][0] = t * a.x * a.y + s * a.z;
    r.m[1][1] = t * a.y * a.y + c;
    r.m[1][2] = t * a.y * a.z - s * a.x;
    r.m[2][0] = t * a.x * a.z - s * a.y;
    r.m[2][1] = t * a.y * a.z + s * a.x;
    r.m[2][2] = t * a.z * a.z + c;
    return r;
}

M3 M3::transposed() const
{
    M3 r;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = m[j][i];
        }
    }
    return r;
}

std::string Codegen::function(NodePtr const& node)
{
    auto it = m_functions.find(node.get());
    if (it != m_functions.end()) {
        return it->second;
    }
    std::string base = "n" + std::to_string(m_functions.size());
    std::string name = base + "$S";
    m_functions[node.get()] = name; // children get their own names first, but this one is taken
    Box3 b = node->bounds();
    if (node->cullable() && !b.isInfinite() && !b.isEmpty()) {
        // far from its box, the distance to the box is a cheap lower bound
        std::string inner = base + "c$S";
        node->glsl(*this, inner);
        double margin = 0.08 * length(b.size()) + 1e-9;
        define("float " + name + "(vec3 p) { float b = length(max(max(" + vec(b.lo) + " - p, p - " + vec(b.hi) +
               "), 0.0)); return !sdfExact && b > " + param(margin) + " ? b : " + inner + "(p); }\n");
    }
    else {
        node->glsl(*this, name);
    }
    return name;
}

std::string Codegen::param(double value)
{
    size_t i = m_params.size();
    m_params.push_back(static_cast<float>(value));
    return std::string(paramArray) + "[" + std::to_string(i / 4) + "]." + "xyzw"[i % 4];
}

std::string Codegen::vec(V3 const& v)
{
    return "vec3(" + param(v.x) + ", " + param(v.y) + ", " + param(v.z) + ")";
}

std::string Codegen::mat(M3 const& m)
{
    std::string s = "mat3(";
    for (int col = 0; col < 3; ++col) {
        for (int row = 0; row < 3; ++row) {
            s += param(m.m[row][col]);
            s += (col == 2 && row == 2) ? ")" : ", ";
        }
    }
    return s;
}

std::string Codegen::grid(GridPtr const& grid)
{
    for (size_t i = 0; i < m_grids.size(); ++i) {
        if (m_grids[i] == grid) {
            return "u_grid" + std::to_string(i);
        }
    }
    m_grids.push_back(grid);
    return "u_grid" + std::to_string(m_grids.size() - 1);
}

V3 normal(Node const& node, V3 const& p, double e)
{
    V3 g(node.eval(p + V3(e, 0, 0)) - node.eval(p - V3(e, 0, 0)), node.eval(p + V3(0, e, 0)) - node.eval(p - V3(0, e, 0)),
         node.eval(p + V3(0, 0, e)) - node.eval(p - V3(0, 0, e)));
    return normalize(g);
}

namespace
{
void collect(NodePtr const& node, std::set<Node const*>& seen, std::vector<GridPtr>* grids)
{
    if (!seen.insert(node.get()).second) {
        return;
    }
    if (grids) {
        if (auto g = dynamic_cast<GridNode const*>(node.get())) {
            grids->push_back(g->grid());
        }
    }
    for (auto const& c : node->children()) {
        collect(c, seen, grids);
    }
}
} // namespace

int nodeCount(NodePtr const& node)
{
    std::set<Node const*> seen;
    collect(node, seen, nullptr);
    return static_cast<int>(seen.size());
}

std::vector<GridPtr> gridsOf(NodePtr const& node)
{
    std::set<Node const*> seen;
    std::vector<GridPtr> grids;
    collect(node, seen, &grids);
    return grids;
}

NodePtr sphere(V3 center, double radius) { return std::make_shared<Sphere>(center, std::fabs(radius)); }
NodePtr box(V3 center, V3 size, double rounding) { return std::make_shared<BoxNode>(center, size, rounding); }
NodePtr cylinder(V3 a, V3 b, double radius) { return std::make_shared<Cylinder>(a, b, std::fabs(radius), false); }
NodePtr capsule(V3 a, V3 b, double radius) { return std::make_shared<Cylinder>(a, b, std::fabs(radius), true); }
NodePtr cone(V3 a, V3 b, double ra, double rb) { return std::make_shared<Cone>(a, b, ra, rb); }
NodePtr torus(V3 c, V3 axis, double R, double r) { return std::make_shared<Torus>(c, axis, R, std::fabs(r)); }
NodePtr halfSpace(V3 point, V3 normal) { return std::make_shared<HalfSpace>(point, normal); }
NodePtr lattice(Tpms type, double cell, double thickness, bool sheet, V3 origin)
{
    return std::make_shared<Lattice>(type, cell, thickness, sheet, origin);
}
NodePtr gridNode(GridPtr grid, std::shared_ptr<void const> source)
{
    return std::make_shared<GridNode>(std::move(grid), std::move(source));
}

NodePtr unite(std::vector<NodePtr> nodes, double k)
{
    if (nodes.size() == 1) {
        return nodes[0];
    }
    return std::make_shared<Boolean>(Op::Union, std::move(nodes), k);
}
NodePtr intersect(std::vector<NodePtr> nodes, double k)
{
    if (nodes.size() == 1) {
        return nodes[0];
    }
    return std::make_shared<Boolean>(Op::Intersection, std::move(nodes), k);
}
NodePtr subtract(NodePtr from, std::vector<NodePtr> tools, double k)
{
    if (tools.empty()) {
        return from;
    }
    tools.insert(tools.begin(), std::move(from));
    return std::make_shared<Boolean>(Op::Difference, std::move(tools), k);
}
NodePtr offset(NodePtr node, double d) { return std::make_shared<Offset>(std::move(node), d); }
NodePtr shell(NodePtr node, double t, ShellSide side) { return std::make_shared<Shell>(std::move(node), t, side); }
NodePtr translate(NodePtr node, V3 v) { return std::make_shared<Translate>(std::move(node), v); }
NodePtr rotate(NodePtr node, V3 c, V3 axis, double angle) { return std::make_shared<Rotate>(std::move(node), c, axis, angle); }
NodePtr scale(NodePtr node, V3 c, double s) { return std::make_shared<Scale>(std::move(node), c, s); }
NodePtr mirrorCopy(NodePtr node, V3 p, V3 n) { return std::make_shared<MirrorCopy>(std::move(node), p, n); }
NodePtr linearArray(NodePtr node, int count, V3 step) { return std::make_shared<LinearArray>(std::move(node), count, step); }
NodePtr polarArray(NodePtr node, int count, V3 c, V3 axis)
{
    return std::make_shared<PolarArray>(std::move(node), count, c, axis);
}
NodePtr twist(NodePtr node, V3 c, V3 axis, double degreesPerUnit)
{
    return std::make_shared<Twist>(std::move(node), c, axis, degreesPerUnit * twoPi / 360.0);
}

double smoothMin(double a, double b, double k)
{
    if (k <= 0) {
        return std::fmin(a, b);
    }
    double h = std::fmax(k - std::fabs(a - b), 0.0) / k;
    return std::fmin(a, b) - h * h * k * 0.25;
}

double smoothMax(double a, double b, double k)
{
    return -smoothMin(-a, -b, k);
}

std::string glslPrelude()
{
    return R"GLSL(
// true: no culling, the exact distance everywhere (e.g. to draw iso-lines of the distance field)
bool sdfExact = false;
float smin(float a, float b, float k) { if (k <= 0.0) return min(a, b); float h = max(k - abs(a - b), 0.0) / k; return min(a, b) - h * h * k * 0.25; }
float smax(float a, float b, float k) { return -smin(-a, -b, k); }
float sdBox(vec3 p, vec3 b, float r) { vec3 q = abs(p) - b + r; return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - r; }
float sdCylinder(vec3 p, vec3 a, vec3 b, float r)
{
    vec3 ba = b - a, pa = p - a;
    float baba = dot(ba, ba), paba = dot(pa, ba);
    float x = length(pa * baba - ba * paba) - r * baba;
    float y = abs(paba - baba * 0.5) - baba * 0.5;
    float x2 = x * x, y2 = y * y * baba;
    float d = (max(x, y) < 0.0) ? -min(x2, y2) : ((x > 0.0 ? x2 : 0.0) + (y > 0.0 ? y2 : 0.0));
    return sign(d) * sqrt(abs(d)) / baba;
}
float sdCapsule(vec3 p, vec3 a, vec3 b, float r)
{
    vec3 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h) - r;
}
float sdCone(vec3 p, vec3 a, vec3 b, float ra, float rb)
{
    float rba = rb - ra;
    float baba = dot(b - a, b - a);
    float papa = dot(p - a, p - a);
    float paba = dot(p - a, b - a) / baba;
    float x = sqrt(max(papa - paba * paba * baba, 0.0));
    float cax = max(0.0, x - ((paba < 0.5) ? ra : rb));
    float cay = abs(paba - 0.5) - 0.5;
    float k = rba * rba + baba;
    float f = clamp((rba * (x - ra) + paba * baba) / k, 0.0, 1.0);
    float cbx = x - ra - f * rba;
    float cby = paba - f;
    float s = (cbx < 0.0 && cay < 0.0) ? -1.0 : 1.0;
    return s * sqrt(min(cax * cax + cay * cay * baba, cbx * cbx + cby * cby * baba));
}
float sdLattice(vec3 p, int type, float cell, float t, bool sheet)
{
    float k = 6.28318530718 / cell;
    vec3 q = p * k;
    vec3 s = sin(q), c = cos(q);
    float g;
    vec3 gr;
    if (type == 0) {
        g = s.x * c.y + s.y * c.z + s.z * c.x;
        gr = vec3(c.x * c.y - s.z * s.x, c.y * c.z - s.x * s.y, c.z * c.x - s.y * s.z);
    } else if (type == 1) {
        g = c.x + c.y + c.z;
        gr = -s;
    } else {
        g = s.x * s.y * s.z + s.x * c.y * c.z + c.x * s.y * c.z + c.x * c.y * s.z;
        gr = vec3(c.x * s.y * s.z + c.x * c.y * c.z - s.x * s.y * c.z - s.x * c.y * s.z,
                  s.x * c.y * s.z - s.x * s.y * c.z + c.x * c.y * c.z - c.x * s.y * s.z,
                  s.x * s.y * c.z - s.x * c.y * s.z - c.x * s.y * s.z + c.x * c.y * c.z);
    }
    float d = g / (k * max(length(gr), 0.7));
    return 0.75 * (sheet ? abs(d) - 0.5 * t : d - 0.5 * t);
}
// outside the grid: lower bounds (the distance is 1-Lipschitz, and the surface is inside the solid box)
float sdGrid(sampler3D tex, vec3 p, vec3 lo, vec3 hi, vec3 a, vec3 b, vec3 slo, vec3 shi)
{
    vec3 q = clamp(p, lo, hi);
    float o = length(p - q), s = gridSample(tex, q * a + b);
    if (o > 0.0 && sdfExact) return sqrt(s * s + o * o); // between the bounds s - o and s + o, smooth
    return o > 0.0 ? max(s - o, length(max(max(slo - p, p - shi), 0.0))) : s;
}
float sdGrid_s(sampler3D tex, vec3 p, vec3 lo, vec3 hi, vec3 a, vec3 b, vec3 slo, vec3 shi)
{
    vec3 q = clamp(p, lo, hi);
    float o = length(p - q), s = gridSampleSmooth(tex, q * a + b);
    if (o > 0.0 && sdfExact) return sqrt(s * s + o * o); // between the bounds s - o and s + o, smooth
    return o > 0.0 ? max(s - o, length(max(max(slo - p, p - shi), 0.0))) : s;
}
)GLSL";
}

void parallelFor(int n, std::function<void(int, int)> const& fn)
{
    if (n <= 0) {
        return;
    }
    int threads = static_cast<int>(std::min(32u, std::max(1u, std::thread::hardware_concurrency())));
    if (threads == 1 || n == 1) {
        fn(0, n);
        return;
    }
    int chunk = std::max(1, n / (threads * 8));
    std::atomic<int> next{0};
    auto worker = [&]() {
        for (;;) {
            int begin = next.fetch_add(chunk);
            if (begin >= n) {
                return;
            }
            fn(begin, std::min(n, begin + chunk));
        }
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < threads; ++i) {
        pool.emplace_back(worker);
    }
    worker();
    for (auto& t : pool) {
        t.join();
    }
}

} // namespace sdf

#include "sdf/SdfGrid.h"

#include <BRepBndLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <StdPrs_ToolTriangulatedShape.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <numeric>
#include <stdexcept>

namespace sdf
{

Box3 TriangleMesh::bounds() const
{
    Box3 b;
    for (auto const& v : vertices) {
        b.add(v);
    }
    return b;
}

// ---------------------------------------------------------------------------------------------------------
// Grid

Grid::Grid(int nx, int ny, int nz, V3 origin, double spacing)
    : m_n{std::max(nx, 2), std::max(ny, 2), std::max(nz, 2)}
    , m_origin(origin)
    , m_h(spacing)
    , m_values(size_t(std::max(nx, 2)) * std::max(ny, 2) * std::max(nz, 2), 0.0f)
{
}

Box3 Grid::box() const
{
    Box3 b;
    b.lo = m_origin;
    b.hi = m_origin + V3((m_n[0] - 1) * m_h, (m_n[1] - 1) * m_h, (m_n[2] - 1) * m_h);
    return b;
}

double Grid::eval(V3 const& p) const
{
    Box3 b = box();
    V3 q = vmin(vmax(p, b.lo), b.hi);
    double outside = length(p - q);
    double f[3] = {(q.x - m_origin.x) / m_h, (q.y - m_origin.y) / m_h, (q.z - m_origin.z) / m_h};
    int c[3];
    double t[3];
    for (int a = 0; a < 3; ++a) {
        c[a] = std::clamp(static_cast<int>(f[a]), 0, m_n[a] - 2);
        t[a] = std::clamp(f[a] - c[a], 0.0, 1.0);
    }
    auto v = [&](int di, int dj, int dk) { return double(at(c[0] + di, c[1] + dj, c[2] + dk)); };
    auto lerp = [](double a, double b, double s) { return a + (b - a) * s; };
    double x00 = lerp(v(0, 0, 0), v(1, 0, 0), t[0]);
    double x10 = lerp(v(0, 1, 0), v(1, 1, 0), t[0]);
    double x01 = lerp(v(0, 0, 1), v(1, 0, 1), t[0]);
    double x11 = lerp(v(0, 1, 1), v(1, 1, 1), t[0]);
    double s = lerp(lerp(x00, x10, t[1]), lerp(x01, x11, t[1]), t[2]);
    if (outside <= 0) {
        return s;
    }
    // outside the grid: two lower bounds (sample + outside would overestimate, and rays would step into the
    // solid): the distance is 1-Lipschitz, and the surface is inside the solid box
    double toSolid = m_solid.isEmpty() ? 0.0 : length(vmax(vmax(m_solid.lo - p, p - m_solid.hi), V3()));
    return std::max(s - outside, toSolid);
}

// ---------------------------------------------------------------------------------------------------------
// a bounding volume hierarchy over triangles: nearest distance and fast generalized winding number

namespace
{

constexpr double fourPi = 12.5663706143591729539;

double dist2(V3 const& a, V3 const& b)
{
    V3 d = a - b;
    return dot(d, d);
}

// Ericson, Real-Time Collision Detection, 5.1.5
double pointTriangleDist2(V3 const& p, V3 const& a, V3 const& b, V3 const& c)
{
    V3 ab = b - a, ac = c - a, ap = p - a;
    double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) {
        return dot(ap, ap);
    }
    V3 bp = p - b;
    double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) {
        return dot(bp, bp);
    }
    double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        double v = d1 / (d1 - d3);
        return dist2(p, a + ab * v);
    }
    V3 cp = p - c;
    double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) {
        return dot(cp, cp);
    }
    double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        double w = d2 / (d2 - d6);
        return dist2(p, a + ac * w);
    }
    double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return dist2(p, b + (c - b) * w);
    }
    double denom = 1.0 / (va + vb + vc);
    double v = vb * denom, w = vc * denom;
    return dist2(p, a + ab * v + ac * w);
}

// the signed solid angle of a triangle seen from the origin (van Oosterom and Strackee)
double solidAngle(V3 const& a, V3 const& b, V3 const& c)
{
    double la = length(a), lb = length(b), lc = length(c);
    double det = dot(a, cross(b, c));
    double den = la * lb * lc + dot(a, b) * lc + dot(b, c) * la + dot(c, a) * lb;
    return 2.0 * std::atan2(det, den);
}

struct Tri
{
    V3 a, b, c;
};

class Bvh
{
public:
    explicit Bvh(std::vector<Tri> tris) : m_tris(std::move(tris))
    {
        m_order.resize(m_tris.size());
        std::iota(m_order.begin(), m_order.end(), 0);
        m_nodes.reserve(2 * m_tris.size() / 4 + 2);
        build(0, static_cast<int>(m_tris.size()));
    }

    /// min(best2, the squared distance from p to the nearest triangle); index: that triangle, if nearer
    double nearest2(V3 const& p, double best2, int* index = nullptr) const
    {
        int stack[96];
        int sp = 0;
        stack[sp++] = 0;
        while (sp > 0) {
            Node const& n = m_nodes[stack[--sp]];
            if (boxDist2(p, n) >= best2) {
                continue;
            }
            if (n.count > 0) {
                for (int i = n.first; i < n.first + n.count; ++i) {
                    Tri const& t = m_tris[m_order[i]];
                    double d2 = pointTriangleDist2(p, t.a, t.b, t.c);
                    if (d2 < best2) {
                        best2 = d2;
                        if (index) {
                            *index = m_order[i];
                        }
                    }
                }
                continue;
            }
            double dl = boxDist2(p, m_nodes[n.left]), dr = boxDist2(p, m_nodes[n.right]);
            int nearChild = dl <= dr ? n.left : n.right, farChild = dl <= dr ? n.right : n.left;
            if (std::max(dl, dr) < best2 && sp < 95) {
                stack[sp++] = farChild;
            }
            if (std::min(dl, dr) < best2 && sp < 95) {
                stack[sp++] = nearChild;
            }
        }
        return best2;
    }

    /// The generalized winding number of the triangles at p (1 inside a closed, outward oriented surface,
    /// 0 outside); far clusters are approximated by dipoles (Barill et al., Fast Winding Numbers, 2018).
    double winding(V3 const& p) const
    {
        constexpr double beta = 2.0;
        double w = 0;
        int stack[96];
        int sp = 0;
        stack[sp++] = 0;
        while (sp > 0) {
            Node const& n = m_nodes[stack[--sp]];
            V3 d = n.centroid - p;
            double r = length(d);
            if (r > beta * n.radius) {
                w += dot(d, n.areaNormal) / (fourPi * r * r * r);
                continue;
            }
            if (n.count > 0) {
                for (int i = n.first; i < n.first + n.count; ++i) {
                    Tri const& t = m_tris[m_order[i]];
                    w += solidAngle(t.a - p, t.b - p, t.c - p) / fourPi;
                }
                continue;
            }
            if (sp < 94) {
                stack[sp++] = n.left;
                stack[sp++] = n.right;
            }
        }
        return w;
    }

private:
    struct Node
    {
        V3 lo, hi;
        int left = -1, right = -1;
        int first = 0, count = 0;
        V3 areaNormal, centroid;
        double radius = 0;
    };

    static double boxDist2(V3 const& p, Node const& n)
    {
        V3 d = vmax(vmax(n.lo - p, p - n.hi), V3());
        return dot(d, d);
    }

    int build(int first, int count)
    {
        int index = static_cast<int>(m_nodes.size());
        m_nodes.emplace_back();
        Box3 bounds, centroids;
        V3 areaNormal, weighted;
        double area = 0;
        for (int i = first; i < first + count; ++i) {
            Tri const& t = m_tris[m_order[i]];
            bounds.add(t.a);
            bounds.add(t.b);
            bounds.add(t.c);
            V3 c = (t.a + t.b + t.c) / 3.0;
            centroids.add(c);
            V3 n = cross(t.b - t.a, t.c - t.a) * 0.5;
            double a = length(n);
            areaNormal += n;
            weighted += c * a;
            area += a;
        }
        Node node;
        node.lo = bounds.lo;
        node.hi = bounds.hi;
        node.areaNormal = areaNormal;
        node.centroid = area > 0 ? weighted / area : bounds.center();
        for (V3 const& corner : bounds.corners()) {
            node.radius = std::max(node.radius, length(corner - node.centroid));
        }
        if (count <= 4) {
            node.first = first;
            node.count = count;
            m_nodes[index] = node;
            return index;
        }
        V3 ext = centroids.size();
        int axis = ext.x >= ext.y && ext.x >= ext.z ? 0 : (ext.y >= ext.z ? 1 : 2);
        int mid = first + count / 2;
        std::nth_element(m_order.begin() + first, m_order.begin() + mid, m_order.begin() + first + count,
                         [&](int a, int b) {
                             Tri const& ta = m_tris[a];
                             Tri const& tb = m_tris[b];
                             return (ta.a[axis] + ta.b[axis] + ta.c[axis]) < (tb.a[axis] + tb.b[axis] + tb.c[axis]);
                         });
        node.left = build(first, mid - first);
        node.right = build(mid, first + count - mid);
        m_nodes[index] = node;
        return index;
    }

    std::vector<Tri> m_tris;
    std::vector<int> m_order;
    std::vector<Node> m_nodes;
};

} // namespace

struct FaceLocator
{
    explicit FaceLocator(std::vector<Tri> tris) : bvh(std::move(tris)) {}
    Bvh bvh;
    std::vector<int> faceIds;
    std::vector<TopoDS_Shape> faces;
};

std::vector<TopoDS_Shape> const& Grid::sourceFaces() const
{
    static std::vector<TopoDS_Shape> const none;
    return m_faces ? m_faces->faces : none;
}

int Grid::nearestFace(V3 const& p) const
{
    if (!m_faces) {
        return -1;
    }
    int index = -1;
    m_faces->bvh.nearest2(p, 1e300, &index);
    return index >= 0 && index < int(m_faces->faceIds.size()) ? m_faces->faceIds[index] : -1;
}

GridPtr gridFromMesh(TriangleMesh const& mesh, int resolution, double thickness)
{
    return gridFromMesh(mesh, resolution, thickness, thickness > 0 ? SurfaceMode::Wall : SurfaceMode::Solid);
}

GridPtr gridFromMesh(TriangleMesh const& mesh, int resolution, double thickness, SurfaceMode mode)
{
    if (mode == SurfaceMode::Auto) {
        mode = thickness > 0 ? SurfaceMode::Wall : SurfaceMode::Solid;
    }
    if (mesh.empty()) {
        throw std::runtime_error("there are no triangles to convert (the shape has no faces)");
    }
    thickness = std::max(thickness, 0.0);
    Box3 b = mesh.bounds();
    V3 ext = b.size();
    double longest = std::max(ext.x, std::max(ext.y, ext.z));
    if (!(longest > 0)) {
        throw std::runtime_error("the mesh is degenerate");
    }
    resolution = std::clamp(resolution, 8, 1024);
    double h = longest / resolution;
    if (mode == SurfaceMode::Wall && !(thickness > 0)) {
        thickness = std::max(0.01 * longest, 2.5 * h);
    }
    if (mode != SurfaceMode::Wall) {
        thickness = 0;
    }
    // the side of a surface reaches beyond it: a larger box
    // outside its box a grid only bounds the distance from below: a margin keeps it accurate near the shape
    double extra = mode == SurfaceMode::Side ? 0.35 * longest : 0.08 * longest;
    int n[3];
    V3 origin;
    for (;;) {
        double margin = 3 * h + thickness + extra;
        origin = b.lo - V3(margin, margin, margin);
        for (int a = 0; a < 3; ++a) {
            n[a] = static_cast<int>(std::ceil((ext[a] + 2 * margin) / h)) + 1;
        }
        if (double(n[0]) * n[1] * n[2] <= 48e6) {
            break;
        }
        h *= 1.08; // keep the grid below ~200 MB
    }

    auto grid = std::make_shared<Grid>(n[0], n[1], n[2], origin, h);
    grid->setSolidBounds(mode == SurfaceMode::Side ? grid->box() : thickness > 0 ? b.grown(0.5 * thickness) : b);

    std::vector<Tri> tris;
    tris.reserve(mesh.triangles.size());
    for (auto const& t : mesh.triangles) {
        tris.push_back({mesh.vertices[t[0]], mesh.vertices[t[1]], mesh.vertices[t[2]]});
    }
    auto locator = std::make_shared<FaceLocator>(std::move(tris));
    Bvh const& bvh = locator->bvh;
    if (mesh.faceIds.size() == mesh.triangles.size() && !mesh.faces.empty()) {
        // the grid remembers the faces: SDF faces can name the BRep faces they come from
        locator->faceIds = mesh.faceIds;
        locator->faces = mesh.faces;
        grid->setFaceLocator(locator);
    }

    auto& values = grid->values();
    int nx = n[0], ny = n[1], nz = n[2];
    auto point = [&](size_t idx) {
        int i = static_cast<int>(idx % nx);
        int j = static_cast<int>((idx / nx) % ny);
        int k = static_cast<int>(idx / (size_t(nx) * ny));
        return origin + V3(i * h, j * h, k * h);
    };

    // unsigned distances, row by row; the distance at the previous point bounds the search
    parallelFor(ny * nz, [&](int begin, int end) {
        for (int row = begin; row < end; ++row) {
            int j = row % ny, k = row / ny;
            double prev = -1;
            for (int i = 0; i < nx; ++i) {
                V3 p = origin + V3(i * h, j * h, k * h);
                double bound = prev < 0 ? 1e300 : (prev + h * 1.0001) * (prev + h * 1.0001);
                double d = std::sqrt(bvh.nearest2(p, bound));
                prev = d;
                values[grid->index(i, j, k)] = static_cast<float>(d);
            }
        }
    });

    if (mode == SurfaceMode::Wall) {
        for (float& v : values) {
            v -= static_cast<float>(0.5 * thickness);
        }
        return grid;
    }
    if (mode == SurfaceMode::Side) {
        // an open surface: the winding number jumps by one across it, from about -1/2 in front to +1/2
        // behind; regions do not separate, so every point gets its own winding number
        parallelFor(static_cast<int>(values.size() / 64 + 1), [&](int begin, int end) {
            for (int block = begin; block < end; ++block) {
                size_t i0 = size_t(block) * 64, i1 = std::min(values.size(), i0 + 64);
                for (size_t idx = i0; idx < i1; ++idx) {
                    if (bvh.winding(point(idx)) > 0) {
                        values[idx] = -values[idx];
                    }
                }
            }
        });
        return grid;
    }

    // signs: the winding number at the points near the surface; the other points form regions that the
    // surface does not cross, each gets the sign of the winding number at one of its points
    std::vector<int8_t> sign(values.size(), 0);
    std::vector<size_t> band;
    for (size_t i = 0; i < values.size(); ++i) {
        if (values[i] < h) {
            band.push_back(i);
        }
    }
    parallelFor(static_cast<int>(band.size()), [&](int begin, int end) {
        for (int b2 = begin; b2 < end; ++b2) {
            size_t idx = band[b2];
            sign[idx] = bvh.winding(point(idx)) > 0.5 ? -1 : 1;
        }
    });
    std::vector<uint32_t> stack;
    for (size_t seed = 0; seed < values.size(); ++seed) {
        if (sign[seed] != 0) {
            continue;
        }
        int8_t s = bvh.winding(point(seed)) > 0.5 ? -1 : 1;
        sign[seed] = s;
        stack.push_back(static_cast<uint32_t>(seed));
        while (!stack.empty()) {
            size_t idx = stack.back();
            stack.pop_back();
            int i = static_cast<int>(idx % nx);
            int j = static_cast<int>((idx / nx) % ny);
            int k = static_cast<int>(idx / (size_t(nx) * ny));
            auto visit = [&](int ii, int jj, int kk) {
                if (ii < 0 || jj < 0 || kk < 0 || ii >= nx || jj >= ny || kk >= nz) {
                    return;
                }
                size_t m = grid->index(ii, jj, kk);
                if (sign[m] == 0) {
                    sign[m] = s;
                    stack.push_back(static_cast<uint32_t>(m));
                }
            };
            visit(i - 1, j, k);
            visit(i + 1, j, k);
            visit(i, j - 1, k);
            visit(i, j + 1, k);
            visit(i, j, k - 1);
            visit(i, j, k + 1);
        }
    }
    for (size_t i = 0; i < values.size(); ++i) {
        values[i] *= sign[i];
    }
    return grid;
}

TriangleMesh triangulate(TopoDS_Shape const& shape, double deflection, bool normals)
{
    TriangleMesh mesh;
    if (shape.IsNull()) {
        return mesh;
    }
    try {
        BRepMesh_IncrementalMesh mesher(shape, deflection, false, 0.35, true);
    }
    catch (...) {
        // faces that only have a triangulation (meshes) cannot be meshed again; they are used as they are
    }
    for (TopExp_Explorer e(shape, TopAbs_FACE); e.More(); e.Next()) {
        TopoDS_Face const& face = TopoDS::Face(e.Current());
        TopLoc_Location location;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, location);
        if (tri.IsNull() || tri->NbTriangles() == 0) {
            continue;
        }
        gp_Trsf trsf = location.Transformation();
        bool reversed = face.Orientation() == TopAbs_REVERSED;
        bool mirrored = trsf.VectorialPart().Determinant() < 0;
        if (normals && !tri->HasNormals() && !BRep_Tool::Surface(face).IsNull()) {
            StdPrs_ToolTriangulatedShape::ComputeNormals(face, tri);
        }
        int base = static_cast<int>(mesh.vertices.size());
        int faceId = static_cast<int>(mesh.faces.size());
        mesh.faces.push_back(face);
        for (int i = 1; i <= tri->NbNodes(); ++i) {
            gp_Pnt p = tri->Node(i).Transformed(trsf);
            mesh.vertices.emplace_back(p.X(), p.Y(), p.Z());
            if (normals) {
                if (tri->HasNormals()) {
                    gp_Dir d = tri->Normal(i).Transformed(trsf);
                    V3 v(d.X(), d.Y(), d.Z());
                    mesh.normals.push_back(reversed != mirrored ? -v : v);
                }
                else {
                    mesh.normals.emplace_back(0, 0, 0); // filled from the triangles below
                }
            }
        }
        for (int i = 1; i <= tri->NbTriangles(); ++i) {
            int a, b, c;
            tri->Triangle(i).Get(a, b, c);
            if (reversed) {
                std::swap(b, c);
            }
            mesh.triangles.push_back({base + a - 1, base + b - 1, base + c - 1});
            mesh.faceIds.push_back(faceId);
        }
        if (normals && !tri->HasNormals()) {
            for (int t = static_cast<int>(mesh.triangles.size()) - tri->NbTriangles(); t < int(mesh.triangles.size()); ++t) {
                auto const& tr = mesh.triangles[t];
                V3 n = cross(mesh.vertices[tr[1]] - mesh.vertices[tr[0]], mesh.vertices[tr[2]] - mesh.vertices[tr[0]]);
                for (int v : tr) {
                    mesh.normals[v] += n;
                }
            }
            for (int v = base; v < int(mesh.vertices.size()); ++v) {
                mesh.normals[v] = normalize(mesh.normals[v]);
            }
        }
    }
    return mesh;
}

bool isClosedShape(TopoDS_Shape const& shape)
{
    TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
    if (edgeFaces.IsEmpty()) {
        // faces without edges are meshes (e.g. from "to mesh"): taken as closed, the winding number decides
        return TopExp_Explorer(shape, TopAbs_FACE).More();
    }
    for (int i = 1; i <= edgeFaces.Extent(); ++i) {
        TopoDS_Edge edge = TopoDS::Edge(edgeFaces.FindKey(i));
        TopTools_ListOfShape const& faces = edgeFaces(i);
        if (BRep_Tool::Degenerated(edge)) {
            continue;
        }
        if (faces.Extent() == 1 && !BRep_Tool::IsClosed(edge, TopoDS::Face(faces.First()))) {
            return false;
        }
    }
    return true;
}

GridPtr gridFromShape(TopoDS_Shape const& shape, int resolution, double thickness, SurfaceMode mode)
{
    if (mode == SurfaceMode::Auto) {
        mode = thickness > 0 || !isClosedShape(shape) ? SurfaceMode::Wall : SurfaceMode::Solid;
    }
    struct Entry
    {
        TopoDS_Shape shape;
        int resolution;
        double thickness;
        SurfaceMode mode;
        GridPtr grid;
    };
    static std::vector<Entry> cache;
    static std::mutex mutex;
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (size_t i = 0; i < cache.size(); ++i) {
            if (cache[i].shape.IsEqual(shape) && cache[i].resolution == resolution && cache[i].thickness == thickness &&
                cache[i].mode == mode) {
                Entry hit = cache[i];
                cache.erase(cache.begin() + i);
                cache.insert(cache.begin(), hit);
                return hit.grid;
            }
        }
    }
    Bnd_Box bnd;
    BRepBndLib::Add(shape, bnd, false);
    if (bnd.IsVoid()) {
        throw std::runtime_error("the shape is empty");
    }
    double x0, y0, z0, x1, y1, z1;
    bnd.Get(x0, y0, z0, x1, y1, z1);
    double longest = std::max(x1 - x0, std::max(y1 - y0, z1 - z0));
    double deflection = std::max(0.2 * longest / std::max(resolution, 8), 1e-7);
    GridPtr grid = gridFromMesh(triangulate(shape, deflection), resolution, thickness, mode);
    std::lock_guard<std::mutex> lock(mutex);
    cache.insert(cache.begin(), Entry{shape, resolution, thickness, mode, grid});
    if (cache.size() > 24) {
        cache.pop_back();
    }
    return grid;
}

// ---------------------------------------------------------------------------------------------------------
// surface nets

TriangleMesh meshNode(Node const& node, Box3 const& box0, int resolution)
{
    if (box0.isEmpty()) {
        return {};
    }
    if (box0.isInfinite()) {
        throw std::runtime_error("the solid is unbounded: intersect it with a bounded solid first");
    }
    resolution = std::clamp(resolution, 8, 400);
    V3 ext0 = box0.size();
    double h = std::max(ext0.x, std::max(ext0.y, ext0.z)) / resolution;
    if (!(h > 0)) {
        return {};
    }
    Box3 box = box0.grown(1.5 * h);
    V3 ext = box.size();
    int n[3];
    for (int a = 0; a < 3; ++a) {
        n[a] = static_cast<int>(std::ceil(ext[a] / h)) + 1;
    }
    int nx = n[0], ny = n[1], nz = n[2];
    auto pointIndex = [&](int i, int j, int k) { return (size_t(k) * ny + j) * nx + i; };
    auto position = [&](int i, int j, int k) { return box.lo + V3(i * h, j * h, k * h); };

    std::vector<float> f(size_t(nx) * ny * nz);
    parallelFor(ny * nz, [&](int begin, int end) {
        for (int row = begin; row < end; ++row) {
            int j = row % ny, k = row / ny;
            for (int i = 0; i < nx; ++i) {
                f[pointIndex(i, j, k)] = static_cast<float>(node.eval(position(i, j, k)));
            }
        }
    });

    // one vertex per cell the surface passes through, at the mean of the edge crossings
    int cx = nx - 1, cy = ny - 1, cz = nz - 1;
    auto cellIndex = [&](int i, int j, int k) { return (size_t(k) * cy + j) * cx + i; };
    std::vector<int> vertexOf(size_t(cx) * cy * cz, -1);
    TriangleMesh mesh;
    std::vector<std::array<int, 3>> cellOf;
    static int const corner[8][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}};
    static int const edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int k = 0; k < cz; ++k) {
        for (int j = 0; j < cy; ++j) {
            for (int i = 0; i < cx; ++i) {
                float v[8];
                int inside = 0;
                for (int c = 0; c < 8; ++c) {
                    v[c] = f[pointIndex(i + corner[c][0], j + corner[c][1], k + corner[c][2])];
                    inside += v[c] < 0;
                }
                if (inside == 0 || inside == 8) {
                    continue;
                }
                V3 sum;
                int crossings = 0;
                for (auto const& e : edges) {
                    float a = v[e[0]], b = v[e[1]];
                    if ((a < 0) == (b < 0)) {
                        continue;
                    }
                    double t = a / (a - b);
                    V3 pa = position(i + corner[e[0]][0], j + corner[e[0]][1], k + corner[e[0]][2]);
                    V3 pb = position(i + corner[e[1]][0], j + corner[e[1]][1], k + corner[e[1]][2]);
                    sum += pa + (pb - pa) * t;
                    ++crossings;
                }
                vertexOf[cellIndex(i, j, k)] = static_cast<int>(mesh.vertices.size());
                mesh.vertices.push_back(sum / crossings);
                cellOf.push_back({i, j, k});
            }
        }
    }

    // move the vertices onto the surface (sharper features), and take the normals from the gradient
    mesh.normals.resize(mesh.vertices.size());
    parallelFor(static_cast<int>(mesh.vertices.size()), [&](int begin, int end) {
        double e = 0.25 * h;
        for (int vi = begin; vi < end; ++vi) {
            V3 p = mesh.vertices[vi];
            V3 lo = position(cellOf[vi][0], cellOf[vi][1], cellOf[vi][2]);
            V3 hi = lo + V3(h, h, h);
            for (int it = 0; it < 2; ++it) {
                double d = node.eval(p);
                V3 g((node.eval(p + V3(e, 0, 0)) - node.eval(p - V3(e, 0, 0))) / (2 * e),
                     (node.eval(p + V3(0, e, 0)) - node.eval(p - V3(0, e, 0))) / (2 * e),
                     (node.eval(p + V3(0, 0, e)) - node.eval(p - V3(0, 0, e))) / (2 * e));
                double g2 = dot(g, g);
                if (g2 < 1e-12) {
                    break;
                }
                p = vmin(vmax(p - g * (d / g2), lo), hi);
            }
            mesh.vertices[vi] = p;
            mesh.normals[vi] = normal(node, p, 0.5 * h);
        }
    });

    // a quad around every grid edge the surface crosses
    auto addQuad = [&](int a, int b, int c, int d, bool flip) {
        if (a < 0 || b < 0 || c < 0 || d < 0) {
            return;
        }
        if (flip) {
            std::swap(b, d);
        }
        V3 const& pa = mesh.vertices[a];
        V3 const& pb = mesh.vertices[b];
        V3 const& pc = mesh.vertices[c];
        V3 const& pd = mesh.vertices[d];
        if (dist2(pa, pc) < dist2(pb, pd)) {
            mesh.triangles.push_back({a, b, c});
            mesh.triangles.push_back({a, c, d});
        }
        else {
            mesh.triangles.push_back({a, b, d});
            mesh.triangles.push_back({b, c, d});
        }
    };
    for (int k = 0; k < nz; ++k) {
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                float f0 = f[pointIndex(i, j, k)];
                bool in0 = f0 < 0;
                if (i < nx - 1 && j >= 1 && k >= 1 && j < cy && k < cz && in0 != (f[pointIndex(i + 1, j, k)] < 0)) {
                    addQuad(vertexOf[cellIndex(i, j - 1, k - 1)], vertexOf[cellIndex(i, j, k - 1)],
                            vertexOf[cellIndex(i, j, k)], vertexOf[cellIndex(i, j - 1, k)], !in0);
                }
                if (j < ny - 1 && i >= 1 && k >= 1 && i < cx && k < cz && in0 != (f[pointIndex(i, j + 1, k)] < 0)) {
                    addQuad(vertexOf[cellIndex(i - 1, j, k - 1)], vertexOf[cellIndex(i - 1, j, k)],
                            vertexOf[cellIndex(i, j, k)], vertexOf[cellIndex(i, j, k - 1)], !in0);
                }
                if (k < nz - 1 && i >= 1 && j >= 1 && i < cx && j < cy && in0 != (f[pointIndex(i, j, k + 1)] < 0)) {
                    addQuad(vertexOf[cellIndex(i - 1, j - 1, k)], vertexOf[cellIndex(i, j - 1, k)],
                            vertexOf[cellIndex(i, j, k)], vertexOf[cellIndex(i - 1, j, k)], !in0);
                }
            }
        }
    }
    return mesh;
}

TopoDS_Shape meshToShape(TriangleMesh const& mesh)
{
    if (mesh.empty()) {
        return {};
    }
    bool hasNormals = mesh.normals.size() == mesh.vertices.size();
    Handle(Poly_Triangulation) tri = new Poly_Triangulation(static_cast<int>(mesh.vertices.size()),
                                                            static_cast<int>(mesh.triangles.size()), false, hasNormals);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        V3 const& v = mesh.vertices[i];
        tri->SetNode(static_cast<int>(i + 1), gp_Pnt(v.x, v.y, v.z));
        if (hasNormals) {
            V3 n = mesh.normals[i];
            if (length(n) < 1e-12) {
                n = V3(0, 0, 1);
            }
            tri->SetNormal(static_cast<int>(i + 1), gp_Dir(n.x, n.y, n.z));
        }
    }
    for (size_t t = 0; t < mesh.triangles.size(); ++t) {
        auto const& tr = mesh.triangles[t];
        tri->SetTriangle(static_cast<int>(t + 1), Poly_Triangle(tr[0] + 1, tr[1] + 1, tr[2] + 1));
    }
    TopoDS_Face face;
    BRep_Builder().MakeFace(face, tri);
    return face;
}

} // namespace sdf

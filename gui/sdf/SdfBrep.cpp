#include "sdf/SdfBrep.h"

#include <BRep_Builder.hxx>
#include <Poly_Polygon3D.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <Poly_Triangulation.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>

#include <algorithm>
#include <map>
#include <numeric>
#include <thread>
#include <unordered_map>

namespace sdf
{

namespace
{

// the label of a triangle: its origin, and for a fillet both origins in a fixed order
struct Key
{
    Origin a, b;
    bool blend = false;
    bool operator<(Key const& o) const
    {
        if (blend != o.blend) return blend < o.blend;
        if (a != o.a) return a < o.a;
        return b < o.b;
    }
};

Key keyOf(Tag const& tag, double blendThreshold)
{
    Key k;
    k.a = tag.a;
    if (tag.b.leaf && tag.blend > blendThreshold && tag.b != tag.a) {
        k.blend = true;
        k.b = tag.b;
        if (k.b < k.a) {
            std::swap(k.a, k.b);
        }
    }
    return k;
}

template <typename F>
void parallelRange(int n, F&& f)
{
    int threads = std::max(1, std::min(int(std::thread::hardware_concurrency()), 16));
    if (n < 2000) {
        threads = 1;
    }
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
        pool.emplace_back([&, t] {
            for (int i = t; i < n; i += threads) {
                f(i);
            }
        });
    }
    for (auto& th : pool) {
        th.join();
    }
}

struct UnionFind
{
    std::vector<int> parent;
    explicit UnionFind(int n) : parent(n) { std::iota(parent.begin(), parent.end(), 0); }
    int find(int x)
    {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void unite(int a, int b) { parent[find(a)] = find(b); }
};

uint64_t edgeKey(int a, int b)
{
    return (uint64_t(uint32_t(std::min(a, b))) << 32) | uint32_t(std::max(a, b));
}

} // namespace

SdfBrep brepOf(NodePtr const& node, Box3 const& box, int resolution, int minTriangles)
{
    SdfBrep result;
    TriangleMesh mesh = meshNode(*node, box, resolution);
    int nt = static_cast<int>(mesh.triangles.size());
    if (nt == 0) {
        return result;
    }
    auto const& tris = mesh.triangles;
    auto const& verts = mesh.vertices;

    // ---- the origin of every triangle, at its centroid
    std::vector<Tag> tags(nt);
    parallelRange(nt, [&](int t) {
        V3 c = (verts[tris[t][0]] + verts[tris[t][1]] + verts[tris[t][2]]) / 3.0;
        node->evalTag(c, tags[t]);
    });
    std::map<Key, int> keyIds;
    std::vector<Key> keys;
    std::vector<int> label(nt);
    for (int t = 0; t < nt; ++t) {
        Key k = keyOf(tags[t], 0.05);
        auto it = keyIds.find(k);
        if (it == keyIds.end()) {
            it = keyIds.emplace(k, int(keys.size())).first;
            keys.push_back(k);
        }
        label[t] = it->second;
    }

    // ---- adjacency: the triangle across each edge (-1: none, or non-manifold)
    std::unordered_map<uint64_t, std::vector<int>> edgeTris; // (triangle * 3 + side)
    edgeTris.reserve(size_t(nt) * 2);
    for (int t = 0; t < nt; ++t) {
        for (int s = 0; s < 3; ++s) {
            edgeTris[edgeKey(tris[t][s], tris[t][(s + 1) % 3])].push_back(t * 3 + s);
        }
    }
    std::vector<int> across(size_t(nt) * 3, -1);
    for (auto const& [key, list] : edgeTris) {
        if (list.size() == 2) {
            across[list[0]] = list[1] / 3;
            across[list[1]] = list[0] / 3;
        }
    }

    // ---- clean the labels: a triangle that disagrees with two agreeing neighbours takes their label
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<int> next = label;
        for (int t = 0; t < nt; ++t) {
            int n[3];
            for (int s = 0; s < 3; ++s) {
                int o = across[t * 3 + s];
                n[s] = o >= 0 ? label[o] : -1;
            }
            for (int s = 0; s < 3; ++s) {
                int l = n[s], m = n[(s + 1) % 3];
                if (l >= 0 && l == m && l != label[t]) {
                    next[t] = l;
                }
            }
        }
        label.swap(next);
    }

    // straighten the boundaries: a triangle takes the label most triangles around its corners have (a clear
    // majority), which removes the zigzag where surface nets cut a sharp edge
    {
        std::vector<std::vector<int>> vertexTris(verts.size());
        for (int t = 0; t < nt; ++t) {
            for (int v : tris[t]) {
                vertexTris[v].push_back(t);
            }
        }
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<int> next = label;
            for (int t = 0; t < nt; ++t) {
                std::map<int, int> votes;
                int total = 0;
                for (int v : tris[t]) {
                    for (int o : vertexTris[v]) {
                        if (o != t) {
                            ++votes[label[o]];
                            ++total;
                        }
                    }
                }
                for (auto const& [l, count] : votes) {
                    if (l != label[t] && count * 3 > total * 2) {
                        next[t] = l;
                    }
                }
            }
            label.swap(next);
        }
    }

    // ---- faces: connected triangles of one label; small ones join the neighbour they share most edges with
    std::vector<int> face(nt);
    int faceCount = 0;
    for (int round = 0; round < 6; ++round) {
        UnionFind uf(nt);
        for (int t = 0; t < nt; ++t) {
            for (int s = 0; s < 3; ++s) {
                int o = across[t * 3 + s];
                if (o >= 0 && label[o] == label[t]) {
                    uf.unite(t, o);
                }
            }
        }
        std::unordered_map<int, int> rootId;
        for (int t = 0; t < nt; ++t) {
            auto it = rootId.emplace(uf.find(t), int(rootId.size())).first;
            face[t] = it->second;
        }
        faceCount = static_cast<int>(rootId.size());
        std::vector<int> size(faceCount, 0);
        for (int t = 0; t < nt; ++t) {
            ++size[face[t]];
        }
        bool changed = false;
        std::vector<std::map<int, int>> shared(faceCount);
        for (int t = 0; t < nt; ++t) {
            if (size[face[t]] >= minTriangles) {
                continue;
            }
            for (int s = 0; s < 3; ++s) {
                int o = across[t * 3 + s];
                if (o >= 0 && face[o] != face[t]) {
                    ++shared[face[t]][face[o]];
                }
            }
        }
        std::vector<int> newLabel(faceCount, -1);
        for (int f = 0; f < faceCount; ++f) {
            if (size[f] >= minTriangles || shared[f].empty()) {
                continue;
            }
            int best = -1, bestCount = 0;
            for (auto const& [g, count] : shared[f]) {
                if (count > bestCount || (count == bestCount && size[g] > size[best])) {
                    best = g;
                    bestCount = count;
                }
            }
            newLabel[f] = best;
        }
        // the label of the face each small face joins
        std::vector<int> faceLabel(faceCount, -1);
        for (int t = 0; t < nt; ++t) {
            faceLabel[face[t]] = label[t];
        }
        for (int t = 0; t < nt; ++t) {
            int g = newLabel[face[t]];
            if (g >= 0 && size[g] >= size[face[t]]) {
                label[t] = faceLabel[g];
                changed = true;
            }
        }
        if (!changed) {
            break;
        }
    }

    // ---- boundaries: half-edges (triangle side) whose triangle across belongs to another face, or to none
    auto from = [&](int h) { return tris[h / 3][h % 3]; };
    auto to = [&](int h) { return tris[h / 3][(h % 3 + 1) % 3]; };
    auto neighbour = [&](int h) {
        int o = across[h];
        return o >= 0 ? face[o] : -1;
    };
    std::vector<std::vector<int>> boundary(faceCount);
    for (int h = 0; h < nt * 3; ++h) {
        if (neighbour(h) != face[h / 3]) {
            boundary[face[h / 3]].push_back(h);
        }
    }

    // loops of each face: follow the boundary half-edges head to tail
    std::vector<std::vector<std::vector<int>>> loops(faceCount); // half-edges
    std::unordered_map<int, int> outCount;                       // boundary half-edges leaving a vertex, per face
    std::vector<char> breakVertex(verts.size(), 0);
    for (int f = 0; f < faceCount; ++f) {
        std::unordered_map<int, std::vector<int>> outgoing;
        for (int h : boundary[f]) {
            outgoing[from(h)].push_back(h);
        }
        for (auto const& [v, list] : outgoing) {
            if (list.size() > 1) {
                breakVertex[v] = 1; // the face touches itself here
            }
        }
        std::unordered_map<int, char> used;
        for (int h0 : boundary[f]) {
            if (used[h0]) {
                continue;
            }
            std::vector<int> loop;
            int h = h0;
            while (h >= 0 && !used[h]) {
                used[h] = 1;
                loop.push_back(h);
                int next = -1;
                for (int c : outgoing[to(h)]) {
                    if (!used[c]) {
                        next = c;
                        break;
                    }
                }
                h = next;
            }
            loops[f].push_back(std::move(loop));
        }
    }
    // vertices where the face across changes along a loop: there edges end
    for (int f = 0; f < faceCount; ++f) {
        for (auto const& loop : loops[f]) {
            for (size_t i = 0; i < loop.size(); ++i) {
                int h = loop[i], n = loop[(i + 1) % loop.size()];
                if (neighbour(h) != neighbour(n) || to(h) != from(n)) {
                    breakVertex[to(h)] = 1;
                }
            }
        }
    }

    // ---- edges: each loop of a face, split at the break vertices into chains of vertices
    struct Loop
    {
        std::vector<std::vector<int>> chains;
        bool closed = true;
    };
    std::vector<std::vector<Loop>> faceLoops(faceCount);
    bool closed = true;
    for (int f = 0; f < faceCount; ++f) {
        for (auto const& loop : loops[f]) {
            if (loop.empty()) {
                continue;
            }
            std::vector<int> chainVerts;
            chainVerts.push_back(from(loop[0]));
            for (int h : loop) {
                chainVerts.push_back(to(h));
                if (neighbour(h) < 0) {
                    closed = false;
                }
            }
            // a loop as vertices v0 .. vn (= v0 if closed); start at a break vertex, else at the smallest
            Loop l;
            l.closed = chainVerts.front() == chainVerts.back();
            std::vector<int> ring(chainVerts.begin(), chainVerts.end() - (l.closed ? 1 : 0));
            size_t first = 0;
            bool anyBreak = false;
            for (size_t i = 0; i < ring.size(); ++i) {
                if (breakVertex[ring[i]]) {
                    first = i;
                    anyBreak = true;
                    break;
                }
            }
            if (!anyBreak) {
                first = std::min_element(ring.begin(), ring.end()) - ring.begin();
            }
            std::rotate(ring.begin(), ring.begin() + first, ring.end());
            if (l.closed) {
                ring.push_back(ring.front());
            }
            std::vector<int> chain{ring[0]};
            for (size_t i = 1; i < ring.size(); ++i) {
                chain.push_back(ring[i]);
                if (breakVertex[ring[i]] || i + 1 == ring.size()) {
                    l.chains.push_back(chain);
                    chain = {ring[i]};
                }
            }
            faceLoops[f].push_back(std::move(l));
        }
    }

    // ---- fair edges: surface nets cut sharp edges into a zigzag; smooth every chain along itself (Taubin:
    // without shrinking) and put its points back on the surface. The triangles follow their vertices.
    std::vector<V3> pos = verts;
    std::vector<V3> normals = mesh.normals;
    {
        std::map<std::vector<int>, bool> unique;
        for (auto const& fl : faceLoops) {
            for (auto const& l : fl) {
                for (auto const& c : l.chains) {
                    std::vector<int> r(c.rbegin(), c.rend());
                    unique.emplace(c <= r ? c : r, true);
                }
            }
        }
        std::vector<std::vector<int>> chains;
        for (auto const& [c, unused] : unique) {
            chains.push_back(c);
        }
        V3 size = box.size();
        double h = std::max(size.x, std::max(size.y, size.z)) / std::max(resolution, 8);
        std::vector<char> moved(pos.size(), 0);
        parallelRange(static_cast<int>(chains.size()), [&](int ci) {
            std::vector<int> const& c = chains[ci];
            bool cyclic = c.front() == c.back() && !breakVertex[c.front()];
            int n = static_cast<int>(c.size()) - (c.front() == c.back() ? 1 : 0);
            if (n < 3) {
                return;
            }
            std::vector<V3> p(n);
            for (int i = 0; i < n; ++i) {
                p[i] = pos[c[i]];
            }
            for (int iteration = 0; iteration < 12; ++iteration) {
                for (double w : {0.5, -0.53}) {
                    std::vector<V3> q = p;
                    for (int i = 0; i < n; ++i) {
                        bool end = !cyclic && (i == 0 || i == n - 1);
                        if (end) {
                            continue;
                        }
                        V3 const& a = p[(i + n - 1) % n];
                        V3 const& b = p[(i + 1) % n];
                        q[i] = p[i] + ((a + b) * 0.5 - p[i]) * w;
                    }
                    p.swap(q);
                }
            }
            for (int i = 0; i < n; ++i) {
                bool end = !cyclic && (i == 0 || i == n - 1);
                if (end) {
                    continue;
                }
                V3 x = p[i];
                for (int k = 0; k < 3; ++k) {
                    double d = node->eval(x);
                    x = x - normal(*node, x, 0.25 * h) * d;
                }
                // a vertex moves at most about a cell: more would fold the triangles around it
                V3 delta = x - pos[c[i]];
                double len = length(delta);
                if (len > 1.5 * h) {
                    x = pos[c[i]] + delta * (1.5 * h / len);
                }
                pos[c[i]] = x;
                moved[c[i]] = 1;
            }
        });
        if (normals.size() == pos.size()) {
            for (size_t v = 0; v < pos.size(); ++v) {
                if (moved[v]) {
                    normals[v] = normal(*node, pos[v], 0.5 * h);
                }
            }
        }
    }

    // ---- topology
    BRep_Builder builder;
    std::unordered_map<int, TopoDS_Vertex> vertexOf;
    auto vertex = [&](int v) {
        auto it = vertexOf.find(v);
        if (it != vertexOf.end()) {
            return it->second;
        }
        TopoDS_Vertex V;
        builder.MakeVertex(V, gp_Pnt(pos[v].x, pos[v].y, pos[v].z), 1e-7);
        vertexOf.emplace(v, V);
        return V;
    };
    std::map<std::vector<int>, TopoDS_Edge> edgeOf; // canonical vertex chain -> edge
    auto edge = [&](std::vector<int> const& chain, TopAbs_Orientation& orientation) {
        std::vector<int> reversed(chain.rbegin(), chain.rend());
        bool forward = chain <= reversed;
        std::vector<int> const& key = forward ? chain : reversed;
        orientation = forward ? TopAbs_FORWARD : TopAbs_REVERSED;
        auto it = edgeOf.find(key);
        if (it != edgeOf.end()) {
            return it->second;
        }
        TColgp_Array1OfPnt points(1, static_cast<int>(key.size()));
        for (size_t i = 0; i < key.size(); ++i) {
            V3 const& p = pos[key[i]];
            points.SetValue(static_cast<int>(i + 1), gp_Pnt(p.x, p.y, p.z));
        }
        TopoDS_Edge E;
        builder.MakeEdge(E, new Poly_Polygon3D(points));
        builder.Add(E, vertex(key.front()).Oriented(TopAbs_FORWARD));
        builder.Add(E, vertex(key.back()).Oriented(TopAbs_REVERSED));
        if (key.front() == key.back()) {
            E.Closed(true);
        }
        edgeOf.emplace(key, E);
        return E;
    };

    std::vector<std::vector<int>> faceTris(faceCount);
    for (int t = 0; t < nt; ++t) {
        faceTris[face[t]].push_back(t);
    }
    bool hasNormals = normals.size() == pos.size();
    TopoDS_Shell shell;
    builder.MakeShell(shell);
    for (int f = 0; f < faceCount; ++f) {
        // the triangulation, with the face's own node numbering
        std::unordered_map<int, int> local;
        std::vector<int> nodes;
        for (int t : faceTris[f]) {
            for (int v : tris[t]) {
                if (local.emplace(v, int(nodes.size()) + 1).second) {
                    nodes.push_back(v);
                }
            }
        }
        Handle(Poly_Triangulation) triangulation = new Poly_Triangulation(
            static_cast<int>(nodes.size()), static_cast<int>(faceTris[f].size()), false, hasNormals);
        for (size_t i = 0; i < nodes.size(); ++i) {
            V3 const& p = pos[nodes[i]];
            triangulation->SetNode(static_cast<int>(i + 1), gp_Pnt(p.x, p.y, p.z));
            if (hasNormals) {
                V3 n = normals[nodes[i]];
                if (length(n) < 1e-12) {
                    n = V3(0, 0, 1);
                }
                triangulation->SetNormal(static_cast<int>(i + 1), gp_Dir(n.x, n.y, n.z));
            }
        }
        for (size_t i = 0; i < faceTris[f].size(); ++i) {
            auto const& tr = tris[faceTris[f][i]];
            triangulation->SetTriangle(static_cast<int>(i + 1), Poly_Triangle(local[tr[0]], local[tr[1]], local[tr[2]]));
        }
        TopoDS_Face F;
        builder.MakeFace(F, triangulation);

        // the wires; every edge also gets its polygon on this face's triangulation (OCC draws face
        // boundaries from it)
        for (Loop const& l : faceLoops[f]) {
            TopoDS_Wire W;
            builder.MakeWire(W);
            for (auto const& chain : l.chains) {
                TopAbs_Orientation o;
                TopoDS_Edge E = edge(chain, o);
                std::vector<int> key = o == TopAbs_FORWARD ? chain : std::vector<int>(chain.rbegin(), chain.rend());
                TColStd_Array1OfInteger indices(1, static_cast<int>(key.size()));
                for (size_t i = 0; i < key.size(); ++i) {
                    indices.SetValue(static_cast<int>(i + 1), local[key[i]]);
                }
                builder.UpdateEdge(E, new Poly_PolygonOnTriangulation(indices), triangulation, TopLoc_Location());
                builder.Add(W, E.Oriented(o));
            }
            W.Closed(l.closed);
            builder.Add(F, W);
        }
        builder.Add(shell, F);
        result.faces.push_back(F);
        Tag origin;
        Key const& k = keys[label[faceTris[f][0]]];
        origin.a = k.a;
        if (k.blend) {
            origin.b = k.b;
            origin.blend = 1;
        }
        result.origins.push_back(origin);
    }
    shell.Closed(closed);
    if (closed) {
        TopoDS_Solid solid;
        builder.MakeSolid(solid);
        builder.Add(solid, shell);
        result.shape = solid;
    }
    else {
        result.shape = shell;
    }
    result.edgeCount = static_cast<int>(edgeOf.size());
    result.vertexCount = static_cast<int>(vertexOf.size());
    return result;
}

} // namespace sdf

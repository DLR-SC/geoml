#pragma once
// SDF modelling: distance grids. They bring BRep shapes and triangle meshes into the SDF world, and
// SDF solids back as meshes (surface nets).

#include "sdf/Sdf.h"

#include <TopoDS_Shape.hxx>

#include <array>
#include <cstdint>
#include <vector>

namespace sdf
{

struct TriangleMesh
{
    std::vector<V3> vertices;
    std::vector<std::array<int, 3>> triangles; // counter-clockwise seen from outside
    std::vector<V3> normals;                   // per vertex, optional
    // optional, for meshes of shapes: the face of every triangle, an index into faces
    std::vector<int> faceIds;
    std::vector<TopoDS_Shape> faces;

    Box3 bounds() const;
    bool empty() const { return triangles.empty(); }
};

struct FaceLocator;

/// Distances sampled on a regular grid; trilinear in between, and outside the grid the distance to the grid
/// box plus the value at the nearest point of the box (a lower bound, good enough for ray marching).
class Grid
{
public:
    Grid(int nx, int ny, int nz, V3 origin, double spacing);

    int nx() const { return m_n[0]; }
    int ny() const { return m_n[1]; }
    int nz() const { return m_n[2]; }
    double spacing() const { return m_h; }
    V3 origin() const { return m_origin; }
    /// The box spanned by the grid points.
    Box3 box() const;
    /// The box of the solid the grid describes.
    Box3 solidBounds() const { return m_solid; }
    void setSolidBounds(Box3 const& b) { m_solid = b; }

    size_t index(int i, int j, int k) const { return (size_t(k) * m_n[1] + j) * m_n[0] + i; }
    float at(int i, int j, int k) const { return m_values[index(i, j, k)]; }
    std::vector<float>& values() { return m_values; }
    std::vector<float> const& values() const { return m_values; }

    double eval(V3 const& p) const;
    size_t memoryBytes() const { return m_values.size() * sizeof(float); }

    /// For grids of shapes: the faces of the shape, and the index of the face nearest to p (-1: unknown).
    std::vector<TopoDS_Shape> const& sourceFaces() const;
    int nearestFace(V3 const& p) const;
    void setFaceLocator(std::shared_ptr<FaceLocator const> locator) { m_faces = std::move(locator); }

private:
    int m_n[3];
    V3 m_origin;
    double m_h;
    Box3 m_solid;
    std::vector<float> m_values;
    std::shared_ptr<FaceLocator const> m_faces;
};

/// How the surface of a mesh or shape becomes a solid.
enum class SurfaceMode
{
    Auto,  // shapes: closed shapes are solids, open ones (faces, open shells) walls; meshes: Solid
    Solid, // the solid the surface bounds; the sign comes from the generalized winding number, so small gaps
           // (e.g. between separately meshed faces) do not matter
    Wall,  // a wall of the given thickness centered on the surface (0: a thin wall, 1 % of the size)
    Side   // the side behind the surface (against the face normals), within a box around the surface: for
           // trimming solids with an open, freeform surface
};

/// The distance grid of a triangle mesh, with `resolution` cells along its longest side.
/// thickness == 0: the signed distance of the solid the mesh bounds. The sign comes from the generalized
/// winding number, so the mesh may have small gaps (e.g. between separately meshed faces).
/// thickness > 0: a wall of that thickness centered on the surface (for open surfaces).
GridPtr gridFromMesh(TriangleMesh const& mesh, int resolution, double thickness = 0);
GridPtr gridFromMesh(TriangleMesh const& mesh, int resolution, double thickness, SurfaceMode mode);

/// Is a shape closed: does every edge of its faces bound two faces (seams and degenerated edges aside)?
bool isClosedShape(TopoDS_Shape const& shape);

/// The triangles of the faces of a shape, meshed with the given deflection if needed. Faces keep their
/// orientation, so the triangles of a solid face outward. With normals = true, also the vertex normals.
TriangleMesh triangulate(TopoDS_Shape const& shape, double deflection, bool normals = false);

/// gridFromMesh(triangulate(shape)) with a cache: converting the same shape with the same settings again is free.
GridPtr gridFromShape(TopoDS_Shape const& shape, int resolution, double thickness = 0,
                      SurfaceMode mode = SurfaceMode::Auto);

/// A triangle mesh of the surface of an SDF solid inside a box (surface nets), with vertex normals.
TriangleMesh meshNode(Node const& node, Box3 const& box, int resolution);

/// A shape with one face that has only a triangulation, e.g. to display a mesh or to write it as STL.
TopoDS_Shape meshToShape(TriangleMesh const& mesh);

} // namespace sdf

#pragma once
// SDF modelling: a boundary representation of SDF solids. Every point of the surface of an SDF tree knows
// where it comes from (see Tag): which leaf (primitive, lattice, converted shape and its face), which wall of a
// shell, which copy of a pattern, and whether it lies in the fillet of a smooth boolean between two of them. The
// surface mesh splits into faces by this origin; where faces meet, edges; where edges meet, vertices. The faces
// and edges are triangulations and polylines (no exact geometry), with a real topology: wires, shared edges and
// vertices, a closed shell or a solid.

#include "sdf/SdfGrid.h"

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <vector>

namespace sdf
{

struct SdfBrep
{
    TopoDS_Shape shape;             // a solid if the surface is closed, else a shell
    std::vector<TopoDS_Face> faces; // the faces of shape
    std::vector<Tag> origins;       // per face: its origin (blend > 0: a fillet between a and b)
    int edgeCount = 0;
    int vertexCount = 0;
};

/// The boundary representation of an SDF solid inside a box, meshed with `resolution` cells along the longest
/// side. Faces smaller than minTriangles triangles join a neighbour.
SdfBrep brepOf(NodePtr const& node, Box3 const& box, int resolution, int minTriangles = 8);

} // namespace sdf

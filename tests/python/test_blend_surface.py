from geoml import pygeoml
from OCC.Core.BRepBuilderAPI import BRepBuilderAPI_MakeFace
from OCC.Core.BRep import BRep_Tool
from OCC.Core.Geom import Geom_BSplineSurface
from OCC.Core.TopAbs import TopAbs_EDGE
from OCC.Core.TopExp import TopExp_Explorer
from OCC.Core.TopoDS import TopoDS_Face, topods
from OCC.Core.gp import gp_Ax3, gp_Dir, gp_Pln, gp_Pnt


###########################################################################
################## test geoml/surfaces/BlendSurface.h #####################
###########################################################################


def find_edge(face, point):
    best_edge, best_distance = None, None
    explorer = TopExp_Explorer(face, TopAbs_EDGE)
    while explorer.More():
        edge = topods.Edge(explorer.Current())
        curve, first, last = BRep_Tool.Curve(edge)
        distance = curve.Value(0.5 * (first + last)).Distance(point)
        if best_distance is None or distance < best_distance:
            best_edge, best_distance = edge, distance
        explorer.Next()
    return best_edge


def test_blend_surface():
    # plane z = 0, x in [0, 1], y in [0, 1]
    plane_1 = gp_Pln(gp_Ax3(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0), gp_Dir(1.0, 0.0, 0.0)))
    face_1 = BRepBuilderAPI_MakeFace(plane_1, 0.0, 1.0, 0.0, 1.0).Face()
    edge_1 = find_edge(face_1, gp_Pnt(1.0, 0.5, 0.0))

    # plane z = 1, x in [2, 3], y in [0, 1]
    plane_2 = gp_Pln(gp_Ax3(gp_Pnt(2.0, 0.0, 1.0), gp_Dir(0.0, 0.0, 1.0), gp_Dir(1.0, 0.0, 0.0)))
    face_2 = BRepBuilderAPI_MakeFace(plane_2, 0.0, 1.0, 0.0, 1.0).Face()
    edge_2 = find_edge(face_2, gp_Pnt(2.0, 0.5, 1.0))

    start_connection = pygeoml.BlendSurfaceConnection(face_1, edge_1, pygeoml.GContinuity_G2)
    end_connection = pygeoml.BlendSurfaceConnection(face_2, edge_2, pygeoml.GContinuity_G1)

    blend_surface = pygeoml.BlendSurface(start_connection, end_connection)

    surface = blend_surface.surface()
    assert type(surface) is Geom_BSplineSurface
    assert surface.VDegree() == 4

    # the blend surface starts on edge_1 and ends on edge_2
    assert surface.Value(0.5, 0.0).Distance(gp_Pnt(1.0, 0.5, 0.0)) < 1e-7
    assert surface.Value(0.5, 1.0).Distance(gp_Pnt(2.0, 0.5, 1.0)) < 1e-7

    result = pygeoml.blend_surface(start_connection, end_connection)
    assert type(result) is TopoDS_Face

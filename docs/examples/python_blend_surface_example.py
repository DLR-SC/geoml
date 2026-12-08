import math

from geoml import pygeoml
from geoml.occ_helpers import containers
from OCC.Core.BRep import BRep_Tool
from OCC.Core.TopAbs import TopAbs_EDGE
from OCC.Core.TopExp import TopExp_Explorer
from OCC.Core.TopoDS import topods
from OCC.Core.gp import gp_Pnt


def patch(profile, span=3.0, n_sections=4):
    """Lofts a B-spline face through copies of a profile, shifted along y."""
    sections = []
    for i in range(n_sections):
        y = span * i / (n_sections - 1)
        points = [gp_Pnt(x, y, z(y)) for x, z in profile]
        sections.append(pygeoml.interpolate_points_to_b_spline_curve(containers.point_vector(points), 2))
    surface = pygeoml.interpolate_curves(containers.geomcurve_vector(sections), 3)
    return pygeoml.SurfaceToFace(surface, 1e-6)


def edge_near(face, point):
    """Returns the edge of face whose midpoint is closest to point."""
    best = None
    explorer = TopExp_Explorer(face, TopAbs_EDGE)
    while explorer.More():
        edge = topods.Edge(explorer.Current())
        curve, first, last = BRep_Tool.Curve(edge)
        distance = curve.Value(0.5 * (first + last)).Distance(point)
        if best is None or distance < best[0]:
            best = (distance, edge)
        explorer.Next()
    return best[1]


# a lower patch that bends down towards x = 2, and an upper patch starting at x = 4
lower_face = patch([
    (0.0, lambda y: 0.0),
    (1.0, lambda y: 0.35),
    (2.0, lambda y: 0.2 + 0.15 * math.sin(y)),
])
upper_face = patch([
    (4.0, lambda y: 1.5 - 0.1 * y),
    (5.0, lambda y: 1.9),
    (6.0, lambda y: 1.7),
])

lower_edge = edge_near(lower_face, gp_Pnt(2.0, 1.5, 0.3))
upper_edge = edge_near(upper_face, gp_Pnt(4.0, 1.5, 1.35))

# bridge the gap with a curvature continuous (G2) blend on both sides.
# beta scales the face's derivative across the edge, which is about as long as the gap here
# (about 2 units), so beta = 0.2 keeps the inner control rows well inside the gap.
beta, gamma = 0.2, 1.0
start = pygeoml.BlendSurfaceConnection(lower_face, lower_edge, pygeoml.GContinuity_G2, True, beta, gamma)
end = pygeoml.BlendSurfaceConnection(upper_face, upper_edge, pygeoml.GContinuity_G2, True, beta, gamma)

blend_face = pygeoml.blend_surface(start, end)

# the underlying B-spline surface: v = 0 on lower_edge, v = 1 on upper_edge
blend_surface = pygeoml.BlendSurface(start, end).surface()
print("blend surface degree (u, v):", blend_surface.UDegree(), blend_surface.VDegree())

from OCC.Core.gp import gp_Pnt

from geoml import pygeoml
from geoml.occ_helpers import containers

points = containers.point_vector([
    gp_Pnt(0.0, 0.0, 0.0),
    gp_Pnt(1.0, 0.0, 0.0),
    gp_Pnt(2.0, 0.0, 1.0),
])

curve = pygeoml.interpolate_points_to_b_spline_curve(points)

print("Created a B-spline curve with", curve.NbPoles(), "poles")

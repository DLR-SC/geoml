#include <vector>

#include <Geom_BSplineCurve.hxx>
#include <gp_Pnt.hxx>

#include <geoml/curves/curves.h>

int main()
{
    std::vector<gp_Pnt> points {
        gp_Pnt(0.0, 0.0, 0.0),
        gp_Pnt(1.0, 0.0, 0.0),
        gp_Pnt(2.0, 0.0, 1.0)
    };

    Handle(Geom_BSplineCurve) curve =
        geoml::interpolate_points_to_b_spline_curve(points);

    return curve.IsNull() ? 1 : 0;
}

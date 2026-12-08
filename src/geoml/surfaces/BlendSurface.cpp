#include "surfaces/BlendSurface.h"

#include "geoml/error.h"
#include "geoml/geom_topo_conversions/geom_topo_conversions.h"
#include "geometry/PointsToBSplineInterpolation.h"

#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <Geom_BSplineCurve.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Pnt2d.hxx>
#include <Precision.hxx>

#include <algorithm>
#include <cmath>

namespace geoml
{

BlendSurfaceConnection::BlendSurfaceConnection(TopoDS_Face const& face, TopoDS_Edge const& edge, GContinuity continuity,
                                               bool outward_direction, Standard_Real beta, Standard_Real gamma)
    : m_continuity(continuity)
    , m_beta(beta)
    , m_gamma(gamma)
    , m_outward_direction(outward_direction)
    , m_surface(BRep_Tool::Surface(face))
    , m_edge_first_param(0.)
    , m_edge_last_param(0.)
    , m_edge_on_u_iso(true)
    , m_cross_sign(1.)
{
    bool edge_in_face = false;
    for (TopExp_Explorer explorer(face, TopAbs_EDGE); explorer.More(); explorer.Next()) {
        if (explorer.Current().IsSame(edge)) {
            edge_in_face = true;
            break;
        }
    }
    if (!edge_in_face) {
        throw geoml::Error("The edge to blend is not an edge of the face to blend", GENERIC_ERROR);
    }

    m_pcurve = BRep_Tool::CurveOnSurface(edge, face, m_edge_first_param, m_edge_last_param);
    if (m_pcurve.IsNull()) {
        throw geoml::Error("The edge to blend has no parameter curve on the face to blend", NULL_POINTER);
    }

    classify_edge(face);
}

void BlendSurfaceConnection::classify_edge(TopoDS_Face const& face)
{
    Standard_Real umin, umax, vmin, vmax;
    BRepTools::UVBounds(face, umin, umax, vmin, vmax);

    // check, along which parameter direction the edge is constant
    const int n_checks = 11;
    Standard_Real u_lo = Precision::Infinite(), u_hi = -Precision::Infinite();
    Standard_Real v_lo = Precision::Infinite(), v_hi = -Precision::Infinite();
    for (int i = 0; i < n_checks; ++i) {
        Standard_Real t = m_edge_first_param + (m_edge_last_param - m_edge_first_param) * i / (n_checks - 1);
        gp_Pnt2d uv = m_pcurve->Value(t);
        u_lo = std::min(u_lo, uv.X());
        u_hi = std::max(u_hi, uv.X());
        v_lo = std::min(v_lo, uv.Y());
        v_hi = std::max(v_hi, uv.Y());
    }

    const Standard_Real u_tol = 1e-7 * std::max(1., umax - umin);
    const Standard_Real v_tol = 1e-7 * std::max(1., vmax - vmin);

    if (u_hi - u_lo < u_tol) {
        m_edge_on_u_iso = true;
        Standard_Real u_edge = 0.5 * (u_lo + u_hi);
        m_cross_sign = (std::abs(u_edge - umax) < std::abs(u_edge - umin)) ? 1. : -1.;
    }
    else if (v_hi - v_lo < v_tol) {
        m_edge_on_u_iso = false;
        Standard_Real v_edge = 0.5 * (v_lo + v_hi);
        m_cross_sign = (std::abs(v_edge - vmax) < std::abs(v_edge - vmin)) ? 1. : -1.;
    }
    else {
        throw geoml::Error("The edge to blend must lie on an isoparametric line (u = const or v = const) of the face's surface",
                           GENERIC_ERROR);
    }
}

gp_Pnt BlendSurfaceConnection::point(Standard_Real s) const
{
    gp_Pnt2d uv = m_pcurve->Value(m_edge_first_param + s * (m_edge_last_param - m_edge_first_param));
    return m_surface->Value(uv.X(), uv.Y());
}

void BlendSurfaceConnection::cross_derivatives(Standard_Real s, gp_Pnt& point, gp_Vec& d1, gp_Vec& d2) const
{
    gp_Pnt2d uv = m_pcurve->Value(m_edge_first_param + s * (m_edge_last_param - m_edge_first_param));

    gp_Vec d1u, d1v, d2u, d2v, d2uv;
    m_surface->D2(uv.X(), uv.Y(), point, d1u, d1v, d2u, d2v, d2uv);

    if (m_edge_on_u_iso) {
        d1 = m_cross_sign * d1u;
        d2 = d2u;
    }
    else {
        d1 = m_cross_sign * d1v;
        d2 = d2v;
    }
}

BlendSurface::BlendSurface(BlendSurfaceConnection const& start, BlendSurfaceConnection const& end, unsigned int num_samples)
    : m_start(start)
    , m_end(end)
    , m_num_samples(num_samples)
    , m_degree(static_cast<int>(start.m_continuity) + static_cast<int>(end.m_continuity) + 1)
    , m_reverse_end(false)
{
    if (m_num_samples < 2) {
        throw geoml::Error("The number of samples along the edges must be at least 2", MATH_ERROR);
    }

    // match the edge directions such that the end points of both edges are close to each other
    gp_Pnt s0 = m_start.point(0.), s1 = m_start.point(1.);
    gp_Pnt e0 = m_end.point(0.), e1 = m_end.point(1.);
    m_reverse_end = s0.Distance(e1) + s1.Distance(e0) < s0.Distance(e0) + s1.Distance(e1);
}

gp_Pnt BlendSurface::compute_control_point(int index, BlendSurfaceConnection const& side, Standard_Real s,
                                           Standard_Real gap) const
{
    gp_Pnt point;
    gp_Vec d1, d2;
    side.cross_derivatives(s, point, d1, d2);

    if (index == 0) {
        return point;
    }

    if (d1.SquareMagnitude() < Precision::SquareConfusion()) {
        throw geoml::Error("Vanishing cross derivative along the edge to blend, the face is degenerated there", MATH_ERROR);
    }

    // Reparametrize the cross-boundary curve of the face such that its speed is gap / degree.
    // Then beta = gamma = 1 spreads the control points evenly over the gap, independent of the
    // parametrization of the face. The curvature is invariant under this reparametrization.
    const Standard_Real scale = gap / (m_degree * d1.Magnitude());
    d1 *= scale;
    d2 *= scale * scale;

    // d1 points away from the face, so the outward direction continues the face beyond the edge
    Standard_Real sign = side.m_outward_direction ? 1. : -1.;

    if (index == 1) {
        return point.Translated(sign * side.m_beta * d1);
    }

    if (index == 2) {
        gp_Vec displacement = (side.m_beta * side.m_beta * m_degree / (m_degree - 1)) * d2;
        gp_Vec h1 = displacement - (displacement.Dot(d1) / d1.SquareMagnitude()) * d1;
        gp_Vec h2 = 2. * sign * side.m_gamma * side.m_beta * d1;
        return point.Translated(h1 + h2);
    }

    throw geoml::Error("The index is not equal to 0, 1 or 2.", INDEX_ERROR);
}

std::vector<gp_Pnt> BlendSurface::control_points_at(Standard_Real s) const
{
    Standard_Real s_end = m_reverse_end ? 1. - s : s;

    // the width of the gap between the two edges at this sample
    const Standard_Real gap = m_start.point(s).Distance(m_end.point(s_end));
    const bool needs_tangents = m_start.m_continuity != GContinuity::G0 || m_end.m_continuity != GContinuity::G0;
    if (needs_tangents && gap < Precision::Confusion()) {
        throw geoml::Error("The edges to blend touch each other, a G1 or G2 blend surface cannot be built there", MATH_ERROR);
    }

    std::vector<gp_Pnt> cp_vec;
    cp_vec.reserve(m_degree + 1);

    for (int i = 0; i <= static_cast<int>(m_start.m_continuity); ++i) {
        cp_vec.push_back(compute_control_point(i, m_start, s, gap));
    }

    for (int i = static_cast<int>(m_end.m_continuity); i >= 0; --i) {
        cp_vec.push_back(compute_control_point(i, m_end, s_end, gap));
    }

    return cp_vec;
}

Handle(Geom_BSplineSurface) BlendSurface::surface()
{
    const int n_rows = m_degree + 1;

    // rows[j][k]: control point j of the cross-boundary Bezier curve at sample k
    std::vector<Handle(TColgp_HArray1OfPnt)> rows;
    for (int j = 0; j < n_rows; ++j) {
        rows.push_back(new TColgp_HArray1OfPnt(1, static_cast<int>(m_num_samples)));
    }

    std::vector<double> params(m_num_samples);
    for (unsigned int k = 0; k < m_num_samples; ++k) {
        params[k] = static_cast<double>(k) / (m_num_samples - 1);
        std::vector<gp_Pnt> cps = control_points_at(params[k]);
        for (int j = 0; j < n_rows; ++j) {
            rows[j]->SetValue(static_cast<int>(k) + 1, cps[j]);
        }
    }

    // interpolate each row along the edges, all with the same parameters and therefore the same knots
    std::vector<Handle(Geom_BSplineCurve)> row_curves;
    for (int j = 0; j < n_rows; ++j) {
        row_curves.push_back(PointsToBSplineInterpolation(rows[j], params, 3).Curve());
    }

    const Handle(Geom_BSplineCurve)& reference = row_curves.front();
    for (auto const& curve : row_curves) {
        bool compatible = curve->NbPoles() == reference->NbPoles() && curve->NbKnots() == reference->NbKnots() &&
                          curve->Degree() == reference->Degree();
        for (int i = 1; compatible && i <= reference->NbKnots(); ++i) {
            compatible = std::abs(curve->Knot(i) - reference->Knot(i)) < Precision::PConfusion() &&
                         curve->Multiplicity(i) == reference->Multiplicity(i);
        }
        if (!compatible) {
            throw geoml::Error("Interpolated rows of the blend surface have incompatible knot vectors", MATH_ERROR);
        }
    }

    TColgp_Array2OfPnt poles(1, reference->NbPoles(), 1, n_rows);
    for (int j = 0; j < n_rows; ++j) {
        for (int i = 1; i <= reference->NbPoles(); ++i) {
            poles.SetValue(i, j + 1, row_curves[j]->Pole(i));
        }
    }

    TColStd_Array1OfReal v_knots(1, 2);
    v_knots.SetValue(1, 0.);
    v_knots.SetValue(2, 1.);
    TColStd_Array1OfInteger v_mults(1, 2);
    v_mults.SetValue(1, n_rows);
    v_mults.SetValue(2, n_rows);

    return new Geom_BSplineSurface(poles, reference->Knots(), v_knots, reference->Multiplicities(), v_mults,
                                   reference->Degree(), m_degree);
}

TopoDS_Face BlendSurface::blend_surface()
{
    return SurfaceToFace(surface(), Precision::Confusion());
}

TopoDS_Face blend_surface(BlendSurfaceConnection const& start, BlendSurfaceConnection const& end, unsigned int num_samples)
{
    BlendSurface my_blend_surface(start, end, num_samples);
    return my_blend_surface.blend_surface();
}

} // namespace geoml

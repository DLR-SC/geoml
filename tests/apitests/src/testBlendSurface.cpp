#include <geoml/surfaces/BlendSurface.h>
#include <geoml/error.h>

#include <gtest/gtest.h>

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Tool.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Curve.hxx>
#include <GeomLProp_CLProps.hxx>
#include <GeomLProp_SLProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Ax3.hxx>
#include <gp_Pln.hxx>

#include <cmath>

namespace
{

const double pi = 3.14159265358979323846;

// returns the edge of face whose midpoint is closest to point
TopoDS_Edge find_edge(TopoDS_Face const& face, gp_Pnt const& point)
{
    TopoDS_Edge result;
    double best = 1e100;
    for (TopExp_Explorer explorer(face, TopAbs_EDGE); explorer.More(); explorer.Next()) {
        TopoDS_Edge edge = TopoDS::Edge(explorer.Current());
        double first, last;
        Handle(Geom_Curve) curve = BRep_Tool::Curve(edge, first, last);
        double distance = curve->Value(0.5 * (first + last)).Distance(point);
        if (distance < best) {
            best = distance;
            result = edge;
        }
    }
    return result;
}

double distance_to_shape(gp_Pnt const& point, TopoDS_Shape const& shape)
{
    BRepExtrema_DistShapeShape dist(BRepBuilderAPI_MakeVertex(point).Vertex(), shape);
    return dist.Value();
}

gp_Dir surface_normal(Handle(Geom_Surface) const& surface, double u, double v)
{
    GeomLProp_SLProps props(surface, u, v, 1, 1e-9);
    return props.Normal();
}

} // namespace

class FacesToBlend : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // quarter cylinder with radius 1 around the z-axis, u = angle in [0, pi/2], v = z in [0, 1]
        Handle(Geom_CylindricalSurface) cylinder = new Geom_CylindricalSurface(gp_Ax3(gp::XOY()), 1.);
        cylinder_face = BRepBuilderAPI_MakeFace(cylinder, 0., pi / 2., 0., 1., 1e-7).Face();
        // straight edge at angle pi/2, i.e. through (0, 1, z)
        cylinder_edge = find_edge(cylinder_face, gp_Pnt(0., 1., 0.5));

        // planar face y = 3, x in [-3, -2], z in [0, 1]; u runs along -x, v along -z
        gp_Pln plane(gp_Ax3(gp_Pnt(-2., 3., 0.), gp_Dir(0., -1., 0.), gp_Dir(-1., 0., 0.)));
        plane_face = BRepBuilderAPI_MakeFace(plane, 0., 1., -1., 0.).Face();
        // edge at u = 0, i.e. through (-2, 3, z)
        plane_edge = find_edge(plane_face, gp_Pnt(-2., 3., 0.5));
    }

    TopoDS_Face cylinder_face;
    TopoDS_Edge cylinder_edge;
    TopoDS_Face plane_face;
    TopoDS_Edge plane_edge;
};

TEST_F(FacesToBlend, g0_boundaries_match_edges)
{
    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G0);
    geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G0);

    Handle(Geom_BSplineSurface) surface = geoml::BlendSurface(start, end).surface();

    EXPECT_EQ(surface->VDegree(), 1);

    for (double u : {0., 0.13, 0.5, 0.77, 1.}) {
        EXPECT_LT(distance_to_shape(surface->Value(u, 0.), cylinder_edge), 1e-7);
        EXPECT_LT(distance_to_shape(surface->Value(u, 1.), plane_edge), 1e-7);
    }

    // the corners of matching edge ends are connected
    gp_Pnt corner_start = surface->Value(0., 0.);
    gp_Pnt corner_end = surface->Value(0., 1.);
    EXPECT_NEAR(corner_start.Z(), corner_end.Z(), 1e-7);
}

TEST_F(FacesToBlend, g1_tangent_planes_match)
{
    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G1);
    geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G1);

    Handle(Geom_BSplineSurface) surface = geoml::BlendSurface(start, end).surface();
    EXPECT_EQ(surface->VDegree(), 3);

    Handle(Geom_Surface) cylinder = BRep_Tool::Surface(cylinder_face);
    Handle(Geom_Surface) plane = BRep_Tool::Surface(plane_face);

    for (double u : {0., 0.25, 0.5, 0.8, 1.}) {
        gp_Pnt p0 = surface->Value(u, 0.);
        gp_Dir n_blend_start = surface_normal(surface, u, 0.);
        gp_Dir n_cylinder = surface_normal(cylinder, pi / 2., p0.Z());
        EXPECT_LT(gp_Vec(n_blend_start).Crossed(gp_Vec(n_cylinder)).Magnitude(), 1e-6);

        gp_Pnt p1 = surface->Value(u, 1.);
        gp_Dir n_blend_end = surface_normal(surface, u, 1.);
        gp_Dir n_plane = surface_normal(plane, 0., -p1.Z());
        EXPECT_LT(gp_Vec(n_blend_end).Crossed(gp_Vec(n_plane)).Magnitude(), 1e-6);
    }

    // the blend continues the cylinder beyond its edge: it starts in -x direction
    gp_Pnt p;
    gp_Vec du, dv;
    surface->D1(0.5, 0., p, du, dv);
    EXPECT_LT(dv.X(), 0.);
}

TEST_F(FacesToBlend, beta_is_relative_to_gap)
{
    // at u = 0.5 the blend connects (0, 1, 0.5) on the cylinder with (-2, 3, 0.5) on the plane
    const double gap = std::sqrt(8.);

    for (double beta : {1., 0.5, 2.}) {
        geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G1, true, beta);
        geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G1, true, beta);

        Handle(Geom_BSplineSurface) surface = geoml::BlendSurface(start, end).surface();

        // for a Bezier curve of degree n, the start derivative is n * (P1 - P0) = n * beta * gap / n
        gp_Pnt p;
        gp_Vec du, dv_start, dv_end;
        surface->D1(0.5, 0., p, du, dv_start);
        EXPECT_NEAR(dv_start.Magnitude(), beta * gap, 1e-9);
        surface->D1(0.5, 1., p, du, dv_end);
        EXPECT_NEAR(dv_end.Magnitude(), beta * gap, 1e-9);
    }
}

TEST_F(FacesToBlend, g2_cross_curvature_matches)
{
    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G2);
    geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G0);

    Handle(Geom_BSplineSurface) surface = geoml::BlendSurface(start, end, 21).surface();
    EXPECT_EQ(surface->VDegree(), 3);

    // u = k / 20 are sample parameters, where the cross-boundary curves are exact
    for (double u : {0., 0.25, 0.5, 1.}) {
        Handle(Geom_Curve) cross_curve = surface->UIso(u);
        GeomLProp_CLProps props(cross_curve, 0., 2, 1e-9);
        EXPECT_NEAR(props.Curvature(), 1., 1e-6);
    }
}

TEST_F(FacesToBlend, g2_on_both_sides)
{
    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G2, true, 0.8, 1.2);
    geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G2);

    Handle(Geom_BSplineSurface) surface = geoml::BlendSurface(start, end).surface();
    EXPECT_EQ(surface->VDegree(), 5);

    GeomLProp_CLProps props_start(surface->UIso(0.5), 0., 2, 1e-9);
    EXPECT_NEAR(props_start.Curvature(), 1., 1e-6);

    GeomLProp_CLProps props_end(surface->UIso(0.5), 1., 2, 1e-9);
    EXPECT_NEAR(props_end.Curvature(), 0., 1e-6);
}

TEST_F(FacesToBlend, reversed_end_edge_is_matched)
{
    // planar face with u along -z and v along -x: its edge (-2, 3, z) runs from z = 1 to z = 0
    gp_Pln plane(gp_Ax3(gp_Pnt(-2., 3., 1.), gp_Dir(0., 1., 0.), gp_Dir(0., 0., -1.)));
    TopoDS_Face reversed_face = BRepBuilderAPI_MakeFace(plane, 0., 1., 0., 1.).Face();
    TopoDS_Edge reversed_edge = find_edge(reversed_face, gp_Pnt(-2., 3., 0.5));

    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G1);
    geoml::BlendSurfaceConnection end(reversed_face, reversed_edge, geoml::GContinuity::G1);

    Handle(Geom_BSplineSurface) surface = geoml::BlendSurface(start, end).surface();

    for (double u : {0., 0.3, 1.}) {
        EXPECT_NEAR(surface->Value(u, 0.).Z(), surface->Value(u, 1.).Z(), 1e-7);
    }
}

TEST_F(FacesToBlend, free_function_returns_face)
{
    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G1);
    geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G2);

    TopoDS_Face face = geoml::blend_surface(start, end);
    EXPECT_FALSE(face.IsNull());
    EXPECT_FALSE(Handle(Geom_BSplineSurface)::DownCast(BRep_Tool::Surface(face)).IsNull());
}

TEST_F(FacesToBlend, edge_not_in_face_throws)
{
    EXPECT_THROW(geoml::BlendSurfaceConnection(cylinder_face, plane_edge, geoml::GContinuity::G1), geoml::Error);
}

TEST_F(FacesToBlend, too_few_samples_throws)
{
    geoml::BlendSurfaceConnection start(cylinder_face, cylinder_edge, geoml::GContinuity::G1);
    geoml::BlendSurfaceConnection end(plane_face, plane_edge, geoml::GContinuity::G1);
    EXPECT_THROW(geoml::BlendSurface(start, end, 1), geoml::Error);
}

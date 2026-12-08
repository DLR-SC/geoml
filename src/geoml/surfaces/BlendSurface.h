/*
* Copyright (C) 2026 German Aerospace Center (DLR/SC)
*
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
* You may obtain a copy of the License at
*
*     http://www.apache.org/licenses/LICENSE-2.0
*
* Unless required by applicable law or agreed to in writing, software
* distributed under the License is distributed on an "AS IS" BASIS,
* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
* See the License for the specific language governing permissions and
* limitations under the License.
*/
/**
* @file
* @brief  Implementation of a blend surface bridging two faces.
*/
#pragma once

#include <geoml/geoml.h>

#include "geoml/Continuity.h"

#include <TopoDS_Face.hxx>
#include <TopoDS_Edge.hxx>
#include <Geom_Surface.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom2d_Curve.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <vector>

namespace geoml
{

/**
 * @brief The BlendSurfaceConnection class contains the information a blend surface needs to
 * connect to a given face along one of its boundary edges.
 *
 * It is the surface counterpart of geoml::BlendCurveConnection: along the edge, the blend surface behaves
 * like a family of blend curves that leave the face across the edge.
 *
 * The edge must be a boundary edge of the face that lies on an isoparametric line of the face's
 * underlying surface (u = const or v = const), as it is the case for the boundary edges of untrimmed
 * B-spline patches. The derivatives across the edge are taken in the parameter direction that is
 * constant along the edge.
 *
 * @param face The face to be blended
 * @param edge A boundary edge of face along which the blend surface attaches
 * @param continuity The geometric continuity across the edge: geoml::GContinuity::G0, geoml::GContinuity::G1 or
 *                   geoml::GContinuity::G2. G1 means the tangent planes match along the edge. G2 additionally matches
 *                   the curvature of the cross-boundary curves.
 * @param outward_direction Only relevant for G1 or higher. If true (default value), the blend surface continues
 *                          the face beyond the edge, away from the face. If false, it starts by folding back over the face.
 * @param beta Only relevant for G1 or higher. The second row of control points lies at the distance
 *             beta * gap / degree from the edge, in the face's tangent direction across the edge. Here gap is the
 *             distance between the two edges at that point and degree is the degree of the blend surface across
 *             the gap. Unlike beta in geoml::BlendCurveConnection, it does not depend on the parametrization
 *             of the face: with beta = gamma = 1 (default values), the control points are spread evenly over the gap.
 *             Larger values make the blend follow the face further, smaller values turn it sooner.
 * @param gamma Only relevant for G2. The third row of control points lies at the tangential distance
 *              2 * gamma * beta * gap / degree from the edge.
 */
class BlendSurfaceConnection
{
public:

    GEOML_API_EXPORT BlendSurfaceConnection(TopoDS_Face const& face, TopoDS_Edge const& edge, GContinuity continuity,
                                            bool outward_direction = true, Standard_Real beta = 1., Standard_Real gamma = 1.);

    /**
     * @brief Returns the point on the edge at the normalized edge parameter s in [0, 1].
     */
    GEOML_API_EXPORT gp_Pnt point(Standard_Real s) const;

    /**
     * @brief Evaluates the face at the normalized edge parameter s in [0, 1].
     *
     * @param s Normalized parameter along the edge
     * @param point The point on the edge
     * @param d1 The first derivative across the edge, pointing away from the face
     * @param d2 The second derivative across the edge
     */
    GEOML_API_EXPORT void cross_derivatives(Standard_Real s, gp_Pnt& point, gp_Vec& d1, gp_Vec& d2) const;

    GContinuity m_continuity;
    Standard_Real m_beta;
    Standard_Real m_gamma;
    bool m_outward_direction;

    Handle(Geom_Surface) m_surface;
    Handle(Geom2d_Curve) m_pcurve;
    Standard_Real m_edge_first_param;
    Standard_Real m_edge_last_param;

    // true if the edge lies on u = const, false if it lies on v = const
    bool m_edge_on_u_iso;
    // +1 if leaving the face across the edge means increasing the cross parameter, -1 otherwise
    Standard_Real m_cross_sign;

private:

    GEOML_API_EXPORT void classify_edge(TopoDS_Face const& face);
};

/**
 * @brief The class BlendSurface takes two BlendSurfaceConnections and computes a B-spline surface that
 * bridges the two edges with the requested continuities.
 *
 * The blend surface is a Bezier patch in v (v = 0 on the start edge, v = 1 on the end edge) whose degree is
 * continuity(start) + continuity(end) + 1. Along the edges (u), each row of control points is computed
 * at num_samples points like the control points of geoml::BlendCurve and is interpolated by a cubic B-spline.
 * The boundary conditions therefore hold exactly at the sample points and up to the interpolation error in between.
 *
 * The two edges are matched start to start, unless matching the start of one with the end of the other
 * gives closer endpoints; then the end edge is traversed in reverse.
 */
class BlendSurface
{
public:

    /**
     * @brief Constructs a BlendSurface object from two BlendSurfaceConnections.
     *
     * @param start The BlendSurfaceConnection specifying the start (v = 0) of the blend surface
     * @param end The BlendSurfaceConnection specifying the end (v = 1) of the blend surface
     * @param num_samples The number of sample points along the edges, at least 2
     */
    GEOML_API_EXPORT BlendSurface(BlendSurfaceConnection const& start, BlendSurfaceConnection const& end,
                                  unsigned int num_samples = 21);

    /**
     * @brief Returns the blend surface as a B-spline surface.
     */
    GEOML_API_EXPORT Handle(Geom_BSplineSurface) surface();

    /**
     * @brief Returns the blend surface as a face.
     */
    GEOML_API_EXPORT TopoDS_Face blend_surface();

private:

    GEOML_API_EXPORT std::vector<gp_Pnt> control_points_at(Standard_Real s) const;

    GEOML_API_EXPORT gp_Pnt compute_control_point(int index, BlendSurfaceConnection const& side, Standard_Real s,
                                                  Standard_Real gap) const;

    BlendSurfaceConnection m_start;
    BlendSurfaceConnection m_end;
    unsigned int m_num_samples;
    int m_degree;
    bool m_reverse_end;
};

/**
 * @brief The free function blend_surface returns a blend face according to the specifications in the
 * BlendSurfaceConnections of its arguments.
 */
GEOML_API_EXPORT TopoDS_Face blend_surface(BlendSurfaceConnection const& start, BlendSurfaceConnection const& end,
                                           unsigned int num_samples = 21);

} // namespace geoml

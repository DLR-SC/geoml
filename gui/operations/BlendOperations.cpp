// geoml/curves/BlendCurve.h and geoml/surfaces/BlendSurface.h

#include "operations/Operations.h"

#include <geoml/curves/BlendCurve.h>
#include <geoml/surfaces/BlendSurface.h>

#include <memory>

namespace gui
{

namespace
{

std::vector<ParamSpec> curveConnectionParams(std::string const& prefix, gp_Pnt nearPoint)
{
    return {
        param::ref(prefix + "edge", "The edge to blend (pick one in the 3D view)", TopAbs_EDGE),
        param::point(prefix + "near_connection_point", nearPoint,
                     "The blend attaches to the edge vertex closest to this point"),
        param::continuity(prefix + "continuity", geoml::GContinuity::G1, "Geometric continuity at the edge"),
        param::boolean(prefix + "outward_direction", true, "Continue the edge beyond its end"),
        param::real(prefix + "beta", 1.0, "Distance of the second control point", 0, 5, true),
        param::real(prefix + "gamma", 1.0, "Tangential distance of the third control point (G2)", 0, 5, true),
    };
}

std::vector<ParamSpec> surfaceConnectionParams(std::string const& prefix)
{
    return {
        param::ref(prefix + "face", "The face to blend (pick one in the 3D view)", TopAbs_FACE),
        param::ref(prefix + "edge", "A boundary edge of the face (pick one in the 3D view)", TopAbs_EDGE),
        param::continuity(prefix + "continuity", geoml::GContinuity::G1, "Geometric continuity across the edge"),
        param::boolean(prefix + "outward_direction", true, "Continue the face beyond the edge"),
        param::real(prefix + "beta", 1.0, "Distance of the second control row, relative to gap / degree", 0, 3, true),
        param::real(prefix + "gamma", 1.0, "Tangential distance of the third control row (G2)", 0, 3, true),
    };
}

std::shared_ptr<geoml::BlendCurveConnection> curveConnection(Arguments const& a, std::string const& prefix)
{
    return std::make_shared<geoml::BlendCurveConnection>(
        a.edge(prefix + "edge"), a.point(prefix + "near_connection_point"), a.continuity(prefix + "continuity"),
        a.boolean(prefix + "outward_direction"), a.real(prefix + "beta"), a.real(prefix + "gamma"));
}

std::shared_ptr<geoml::BlendSurfaceConnection> surfaceConnection(Arguments const& a, std::string const& prefix)
{
    return std::make_shared<geoml::BlendSurfaceConnection>(
        a.face(prefix + "face"), a.edge(prefix + "edge"), a.continuity(prefix + "continuity"),
        a.boolean(prefix + "outward_direction"), a.real(prefix + "beta"), a.real(prefix + "gamma"));
}

template <typename T>
std::vector<T> concat(std::vector<T> a, std::vector<T> const& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

} // namespace

void registerBlendOperations(OperationRegistry& r)
{
    // ---- blend curves

    addOperation(
        r, "Blending", "BlendCurveConnection",
        "BlendCurveConnection(edge, near_connection_point, continuity, outward_direction, beta, gamma)",
        "Describes how a blend curve connects to an edge. Use it as input of BlendCurve / blend_curve.",
        curveConnectionParams("", gp_Pnt(0, 0, 0)),
        [](Arguments const& a) -> OperationResult {
            OperationResult result(curveConnection(a, ""));
            result.shape = a.shape("edge");
            return result;
        });

    addOperation(
        r, "Blending", "BlendCurve", "TopoDS_Edge BlendCurve(start, end).blend_curve()",
        "Computes the blend curve between two BlendCurveConnections.",
        {
            param::ref("start", "The BlendCurveConnection at the start"),
            param::ref("end", "The BlendCurveConnection at the end"),
        },
        [](Arguments const& a) -> OperationResult {
            geoml::BlendCurve blend(*a.blendCurveConnection("start"), *a.blendCurveConnection("end"));
            return geoml::Shape(blend.blend_curve());
        });

    addOperation(
        r, "Blending", "blend_curve", "TopoDS_Edge blend_curve(start, end)",
        "Free function: the blend curve between two BlendCurveConnections.",
        {
            param::ref("start", "The BlendCurveConnection at the start"),
            param::ref("end", "The BlendCurveConnection at the end"),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::blend_curve(*a.blendCurveConnection("start"), *a.blendCurveConnection("end")));
        });

    addOperation(
        r, "Blending", "blend_curve (all parameters)",
        "blend_curve(BlendCurveConnection(start_...), BlendCurveConnection(end_...))",
        "Blend curve with the parameters of both connections in one place - handy for experimenting.\n"
        "Drag the beta / gamma sliders and watch the blend change.",
        concat(curveConnectionParams("start_", gp_Pnt(0, 0, 0)), curveConnectionParams("end_", gp_Pnt(0, 0, 0))),
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::blend_curve(*curveConnection(a, "start_"), *curveConnection(a, "end_")));
        });

    // ---- blend surfaces

    addOperation(
        r, "Blending", "BlendSurfaceConnection",
        "BlendSurfaceConnection(face, edge, continuity, outward_direction, beta, gamma)",
        "Describes how a blend surface connects to a face along one of its boundary edges.\n"
        "The edge must lie on an isoparametric line of the face's surface (e.g. a boundary of a B-spline patch).\n"
        "Use it as input of BlendSurface / blend_surface.",
        surfaceConnectionParams(""),
        [](Arguments const& a) -> OperationResult {
            OperationResult result(surfaceConnection(a, ""));
            result.shape = a.shape("edge");
            return result;
        });

    addOperation(
        r, "Blending", "BlendSurface", "Handle(Geom_BSplineSurface) BlendSurface(start, end, num_samples).surface()",
        "Computes the blend surface between two BlendSurfaceConnections, as a B-spline surface.",
        {
            param::ref("start", "The BlendSurfaceConnection at v = 0"),
            param::ref("end", "The BlendSurfaceConnection at v = 1"),
            param::integer("num_samples", 21, "Samples along the edges", 2, 500),
        },
        [](Arguments const& a) -> OperationResult {
            geoml::BlendSurface blend(*a.blendSurfaceConnection("start"), *a.blendSurfaceConnection("end"),
                                      static_cast<unsigned int>(a.integer("num_samples")));
            return Handle(Geom_Surface)(blend.surface());
        });

    addOperation(
        r, "Blending", "blend_surface", "TopoDS_Face blend_surface(start, end, num_samples)",
        "Free function: the blend face between two BlendSurfaceConnections.",
        {
            param::ref("start", "The BlendSurfaceConnection at v = 0"),
            param::ref("end", "The BlendSurfaceConnection at v = 1"),
            param::integer("num_samples", 21, "Samples along the edges", 2, 500),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::blend_surface(*a.blendSurfaceConnection("start"),
                                                     *a.blendSurfaceConnection("end"),
                                                     static_cast<unsigned int>(a.integer("num_samples"))));
        });

    auto params = concat(surfaceConnectionParams("start_"), surfaceConnectionParams("end_"));
    params.push_back(param::integer("num_samples", 21, "Samples along the edges", 2, 500));
    addOperation(
        r, "Blending", "blend_surface (all parameters)",
        "blend_surface(BlendSurfaceConnection(start_...), BlendSurfaceConnection(end_...), num_samples)",
        "Blend surface with the parameters of both connections in one place - handy for experimenting.\n"
        "Drag the beta / gamma sliders, switch continuities and watch the blend change. "
        "Turn on View > Control nets to see the control points.",
        params,
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::blend_surface(*surfaceConnection(a, "start_"), *surfaceConnection(a, "end_"),
                                                     static_cast<unsigned int>(a.integer("num_samples"))));
        });
}

} // namespace gui

// geoml/transformations/Transform.h and geoml/transformations/transformations.h

#include "operations/Operations.h"

#include <geoml/transformations/Transform.h>
#include <geoml/transformations/transformations.h>

#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Trsf.hxx>

#include <memory>
#include <stdexcept>

namespace gui
{

namespace
{
OperationResult transformResult(geoml::Transform const& t)
{
    return std::make_shared<geoml::Transform>(t);
}

double toRadians(double degrees)
{
    return degrees * M_PI / 180.;
}
} // namespace

void registerTransformOperations(OperationRegistry& r)
{
    char const* cat = "Transformations";

    // ---- constructing Transform objects

    addOperation(
        r, cat, "Transform (identity)", "Transform()", "The identity transformation.", {},
        [](Arguments const&) -> OperationResult { return transformResult(geoml::Transform()); });

    addOperation(
        r, cat, "Transform (translation)", "Transform(const gp_Vec& translation)", "A translation.",
        {param::vector("translation", gp_Vec(1, 0, 0), "Translation vector")},
        [](Arguments const& a) -> OperationResult { return transformResult(geoml::Transform(a.vector("translation"))); });

    addOperation(
        r, cat, "Transform (rotation)", "Transform(const gp_Trsf& trans)   with gp_Trsf::SetRotation",
        "A rotation around an axis.",
        {
            param::point("axis_point", gp_Pnt(0, 0, 0), "A point on the axis"),
            param::vector("axis_direction", gp_Vec(0, 0, 1), "Axis direction"),
            param::real("angle_degrees", 45, "Rotation angle in degrees", -360, 360, true),
        },
        [](Arguments const& a) -> OperationResult {
            gp_Trsf t;
            t.SetRotation(gp_Ax1(a.point("axis_point"), gp_Dir(a.vector("axis_direction"))),
                          toRadians(a.real("angle_degrees")));
            return transformResult(geoml::Transform(t));
        });

    addOperation(
        r, cat, "Transform (scaling)", "Transform(const gp_Trsf& trans)   with gp_Trsf::SetScale",
        "A uniform scaling around a center point.",
        {
            param::point("center", gp_Pnt(0, 0, 0), "Center of the scaling"),
            param::real("factor", 2, "Scale factor", 1e-6, 1e6),
        },
        [](Arguments const& a) -> OperationResult {
            gp_Trsf t;
            t.SetScale(a.point("center"), a.real("factor"));
            return transformResult(geoml::Transform(t));
        });

    addOperation(
        r, cat, "Transform (mirror)", "Transform(const gp_Trsf& trans)   with gp_Trsf::SetMirror(gp_Ax2)",
        "A mirroring at a plane.",
        {
            param::point("plane_point", gp_Pnt(0, 0, 0), "A point of the mirror plane"),
            param::vector("plane_normal", gp_Vec(1, 0, 0), "Normal of the mirror plane"),
        },
        [](Arguments const& a) -> OperationResult {
            gp_Trsf t;
            t.SetMirror(gp_Ax2(a.point("plane_point"), gp_Dir(a.vector("plane_normal"))));
            return transformResult(geoml::Transform(t));
        });

    addOperation(
        r, cat, "Transform (general matrix)", "Transform(const gp_GTrsf& ocMatrix)",
        "A general affine transformation, e.g. a non-uniform scaling.\n"
        "Enter the 3x4 matrix [A | t], one row per line: a11 a12 a13 t1.",
        {param::realGrid("matrix", "2 0 0 0\n0 1 0 0\n0 0 1 0", "3 rows with 4 values")},
        [](Arguments const& a) -> OperationResult {
            RealGrid m = a.realGrid("matrix");
            if (m.rowLength() != 3 || m.colLength() != 4) {
                throw std::runtime_error("the matrix needs 3 rows with 4 values");
            }
            gp_GTrsf g;
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 4; ++j) {
                    g.SetValue(i + 1, j + 1, m.at(i, j));
                }
            }
            return transformResult(geoml::Transform(g));
        });

    addOperation(
        r, cat, "operator* (compose)", "Transform operator*(const Transform& a, const Transform& b)",
        "Composes two transformations: (a * b)(x) = a(b(x)).",
        {param::ref("a", "Applied second"), param::ref("b", "Applied first")},
        [](Arguments const& a) -> OperationResult { return transformResult(a.transform("a") * a.transform("b")); });

    addOperation(
        r, cat, "pre_multiply", "void Transform::pre_multiply(const Transform& aTrans)",
        "Returns a copy of 'transform' pre-multiplied by 'other'.",
        {param::ref("transform", "The transformation"), param::ref("other", "The transformation to pre-multiply")},
        [](Arguments const& a) -> OperationResult {
            geoml::Transform t = a.transform("transform");
            t.pre_multiply(a.transform("other"));
            return transformResult(t);
        });

    // ---- applying Transform objects

    addOperation(
        r, cat, "apply to shape", "TopoDS_Shape Transform::operator()(const TopoDS_Shape& shape) const",
        "Applies a transformation to a shape.",
        {param::ref("transform", "The transformation"), param::ref("shape", "The shape")},
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(a.transform("transform")(a.shape("shape").shape()));
        },
        {"shape"});

    addOperation(
        r, cat, "apply to surface", "Handle(Geom_Surface) Transform::operator()(const Handle(Geom_Surface)& surf) const",
        "Applies a transformation to a surface.",
        {param::ref("transform", "The transformation"), param::ref("surface", "A surface or a face", TopAbs_FACE)},
        [](Arguments const& a) -> OperationResult { return a.transform("transform")(a.surface("surface")); },
        {"surface"});

    addOperation(
        r, cat, "apply to point", "gp_Pnt Transform::operator()(const gp_Pnt& point) const",
        "Applies a transformation to a point.",
        {param::ref("transform", "The transformation"), param::point("point", gp_Pnt(1, 0, 0), "The point")},
        [](Arguments const& a) -> OperationResult { return a.transform("transform")(a.point("point")); });

    addOperation(
        r, cat, "apply to vector", "gp_Vec Transform::operator()(const gp_Vec& vec) const",
        "Applies a transformation to a vector.",
        {param::ref("transform", "The transformation"), param::vector("vector", gp_Vec(1, 0, 0), "The vector")},
        [](Arguments const& a) -> OperationResult { return a.transform("transform")(a.vector("vector")); });

    // ---- free functions

    addOperation(
        r, cat, "translate (shape)",
        "TopoDS_Shape translate(TopoDS_Shape const& origin, gp_Vec const& direction, double factor)",
        "Translates a shape by factor * direction.",
        {
            param::ref("origin", "The shape to translate"),
            param::vector("direction", gp_Vec(1, 0, 0), "Direction"),
            param::real("factor", 1, "Factor", -100, 100, true),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(geoml::translate(a.shape("origin").shape(), a.vector("direction"), a.real("factor")));
        },
        {"origin"});

    addOperation(
        r, cat, "translate (point)", "gp_Pnt translate(gp_Pnt const& origin, gp_Vec const& direction, double factor)",
        "Translates a point by factor * direction.",
        {
            param::point("origin", gp_Pnt(0, 0, 0), "The point"),
            param::vector("direction", gp_Vec(1, 0, 0), "Direction"),
            param::real("factor", 1, "Factor", -100, 100, true),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::translate(a.point("origin"), a.vector("direction"), a.real("factor"));
        });

    addOperation(
        r, cat, "translate (points)",
        "std::vector<gp_Pnt> translate(std::vector<gp_Pnt> const& origin, gp_Vec const& direction, double factor)",
        "Translates points by factor * direction.",
        {
            param::pointList("origin", {gp_Pnt(0, 0, 0), gp_Pnt(1, 0, 0)}, "One point per line"),
            param::vector("direction", gp_Vec(0, 1, 0), "Direction"),
            param::real("factor", 1, "Factor", -100, 100, true),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::translate(a.pointList("origin"), a.vector("direction"), a.real("factor"));
        });

    addOperation(
        r, cat, "repeat_shape",
        "TopoDS_Compound repeat_shape(TopoDS_Shape const& origin, Transform const& trans, int n_repeats)",
        "Repeats a shape by applying a transformation again and again.",
        {
            param::ref("origin", "The shape to repeat"),
            param::ref("trans", "The transformation between two copies"),
            param::integer("n_repeats", 3, "Number of repeats", 0, 1000),
        },
        [](Arguments const& a) -> OperationResult {
            return geoml::Shape(
                geoml::repeat_shape(a.shape("origin").shape(), a.transform("trans"), a.integer("n_repeats")));
        },
        {"origin"});
}

} // namespace gui

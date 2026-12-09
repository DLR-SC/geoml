// geoml/naming_choosing/Shape.h and geoml/predicates/predicate_functions.h

#include "operations/Operations.h"

#include <geoml/predicates/predicate_functions.h>

#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS.hxx>

#include <cmath>

#include <memory>
#include <stdexcept>

namespace gui
{

namespace
{

OperationResult predicateResult(geoml::ShapePredicate const& p)
{
    return std::make_shared<geoml::ShapePredicate>(p);
}

ParamSpec maxDepth()
{
    return param::integer("max_depth", 1000000, "Maximum history depth (1000000 = unlimited)", 0, 1000000);
}

using ShapeQuery = bool (*)(geoml::Shape const&, geoml::Shape const&, int);

} // namespace

void registerNamingOperations(OperationRegistry& r)
{
    char const* shapes = "Shape (naming & choosing)";
    char const* preds = "Predicates";

    // ---- Shape construction and sub-shape selection

    addOperation(
        r, shapes, "Shape", "Shape(TopoDS_Shape const& theShape)",
        "Wraps the geometry of an object (or a picked sub-shape) into a new Shape without history.",
        {param::ref("shape", "Any object or sub-shape")},
        [](Arguments const& a) -> OperationResult { return geoml::Shape(a.shape("shape").shape()); });

    addOperation(
        r, shapes, "get_subshapes", "Shape Shape::get_subshapes() const",
        "All sub-shapes of a shape, as a compound.", {param::ref("shape", "The shape")},
        [](Arguments const& a) -> OperationResult { return a.shape("shape").get_subshapes(); });

    addOperation(
        r, shapes, "operator[] (direct sub-shape)", "Shape const& Shape::operator[](int i) const",
        "The i-th direct sub-shape (0-based) of a shape.",
        {param::ref("shape", "The shape"), param::integer("i", 0, "Index, 0-based", 0, 1000000)},
        [](Arguments const& a) -> OperationResult {
            geoml::Shape s = a.shape("shape");
            int i = a.integer("i");
            if (i >= static_cast<int>(s.size())) {
                throw std::runtime_error("the shape has only " + std::to_string(s.size()) + " direct sub-shapes");
            }
            return s[i];
        });

    addOperation(
        r, shapes, "select_subshapes", "Shape Shape::select_subshapes(Pred&& f, int max_depth) const",
        "All sub-shapes satisfying a predicate, as a compound.",
        {
            param::ref("shape", "The shape"),
            param::ref("predicate", "A predicate (see the Predicates category)"),
            param::integer("max_depth", 1000000, "Maximum topology depth", 0, 1000000),
        },
        [](Arguments const& a) -> OperationResult {
            return a.shape("shape").select_subshapes(a.predicate("predicate"), a.integer("max_depth"));
        });

    addOperation(
        r, shapes, "filter", "Shape Shape::filter(Pred&& f) const",
        "The direct sub-shapes satisfying a predicate, e.g. to filter the result of select_subshapes.",
        {param::ref("shape", "The shape"), param::ref("predicate", "A predicate")},
        [](Arguments const& a) -> OperationResult { return a.shape("shape").filter(a.predicate("predicate")); });

    addOperation(
        r, shapes, "unique_element", "Shape Shape::unique_element() const",
        "The single element of a compound (e.g. the result of select_subshapes); fails if there is not exactly one.",
        {param::ref("shape", "The shape")},
        [](Arguments const& a) -> OperationResult { return a.shape("shape").unique_element(); });

    addOperation(
        r, shapes, "unique_element_or", "Shape Shape::unique_element_or(Shape const& other) const",
        "The single element of a compound (e.g. the result of select_subshapes), or 'other' if there is not exactly one.",
        {param::ref("shape", "The shape"), param::ref("other", "The fallback")},
        [](Arguments const& a) -> OperationResult { return a.shape("shape").unique_element_or(a.shape("other")); });

    // ---- tagging (these modify the tags of the input shape, which the result shares)

    addOperation(
        r, shapes, "add_meta_tag", "void Shape::add_meta_tag(std::string const& tag)",
        "Adds a tag to a shape. The result is the same (tagged) shape.",
        {param::ref("shape", "The shape to tag"), param::string("tag", "my-tag", "The tag")},
        [](Arguments const& a) -> OperationResult {
            geoml::Shape s = a.shape("shape");
            s.add_meta_tag(a.string("tag"));
            return s;
        },
        {"shape"});

    addOperation(
        r, shapes, "add_meta_tag_to_subshapes",
        "void Shape::add_meta_tag_to_subshapes(Pred&& f, std::string const& tag)",
        "Tags all sub-shapes satisfying a predicate. The result is the same shape.",
        {
            param::ref("shape", "The shape"),
            param::ref("predicate", "Which sub-shapes to tag"),
            param::string("tag", "my-tag", "The tag"),
        },
        [](Arguments const& a) -> OperationResult {
            geoml::Shape s = a.shape("shape");
            s.add_meta_tag_to_subshapes(a.predicate("predicate"), a.string("tag"));
            return s;
        },
        {"shape"});

    addOperation(
        r, shapes, "add_tag_track", "void Shape::add_tag_track(TagTrack const& tt)   with TagTrack(tag, criterion, remainingSteps)",
        "Adds a tag track: operations on the shape pass the tag on to result sub-shapes satisfying the criterion, "
        "for the given number of steps. The result is the same shape.",
        {
            param::ref("shape", "The shape"),
            param::string("tag", "my-tag", "The tag"),
            param::ref("criterion", "A predicate"),
            param::integer("remainingSteps", 1, "Number of operations the track survives", 0, 1000),
        },
        [](Arguments const& a) -> OperationResult {
            geoml::Shape s = a.shape("shape");
            s.add_tag_track(geoml::TagTrack(a.string("tag"), a.predicate("criterion"), a.integer("remainingSteps")));
            return s;
        },
        {"shape"});

    addOperation(
        r, shapes, "apply_tag_tracks", "void Shape::apply_tag_tracks()",
        "Applies the tag tracks of a shape to its sub-shapes. The result is the same shape.",
        {param::ref("shape", "The shape")},
        [](Arguments const& a) -> OperationResult {
            geoml::Shape s = a.shape("shape");
            s.apply_tag_tracks();
            return s;
        },
        {"shape"});

    // ---- queries; their result is shown as a value

    auto unary = [&](std::string const& name, std::string const& signature, std::string const& doc,
                     std::function<std::string(geoml::Shape const&)> f) {
        addOperation(r, shapes, name, signature, doc, {param::ref("shape", "The shape")},
                     [f](Arguments const& a) -> OperationResult { return f(a.shape("shape")); });
    };
    unary("is_empty", "bool Shape::is_empty() const", "Whether the shape has no sub-shapes.",
          [](geoml::Shape const& s) { return boolText(s.is_empty()); });
    unary("is_null", "bool Shape::is_null() const", "Whether the shape is null.",
          [](geoml::Shape const& s) { return boolText(s.is_null()); });
    unary("has_origin", "bool Shape::has_origin() const", "Whether the shape has a history origin.",
          [](geoml::Shape const& s) { return boolText(s.has_origin()); });
    unary("get_tag_tracks (count)", "std::vector<TagTrack>& Shape::get_tag_tracks()", "Number of tag tracks.",
          [](geoml::Shape const& s) { return std::to_string(s.get_tag_tracks().size()); });

    addOperation(
        r, shapes, "is_type", "bool Shape::is_type(TopAbs_ShapeEnum shape_type) const", "Checks the shape type.",
        {param::ref("shape", "The shape"), param::shapeType("shape_type", TopAbs_FACE, "The type")},
        [](Arguments const& a) -> OperationResult {
            return boolText(a.shape("shape").is_type(a.shapeType("shape_type")));
        });

    addOperation(
        r, shapes, "has_tag", "bool Shape::has_tag(std::string const& tag) const", "Checks for a tag.",
        {param::ref("shape", "The shape"), param::string("tag", "my-tag", "The tag")},
        [](Arguments const& a) -> OperationResult { return boolText(a.shape("shape").has_tag(a.string("tag"))); });

    addOperation(
        r, shapes, "has_subshape_that", "bool Shape::has_subshape_that(Pred&& pred) const",
        "Whether any sub-shape satisfies the predicate.",
        {param::ref("shape", "The shape"), param::ref("predicate", "A predicate")},
        [](Arguments const& a) -> OperationResult {
            return boolText(a.shape("shape").has_subshape_that(a.predicate("predicate")));
        });

    addOperation(
        r, shapes, "size", "size_t Shape::size() const", "Number of direct sub-shapes, e.g. of a selection. The result is a Number that can be wired.",
        {param::ref("shape", "The shape")},
        [](Arguments const& a) -> OperationResult { return static_cast<double>(a.shape("shape").size()); });

    auto binary = [&](std::string const& name, std::string const& signature, std::string const& doc,
                      std::function<bool(geoml::Shape const&, geoml::Shape const&)> f) {
        addOperation(r, shapes, name, signature, doc, {param::ref("shape", "The shape"), param::ref("other", "The other shape")},
                     [f](Arguments const& a) -> OperationResult { return boolText(f(a.shape("shape"), a.shape("other"))); });
    };
    binary("is_same", "bool Shape::is_same(Shape const& other) const", "Whether both are the same shape.",
           [](geoml::Shape const& s, geoml::Shape const& o) { return s.is_same(o); });
    binary("has_subshape", "bool Shape::has_subshape(Shape const& shape) const", "Whether 'other' is a sub-shape.",
           [](geoml::Shape const& s, geoml::Shape const& o) { return s.has_subshape(o); });

    auto history = [&](std::string const& name, std::string const& doc,
                       std::function<bool(geoml::Shape const&, geoml::Shape const&, int)> f) {
        addOperation(r, shapes, name, "bool Shape::" + name + "(Shape const& other, int max_depth) const", doc,
                     {param::ref("shape", "The shape"), param::ref("other", "The other shape"), maxDepth()},
                     [f](Arguments const& a) -> OperationResult {
                         return boolText(f(a.shape("shape"), a.shape("other"), a.integer("max_depth")));
                     });
    };
    history("is_unmodified_descendent_of", "History query.",
            [](geoml::Shape const& s, geoml::Shape const& o, int d) { return s.is_unmodified_descendent_of(o, d); });
    history("is_unmodified_descendent_of_subshape_in", "History query.", [](geoml::Shape const& s, geoml::Shape const& o, int d) {
        return s.is_unmodified_descendent_of_subshape_in(o, d);
    });
    history("is_modified_descendent_of", "History query.",
            [](geoml::Shape const& s, geoml::Shape const& o, int d) { return s.is_modified_descendent_of(o, d); });
    history("is_modified_descendent_of_subshape_in", "History query.", [](geoml::Shape const& s, geoml::Shape const& o, int d) {
        return s.is_modified_descendent_of_subshape_in(o, d);
    });
    history("is_descendent_of_subshape_in", "History query.", [](geoml::Shape const& s, geoml::Shape const& o, int d) {
        return s.is_descendent_of_subshape_in(o, d);
    });
    history("is_descendent_of", "History query.",
            [](geoml::Shape const& s, geoml::Shape const& o, int d) { return s.is_descendent_of(o, d); });
    history("is_ancestor_of", "History query.",
            [](geoml::Shape const& s, geoml::Shape const& o, int d) { return s.is_ancestor_of(o, d); });

    // ---- predicates

    auto constant = [&](std::string const& name, geoml::ShapePredicate const& p) {
        addOperation(r, preds, name, "inline ShapePredicate const " + name, "A predicate constant.", {},
                     [p](Arguments const&) -> OperationResult { return predicateResult(p); });
    };
    constant("is_vertex", geoml::is_vertex);
    constant("is_edge", geoml::is_edge);
    constant("is_face", geoml::is_face);
    constant("is_solid", geoml::is_solid);
    constant("has_origin", geoml::has_origin);

    addOperation(
        r, preds, "has_tag", "ShapePredicate has_tag(std::string const& tag)", "Shapes with a tag.",
        {param::string("tag", "my-tag", "The tag")},
        [](Arguments const& a) -> OperationResult { return predicateResult(geoml::has_tag(a.string("tag"))); });

    addOperation(
        r, preds, "is_type", "ShapePredicate is_type(TopAbs_ShapeEnum shape_type)", "Shapes of a type.",
        {param::shapeType("shape_type", TopAbs_EDGE, "The type")},
        [](Arguments const& a) -> OperationResult { return predicateResult(geoml::is_type(a.shapeType("shape_type"))); });

    auto withShape = [&](std::string const& name, std::string const& doc,
                         std::function<geoml::ShapePredicate(geoml::Shape const&)> f) {
        addOperation(r, preds, name, "ShapePredicate " + name + "(Shape const& other)", doc,
                     {param::ref("other", "The shape")},
                     [f](Arguments const& a) -> OperationResult { return predicateResult(f(a.shape("other"))); });
    };
    withShape("is_same", "Shapes that are the same as 'other'.",
              [](geoml::Shape const& o) { return geoml::is_same(o); });
    withShape("has_subshape", "Shapes that have 'other' as sub-shape.",
              [](geoml::Shape const& o) { return geoml::has_subshape(o); });
    withShape("is_subshape_of", "Sub-shapes of 'other'.", [](geoml::Shape const& o) { return geoml::is_subshape_of(o); });

    auto withHistory = [&](std::string const& name, std::function<geoml::ShapePredicate(geoml::Shape const&, int)> f) {
        addOperation(r, preds, name, "ShapePredicate " + name + "(Shape const& other, int max_depth)",
                     "History predicate.", {param::ref("other", "The shape"), maxDepth()},
                     [f](Arguments const& a) -> OperationResult {
                         return predicateResult(f(a.shape("other"), a.integer("max_depth")));
                     });
    };
    withHistory("is_unmodified_descendent_of",
                [](geoml::Shape const& o, int d) { return geoml::is_unmodified_descendent_of(o, d); });
    withHistory("is_unmodified_descendent_of_subshape_in",
                [](geoml::Shape const& o, int d) { return geoml::is_unmodified_descendent_of_subshape_in(o, d); });
    withHistory("is_modified_descendent_of",
                [](geoml::Shape const& o, int d) { return geoml::is_modified_descendent_of(o, d); });
    withHistory("is_modified_descendent_of_subshape_in",
                [](geoml::Shape const& o, int d) { return geoml::is_modified_descendent_of_subshape_in(o, d); });
    withHistory("is_descendent_of_subshape_in",
                [](geoml::Shape const& o, int d) { return geoml::is_descendent_of_subshape_in(o, d); });
    withHistory("is_descendent_of", [](geoml::Shape const& o, int d) { return geoml::is_descendent_of(o, d); });

    addOperation(
        r, preds, "has_subshape_that", "ShapePredicate has_subshape_that(ShapePredicate const& pred)",
        "Shapes having a sub-shape that satisfies 'predicate'.", {param::ref("predicate", "A predicate")},
        [](Arguments const& a) -> OperationResult {
            return predicateResult(geoml::has_subshape_that(a.predicate("predicate")));
        });

    addOperation(
        r, preds, "operator&& (and)", "ShapePredicate operator&&(ShapePredicate const& l, ShapePredicate const& r)",
        "Both predicates hold.", {param::ref("l", "A predicate"), param::ref("r", "A predicate")},
        [](Arguments const& a) -> OperationResult {
            return predicateResult(geoml::operator&&(a.predicate("l"), a.predicate("r")));
        });

    addOperation(
        r, preds, "operator|| (or)", "ShapePredicate operator||(ShapePredicate const& l, ShapePredicate const& r)",
        "At least one predicate holds.", {param::ref("l", "A predicate"), param::ref("r", "A predicate")},
        [](Arguments const& a) -> OperationResult {
            return predicateResult(geoml::operator||(a.predicate("l"), a.predicate("r")));
        });

    addOperation(
        r, preds, "operator! (not)", "ShapePredicate operator!(ShapePredicate const& pred)", "The predicate does not hold.",
        {param::ref("pred", "A predicate")},
        [](Arguments const& a) -> OperationResult { return predicateResult(geoml::operator!(a.predicate("pred"))); });

    addOperation(
        r, preds, "evaluate", "bool ShapePredicate::operator()(Shape const& s) const",
        "Evaluates a predicate on a shape.", {param::ref("predicate", "A predicate"), param::ref("shape", "The shape")},
        [](Arguments const& a) -> OperationResult { return boolText(a.predicate("predicate")(a.shape("shape"))); });

    // ---- geometric predicates and case selection, as in the geoml documentation examples

    addOperation(
        r, preds, "is_face_at", "ShapePredicate is_face_at(int axis, double value)   (documentation example)",
        "Faces whose centre of mass has the coordinate 'value' in direction 'axis' (0: x, 1: y, 2: z). A custom "
        "geometric predicate, as in the selection examples of the documentation.",
        {param::integer("axis", 2, "0: x, 1: y, 2: z", 0, 2), param::real("value", 0.0, "The coordinate"),
         param::real("tolerance", 1e-6, "Tolerance", 0, 1e6)},
        [](Arguments const& a) -> OperationResult {
            int axis = a.integer("axis");
            double value = a.real("value"), tolerance = a.real("tolerance");
            if (axis < 0 || axis > 2) {
                throw std::runtime_error("axis must be 0, 1 or 2");
            }
            return predicateResult(geoml::ShapePredicate([axis, value, tolerance](geoml::Shape const& s) {
                if (!s.is_type(TopAbs_FACE)) {
                    return false;
                }
                GProp_GProps props;
                BRepGProp::SurfaceProperties(s.shape(), props);
                return std::abs(props.CentreOfMass().Coord(axis + 1) - value) < tolerance;
            }));
        });

    addOperation(
        r, preds, "is_cylindrical_face", "ShapePredicate select_cylindrical_face   (documentation example)",
        "Faces whose surface is a cylinder, e.g. the wall of a drill.", {},
        [](Arguments const&) -> OperationResult {
            return predicateResult(geoml::ShapePredicate([](geoml::Shape const& s) {
                return s.is_type(TopAbs_FACE) &&
                       BRepAdaptor_Surface(TopoDS::Face(s.shape())).GetType() == GeomAbs_Cylinder;
            }));
        });

    addOperation(
        r, preds, "select_case (two cases)",
        "ShapePredicate L = (case_1 && selection_1) || (!case_1 && selection_2)   (documentation example)",
        "The selection criterion of two mutually exclusive cases: selection_1 if case_1 holds, else selection_2. "
        "Wire a true/false query into case_1, e.g. has_subshape_that with a history predicate.",
        {param::boolean("case_1", true, "Whether case 1 applies (case 2 is its negation)"),
         param::ref("selection_1", "The predicate of case 1"), param::ref("selection_2", "The predicate of case 2")},
        [](Arguments const& a) -> OperationResult {
            return predicateResult(a.boolean("case_1") ? a.predicate("selection_1") : a.predicate("selection_2"));
        });
}

} // namespace gui

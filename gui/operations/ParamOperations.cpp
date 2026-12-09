// Parameters and math for visual programming in the node editor: sliders, toggles, points and vectors from
// numbers, and arithmetic. Their results can be wired into the value parameters of every other operation.

#include "operations/Operations.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace gui
{

void registerParamOperations(OperationRegistry& r)
{
    char const* params = "Params";
    char const* math = "Math";

    addOperation(
        r, params, "Number slider", "double (GUI parameter)",
        "A number between a minimum and a maximum. Wire it into number parameters of other nodes and drag the "
        "slider on the node to change everything that depends on it.",
        {
            param::real("value", 1.0, "The number"),
            param::real("minimum", 0.0, "Left end of the slider"),
            param::real("maximum", 10.0, "Right end of the slider"),
        },
        [](Arguments const& a) -> OperationResult {
            double lo = a.real("minimum"), hi = a.real("maximum");
            if (hi < lo) {
                throw std::runtime_error("the maximum is smaller than the minimum");
            }
            return std::clamp(a.real("value"), lo, hi);
        });

    addOperation(
        r, params, "Integer slider", "int (GUI parameter)",
        "A whole number between a minimum and a maximum, e.g. a number of repeats.",
        {
            param::integer("value", 3, "The number"),
            param::integer("minimum", 0, "Left end of the slider"),
            param::integer("maximum", 10, "Right end of the slider"),
        },
        [](Arguments const& a) -> OperationResult {
            int lo = a.integer("minimum"), hi = a.integer("maximum");
            if (hi < lo) {
                throw std::runtime_error("the maximum is smaller than the minimum");
            }
            return static_cast<double>(std::clamp(a.integer("value"), lo, hi));
        });

    addOperation(
        r, params, "Boolean toggle", "bool (GUI parameter)",
        "true or false (1 or 0), e.g. to switch between two cases.", {param::boolean("value", true, "The value")},
        [](Arguments const& a) -> OperationResult { return a.boolean("value") ? 1.0 : 0.0; });

    addOperation(
        r, params, "Point XYZ", "gp_Pnt(x, y, z)", "A point from three numbers.",
        {param::real("x", 0, "x"), param::real("y", 0, "y"), param::real("z", 0, "z")},
        [](Arguments const& a) -> OperationResult { return gp_Pnt(a.real("x"), a.real("y"), a.real("z")); });

    addOperation(
        r, params, "Vector XYZ", "gp_Vec(x, y, z)", "A vector from three numbers.",
        {param::real("x", 1, "x"), param::real("y", 0, "y"), param::real("z", 0, "z")},
        [](Arguments const& a) -> OperationResult { return gp_Vec(a.real("x"), a.real("y"), a.real("z")); });

    addOperation(
        r, params, "Merge points", "std::vector<gp_Pnt>", "A list of points from point objects, in order.",
        {param::refList("points", "Point objects", TopAbs_VERTEX)},
        [](Arguments const& a) -> OperationResult {
            PointList points;
            for (auto const& p : a.payloads("points")) {
                if (auto pt = std::get_if<gp_Pnt>(&p)) {
                    points.push_back(*pt);
                }
                else {
                    throw std::runtime_error("'points' takes Point objects, e.g. from Point XYZ");
                }
            }
            return points;
        });

    auto binary = [&](std::string const& name, std::string const& doc, std::function<double(double, double)> f) {
        addOperation(r, math, name, "double " + name, doc,
                     {param::real("a", 1.0, "First number"), param::real("b", 1.0, "Second number")},
                     [f](Arguments const& a) -> OperationResult { return f(a.real("a"), a.real("b")); });
    };
    binary("a + b", "Sum.", [](double a, double b) { return a + b; });
    binary("a - b", "Difference.", [](double a, double b) { return a - b; });
    binary("a * b", "Product.", [](double a, double b) { return a * b; });
    binary("a / b", "Quotient.", [](double a, double b) {
        if (b == 0.0) {
            throw std::runtime_error("division by zero");
        }
        return a / b;
    });
    binary("a < b", "1 if a is smaller than b, else 0. Wire it into a true/false parameter.",
           [](double a, double b) { return a < b ? 1.0 : 0.0; });

    auto unary = [&](std::string const& name, std::string const& doc, std::function<double(double)> f) {
        addOperation(r, math, name, "double " + name, doc, {param::real("x", 30.0, "The number")},
                     [f](Arguments const& a) -> OperationResult { return f(a.real("x")); });
    };
    unary("sin (degrees)", "Sine of an angle in degrees.", [](double x) { return std::sin(x * M_PI / 180.0); });
    unary("cos (degrees)", "Cosine of an angle in degrees.", [](double x) { return std::cos(x * M_PI / 180.0); });
}

} // namespace gui

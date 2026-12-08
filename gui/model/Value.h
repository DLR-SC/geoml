#pragma once
// Model: the argument values that operations take, and their text form.

#include <geoml/data_structures/Array2d.h>

#include <TopAbs_ShapeEnum.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <string>
#include <variant>
#include <vector>

namespace gui
{

/// A reference to an object of the document, or to one of its sub-shapes.
/// subType == TopAbs_SHAPE refers to the whole object, otherwise subIndex is the
/// 1-based index of the sub-shape in TopExp::MapShapes(object shape, subType).
struct ObjectRef
{
    int objectId = -1;
    TopAbs_ShapeEnum subType = TopAbs_SHAPE;
    int subIndex = 0;

    bool isValid() const { return objectId >= 0; }
    bool isSubShape() const { return subType != TopAbs_SHAPE; }
    bool operator==(ObjectRef const& o) const
    {
        return objectId == o.objectId && subType == o.subType && subIndex == o.subIndex;
    }
};

using RealList = std::vector<double>;
using IntList = std::vector<int>;
using PointList = std::vector<gp_Pnt>;
using RefList = std::vector<ObjectRef>;
using PointGrid = geoml::Array2d<gp_Pnt>;
using RealGrid = geoml::Array2d<double>;

using Value = std::variant<std::monostate, double, int, bool, std::string, gp_Pnt, gp_Vec, RealList, IntList,
                           PointList, ObjectRef, RefList, PointGrid, RealGrid>;

/// The type of an operation parameter. It decides which editor the GUI shows.
enum class ParamType
{
    Real,
    Integer,
    Bool,
    String,
    Point,
    Vector,
    RealList,
    IntList,
    PointList,
    PointGrid,
    RealGrid,
    Continuity, // geoml::GContinuity, stored as int
    ShapeType,  // TopAbs_ShapeEnum, stored as int
    Ref,
    RefList
};

// text conversions used by the editors and the properties view
std::string shapeTypeName(TopAbs_ShapeEnum type);
std::string continuityName(int continuity);

std::string formatPoint(gp_Pnt const& p);
std::string formatVector(gp_Vec const& v);
std::string formatRealList(RealList const& values);
std::string formatIntList(IntList const& values);
std::string formatPointList(PointList const& points);     // one point per line
std::string formatPointGrid(PointGrid const& grid);       // one row per line, points separated by ';'
std::string formatRealGrid(RealGrid const& grid);         // one row per line

// parsers throw std::runtime_error with a readable message on bad input
gp_Pnt parsePoint(std::string const& text);
gp_Vec parseVector(std::string const& text);
RealList parseRealList(std::string const& text);
IntList parseIntList(std::string const& text);
PointList parsePointList(std::string const& text);
PointGrid parsePointGrid(std::string const& text);
RealGrid parseRealGrid(std::string const& text);

} // namespace gui

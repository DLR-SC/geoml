#include "model/Value.h"

#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace gui
{

namespace
{

std::string number(double v)
{
    std::ostringstream s;
    s << std::setprecision(10) << v;
    return s.str();
}

std::vector<std::string> split(std::string const& text, char separator)
{
    std::vector<std::string> parts;
    std::string current;
    for (char c : text) {
        if (c == separator) {
            parts.push_back(current);
            current.clear();
        }
        else {
            current += c;
        }
    }
    parts.push_back(current);
    return parts;
}

std::string trim(std::string const& s)
{
    auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) {
        return {};
    }
    auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// splits a line into numbers; separators are whitespace and ','
std::vector<double> numbers(std::string const& text)
{
    std::string cleaned = text;
    for (char& c : cleaned) {
        if (c == ',' || c == '(' || c == ')' || c == '[' || c == ']') {
            c = ' ';
        }
    }
    std::istringstream in(cleaned);
    std::vector<double> result;
    std::string token;
    while (in >> token) {
        try {
            size_t used = 0;
            double v = std::stod(token, &used);
            if (used != token.size()) {
                throw std::invalid_argument(token);
            }
            result.push_back(v);
        }
        catch (std::exception const&) {
            throw std::runtime_error("'" + token + "' is not a number");
        }
    }
    return result;
}

std::vector<std::string> nonEmptyLines(std::string const& text)
{
    std::vector<std::string> lines;
    for (auto const& line : split(text, '\n')) {
        if (!trim(line).empty()) {
            lines.push_back(line);
        }
    }
    return lines;
}

} // namespace

std::string shapeTypeName(TopAbs_ShapeEnum type)
{
    switch (type) {
    case TopAbs_COMPOUND: return "Compound";
    case TopAbs_COMPSOLID: return "CompSolid";
    case TopAbs_SOLID: return "Solid";
    case TopAbs_SHELL: return "Shell";
    case TopAbs_FACE: return "Face";
    case TopAbs_WIRE: return "Wire";
    case TopAbs_EDGE: return "Edge";
    case TopAbs_VERTEX: return "Vertex";
    default: return "Shape";
    }
}

std::string continuityName(int continuity)
{
    return "G" + std::to_string(continuity);
}

std::string formatPoint(gp_Pnt const& p)
{
    return number(p.X()) + " " + number(p.Y()) + " " + number(p.Z());
}

std::string formatVector(gp_Vec const& v)
{
    return number(v.X()) + " " + number(v.Y()) + " " + number(v.Z());
}

std::string formatRealList(RealList const& values)
{
    std::string s;
    for (size_t i = 0; i < values.size(); ++i) {
        s += (i ? " " : "") + number(values[i]);
    }
    return s;
}

std::string formatIntList(IntList const& values)
{
    std::string s;
    for (size_t i = 0; i < values.size(); ++i) {
        s += (i ? " " : "") + std::to_string(values[i]);
    }
    return s;
}

std::string formatPointList(PointList const& points)
{
    std::string s;
    for (size_t i = 0; i < points.size(); ++i) {
        s += (i ? "\n" : "") + formatPoint(points[i]);
    }
    return s;
}

std::string formatPointGrid(PointGrid const& grid)
{
    std::string s;
    for (int i = 0; i < grid.rowLength(); ++i) {
        if (i) {
            s += "\n";
        }
        for (int j = 0; j < grid.colLength(); ++j) {
            s += (j ? "; " : "") + formatPoint(grid.at(i, j));
        }
    }
    return s;
}

std::string formatRealGrid(RealGrid const& grid)
{
    std::string s;
    for (int i = 0; i < grid.rowLength(); ++i) {
        if (i) {
            s += "\n";
        }
        for (int j = 0; j < grid.colLength(); ++j) {
            s += (j ? " " : "") + number(grid.at(i, j));
        }
    }
    return s;
}

gp_Pnt parsePoint(std::string const& text)
{
    auto v = numbers(text);
    if (v.size() != 3) {
        throw std::runtime_error("a point needs 3 coordinates: '" + trim(text) + "'");
    }
    return gp_Pnt(v[0], v[1], v[2]);
}

gp_Vec parseVector(std::string const& text)
{
    auto v = numbers(text);
    if (v.size() != 3) {
        throw std::runtime_error("a vector needs 3 components: '" + trim(text) + "'");
    }
    return gp_Vec(v[0], v[1], v[2]);
}

RealList parseRealList(std::string const& text)
{
    return numbers(text);
}

IntList parseIntList(std::string const& text)
{
    IntList result;
    for (double v : numbers(text)) {
        if (v != static_cast<int>(v)) {
            throw std::runtime_error(number(v) + " is not an integer");
        }
        result.push_back(static_cast<int>(v));
    }
    return result;
}

PointList parsePointList(std::string const& text)
{
    PointList points;
    for (auto const& line : nonEmptyLines(text)) {
        points.push_back(parsePoint(line));
    }
    return points;
}

PointGrid parsePointGrid(std::string const& text)
{
    std::vector<PointList> rows;
    for (auto const& line : nonEmptyLines(text)) {
        PointList row;
        for (auto const& cell : split(line, ';')) {
            if (!trim(cell).empty()) {
                row.push_back(parsePoint(cell));
            }
        }
        if (!rows.empty() && row.size() != rows.front().size()) {
            throw std::runtime_error("all rows of the point grid need the same number of points");
        }
        rows.push_back(row);
    }
    if (rows.empty()) {
        throw std::runtime_error("the point grid is empty");
    }
    PointGrid grid(static_cast<int>(rows.size()), static_cast<int>(rows.front().size()));
    for (size_t i = 0; i < rows.size(); ++i) {
        for (size_t j = 0; j < rows[i].size(); ++j) {
            grid.setValue(static_cast<int>(i), static_cast<int>(j), rows[i][j]);
        }
    }
    return grid;
}

RealGrid parseRealGrid(std::string const& text)
{
    std::vector<RealList> rows;
    for (auto const& line : nonEmptyLines(text)) {
        auto row = numbers(line);
        if (!rows.empty() && row.size() != rows.front().size()) {
            throw std::runtime_error("all rows of the grid need the same number of values");
        }
        rows.push_back(row);
    }
    if (rows.empty()) {
        throw std::runtime_error("the grid is empty");
    }
    RealGrid grid(static_cast<int>(rows.size()), static_cast<int>(rows.front().size()));
    for (size_t i = 0; i < rows.size(); ++i) {
        for (size_t j = 0; j < rows[i].size(); ++j) {
            grid.setValue(static_cast<int>(i), static_cast<int>(j), rows[i][j]);
        }
    }
    return grid;
}

} // namespace gui

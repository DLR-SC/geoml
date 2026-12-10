#include "view/PropertiesView.h"

#include "model/Document.h"

#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BezierCurve.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>

#include <sstream>

namespace gui
{

namespace
{

QString esc(std::string const& s)
{
    return QString::fromStdString(s).toHtmlEscaped();
}

std::string valueText(Document const& doc, ParamSpec const& p, Value const& v)
{
    return doc.describeValue(p, v);
}

void describeCurve(std::ostringstream& s, Handle(Geom_Curve) const& curve)
{
    if (curve.IsNull()) {
        s << "<tr><td>Curve type</td><td>none (a polyline)</td></tr>";
        return;
    }
    s << "<tr><td>Curve type</td><td>" << curve->DynamicType()->Name() << "</td></tr>";
    s << "<tr><td>Parameter range</td><td>[" << curve->FirstParameter() << ", " << curve->LastParameter()
      << "]</td></tr>";
    if (auto b = Handle(Geom_BSplineCurve)::DownCast(curve)) {
        s << "<tr><td>Degree</td><td>" << b->Degree() << (b->IsRational() ? " (rational)" : "") << "</td></tr>";
        s << "<tr><td>Poles</td><td>" << b->NbPoles() << "</td></tr>";
        s << "<tr><td>Knots</td><td>";
        for (int i = 1; i <= b->NbKnots(); ++i) {
            s << b->Knot(i) << "<sup>" << b->Multiplicity(i) << "</sup> ";
        }
        s << "</td></tr>";
    }
    else if (auto bz = Handle(Geom_BezierCurve)::DownCast(curve)) {
        s << "<tr><td>Degree</td><td>" << bz->Degree() << "</td></tr>";
        s << "<tr><td>Poles</td><td>" << bz->NbPoles() << "</td></tr>";
    }
}

void describeSurface(std::ostringstream& s, Handle(Geom_Surface) const& surface)
{
    if (surface.IsNull()) {
        // faces from "to mesh" and the SDF B-rep only have a triangulation
        s << "<tr><td>Surface type</td><td>none (a triangle mesh)</td></tr>";
        return;
    }
    s << "<tr><td>Surface type</td><td>" << surface->DynamicType()->Name() << "</td></tr>";
    double u0, u1, v0, v1;
    surface->Bounds(u0, u1, v0, v1);
    s << "<tr><td>Parameter range</td><td>u [" << u0 << ", " << u1 << "], v [" << v0 << ", " << v1 << "]</td></tr>";
    if (auto b = Handle(Geom_BSplineSurface)::DownCast(surface)) {
        s << "<tr><td>Degree (u, v)</td><td>" << b->UDegree() << ", " << b->VDegree()
          << (b->IsURational() || b->IsVRational() ? " (rational)" : "") << "</td></tr>";
        s << "<tr><td>Poles (u x v)</td><td>" << b->NbUPoles() << " x " << b->NbVPoles() << "</td></tr>";
        s << "<tr><td>Knots u</td><td>" << b->NbUKnots() << "</td></tr>";
        s << "<tr><td>Knots v</td><td>" << b->NbVKnots() << "</td></tr>";
    }
}

} // namespace

PropertiesView::PropertiesView(Document const& document, QWidget* parent)
    : QTextBrowser(parent)
    , m_document(document)
{
    setOpenLinks(false);
}

void PropertiesView::showObject(int objectId)
{
    m_objectId = objectId;
    ModelObject const* object = m_document.object(objectId);
    if (!object) {
        setHtml(tr("<i>Select an object to see its properties.</i>"));
        return;
    }
    OperationSpec const* spec = m_document.registry().find(object->operationId);

    std::ostringstream s;
    s.precision(8);
    s << "<h3>" << esc(object->name).toStdString() << "</h3>";
    s << "<table cellspacing=2 cellpadding=2>";
    s << "<tr><td><b>Kind</b></td><td>" << kindName(object->kind()) << "</td></tr>";
    s << "<tr><td><b>Operation</b></td><td><code>" << esc(spec ? spec->signature : object->operationId).toStdString()
      << "</code></td></tr>";
    if (!object->ok()) {
        s << "<tr><td><b>Error</b></td><td><span style='color:#c00000'>" << esc(object->error).toStdString()
          << "</span></td></tr>";
    }
    s << "</table>";

    if (spec && !spec->params.empty()) {
        s << "<h4>Arguments</h4><table cellspacing=2 cellpadding=2>";
        for (size_t i = 0; i < spec->params.size() && i < object->arguments.size(); ++i) {
            s << "<tr><td>" << spec->params[i].name << "</td><td>"
              << esc(valueText(m_document, spec->params[i], object->arguments[i])).toStdString() << "</td></tr>";
        }
        s << "</table>";
    }

    if (object->ok()) {
        s << "<h4>Result</h4><table cellspacing=2 cellpadding=2>";
        Payload const& p = object->result;
        if (auto text = std::get_if<std::string>(&p)) {
            s << "<tr><td>Value</td><td><b>" << esc(*text).toStdString() << "</b></td></tr>";
        }
        else if (auto number = std::get_if<double>(&p)) {
            s << "<tr><td>Number</td><td><b>" << *number << "</b></td></tr>";
        }
        else if (auto c = std::get_if<Handle(Geom_Curve)>(&p)) {
            describeCurve(s, *c);
        }
        else if (auto sf = std::get_if<Handle(Geom_Surface)>(&p)) {
            describeSurface(s, *sf);
        }
        else if (auto pt = std::get_if<gp_Pnt>(&p)) {
            s << "<tr><td>Point</td><td>" << formatPoint(*pt) << "</td></tr>";
        }
        else if (auto v = std::get_if<gp_Vec>(&p)) {
            s << "<tr><td>Vector</td><td>" << formatVector(*v) << "</td></tr>";
        }
        else if (auto pl = std::get_if<PointList>(&p)) {
            s << "<tr><td>Points</td><td><pre>" << esc(formatPointList(*pl)).toStdString() << "</pre></td></tr>";
        }
        else if (auto pg = std::get_if<PointGrid>(&p)) {
            s << "<tr><td>Grid</td><td><pre>" << esc(formatPointGrid(*pg)).toStdString() << "</pre></td></tr>";
        }

        if (object->shape && !object->shape->is_null()) {
            TopoDS_Shape const& shape = object->shape->shape();
            s << "<tr><td>Shape type</td><td>" << shapeTypeName(shape.ShapeType()) << "</td></tr>";
            for (TopAbs_ShapeEnum t : {TopAbs_SOLID, TopAbs_FACE, TopAbs_EDGE, TopAbs_VERTEX}) {
                TopTools_IndexedMapOfShape map;
                TopExp::MapShapes(shape, t, map);
                if (map.Extent() > 0) {
                    s << "<tr><td>" << shapeTypeName(t) << "s</td><td>" << map.Extent() << "</td></tr>";
                }
            }
            s << "<tr><td>Has origin</td><td>" << (object->shape->has_origin() ? "yes" : "no") << "</td></tr>";
            s << "<tr><td>Tag tracks</td><td>" << object->shape->get_tag_tracks().size() << "</td></tr>";

            Bnd_Box box;
            BRepBndLib::Add(shape, box);
            if (!box.IsVoid()) {
                double x0, y0, z0, x1, y1, z1;
                box.Get(x0, y0, z0, x1, y1, z1);
                s << "<tr><td>Bounding box</td><td>(" << x0 << ", " << y0 << ", " << z0 << ") - (" << x1 << ", " << y1
                  << ", " << z1 << ")</td></tr>";
            }
            if (shape.ShapeType() == TopAbs_FACE) {
                GProp_GProps props;
                BRepGProp::SurfaceProperties(shape, props);
                s << "<tr><td>Area</td><td>" << props.Mass() << "</td></tr>";
                if (!std::holds_alternative<Handle(Geom_Surface)>(p)) {
                    describeSurface(s, BRep_Tool::Surface(TopoDS::Face(shape)));
                }
            }
            else if (shape.ShapeType() == TopAbs_EDGE && !std::holds_alternative<Handle(Geom_Curve)>(p)) {
                double f, l;
                Handle(Geom_Curve) c = BRep_Tool::Curve(TopoDS::Edge(shape), f, l);
                if (!c.IsNull()) {
                    describeCurve(s, c);
                }
            }
            else if (shape.ShapeType() == TopAbs_SOLID || shape.ShapeType() == TopAbs_COMPSOLID) {
                GProp_GProps props;
                BRepGProp::VolumeProperties(shape, props);
                s << "<tr><td>Volume</td><td>" << props.Mass() << "</td></tr>";
            }
        }
        s << "</table>";
    }

    setHtml(QString::fromStdString(s.str()));
}

} // namespace gui

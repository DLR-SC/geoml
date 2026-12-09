#include "model/ModelObject.h"

namespace gui
{

ObjectKind kindOf(Payload const& payload)
{
    switch (payload.index()) {
    case 1: return ObjectKind::Shape;
    case 2: return ObjectKind::Curve;
    case 3: return ObjectKind::Surface;
    case 4: return ObjectKind::Point;
    case 5: return ObjectKind::Vector;
    case 6: return ObjectKind::PointList;
    case 7: return ObjectKind::PointGrid;
    case 8: return ObjectKind::Transform;
    case 9: return ObjectKind::Predicate;
    case 10: return ObjectKind::BlendCurveConnection;
    case 11: return ObjectKind::BlendSurfaceConnection;
    case 12: return ObjectKind::Scalar;
    case 13: return ObjectKind::Number;
    case 14: return ObjectKind::Sdf;
    default: return ObjectKind::None;
    }
}

std::string kindName(ObjectKind kind)
{
    switch (kind) {
    case ObjectKind::Shape: return "Shape";
    case ObjectKind::Curve: return "Curve";
    case ObjectKind::Surface: return "Surface";
    case ObjectKind::Point: return "Point";
    case ObjectKind::Vector: return "Vector";
    case ObjectKind::PointList: return "Points";
    case ObjectKind::PointGrid: return "Point grid";
    case ObjectKind::Transform: return "Transform";
    case ObjectKind::Predicate: return "Predicate";
    case ObjectKind::BlendCurveConnection: return "BlendCurveConnection";
    case ObjectKind::BlendSurfaceConnection: return "BlendSurfaceConnection";
    case ObjectKind::Scalar: return "Value";
    case ObjectKind::Number: return "Number";
    case ObjectKind::Sdf: return "SDF";
    default: return "-";
    }
}

} // namespace gui

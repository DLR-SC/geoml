#include "view/NodeEditor.h"

#include "model/Document.h"
#include "model/Operation.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QFrame>
#include <QGraphicsPathItem>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QInputDialog>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyleOptionGraphicsItem>
#include <QToolBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

namespace gui
{

namespace
{

constexpr double nodeWidth = 210.0;
constexpr double headerHeight = 34.0;
constexpr double rowHeight = 18.0;
constexpr double widgetRowHeight = 28.0;
constexpr double portRadius = 5.5;
constexpr double columnGap = 60.0;
constexpr double nodeGap = 18.0;
constexpr double maxColumnHeight = 1300.0;

// colors of the data that flows through ports and wires
QColor kindColor(ObjectKind kind)
{
    switch (kind) {
    case ObjectKind::Number:
    case ObjectKind::Scalar: return QColor(46, 160, 90);
    case ObjectKind::Point:
    case ObjectKind::Vector:
    case ObjectKind::PointList:
    case ObjectKind::PointGrid: return QColor(230, 130, 30);
    case ObjectKind::Curve: return QColor(60, 120, 200);
    case ObjectKind::Surface: return QColor(40, 90, 170);
    case ObjectKind::Shape: return QColor(70, 80, 110);
    case ObjectKind::Predicate: return QColor(150, 80, 180);
    case ObjectKind::Transform: return QColor(30, 150, 160);
    case ObjectKind::Sdf: return QColor(190, 70, 120);
    case ObjectKind::BlendCurveConnection:
    case ObjectKind::BlendSurfaceConnection: return QColor(160, 110, 60);
    default: return QColor(140, 140, 140);
    }
}

QColor paramColor(ParamType type)
{
    switch (type) {
    case ParamType::Real:
    case ParamType::Integer:
    case ParamType::Bool: return kindColor(ObjectKind::Number);
    case ParamType::Point:
    case ParamType::Vector:
    case ParamType::PointList:
    case ParamType::PointGrid: return kindColor(ObjectKind::Point);
    default: return kindColor(ObjectKind::Shape);
    }
}

bool isMissingInput(ModelObject const& o)
{
    return o.error.rfind("select an object", 0) == 0;
}

QString resultText(ModelObject const& o)
{
    if (!o.ok()) {
        return isMissingInput(o) ? QObject::tr("waiting for input") : QObject::tr("error");
    }
    if (auto d = std::get_if<double>(&o.result)) {
        return QString::number(*d, 'g', 6);
    }
    if (auto text = std::get_if<std::string>(&o.result)) {
        return QString::fromStdString(*text);
    }
    if (o.shape && !o.shape->is_null() && o.kind() == ObjectKind::Shape) {
        QString type = QString::fromStdString(shapeTypeName(o.shape->shape().ShapeType()));
        if (o.shape->shape().ShapeType() == TopAbs_COMPOUND) {
            return QObject::tr("%1 (%2)").arg(type).arg(o.shape->size());
        }
        return type;
    }
    return QString::fromStdString(kindName(o.kind()));
}

QPainterPath wirePath(QPointF const& from, QPointF const& to)
{
    double dx = std::max(40.0, std::abs(to.x() - from.x()) * 0.5);
    QPainterPath path(from);
    path.cubicTo(from + QPointF(dx, 0), to - QPointF(dx, 0), to);
    return path;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// items

class PortItem;
class WireItem;

class NodeItem : public QGraphicsItem
{
public:
    NodeItem(NodeEditor& editor, int id);

    int id() const { return m_id; }
    QRectF boundingRect() const override { return QRectF(-portRadius - 2, -2, nodeWidth + 2 * portRadius + 4, m_height + 4); }
    void paint(QPainter* painter, QStyleOptionGraphicsItem const* option, QWidget* widget) override;
    double height() const { return m_height; }

    void refresh();
    PortItem* input(int paramIndex) const;
    PortItem* output() const { return m_output; }
    std::vector<PortItem*> const& inputs() const { return m_inputs; }

    std::vector<WireItem*> wires; // all wires attached to this node

protected:
    QVariant itemChange(GraphicsItemChange change, QVariant const& value) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;

private:
    QRectF eyeRect() const { return QRectF(nodeWidth - 24, 6, 16, 12); }

    NodeEditor& m_editor;
    int m_id;
    OperationSpec const* m_spec;
    double m_height = 0;
    double m_resultY = 0;
    size_t m_rows = 0; // parameter rows shown
    std::vector<PortItem*> m_inputs; // per wireable parameter
    PortItem* m_output = nullptr;
    QSlider* m_slider = nullptr;
    QCheckBox* m_toggle = nullptr;
    bool m_moved = false;
};

class PortItem : public QGraphicsItem
{
public:
    enum class Highlight
    {
        None,
        Accept,
        Reject
    };

    PortItem(NodeItem* node, int paramIndex, QColor color, bool multiple)
        : QGraphicsItem(node)
        , node(node)
        , paramIndex(paramIndex)
        , m_color(color)
        , m_multiple(multiple)
    {
        setAcceptHoverEvents(true);
        setZValue(2);
    }

    bool isInput() const { return paramIndex >= 0; }
    QRectF boundingRect() const override { return QRectF(-9, -9, 18, 18); }
    void paint(QPainter* painter, QStyleOptionGraphicsItem const*, QWidget*) override
    {
        painter->setRenderHint(QPainter::Antialiasing);
        double r = portRadius + (m_hover ? 1.5 : 0.0);
        QColor fill = m_color;
        QPen pen(Qt::white, 1.5);
        if (highlight == Highlight::Accept) {
            r += 1.5;
            pen = QPen(QColor(20, 170, 60), 2.5);
        }
        else if (highlight == Highlight::Reject) {
            fill = fill.lighter(170);
            fill.setAlpha(110);
        }
        painter->setPen(pen);
        painter->setBrush(fill);
        if (m_multiple) {
            painter->drawRoundedRect(QRectF(-r, -r, 2 * r, 2 * r), 2, 2);
        }
        else {
            painter->drawEllipse(QPointF(0, 0), r, r);
        }
    }
    void setColor(QColor c)
    {
        m_color = c;
        update();
    }

    NodeItem* node;
    int paramIndex; // -1 for the output
    Highlight highlight = Highlight::None;

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent*) override
    {
        m_hover = true;
        update();
    }
    void hoverLeaveEvent(QGraphicsSceneHoverEvent*) override
    {
        m_hover = false;
        update();
    }

private:
    QColor m_color;
    bool m_multiple;
    bool m_hover = false;
};

class WireItem : public QGraphicsPathItem
{
public:
    WireItem(NodeEditor& editor, NodeItem* source, NodeItem* target, int paramIndex, bool subShape)
        : m_editor(editor)
        , source(source)
        , target(target)
        , paramIndex(paramIndex)
        , m_subShape(subShape)
    {
        setZValue(-1);
        setAcceptHoverEvents(true);
        source->wires.push_back(this);
        target->wires.push_back(this);
        updatePath();
    }

    ~WireItem() override
    {
        for (NodeItem* n : {source, target}) {
            n->wires.erase(std::remove(n->wires.begin(), n->wires.end(), this), n->wires.end());
        }
    }

    void updatePath()
    {
        PortItem* in = target->input(paramIndex);
        if (!in || !source->output()) {
            return;
        }
        setPath(wirePath(source->output()->scenePos(), in->scenePos()));
        ModelObject const* o = m_editor.document().object(source->id());
        QColor c = kindColor(o ? o->kind() : ObjectKind::None);
        QPen pen(c, m_hover ? 3.5 : 2.2);
        if (m_subShape) {
            pen.setStyle(Qt::DashLine); // a reference to a sub-shape (edge, face, ...) of the source
        }
        setPen(pen);
    }

    QPainterPath shape() const override
    {
        QPainterPathStroker stroker;
        stroker.setWidth(10);
        return stroker.createStroke(path());
    }

    NodeEditor& m_editor;
    NodeItem* source;
    NodeItem* target;
    int paramIndex;

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent*) override
    {
        m_hover = true;
        updatePath();
    }
    void hoverLeaveEvent(QGraphicsSceneHoverEvent*) override
    {
        m_hover = false;
        updatePath();
    }
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override
    {
        QMenu menu;
        QAction* disconnect = menu.addAction(QObject::tr("Disconnect"));
        if (menu.exec(event->screenPos()) == disconnect) {
            emit m_editor.disconnectRequested(target->id(), paramIndex, source->id());
        }
    }

private:
    bool m_subShape;
    bool m_hover = false;
};

NodeItem::NodeItem(NodeEditor& editor, int id)
    : m_editor(editor)
    , m_id(id)
{
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setAcceptHoverEvents(true);
    setCacheMode(DeviceCoordinateCache);

    ModelObject const* o = editor.document().object(id);
    m_spec = editor.document().registry().find(o->operationId);

    // sliders and toggles are compact: their value, minimum and maximum are edited on the node or in the
    // parameter editor
    std::string const& op = o->operationId;
    bool compact = op == "Params/Number slider" || op == "Params/Integer slider" || op == "Params/Boolean toggle";
    m_rows = compact ? 0 : m_spec->params.size();

    double y = headerHeight + 4;
    m_inputs.assign(m_spec->params.size(), nullptr);
    for (size_t i = 0; i < m_rows; ++i) {
        ParamSpec const& p = m_spec->params[i];
        if (isWireable(p.type)) {
            auto port = new PortItem(this, static_cast<int>(i), paramColor(p.type), p.type == ParamType::RefList);
            port->setPos(0, y + rowHeight / 2);
            port->setToolTip(QString("<b>%1</b><br>%2").arg(QString::fromStdString(p.name),
                                                            QString::fromStdString(p.doc).toHtmlEscaped()));
            m_inputs[i] = port;
        }
        y += rowHeight;
    }

    // parameter nodes get a slider or a toggle to change their value right on the canvas
    if (op == "Params/Number slider" || op == "Params/Integer slider") {
        m_slider = new QSlider(Qt::Horizontal);
        m_slider->setFixedWidth(static_cast<int>(nodeWidth - 24));
        m_slider->setAttribute(Qt::WA_TranslucentBackground);
        auto proxy = new QGraphicsProxyWidget(this);
        proxy->setWidget(m_slider);
        proxy->setPos(12, y + 3);
        bool integer = op == "Params/Integer slider";
        QObject::connect(m_slider, &QSlider::valueChanged, m_slider, [this, integer](int v) {
            ModelObject const* obj = m_editor.document().object(m_id);
            if (!obj) {
                return;
            }
            if (integer) {
                emit m_editor.argumentEdited(m_id, 0, Value(v));
                return;
            }
            double lo = 0, hi = 1;
            if (auto d = std::get_if<double>(&obj->arguments[1])) lo = *d;
            if (auto d = std::get_if<double>(&obj->arguments[2])) hi = *d;
            emit m_editor.argumentEdited(m_id, 0, Value(lo + (hi - lo) * v / 1000.0));
        });
        y += widgetRowHeight;
    }
    else if (op == "Params/Boolean toggle") {
        m_toggle = new QCheckBox(QObject::tr("true"));
        m_toggle->setAttribute(Qt::WA_TranslucentBackground);
        auto proxy = new QGraphicsProxyWidget(this);
        proxy->setWidget(m_toggle);
        proxy->setPos(12, y + 3);
        QObject::connect(m_toggle, &QCheckBox::toggled, m_toggle,
                         [this](bool on) { emit m_editor.argumentEdited(m_id, 0, Value(on)); });
        y += widgetRowHeight;
    }

    m_resultY = y;
    m_output = new PortItem(this, -1, kindColor(o->kind()), false);
    m_output->setPos(nodeWidth, y + rowHeight / 2);
    y += rowHeight + 6;
    m_height = y;
    refresh();
}

PortItem* NodeItem::input(int paramIndex) const
{
    return paramIndex >= 0 && paramIndex < static_cast<int>(m_inputs.size()) ? m_inputs[paramIndex] : nullptr;
}

void NodeItem::refresh()
{
    ModelObject const* o = m_editor.document().object(m_id);
    if (!o) {
        return;
    }
    m_output->setColor(kindColor(o->kind()));
    m_output->setToolTip(QObject::tr("Result: %1. Drag to an input to connect.")
                             .arg(QString::fromStdString(kindName(o->kind()))));
    QString tip = QString("<b>%1</b><br><code>%2</code>")
                      .arg(QString::fromStdString(o->name).toHtmlEscaped(),
                           QString::fromStdString(m_spec->signature).toHtmlEscaped());
    if (!o->ok()) {
        tip += "<br><span style='color:#c00000'>" + QString::fromStdString(o->error).toHtmlEscaped() + "</span>";
    }
    setToolTip(tip);

    if (m_slider && o->arguments.size() == 3) {
        QSignalBlocker block(m_slider);
        bool wired = std::holds_alternative<ObjectRef>(o->arguments[0]);
        m_slider->setEnabled(!wired);
        if (o->operationId == "Params/Integer slider") {
            int lo = std::holds_alternative<int>(o->arguments[1]) ? std::get<int>(o->arguments[1]) : 0;
            int hi = std::holds_alternative<int>(o->arguments[2]) ? std::get<int>(o->arguments[2]) : 10;
            m_slider->setRange(lo, std::max(lo, hi));
            if (auto v = std::get_if<int>(&o->arguments[0])) {
                m_slider->setValue(*v);
            }
        }
        else {
            double lo = std::holds_alternative<double>(o->arguments[1]) ? std::get<double>(o->arguments[1]) : 0;
            double hi = std::holds_alternative<double>(o->arguments[2]) ? std::get<double>(o->arguments[2]) : 1;
            m_slider->setRange(0, 1000);
            if (auto v = std::get_if<double>(&o->arguments[0]); v && hi > lo) {
                m_slider->setValue(static_cast<int>(std::lround((*v - lo) / (hi - lo) * 1000.0)));
            }
        }
    }
    if (m_toggle && !o->arguments.empty()) {
        QSignalBlocker block(m_toggle);
        if (auto b = std::get_if<bool>(&o->arguments[0])) {
            m_toggle->setChecked(*b);
            m_toggle->setText(*b ? QObject::tr("true") : QObject::tr("false"));
        }
        m_toggle->setEnabled(!std::holds_alternative<ObjectRef>(o->arguments[0]));
    }
    update();
}

void NodeItem::paint(QPainter* painter, QStyleOptionGraphicsItem const*, QWidget*)
{
    ModelObject const* o = m_editor.document().object(m_id);
    if (!o) {
        return;
    }
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    QRectF body(0, 0, nodeWidth, m_height);

    // frame: selection, errors and missing inputs
    QPen frame(QColor(175, 180, 190), 1.0);
    if (!o->ok()) {
        frame = QPen(isMissingInput(*o) ? QColor(235, 150, 20) : QColor(210, 40, 40), 2.0);
    }
    if (isSelected()) {
        frame = QPen(QColor(30, 110, 230), 2.5);
    }
    painter->setPen(frame);
    painter->setBrush(Qt::white);
    painter->drawRoundedRect(body, 7, 7);

    // header in the object's color (dimmed when hidden in the 3D view)
    QColor header = o->displayable() ? QColor::fromRgbF(o->color.r, o->color.g, o->color.b).lighter(165)
                             : kindColor(o->kind()).lighter(185);
    if (!o->visible) {
        header = QColor(228, 229, 232);
    }
    QPainterPath head;
    head.addRoundedRect(QRectF(1, 1, nodeWidth - 2, headerHeight), 6, 6);
    head.addRect(QRectF(1, headerHeight - 8, nodeWidth - 2, 8));
    painter->setPen(Qt::NoPen);
    painter->setBrush(header);
    painter->drawPath(head.simplified());

    QFont titleFont = painter->font();
    titleFont.setPointSizeF(8.8);
    titleFont.setBold(true);
    QFont small = painter->font();
    small.setPointSizeF(7.8);

    double textRight = o->displayable() ? nodeWidth - 30 : nodeWidth - 10;
    painter->setPen(QColor(25, 28, 35));
    painter->setFont(titleFont);
    QFontMetricsF tfm(titleFont);
    painter->drawText(QPointF(10, 15), tfm.elidedText(QString::fromStdString(o->name), Qt::ElideRight, textRight - 10));
    painter->setFont(small);
    QFontMetricsF sfm(small);
    painter->setPen(QColor(80, 85, 95));
    painter->drawText(QPointF(10, 28), sfm.elidedText(QString::fromStdString(m_spec->category + " / " + m_spec->name),
                                                       Qt::ElideRight, textRight - 10));

    // the eye: is the object shown in the 3D view?
    if (o->displayable()) {
        QRectF eye = eyeRect();
        painter->setPen(QPen(QColor(60, 65, 75), 1.3));
        painter->setBrush(Qt::NoBrush);
        QPainterPath lid;
        lid.moveTo(eye.left(), eye.center().y());
        lid.quadTo(eye.center().x(), eye.top() - 4, eye.right(), eye.center().y());
        lid.quadTo(eye.center().x(), eye.bottom() + 4, eye.left(), eye.center().y());
        painter->drawPath(lid);
        if (o->visible) {
            painter->setBrush(QColor(60, 65, 75));
            painter->drawEllipse(eye.center(), 2.6, 2.6);
        }
        else {
            painter->drawLine(eye.bottomLeft(), eye.topRight());
        }
    }

    // parameter rows
    double y = headerHeight + 4;
    for (size_t i = 0; i < m_rows; ++i) {
        ParamSpec const& p = m_spec->params[i];
        Value const& v = i < o->arguments.size() ? o->arguments[i] : p.defaultValue;
        bool wired = isReferenceParam(p.type) || isWired(p, v);
        painter->setFont(small);
        painter->setPen(QColor(35, 38, 45));
        QString name = QString::fromStdString(p.name);
        double nameWidth = std::min(sfm.horizontalAdvance(name), nodeWidth * 0.45);
        painter->drawText(QRectF(12, y, nameWidth + 2, rowHeight), Qt::AlignVCenter | Qt::AlignLeft,
                          sfm.elidedText(name, Qt::ElideRight, nameWidth));
        QString value = QString::fromStdString(m_editor.document().describeValue(p, v));
        if (p.type == ParamType::RefList) {
            value = QObject::tr("%1 item(s)").arg(std::get_if<RefList>(&v) ? std::get<RefList>(v).size() : 0);
        }
        painter->setPen(wired ? QColor(40, 100, 200) : QColor(105, 110, 120));
        QRectF valueRect(16 + nameWidth, y, nodeWidth - 24 - nameWidth, rowHeight);
        painter->drawText(valueRect, Qt::AlignVCenter | Qt::AlignRight,
                          sfm.elidedText(value.simplified(), Qt::ElideMiddle, valueRect.width()));
        y += rowHeight;
    }

    // result row
    painter->setPen(QColor(225, 227, 232));
    painter->drawLine(QPointF(8, m_resultY), QPointF(nodeWidth - 8, m_resultY));
    QFont bold = small;
    bold.setBold(true);
    painter->setFont(bold);
    painter->setPen(o->ok() ? QColor(25, 28, 35) : (isMissingInput(*o) ? QColor(200, 120, 0) : QColor(200, 30, 30)));
    painter->drawText(QRectF(10, m_resultY, nodeWidth - 24, rowHeight + 2), Qt::AlignVCenter | Qt::AlignRight,
                      QFontMetricsF(bold).elidedText(resultText(*o), Qt::ElideRight, nodeWidth - 34));
}

QVariant NodeItem::itemChange(GraphicsItemChange change, QVariant const& value)
{
    if (change == ItemPositionHasChanged) {
        m_moved = true;
        for (WireItem* w : wires) {
            w->updatePath();
        }
    }
    return QGraphicsItem::itemChange(change, value);
}

void NodeItem::mousePressEvent(QGraphicsSceneMouseEvent* event)
{
    ModelObject const* o = m_editor.document().object(m_id);
    if (event->button() == Qt::LeftButton && o && o->displayable() && eyeRect().contains(event->pos())) {
        emit m_editor.visibilityToggleRequested(m_id, !o->visible);
        event->accept();
        return;
    }
    m_moved = false;
    QGraphicsItem::mousePressEvent(event);
}

void NodeItem::mouseReleaseEvent(QGraphicsSceneMouseEvent* event)
{
    QGraphicsItem::mouseReleaseEvent(event);
    if (m_moved) {
        m_moved = false;
        for (QGraphicsItem* item : scene()->selectedItems()) {
            if (auto n = dynamic_cast<NodeItem*>(item)) {
                m_editor.nodeMovedByUser(n);
            }
        }
        m_editor.nodeMovedByUser(this);
    }
}

void NodeItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent*)
{
    emit m_editor.nodeActivated(m_id);
}

void NodeItem::contextMenuEvent(QGraphicsSceneContextMenuEvent* event)
{
    ModelObject const* o = m_editor.document().object(m_id);
    if (!o) {
        return;
    }
    QMenu menu;
    QAction* edit = menu.addAction(QObject::tr("Edit parameters"));
    QAction* rename = menu.addAction(QObject::tr("Rename..."));
    QAction* visible = nullptr;
    if (o->displayable()) {
        visible = menu.addAction(o->visible ? QObject::tr("Hide in 3D view") : QObject::tr("Show in 3D view"));
    }
    QAction* add = menu.addAction(QObject::tr("Add a node wired to this output..."));
    menu.addSeparator();
    QAction* disconnectAll = menu.addAction(QObject::tr("Disconnect all inputs"));
    QAction* remove = menu.addAction(QObject::tr("Delete"));
    QAction* chosen = menu.exec(event->screenPos());
    if (!chosen) {
        return;
    }
    int id = m_id;
    NodeEditor& editor = m_editor;
    if (chosen == edit) {
        emit editor.nodeActivated(id);
    }
    else if (chosen == rename) {
        bool ok = false;
        QString name = QInputDialog::getText(nullptr, QObject::tr("Rename"), QObject::tr("Name:"), QLineEdit::Normal,
                                             QString::fromStdString(o->name), &ok);
        if (ok && !name.isEmpty()) {
            emit editor.renameRequested(id, name);
        }
    }
    else if (chosen == visible) {
        emit editor.visibilityToggleRequested(id, !o->visible);
    }
    else if (chosen == add) {
        editor.showAddNodePopup(scenePos() + QPointF(nodeWidth + columnGap, 0), id);
    }
    else if (chosen == disconnectAll) {
        for (size_t i = 0; i < m_inputs.size(); ++i) {
            if (m_inputs[i]) {
                emit editor.disconnectRequested(id, static_cast<int>(i), -1);
            }
        }
    }
    else if (chosen == remove) {
        emit editor.deleteRequested(id);
    }
}

// ---------------------------------------------------------------------------------------------------------
// the view: zoom, pan, wiring by drag and drop

class NodeView : public QGraphicsView
{
public:
    NodeView(NodeEditor& editor, QGraphicsScene* scene)
        : QGraphicsView(scene)
        , m_editor(editor)
    {
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        setDragMode(RubberBandDrag);
        setTransformationAnchor(AnchorUnderMouse);
        setViewportUpdateMode(FullViewportUpdate);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setFrameShape(QFrame::NoFrame);
        setSceneRect(-20000, -20000, 40000, 40000);
    }

protected:
    void drawBackground(QPainter* painter, QRectF const& rect) override
    {
        painter->fillRect(rect, QColor(244, 245, 248));
        double step = 20;
        double left = std::floor(rect.left() / step) * step;
        double top = std::floor(rect.top() / step) * step;
        QPen minor(QColor(232, 234, 239), 0);
        QPen major(QColor(218, 221, 228), 0);
        for (double x = left; x < rect.right(); x += step) {
            painter->setPen(std::fmod(std::abs(x), 100.0) < 1e-6 ? major : minor);
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
        for (double y = top; y < rect.bottom(); y += step) {
            painter->setPen(std::fmod(std::abs(y), 100.0) < 1e-6 ? major : minor);
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    }

    void wheelEvent(QWheelEvent* event) override
    {
        double factor = std::pow(1.0015, event->angleDelta().y());
        double current = transform().m11();
        factor = std::clamp(current * factor, 0.15, 3.0) / current;
        scale(factor, factor);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::MiddleButton) {
            m_panning = true;
            m_panStart = event->pos();
            setCursor(Qt::ClosedHandCursor);
            return;
        }
        if (event->button() == Qt::LeftButton) {
            if (auto port = portAt(event->pos())) {
                startWire(port, mapToScene(event->pos()));
                return;
            }
        }
        QGraphicsView::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_panning) {
            QPoint delta = event->pos() - m_panStart;
            m_panStart = event->pos();
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
            verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
            return;
        }
        if (m_wire) {
            QPointF p = mapToScene(event->pos());
            PortItem* target = portAt(event->pos());
            if (target && target->highlight == PortItem::Highlight::Accept) {
                p = target->scenePos();
            }
            m_wire->setPath(m_fromOutput ? wirePath(m_anchor, p) : wirePath(p, m_anchor));
            return;
        }
        QGraphicsView::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (m_panning && event->button() == Qt::MiddleButton) {
            m_panning = false;
            unsetCursor();
            return;
        }
        if (m_wire && event->button() == Qt::LeftButton) {
            finishWire(portAt(event->pos()), mapToScene(event->pos()));
            return;
        }
        QGraphicsView::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (!itemAt(event->pos())) {
            m_editor.showAddNodePopup(mapToScene(event->pos()));
            return;
        }
        QGraphicsView::mouseDoubleClickEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override
    {
        if (itemAt(event->pos())) {
            QGraphicsView::contextMenuEvent(event);
            return;
        }
        QMenu menu;
        QAction* add = menu.addAction(QObject::tr("Add node..."));
        QAction* arrange = menu.addAction(QObject::tr("Arrange nodes"));
        QAction* fit = menu.addAction(QObject::tr("Fit all"));
        QAction* chosen = menu.exec(event->globalPos());
        if (chosen == add) {
            m_editor.showAddNodePopup(mapToScene(event->pos()));
        }
        else if (chosen == arrange) {
            m_editor.arrange();
            m_editor.fitAll();
        }
        else if (chosen == fit) {
            m_editor.fitAll();
        }
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Escape && m_wire) {
            cancelWire();
            return;
        }
        QGraphicsView::keyPressEvent(event);
    }

private:
    PortItem* portAt(QPoint const& pos) const
    {
        for (QGraphicsItem* item : items(QRect(pos - QPoint(5, 5), QSize(11, 11)))) {
            if (auto port = dynamic_cast<PortItem*>(item)) {
                return port;
            }
        }
        return nullptr;
    }

    void startWire(PortItem* port, QPointF const& scenePos)
    {
        Document const& doc = m_editor.document();
        m_fromOutput = !port->isInput();
        if (m_fromOutput) {
            m_sourceId = port->node->id();
        }
        else {
            // dragging from a connected input picks up its (last) wire, to move it or drop it
            m_targetId = port->node->id();
            m_param = port->paramIndex;
            WireItem* last = nullptr;
            for (WireItem* w : port->node->wires) {
                if (w->target == port->node && w->paramIndex == port->paramIndex) {
                    last = w;
                }
            }
            if (last) {
                m_sourceId = last->source->id();
                m_fromOutput = true;
                m_pickedUp = true;
                emit m_editor.disconnectRequested(m_targetId, m_param, m_sourceId);
                port = m_editor.node(m_sourceId) ? m_editor.node(m_sourceId)->output() : nullptr;
                if (!port) {
                    return;
                }
            }
        }
        m_anchor = port->scenePos();
        m_wire = new QGraphicsPathItem;
        m_wire->setPen(QPen(QColor(30, 110, 230), 2.2, Qt::DashLine));
        m_wire->setZValue(5);
        scene()->addItem(m_wire);
        m_wire->setPath(m_fromOutput ? wirePath(m_anchor, scenePos) : wirePath(scenePos, m_anchor));

        // show which ports accept the wire
        for (QGraphicsItem* item : scene()->items()) {
            auto p = dynamic_cast<PortItem*>(item);
            if (!p) {
                continue;
            }
            bool ok = false;
            if (m_fromOutput && p->isInput()) {
                ok = doc.checkConnection(p->node->id(), p->paramIndex, m_sourceId).empty();
            }
            else if (!m_fromOutput && !p->isInput()) {
                ok = doc.checkConnection(m_targetId, m_param, p->node->id()).empty();
            }
            p->highlight = ok ? PortItem::Highlight::Accept : PortItem::Highlight::Reject;
            p->update();
        }
        emit m_editor.hint(QObject::tr("Drop the wire on a highlighted %1, or on the empty canvas to %2.")
                               .arg(m_fromOutput ? QObject::tr("input") : QObject::tr("output"),
                                    m_fromOutput ? QObject::tr("add a node wired to it")
                                                 : QObject::tr("cancel")));
    }

    void finishWire(PortItem* port, QPointF const& scenePos)
    {
        bool fromOutput = m_fromOutput;
        int source = m_sourceId, target = m_targetId, param = m_param;
        bool pickedUp = m_pickedUp;
        cancelWire();
        if (port && fromOutput && port->isInput()) {
            emit m_editor.connectRequested(port->node->id(), port->paramIndex, source);
        }
        else if (port && !fromOutput && !port->isInput()) {
            emit m_editor.connectRequested(target, param, port->node->id());
        }
        else if (!port && fromOutput && !pickedUp && source >= 0) {
            m_editor.showAddNodePopup(scenePos, source);
        }
    }

    void cancelWire()
    {
        delete m_wire;
        m_wire = nullptr;
        m_sourceId = m_targetId = m_param = -1;
        m_pickedUp = false;
        for (QGraphicsItem* item : scene()->items()) {
            if (auto p = dynamic_cast<PortItem*>(item)) {
                p->highlight = PortItem::Highlight::None;
                p->update();
            }
        }
    }

    NodeEditor& m_editor;
    bool m_panning = false;
    QPoint m_panStart;
    QGraphicsPathItem* m_wire = nullptr;
    bool m_fromOutput = true;
    bool m_pickedUp = false;
    int m_sourceId = -1, m_targetId = -1, m_param = -1;
    QPointF m_anchor;
};

// ---------------------------------------------------------------------------------------------------------
// the operation search popup

namespace
{

class AddNodePopup : public QFrame
{
public:
    AddNodePopup(OperationRegistry const& registry, std::function<void(QString const&)> chosen)
        : QFrame(nullptr, Qt::Popup)
        , m_chosen(std::move(chosen))
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setFrameShape(QFrame::StyledPanel);
        m_filter = new QLineEdit(this);
        m_filter->setPlaceholderText(tr("Search operations, e.g. slider, box, select"));
        m_list = new QListWidget(this);
        for (auto const* spec : registry.all()) {
            auto item = new QListWidgetItem(QString::fromStdString(spec->name) + QStringLiteral("   - ") +
                                            QString::fromStdString(spec->category));
            item->setData(Qt::UserRole, QString::fromStdString(spec->id));
            item->setToolTip(QString::fromStdString(spec->doc));
            m_list->addItem(item);
        }
        m_list->setCurrentRow(0);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(4, 4, 4, 4);
        layout->addWidget(m_filter);
        layout->addWidget(m_list);
        resize(380, 340);

        connect(m_filter, &QLineEdit::textChanged, this, [this](QString const& text) { filter(text); });
        connect(m_filter, &QLineEdit::returnPressed, this, [this]() { choose(m_list->currentItem()); });
        connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { choose(item); });
        m_filter->installEventFilter(this);
        m_filter->setFocus();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_filter && event->type() == QEvent::KeyPress) {
            auto key = static_cast<QKeyEvent*>(event)->key();
            if (key == Qt::Key_Down || key == Qt::Key_Up) {
                int step = key == Qt::Key_Down ? 1 : -1;
                int row = m_list->currentRow();
                for (int r = row + step; r >= 0 && r < m_list->count(); r += step) {
                    if (!m_list->item(r)->isHidden()) {
                        m_list->setCurrentRow(r);
                        break;
                    }
                }
                return true;
            }
        }
        return QFrame::eventFilter(watched, event);
    }

private:
    void filter(QString const& text)
    {
        QStringList words = text.toLower().split(' ', Qt::SkipEmptyParts);
        bool first = true;
        for (int r = 0; r < m_list->count(); ++r) {
            QListWidgetItem* item = m_list->item(r);
            QString hay = item->text().toLower() + " " + item->data(Qt::UserRole).toString().toLower();
            bool match = std::all_of(words.begin(), words.end(), [&](QString const& w) { return hay.contains(w); });
            item->setHidden(!match);
            if (match && first) {
                m_list->setCurrentItem(item);
                first = false;
            }
        }
    }

    void choose(QListWidgetItem* item)
    {
        if (item && !item->isHidden()) {
            QString id = item->data(Qt::UserRole).toString();
            auto chosen = m_chosen;
            close();
            chosen(id);
        }
    }

    std::function<void(QString const&)> m_chosen;
    QLineEdit* m_filter;
    QListWidget* m_list;
};

} // namespace

// ---------------------------------------------------------------------------------------------------------
// NodeEditor

NodeEditor::NodeEditor(Document const& document, QWidget* parent)
    : QWidget(parent)
    , m_document(document)
{
    m_scene = new QGraphicsScene(this);
    m_view = new NodeView(*this, m_scene);

    auto toolbar = new QToolBar(this);
    toolbar->setIconSize(QSize(16, 16));
    toolbar->addAction(tr("+ Add node"), this, [this]() {
        showAddNodePopup(m_view->mapToScene(m_view->viewport()->rect().center()));
    });
    toolbar->addAction(tr("Arrange"), this, [this]() {
        arrange();
        fitAll();
    });
    toolbar->addAction(tr("Fit"), this, &NodeEditor::fitAll);
    auto help = new QLabel(tr("  Drag from an output (right) to an input (left) to connect  |  drag a connected "
                              "input to move or remove its wire  |  double-click the canvas to add a node  "
                              "|  wheel: zoom, middle mouse: pan"),
                           this);
    help->setStyleSheet("color: #666;");
    toolbar->addWidget(help);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(toolbar);
    layout->addWidget(m_view, 1);

    connect(&document, &Document::objectAdded, this, &NodeEditor::onObjectAdded);
    connect(&document, &Document::objectRemoved, this, &NodeEditor::onObjectRemoved);
    connect(&document, &Document::objectChanged, this, &NodeEditor::onObjectChanged);
    connect(&document, &Document::objectAppearanceChanged, this, &NodeEditor::onAppearanceChanged);
    connect(m_scene, &QGraphicsScene::selectionChanged, this, &NodeEditor::onSelectionChanged);

    // the objects that exist already
    for (int row = 0; row < document.count(); ++row) {
        onObjectAdded(document.at(row).id);
    }
}

NodeEditor::~NodeEditor()
{
    // wires remove themselves from their nodes: delete them before the nodes
    for (QGraphicsItem* item : m_scene->items()) {
        if (dynamic_cast<WireItem*>(item)) {
            delete item;
        }
    }
}

NodeItem* NodeEditor::node(int id) const
{
    auto it = m_nodes.find(id);
    return it == m_nodes.end() ? nullptr : it->second;
}

int NodeEditor::wireCount() const
{
    int n = 0;
    for (QGraphicsItem* item : m_scene->items()) {
        n += dynamic_cast<WireItem*>(item) ? 1 : 0;
    }
    return n;
}

QPointF NodeEditor::portScenePos(int id, int paramIndex) const
{
    NodeItem* n = node(id);
    PortItem* port = n ? (paramIndex < 0 ? n->output() : n->input(paramIndex)) : nullptr;
    return port ? port->scenePos() : QPointF();
}

void NodeEditor::onObjectAdded(int id)
{
    auto node = new NodeItem(*this, id);
    m_scene->addItem(node);
    m_nodes[id] = node;
    ModelObject const* o = m_document.object(id);
    if (m_hasPending) {
        m_hasPending = false;
        node->setPos(m_pendingPos);
        emit nodeMoved(id, m_pendingPos.x(), m_pendingPos.y());
    }
    else if (o->hasNodePosition) {
        node->setPos(o->nodeX, o->nodeY);
    }
    else {
        placeNew(node);
    }
    rebuildWires(id);
}

void NodeEditor::onObjectRemoved(int id)
{
    NodeItem* n = node(id);
    if (!n) {
        return;
    }
    removeWires(id);
    m_nodes.erase(id);
    delete n;
}

void NodeEditor::onObjectChanged(int id)
{
    if (NodeItem* n = node(id)) {
        n->refresh();
        rebuildWires(id);
        // the output color follows the result kind
        for (WireItem* w : n->wires) {
            w->updatePath();
        }
    }
}

void NodeEditor::onAppearanceChanged(int id)
{
    if (NodeItem* n = node(id)) {
        n->refresh();
    }
}

void NodeEditor::removeWires(int id)
{
    NodeItem* n = node(id);
    if (!n) {
        return;
    }
    auto wires = n->wires;
    for (WireItem* w : wires) {
        delete w;
    }
}

void NodeEditor::rebuildWires(int targetId)
{
    NodeItem* target = node(targetId);
    ModelObject const* o = m_document.object(targetId);
    if (!target || !o) {
        return;
    }
    auto wires = target->wires;
    for (WireItem* w : wires) {
        if (w->target == target) {
            delete w;
        }
    }
    OperationSpec const* spec = m_document.registry().find(o->operationId);
    for (size_t i = 0; i < o->arguments.size() && i < spec->params.size(); ++i) {
        if (!target->input(static_cast<int>(i))) {
            continue;
        }
        std::vector<ObjectRef> refs;
        if (auto r = std::get_if<ObjectRef>(&o->arguments[i])) {
            refs.push_back(*r);
        }
        else if (auto rl = std::get_if<RefList>(&o->arguments[i])) {
            refs = *rl;
        }
        for (auto const& r : refs) {
            if (NodeItem* source = node(r.objectId)) {
                m_scene->addItem(new WireItem(*this, source, target, static_cast<int>(i), r.isSubShape()));
            }
        }
    }
}

void NodeEditor::placeNew(NodeItem* n)
{
    // right of its inputs, below the nodes that are already in that column
    ModelObject const* o = m_document.object(n->id());
    double x = 0;
    for (auto const& argument : o->arguments) {
        for (int source : Document::sources(argument)) {
            if (NodeItem* s = node(source)) {
                x = std::max(x, s->pos().x() + nodeWidth + columnGap);
            }
        }
    }
    double y = 0;
    for (auto const& [id, other] : m_nodes) {
        if (other != n && std::abs(other->pos().x() - x) < nodeWidth) {
            y = std::max(y, other->pos().y() + other->height() + nodeGap);
        }
    }
    n->setPos(x, y);
}

void NodeEditor::arrange()
{
    // columns by the longest path from the inputs; within a column, order by the mean height of the inputs
    std::map<int, int> column;
    int columns = 0;
    for (int row = 0; row < m_document.count(); ++row) {
        ModelObject const& o = m_document.at(row);
        int c = 0;
        for (auto const& argument : o.arguments) {
            for (int source : Document::sources(argument)) {
                if (column.count(source)) {
                    c = std::max(c, column[source] + 1);
                }
            }
        }
        column[o.id] = c;
        columns = std::max(columns, c + 1);
    }

    std::map<int, double> center; // vertical centers of placed nodes
    double x = 0;
    for (int c = 0; c < columns; ++c) {
        std::vector<std::pair<double, int>> order; // (key, id)
        for (int row = 0; row < m_document.count(); ++row) {
            ModelObject const& o = m_document.at(row);
            if (column[o.id] != c) {
                continue;
            }
            double sum = 0;
            int n = 0;
            for (auto const& argument : o.arguments) {
                for (int source : Document::sources(argument)) {
                    if (center.count(source)) {
                        sum += center[source];
                        ++n;
                    }
                }
            }
            order.emplace_back(n ? sum / n : row * 1000.0, o.id);
        }
        std::stable_sort(order.begin(), order.end(),
                         [](auto const& a, auto const& b) { return a.first < b.first; });

        // stack the column, keeping each node near its inputs where there is room; a column that gets too
        // tall (e.g. many section curves of one loft) wraps into several sub-columns
        bool first = true;
        double next = 0, startTop = 0;
        int sub = 0;
        for (auto const& [key, id] : order) {
            NodeItem* n = node(id);
            if (!n) {
                continue;
            }
            bool hasInputs = key < 999.0 * m_document.count() || c > 0;
            double wanted = (c > 0 && hasInputs) ? key - n->height() / 2 : next;
            double top = first ? wanted : std::max(next, wanted);
            if (first) {
                startTop = top;
            }
            else if (top + n->height() > startTop + maxColumnHeight) {
                ++sub;
                top = startTop;
            }
            first = false;
            n->setPos(x + sub * (nodeWidth + columnGap), top);
            center[id] = top + n->height() / 2;
            next = top + n->height() + nodeGap;
            emit nodeMoved(id, n->pos().x(), n->pos().y());
        }
        x += (sub + 1) * (nodeWidth + columnGap);
    }
}

void NodeEditor::fitAll()
{
    QRectF bounds;
    for (auto const& [id, n] : m_nodes) {
        bounds |= n->sceneBoundingRect();
    }
    if (bounds.isEmpty()) {
        m_view->resetTransform();
        m_view->centerOn(0, 0);
        return;
    }
    m_view->fitInView(bounds.adjusted(-30, -30, 30, 30), Qt::KeepAspectRatio);
    double s = m_view->transform().m11();
    if (s > 1.0) {
        m_view->scale(1.0 / s, 1.0 / s);
    }
    m_view->centerOn(bounds.center());
}

void NodeEditor::selectNode(int id)
{
    m_syncing = true;
    m_scene->clearSelection();
    if (NodeItem* n = node(id)) {
        n->setSelected(true);
        m_view->ensureVisible(n, 40, 40);
    }
    m_syncing = false;
}

void NodeEditor::onSelectionChanged()
{
    if (m_syncing) {
        return;
    }
    auto selected = m_scene->selectedItems();
    if (selected.size() == 1) {
        if (auto n = dynamic_cast<NodeItem*>(selected.front())) {
            emit nodeSelected(n->id());
        }
    }
}

void NodeEditor::nodeMovedByUser(NodeItem* n)
{
    emit nodeMoved(n->id(), n->pos().x(), n->pos().y());
}

void NodeEditor::showAddNodePopup(QPointF const& scenePos, int sourceId)
{
    auto popup = new AddNodePopup(m_document.registry(), [this, scenePos, sourceId](QString const& operationId) {
        m_hasPending = true;
        m_pendingPos = scenePos;
        emit createRequested(operationId, sourceId);
        m_hasPending = false;
    });
    popup->move(m_view->viewport()->mapToGlobal(m_view->mapFromScene(scenePos)));
    popup->show();
}

} // namespace gui

#include "view/ObjectListModel.h"

#include "model/Document.h"

#include <QBrush>
#include <QColor>
#include <QPixmap>
#include <QPainter>
#include <QIcon>

namespace gui
{

ObjectListModel::ObjectListModel(Document const& document, QObject* parent)
    : QAbstractTableModel(parent)
    , m_document(document)
{
    connect(&document, &Document::objectAboutToBeAdded, this, [this](int row) { beginInsertRows({}, row, row); });
    connect(&document, &Document::objectAdded, this, [this](int) { endInsertRows(); });
    connect(&document, &Document::objectAboutToBeRemoved, this,
            [this](int, int row) { beginRemoveRows({}, row, row); });
    connect(&document, &Document::objectRemoved, this, [this](int) { endRemoveRows(); });
    connect(&document, &Document::objectChanged, this, &ObjectListModel::onChanged);
    connect(&document, &Document::aboutToReorder, this, [this]() { beginResetModel(); });
    connect(&document, &Document::reordered, this, [this]() { endResetModel(); });
    connect(&document, &Document::objectAppearanceChanged, this, &ObjectListModel::onChanged);
}

void ObjectListModel::onChanged(int id)
{
    int row = m_document.rowOf(id);
    if (row >= 0) {
        emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    }
}

int ObjectListModel::rowCount(QModelIndex const& parent) const
{
    return parent.isValid() ? 0 : m_document.count();
}

int ObjectListModel::columnCount(QModelIndex const& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

int ObjectListModel::idAt(int row) const
{
    return row >= 0 && row < m_document.count() ? m_document.at(row).id : -1;
}

QModelIndex ObjectListModel::indexOfId(int id, int column) const
{
    int row = m_document.rowOf(id);
    return row < 0 ? QModelIndex() : index(row, column);
}

QVariant ObjectListModel::data(QModelIndex const& index, int role) const
{
    if (!index.isValid() || index.row() >= m_document.count()) {
        return {};
    }
    ModelObject const& object = m_document.at(index.row());
    OperationSpec const* spec = m_document.registry().find(object.operationId);

    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
        switch (index.column()) {
        case NameColumn: return QString::fromStdString(object.name);
        case KindColumn: return QString::fromStdString(kindName(object.kind()));
        case OperationColumn: return spec ? QString::fromStdString(spec->name) : QString();
        case ResultColumn:
            if (!object.ok()) {
                return QString::fromStdString(object.error);
            }
            if (auto text = std::get_if<std::string>(&object.result)) {
                return QString::fromStdString(*text);
            }
            if (auto number = std::get_if<double>(&object.result)) {
                return QString::number(*number, 'g', 8);
            }
            if (object.shape) {
                return QString::fromStdString(shapeTypeName(object.shape->shape().ShapeType()));
            }
            return {};
        }
        break;
    case Qt::CheckStateRole:
        if (index.column() == NameColumn && object.displayable()) {
            return object.visible ? Qt::Checked : Qt::Unchecked;
        }
        break;
    case Qt::DecorationRole:
        if (index.column() == NameColumn) {
            QPixmap pixmap(12, 12);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            QColor color = object.ok() ? QColor::fromRgbF(object.color.r, object.color.g, object.color.b)
                                       : QColor(Qt::red);
            painter.setBrush(color);
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(1, 1, 10, 10);
            return QIcon(pixmap);
        }
        break;
    case Qt::ForegroundRole:
        if (!object.ok()) {
            return QBrush(QColor(200, 0, 0));
        }
        if (!object.visible && object.displayable()) {
            return QBrush(QColor(140, 140, 140));
        }
        break;
    case Qt::ToolTipRole:
        if (!object.ok()) {
            return QString::fromStdString(object.error);
        }
        return spec ? QString::fromStdString(spec->signature) : QString();
    }
    return {};
}

QVariant ObjectListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case NameColumn: return tr("Object");
    case KindColumn: return tr("Kind");
    case OperationColumn: return tr("Operation");
    case ResultColumn: return tr("Result");
    }
    return {};
}

Qt::ItemFlags ObjectListModel::flags(QModelIndex const& index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    if (index.column() == NameColumn) {
        f |= Qt::ItemIsEditable | Qt::ItemIsUserCheckable;
    }
    return f;
}

bool ObjectListModel::setData(QModelIndex const& index, QVariant const& value, int role)
{
    int id = idAt(index.row());
    if (id < 0 || index.column() != NameColumn) {
        return false;
    }
    if (role == Qt::EditRole) {
        emit renameRequested(id, value.toString());
        return true;
    }
    if (role == Qt::CheckStateRole) {
        emit visibilityToggleRequested(id, value.toInt() == Qt::Checked);
        return true;
    }
    return false;
}

} // namespace gui

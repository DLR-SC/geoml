#pragma once
// View: adapts the document to Qt's item views (the object list).
// It only reads the document; edits in the list are forwarded as signals to the controller.

#include <QAbstractTableModel>

namespace gui
{

class Document;

class ObjectListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column
    {
        NameColumn,
        KindColumn,
        OperationColumn,
        ResultColumn,
        ColumnCount
    };

    explicit ObjectListModel(Document const& document, QObject* parent = nullptr);

    int rowCount(QModelIndex const& parent = QModelIndex()) const override;
    int columnCount(QModelIndex const& parent = QModelIndex()) const override;
    QVariant data(QModelIndex const& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(QModelIndex const& index) const override;
    bool setData(QModelIndex const& index, QVariant const& value, int role) override;

    int idAt(int row) const;
    QModelIndex indexOfId(int id, int column = 0) const;

signals:
    void renameRequested(int id, QString const& name);
    void visibilityToggleRequested(int id, bool visible);

private:
    void onChanged(int id);

    Document const& m_document;
};

} // namespace gui

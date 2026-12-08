#pragma once
// View: lists all geoml operations by category, with a search filter.

#include <QWidget>

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;

namespace gui
{

class OperationRegistry;

class OperationBrowser : public QWidget
{
    Q_OBJECT

public:
    explicit OperationBrowser(OperationRegistry const& registry, QWidget* parent = nullptr);

signals:
    /// The user wants to create a new object with this operation (double click or Enter).
    void operationActivated(QString const& operationId);

private:
    void applyFilter(QString const& text);
    void showDoc(QTreeWidgetItem* item);

    OperationRegistry const& m_registry;
    QLineEdit* m_filter;
    QTreeWidget* m_tree;
    QLabel* m_doc;
};

} // namespace gui

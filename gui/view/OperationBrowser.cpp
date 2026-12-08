#include "view/OperationBrowser.h"

#include "model/Operation.h"

#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace gui
{

namespace
{
constexpr int OperationIdRole = Qt::UserRole + 1;
}

OperationBrowser::OperationBrowser(OperationRegistry const& registry, QWidget* parent)
    : QWidget(parent)
    , m_registry(registry)
{
    m_filter = new QLineEdit(this);
    m_filter->setPlaceholderText(tr("Search operations..."));
    m_filter->setClearButtonEnabled(true);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);

    m_doc = new QLabel(this);
    m_doc->setWordWrap(true);
    m_doc->setTextFormat(Qt::RichText);
    m_doc->setMinimumHeight(60);
    m_doc->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_doc->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto create = new QPushButton(tr("Create..."), this);
    create->setToolTip(tr("Create a new object with the selected operation (or double click it)"));

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_filter);
    layout->addWidget(m_tree, 1);
    layout->addWidget(m_doc);
    layout->addWidget(create);

    for (auto const& category : registry.categories()) {
        auto categoryItem = new QTreeWidgetItem(m_tree, {QString::fromStdString(category)});
        QFont bold = categoryItem->font(0);
        bold.setBold(true);
        categoryItem->setFont(0, bold);
        categoryItem->setFlags(Qt::ItemIsEnabled);
        for (auto const* spec : registry.all()) {
            if (spec->category != category) {
                continue;
            }
            auto item = new QTreeWidgetItem(categoryItem, {QString::fromStdString(spec->name)});
            item->setData(0, OperationIdRole, QString::fromStdString(spec->id));
            item->setToolTip(0, QString::fromStdString(spec->signature));
        }
    }
    m_tree->expandAll();

    connect(m_filter, &QLineEdit::textChanged, this, &OperationBrowser::applyFilter);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { showDoc(item); });
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        QString id = item->data(0, OperationIdRole).toString();
        if (!id.isEmpty()) {
            emit operationActivated(id);
        }
    });
    connect(create, &QPushButton::clicked, this, [this]() {
        if (auto item = m_tree->currentItem()) {
            QString id = item->data(0, OperationIdRole).toString();
            if (!id.isEmpty()) {
                emit operationActivated(id);
            }
        }
    });
}

void OperationBrowser::applyFilter(QString const& text)
{
    for (int c = 0; c < m_tree->topLevelItemCount(); ++c) {
        QTreeWidgetItem* category = m_tree->topLevelItem(c);
        bool anyVisible = false;
        for (int i = 0; i < category->childCount(); ++i) {
            QTreeWidgetItem* item = category->child(i);
            bool match = text.isEmpty() || item->text(0).contains(text, Qt::CaseInsensitive) ||
                         category->text(0).contains(text, Qt::CaseInsensitive);
            item->setHidden(!match);
            anyVisible |= match;
        }
        category->setHidden(!anyVisible);
    }
}

void OperationBrowser::showDoc(QTreeWidgetItem* item)
{
    if (!item) {
        m_doc->clear();
        return;
    }
    OperationSpec const* spec = m_registry.find(item->data(0, OperationIdRole).toString().toStdString());
    if (!spec) {
        m_doc->clear();
        return;
    }
    m_doc->setText(QString("<b>%1</b><br><code>%2</code><br>%3")
                       .arg(QString::fromStdString(spec->name).toHtmlEscaped(),
                            QString::fromStdString(spec->signature).toHtmlEscaped(),
                            QString::fromStdString(spec->doc).toHtmlEscaped().replace("\n", "<br>")));
}

} // namespace gui

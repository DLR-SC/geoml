#pragma once
// View: details of the selected object (its recipe, its result and geometric information).

#include <QTextBrowser>

namespace gui
{

class Document;

class PropertiesView : public QTextBrowser
{
    Q_OBJECT

public:
    explicit PropertiesView(Document const& document, QWidget* parent = nullptr);

    void showObject(int objectId);
    int objectId() const { return m_objectId; }

private:
    Document const& m_document;
    int m_objectId = -1;
};

} // namespace gui

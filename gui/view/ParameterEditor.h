#pragma once
// View: a form for the parameters of an operation, either to create a new object
// or to edit the arguments of an existing one (with live update).

#include "model/Value.h"

#include <QWidget>

#include <functional>
#include <vector>

class QCheckBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QScrollArea;

namespace gui
{

class Document;
struct OperationSpec;
struct ParamSpec;

class ParameterEditor : public QWidget
{
    Q_OBJECT

public:
    explicit ParameterEditor(Document const& document, QWidget* parent = nullptr);

    /// Shows the form to create a new object with default arguments.
    void editNew(OperationSpec const* spec);
    /// Shows the form with the arguments of an existing object.
    void editObject(int objectId);
    void clearEditor();

    int objectId() const { return m_objectId; }
    OperationSpec const* spec() const { return m_spec; }

    /// Sets a reference parameter from a pick in the 3D view (appends for reference lists).
    void setPickedRef(int paramIndex, ObjectRef const& ref);

    /// Updates the object choices of reference parameters, e.g. after objects were added or renamed.
    void refreshObjectChoices();

    /// Reloads the argument values of the edited object (e.g. after undoing an edit elsewhere).
    void reloadValues();

signals:
    void createRequested(QString const& operationId, std::vector<gui::Value> const& values);
    void applyRequested(int objectId, std::vector<gui::Value> const& values);
    void pickRequested(int paramIndex, int shapeType);

private:
    struct Field
    {
        std::function<Value()> get;          // throws on invalid input
        std::function<void(Value const&)> set;
        std::function<void()> refreshChoices;
    };

    void rebuild(std::vector<Value> const& values);
    Field makeField(int index, ParamSpec const& p, QWidget*& widget);
    Field makeWiredField(ParamSpec const& p, Value const& value, QWidget*& widget);
    void edited();
    bool collect(std::vector<Value>& values);
    void submit();
    std::vector<std::pair<int, QString>> objectChoices() const;

    Document const& m_document;
    OperationSpec const* m_spec = nullptr;
    int m_objectId = -1;
    bool m_loading = false;

    QLabel* m_title;
    QLabel* m_doc;
    QScrollArea* m_scroll;
    QWidget* m_form = nullptr;
    QLabel* m_status;
    QCheckBox* m_live;
    QPushButton* m_submit;
    std::vector<Field> m_fields;
};

} // namespace gui

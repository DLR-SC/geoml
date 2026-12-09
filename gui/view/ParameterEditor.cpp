#include "view/ParameterEditor.h"

#include "model/Document.h"
#include "model/Operation.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>
#include <memory>
#include <stdexcept>

namespace gui
{

namespace
{

struct SubTypeChoice
{
    char const* name;
    TopAbs_ShapeEnum type;
};

SubTypeChoice const subTypes[] = {
    {"whole object", TopAbs_SHAPE}, {"Vertex", TopAbs_VERTEX}, {"Edge", TopAbs_EDGE}, {"Wire", TopAbs_WIRE},
    {"Face", TopAbs_FACE},          {"Shell", TopAbs_SHELL},   {"Solid", TopAbs_SOLID},
};

SubTypeChoice const shapeTypes[] = {
    {"Vertex", TopAbs_VERTEX}, {"Edge", TopAbs_EDGE},   {"Wire", TopAbs_WIRE},         {"Face", TopAbs_FACE},
    {"Shell", TopAbs_SHELL},   {"Solid", TopAbs_SOLID}, {"CompSolid", TopAbs_COMPSOLID}, {"Compound", TopAbs_COMPOUND},
};

QDoubleSpinBox* makeSpin(QWidget* parent, double minimum, double maximum)
{
    auto spin = new QDoubleSpinBox(parent);
    spin->setDecimals(6);
    spin->setRange(minimum, maximum);
    spin->setSingleStep(0.1);
    spin->setKeyboardTracking(false);
    spin->setMinimumWidth(70);
    return spin;
}

QVariant packRef(ObjectRef const& r)
{
    return QVariantList{r.objectId, static_cast<int>(r.subType), r.subIndex};
}

ObjectRef unpackRef(QVariant const& v)
{
    QVariantList l = v.toList();
    if (l.size() != 3) {
        return {};
    }
    return ObjectRef{l[0].toInt(), static_cast<TopAbs_ShapeEnum>(l[1].toInt()), l[2].toInt()};
}

} // namespace

ParameterEditor::ParameterEditor(Document const& document, QWidget* parent)
    : QWidget(parent)
    , m_document(document)
{
    m_title = new QLabel(this);
    QFont f = m_title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    m_title->setFont(f);
    m_title->setWordWrap(true);

    m_doc = new QLabel(this);
    m_doc->setWordWrap(true);
    m_doc->setTextFormat(Qt::RichText);
    m_doc->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_live = new QCheckBox(tr("Live update"), this);
    m_live->setChecked(true);
    m_live->setToolTip(tr("Recompute the object (and everything depending on it) on every change"));

    m_submit = new QPushButton(this);

    auto buttons = new QHBoxLayout;
    buttons->addWidget(m_live);
    buttons->addStretch();
    buttons->addWidget(m_submit);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_title);
    layout->addWidget(m_doc);
    layout->addWidget(m_scroll, 1);
    layout->addWidget(m_status);
    layout->addLayout(buttons);

    connect(m_submit, &QPushButton::clicked, this, &ParameterEditor::submit);
    clearEditor();
}

void ParameterEditor::clearEditor()
{
    m_spec = nullptr;
    m_objectId = -1;
    m_fields.clear();
    m_title->setText(tr("No operation"));
    m_doc->setText(tr("Double click an operation to create an object, or select an object to edit its parameters."));
    if (m_form) {
        m_form->deleteLater();
        m_form = nullptr;
    }
    m_status->clear();
    m_submit->setEnabled(false);
    m_submit->setText(tr("Create"));
    m_live->setVisible(false);
}

void ParameterEditor::editNew(OperationSpec const* spec)
{
    if (!spec) {
        clearEditor();
        return;
    }
    m_spec = spec;
    m_objectId = -1;
    std::vector<Value> defaults;
    for (auto const& p : spec->params) {
        defaults.push_back(p.defaultValue);
    }
    rebuild(defaults);
    m_title->setText(tr("New: %1").arg(QString::fromStdString(spec->name)));
    m_submit->setText(tr("Create"));
    m_submit->setEnabled(true);
    m_live->setVisible(false);
}

void ParameterEditor::editObject(int objectId)
{
    ModelObject const* object = m_document.object(objectId);
    OperationSpec const* spec = object ? m_document.registry().find(object->operationId) : nullptr;
    if (!spec) {
        clearEditor();
        return;
    }
    m_spec = spec;
    m_objectId = objectId;
    rebuild(object->arguments);
    m_title->setText(QString::fromStdString(object->name + "  (" + spec->name + ")"));
    m_submit->setText(tr("Apply"));
    m_submit->setEnabled(true);
    m_live->setVisible(!spec->params.empty());
}

void ParameterEditor::reloadValues()
{
    ModelObject const* object = m_document.object(m_objectId);
    if (!object || object->arguments.size() != m_fields.size()) {
        return;
    }
    m_loading = true;
    for (size_t i = 0; i < m_fields.size(); ++i) {
        m_fields[i].set(object->arguments[i]);
    }
    m_loading = false;
}

void ParameterEditor::rebuild(std::vector<Value> const& values)
{
    m_loading = true;
    m_fields.clear();
    if (m_form) {
        m_form->deleteLater();
    }
    m_form = new QWidget;
    auto form = new QFormLayout(m_form);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);

    for (size_t i = 0; i < m_spec->params.size(); ++i) {
        ParamSpec const& p = m_spec->params[i];
        QWidget* widget = nullptr;
        Value const& value = i < values.size() ? values[i] : p.defaultValue;
        Field field = isWired(p, value) ? makeWiredField(p, value, widget) : makeField(static_cast<int>(i), p, widget);
        auto label = new QLabel(QString::fromStdString(p.name), m_form);
        label->setToolTip(QString::fromStdString(p.doc));
        widget->setToolTip(QString::fromStdString(p.doc));
        form->addRow(label, widget);
        field.set(i < values.size() ? values[i] : p.defaultValue);
        m_fields.push_back(std::move(field));
    }
    if (m_spec->params.empty()) {
        form->addRow(new QLabel(tr("This operation has no parameters."), m_form));
    }
    m_scroll->setWidget(m_form);

    m_doc->setText(QString("<code>%1</code><br>%2")
                       .arg(QString::fromStdString(m_spec->signature).toHtmlEscaped(),
                            QString::fromStdString(m_spec->doc).toHtmlEscaped().replace("\n", "<br>")));
    m_status->clear();
    m_loading = false;
}

std::vector<std::pair<int, QString>> ParameterEditor::objectChoices() const
{
    // only objects created before the edited one, which avoids cycles
    std::vector<std::pair<int, QString>> choices;
    int limit = m_objectId >= 0 ? m_document.rowOf(m_objectId) : m_document.count();
    for (int row = 0; row < limit; ++row) {
        ModelObject const& o = m_document.at(row);
        choices.emplace_back(o.id, QString::fromStdString(o.name + "  [" + kindName(o.kind()) + "]"));
    }
    return choices;
}

void ParameterEditor::refreshObjectChoices()
{
    bool loading = m_loading;
    m_loading = true;
    for (auto& field : m_fields) {
        if (field.refreshChoices) {
            field.refreshChoices();
        }
    }
    m_loading = loading;
}

ParameterEditor::Field ParameterEditor::makeWiredField(ParamSpec const& p, Value const& value, QWidget*& widget)
{
    // the value comes from another object (e.g. a slider) through a wire of the node editor
    auto label = new QLabel(m_form);
    label->setStyleSheet("color: #2864c8;");
    auto stored = std::make_shared<Value>(value);
    Document const& doc = m_document;
    auto show = [label, stored, &doc, p]() {
        label->setText(tr("%1   (wired in the node editor)").arg(QString::fromStdString(doc.describeValue(p, *stored))));
    };
    Field field;
    field.get = [stored]() { return *stored; };
    field.set = [stored, show](Value const& v) {
        *stored = v;
        show();
    };
    field.refreshChoices = show;
    widget = label;
    return field;
}

ParameterEditor::Field ParameterEditor::makeField(int index, ParamSpec const& p, QWidget*& widget)
{
    Field field;
    QWidget* parent = m_form;
    auto changed = [this]() { edited(); };

    switch (p.type) {
    case ParamType::Real: {
        auto box = new QWidget(parent);
        auto row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        auto spin = makeSpin(box, p.minimum, p.maximum);
        row->addWidget(spin);
        QSlider* slider = nullptr;
        if (p.slider) {
            slider = new QSlider(Qt::Horizontal, box);
            slider->setRange(0, 1000);
            row->addWidget(slider, 1);
            double lo = p.minimum, hi = p.maximum;
            connect(slider, &QSlider::valueChanged, this, [spin, lo, hi](int v) {
                spin->setValue(lo + (hi - lo) * v / 1000.);
            });
            connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [slider, lo, hi](double v) {
                QSignalBlocker block(slider);
                slider->setValue(static_cast<int>(std::lround((v - lo) / (hi - lo) * 1000.)));
            });
        }
        connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, changed);
        field.get = [spin]() -> Value { return spin->value(); };
        field.set = [spin](Value const& v) {
            if (auto d = std::get_if<double>(&v)) {
                spin->setValue(*d);
            }
            else if (auto i = std::get_if<int>(&v)) {
                spin->setValue(*i);
            }
        };
        widget = box;
        break;
    }
    case ParamType::Integer: {
        auto spin = new QSpinBox(parent);
        spin->setRange(static_cast<int>(std::max(p.minimum, -2e9)), static_cast<int>(std::min(p.maximum, 2e9)));
        spin->setKeyboardTracking(false);
        connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, changed);
        field.get = [spin]() -> Value { return spin->value(); };
        field.set = [spin](Value const& v) {
            if (auto i = std::get_if<int>(&v)) {
                spin->setValue(*i);
            }
        };
        widget = spin;
        break;
    }
    case ParamType::Bool: {
        auto check = new QCheckBox(parent);
        connect(check, &QCheckBox::toggled, this, changed);
        field.get = [check]() -> Value { return check->isChecked(); };
        field.set = [check](Value const& v) {
            if (auto b = std::get_if<bool>(&v)) {
                check->setChecked(*b);
            }
        };
        widget = check;
        break;
    }
    case ParamType::String: {
        auto edit = new QLineEdit(parent);
        connect(edit, &QLineEdit::editingFinished, this, changed);
        field.get = [edit]() -> Value { return edit->text().toStdString(); };
        field.set = [edit](Value const& v) {
            if (auto s = std::get_if<std::string>(&v)) {
                edit->setText(QString::fromStdString(*s));
            }
        };
        widget = edit;
        break;
    }
    case ParamType::Point:
    case ParamType::Vector: {
        auto box = new QWidget(parent);
        auto row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        std::vector<QDoubleSpinBox*> spins;
        for (int k = 0; k < 3; ++k) {
            auto spin = makeSpin(box, -1e6, 1e6);
            spin->setPrefix(QString("xyz"[k]) + ": ");
            row->addWidget(spin);
            connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, changed);
            spins.push_back(spin);
        }
        bool isPoint = p.type == ParamType::Point;
        field.get = [spins, isPoint]() -> Value {
            if (isPoint) {
                return gp_Pnt(spins[0]->value(), spins[1]->value(), spins[2]->value());
            }
            return gp_Vec(spins[0]->value(), spins[1]->value(), spins[2]->value());
        };
        field.set = [spins](Value const& v) {
            double x = 0, y = 0, z = 0;
            if (auto pt = std::get_if<gp_Pnt>(&v)) {
                x = pt->X(), y = pt->Y(), z = pt->Z();
            }
            else if (auto vec = std::get_if<gp_Vec>(&v)) {
                x = vec->X(), y = vec->Y(), z = vec->Z();
            }
            spins[0]->setValue(x);
            spins[1]->setValue(y);
            spins[2]->setValue(z);
        };
        widget = box;
        break;
    }
    case ParamType::RealList:
    case ParamType::IntList: {
        auto edit = new QLineEdit(parent);
        edit->setPlaceholderText(tr("values separated by spaces"));
        connect(edit, &QLineEdit::editingFinished, this, changed);
        bool isInt = p.type == ParamType::IntList;
        field.get = [edit, isInt]() -> Value {
            if (isInt) {
                return parseIntList(edit->text().toStdString());
            }
            return parseRealList(edit->text().toStdString());
        };
        field.set = [edit](Value const& v) {
            if (auto r = std::get_if<RealList>(&v)) {
                edit->setText(QString::fromStdString(formatRealList(*r)));
            }
            else if (auto i = std::get_if<IntList>(&v)) {
                edit->setText(QString::fromStdString(formatIntList(*i)));
            }
        };
        widget = edit;
        break;
    }
    case ParamType::PointList:
    case ParamType::PointGrid:
    case ParamType::RealGrid: {
        auto edit = new QPlainTextEdit(parent);
        edit->setMinimumHeight(90);
        edit->setMaximumHeight(160);
        QFont mono("Consolas");
        mono.setStyleHint(QFont::Monospace);
        edit->setFont(mono);
        // apply a short moment after the last key stroke
        auto timer = new QTimer(edit);
        timer->setSingleShot(true);
        timer->setInterval(700);
        connect(edit, &QPlainTextEdit::textChanged, timer, [timer, this]() {
            if (!m_loading) {
                timer->start();
            }
        });
        connect(timer, &QTimer::timeout, this, changed);
        ParamType type = p.type;
        field.get = [edit, type]() -> Value {
            std::string text = edit->toPlainText().toStdString();
            if (type == ParamType::PointList) {
                return parsePointList(text);
            }
            if (type == ParamType::PointGrid) {
                return parsePointGrid(text);
            }
            return parseRealGrid(text);
        };
        field.set = [edit](Value const& v) {
            if (auto pl = std::get_if<PointList>(&v)) {
                edit->setPlainText(QString::fromStdString(formatPointList(*pl)));
            }
            else if (auto pg = std::get_if<PointGrid>(&v)) {
                edit->setPlainText(QString::fromStdString(formatPointGrid(*pg)));
            }
            else if (auto rg = std::get_if<RealGrid>(&v)) {
                edit->setPlainText(QString::fromStdString(formatRealGrid(*rg)));
            }
        };
        widget = edit;
        break;
    }
    case ParamType::Continuity:
    case ParamType::ShapeType: {
        auto combo = new QComboBox(parent);
        if (p.type == ParamType::Continuity) {
            for (int c = 0; c <= 2; ++c) {
                combo->addItem(QString::fromStdString(continuityName(c)), c);
            }
        }
        else {
            for (auto const& t : shapeTypes) {
                combo->addItem(t.name, static_cast<int>(t.type));
            }
        }
        connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, changed);
        field.get = [combo]() -> Value { return combo->currentData().toInt(); };
        field.set = [combo](Value const& v) {
            if (auto i = std::get_if<int>(&v)) {
                combo->setCurrentIndex(std::max(0, combo->findData(*i)));
            }
        };
        widget = combo;
        break;
    }
    case ParamType::Ref: {
        auto box = new QWidget(parent);
        auto grid = new QHBoxLayout(box);
        grid->setContentsMargins(0, 0, 0, 0);
        auto objects = new QComboBox(box);
        objects->setMinimumContentsLength(14);
        objects->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        auto sub = new QComboBox(box);
        for (auto const& t : subTypes) {
            sub->addItem(t.name, static_cast<int>(t.type));
        }
        auto subIndex = new QSpinBox(box);
        subIndex->setRange(1, 100000);
        subIndex->setPrefix("#");
        subIndex->setMinimumWidth(56);
        subIndex->setKeyboardTracking(false);
        auto pick = new QToolButton(box);
        pick->setText(tr("Pick"));
        pick->setToolTip(tr("Pick a %1 in the 3D view").arg(QString::fromStdString(shapeTypeName(p.pickType))));
        grid->addWidget(objects, 1);
        grid->addWidget(sub);
        grid->addWidget(subIndex);
        grid->addWidget(pick);

        auto updateEnabled = [sub, subIndex]() {
            subIndex->setEnabled(sub->currentData().toInt() != static_cast<int>(TopAbs_SHAPE));
        };
        field.refreshChoices = [this, objects]() {
            int current = objects->currentData().toInt();
            QSignalBlocker block(objects);
            objects->clear();
            objects->addItem(tr("(none)"), -1);
            for (auto const& [id, name] : objectChoices()) {
                objects->addItem(name, id);
            }
            objects->setCurrentIndex(std::max(0, objects->findData(current)));
        };
        field.refreshChoices();
        field.get = [objects, sub, subIndex]() -> Value {
            ObjectRef r;
            r.objectId = objects->currentData().toInt();
            r.subType = static_cast<TopAbs_ShapeEnum>(sub->currentData().toInt());
            r.subIndex = r.isSubShape() ? subIndex->value() : 0;
            return r;
        };
        field.set = [objects, sub, subIndex, updateEnabled](Value const& v) {
            ObjectRef r;
            if (auto pr = std::get_if<ObjectRef>(&v)) {
                r = *pr;
            }
            QSignalBlocker b1(objects), b2(sub), b3(subIndex);
            objects->setCurrentIndex(std::max(0, objects->findData(r.objectId)));
            sub->setCurrentIndex(std::max(0, sub->findData(static_cast<int>(r.subType))));
            subIndex->setValue(std::max(1, r.subIndex));
            updateEnabled();
        };
        connect(objects, qOverload<int>(&QComboBox::currentIndexChanged), this, changed);
        connect(sub, qOverload<int>(&QComboBox::currentIndexChanged), this, [updateEnabled, changed]() {
            updateEnabled();
            changed();
        });
        connect(subIndex, qOverload<int>(&QSpinBox::valueChanged), this, changed);
        TopAbs_ShapeEnum pickType = p.pickType;
        connect(pick, &QToolButton::clicked, this,
                [this, index, pickType]() { emit pickRequested(index, static_cast<int>(pickType)); });
        widget = box;
        break;
    }
    case ParamType::RefList: {
        auto box = new QWidget(parent);
        auto layout = new QVBoxLayout(box);
        layout->setContentsMargins(0, 0, 0, 0);
        auto list = new QListWidget(box);
        list->setMaximumHeight(110);
        auto row = new QHBoxLayout;
        auto objects = new QComboBox(box);
        objects->setMinimumContentsLength(12);
        objects->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        auto add = new QToolButton(box);
        add->setText(tr("Add"));
        auto pick = new QToolButton(box);
        pick->setText(tr("Pick"));
        pick->setToolTip(tr("Pick in the 3D view and append"));
        auto remove = new QToolButton(box);
        remove->setText(tr("Remove"));
        auto up = new QToolButton(box);
        up->setArrowType(Qt::UpArrow);
        auto down = new QToolButton(box);
        down->setArrowType(Qt::DownArrow);
        row->addWidget(objects, 1);
        row->addWidget(add);
        row->addWidget(pick);
        row->addWidget(remove);
        row->addWidget(up);
        row->addWidget(down);
        layout->addWidget(list);
        layout->addLayout(row);

        auto describe = [this](ObjectRef const& r) { return QString::fromStdString(m_document.describe(r)); };
        auto addItem = [list, describe](ObjectRef const& r) {
            auto item = new QListWidgetItem(describe(r), list);
            item->setData(Qt::UserRole, packRef(r));
        };
        field.refreshChoices = [this, objects, list, describe]() {
            int current = objects->currentData().toInt();
            objects->clear();
            for (auto const& [id, name] : objectChoices()) {
                objects->addItem(name, id);
            }
            objects->setCurrentIndex(std::max(0, objects->findData(current)));
            for (int i = 0; i < list->count(); ++i) {
                list->item(i)->setText(describe(unpackRef(list->item(i)->data(Qt::UserRole))));
            }
        };
        field.refreshChoices();
        field.get = [list]() -> Value {
            RefList refs;
            for (int i = 0; i < list->count(); ++i) {
                refs.push_back(unpackRef(list->item(i)->data(Qt::UserRole)));
            }
            return refs;
        };
        field.set = [list, addItem](Value const& v) {
            list->clear();
            if (auto refs = std::get_if<RefList>(&v)) {
                for (auto const& r : *refs) {
                    addItem(r);
                }
            }
        };
        connect(add, &QToolButton::clicked, this, [objects, addItem, changed]() {
            if (objects->currentIndex() >= 0) {
                addItem(ObjectRef{objects->currentData().toInt()});
                changed();
            }
        });
        connect(remove, &QToolButton::clicked, this, [list, changed]() {
            delete list->takeItem(list->currentRow());
            changed();
        });
        auto move = [list, changed](int delta) {
            int row = list->currentRow();
            int target = row + delta;
            if (row < 0 || target < 0 || target >= list->count()) {
                return;
            }
            QListWidgetItem* item = list->takeItem(row);
            list->insertItem(target, item);
            list->setCurrentRow(target);
            changed();
        };
        connect(up, &QToolButton::clicked, this, [move]() { move(-1); });
        connect(down, &QToolButton::clicked, this, [move]() { move(1); });
        TopAbs_ShapeEnum pickType = p.pickType;
        connect(pick, &QToolButton::clicked, this,
                [this, index, pickType]() { emit pickRequested(index, static_cast<int>(pickType)); });
        // remember how to append picks
        widget = box;
        widget->setProperty("refList", true);
        list->setObjectName("refList");
        break;
    }
    }
    return field;
}

void ParameterEditor::setPickedRef(int paramIndex, ObjectRef const& ref)
{
    if (!m_spec || paramIndex < 0 || paramIndex >= static_cast<int>(m_fields.size())) {
        return;
    }
    Field& field = m_fields[paramIndex];
    if (m_spec->params[paramIndex].type == ParamType::RefList) {
        RefList refs;
        try {
            refs = std::get<RefList>(field.get());
        }
        catch (...) {
        }
        refs.push_back(ref);
        field.set(refs);
    }
    else {
        field.set(ref);
    }
    edited();
}

bool ParameterEditor::collect(std::vector<Value>& values)
{
    values.clear();
    for (size_t i = 0; i < m_fields.size(); ++i) {
        try {
            values.push_back(m_fields[i].get());
        }
        catch (std::exception const& e) {
            m_status->setStyleSheet("color: #c00000;");
            m_status->setText(QString::fromStdString(m_spec->params[i].name + ": " + e.what()));
            return false;
        }
    }
    return true;
}

void ParameterEditor::edited()
{
    if (m_loading || !m_spec) {
        return;
    }
    if (m_objectId >= 0 && m_live->isChecked()) {
        submit();
    }
}

void ParameterEditor::submit()
{
    if (!m_spec) {
        return;
    }
    std::vector<Value> values;
    if (!collect(values)) {
        return;
    }
    m_status->clear();
    if (m_objectId >= 0) {
        emit applyRequested(m_objectId, values);
        ModelObject const* object = m_document.object(m_objectId);
        if (object && !object->ok()) {
            m_status->setStyleSheet("color: #c00000;");
            m_status->setText(QString::fromStdString(object->error));
        }
    }
    else {
        emit createRequested(QString::fromStdString(m_spec->id), values);
    }
}

} // namespace gui

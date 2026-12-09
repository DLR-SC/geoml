#include "view/RenderView.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QMouseEvent>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

namespace gui
{

// ---------------------------------------------------------------------------------------------------------
// canvas

RenderCanvas::RenderCanvas(QWidget* parent)
    : QOpenGLWidget(parent)
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    setFormat(format);
    setMinimumSize(200, 150);
    setFocusPolicy(Qt::StrongFocus);
}

RenderCanvas::~RenderCanvas()
{
    makeCurrent();
    m_engine.release();
    doneCurrent();
}

void RenderCanvas::setScene(RenderScene const& scene)
{
    bool wasEmpty = m_scene.empty();
    m_scene = scene;
    m_sceneDirty = true;
    if (wasEmpty && !scene.empty()) {
        m_fitPending = true;
    }
    update();
}

void RenderCanvas::setSettings(RenderSettings const& settings)
{
    m_settings = settings;
    m_settingsDirty = true;
    update();
}

void RenderCanvas::setViewDirection(sdf::V3 const& direction)
{
    m_camera.setDirection(direction);
    m_fitPending = true;
    cameraChanged();
}

void RenderCanvas::fitAll()
{
    m_fitPending = true;
    cameraChanged();
}

void RenderCanvas::cameraChanged()
{
    m_cameraDirty = true;
    update();
}

void RenderCanvas::initializeGL()
{
    if (!m_engine.initialize()) {
        m_lastError = QString::fromStdString(m_engine.error());
        emit errorChanged(m_lastError);
    }
    m_sceneDirty = m_cameraDirty = m_settingsDirty = true;
}

void RenderCanvas::resizeGL(int, int)
{
    m_engine.resize(int(width() * devicePixelRatioF()), int(height() * devicePixelRatioF()));
}

void RenderCanvas::paintGL()
{
    if (m_sceneDirty) {
        m_engine.setScene(m_scene);
        m_sceneDirty = false;
    }
    if (m_fitPending && !m_scene.empty()) {
        // fit to what the section leaves of the scene
        sdf::Box3 box = m_scene.bounds();
        if (m_settings.cut && !box.isEmpty()) {
            int axis = std::clamp(m_settings.cutAxis, 0, 2);
            double value = box.lo[axis] + m_settings.cutPosition * (box.hi[axis] - box.lo[axis]);
            (m_settings.cutFlip ? box.lo[axis] : box.hi[axis]) = value;
        }
        m_camera.fit(box, double(std::max(1, width())) / std::max(1, height()));
        m_fitPending = false;
        m_cameraDirty = true;
    }
    if (m_cameraDirty) {
        m_engine.setCamera(m_camera);
        m_cameraDirty = false;
    }
    if (m_settingsDirty) {
        m_engine.setSettings(m_settings);
        m_settingsDirty = false;
    }
    QString error = QString::fromStdString(m_engine.error());
    if (error != m_lastError) {
        m_lastError = error;
        emit errorChanged(error);
    }
    m_engine.render(defaultFramebufferObject(), m_interacting);
    emit progress(m_engine.sampleCount(), m_settings.maxSamples);
    if (m_engine.needsMoreFrames() && !m_interacting) {
        update();
    }
}

void RenderCanvas::mousePressEvent(QMouseEvent* event)
{
    m_lastPos = event->pos();
    m_interacting = true;
}

void RenderCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (!(event->buttons() & (Qt::LeftButton | Qt::RightButton | Qt::MiddleButton))) {
        return;
    }
    QPoint delta = event->pos() - m_lastPos;
    m_lastPos = event->pos();
    if ((event->buttons() & Qt::LeftButton) && !(event->modifiers() & Qt::ShiftModifier)) {
        m_camera.yaw -= delta.x() * 0.008;
        m_camera.pitch = std::clamp(m_camera.pitch + delta.y() * 0.008, -1.5, 1.5);
    }
    else {
        sdf::V3 forward = sdf::normalize(m_camera.target - m_camera.eye());
        sdf::V3 right = sdf::normalize(sdf::cross(forward, sdf::V3(0, 0, 1)));
        sdf::V3 up = sdf::cross(right, forward);
        double scale = 2.0 * m_camera.distance * std::tan(0.5 * m_camera.fovDeg * M_PI / 180.0) / std::max(1, height());
        m_camera.target += (right * -double(delta.x()) + up * double(delta.y())) * scale;
    }
    cameraChanged();
}

void RenderCanvas::mouseReleaseEvent(QMouseEvent*)
{
    m_interacting = false;
    update();
}

void RenderCanvas::mouseDoubleClickEvent(QMouseEvent*)
{
    fitAll();
}

void RenderCanvas::wheelEvent(QWheelEvent* event)
{
    double steps = event->angleDelta().y() / 120.0;
    m_camera.distance *= std::pow(0.88, steps);
    cameraChanged();
}

// ---------------------------------------------------------------------------------------------------------
// view

RenderView::RenderView(QWidget* parent)
    : QWidget(parent)
{
    m_canvas = new RenderCanvas(this);

    m_mode = new QComboBox(this);
    m_mode->addItems({tr("Studio"), tr("Clay"), tr("X-ray"), tr("Distance field")});
    m_mode->setToolTip(tr("Studio: materials, soft shadows and reflections. Clay: matte, to read the shape. "
                          "X-ray: material along the view rays, shows the inside of SDF solids. Distance field: "
                          "the signed distance on the section plane (warm inside, cool outside) with iso-lines; "
                          "the surface is the black line."));
    m_material = new QComboBox(this);
    m_material->addItems({tr("Polished metal"), tr("Brushed metal"), tr("Ceramic"), tr("Plastic")});

    m_cut = new QCheckBox(tr("Section"), this);
    m_cut->setToolTip(tr("Cut the scene with a plane; the cut faces of SDF solids are colored"));
    m_cutAxis = new QComboBox(this);
    m_cutAxis->addItems({"X", "Y", "Z"});
    m_cutPosition = new QSlider(Qt::Horizontal, this);
    m_cutPosition->setRange(0, 1000);
    m_cutPosition->setValue(500);
    m_cutPosition->setMinimumWidth(140);
    m_cutFlip = new QCheckBox(tr("Flip"), this);

    m_light = new QSlider(Qt::Horizontal, this);
    m_light->setRange(-180, 180);
    m_light->setValue(35);
    m_light->setMinimumWidth(90);
    m_light->setToolTip(tr("Direction of the key light, relative to the view"));
    m_ground = new QCheckBox(tr("Ground"), this);
    m_ground->setChecked(true);

    m_offset = new QDoubleSpinBox(this);
    m_offset->setRange(-1e6, 1e6);
    m_offset->setDecimals(3);
    m_offset->setSingleStep(0.05);
    m_offset->setToolTip(tr("Show the equidistant surface of the SDF solids at this distance (> 0 outside, "
                            "< 0 inside); in the distance field mode it is the white line"));
    m_isoStep = new QDoubleSpinBox(this);
    m_isoStep->setRange(0, 1e6);
    m_isoStep->setDecimals(3);
    m_isoStep->setSingleStep(0.05);
    m_isoStep->setSpecialValueText(tr("auto"));
    m_isoStep->setToolTip(tr("Distance between the iso-lines of the distance field (auto: about 25 across the "
                             "scene); every fifth line is stronger"));

    auto fit = new QToolButton(this);
    fit->setText(tr("Fit"));
    auto match = new QToolButton(this);
    match->setText(tr("Match 3D view"));
    match->setToolTip(tr("Look from the direction of the OpenCASCADE view"));
    auto save = new QToolButton(this);
    save->setText(tr("Save image..."));

    m_status = new QLabel(this);
    m_status->setMinimumWidth(120);

    auto bar = new QHBoxLayout();
    bar->setContentsMargins(6, 3, 6, 3);
    bar->addWidget(m_mode);
    bar->addWidget(m_material);
    bar->addSpacing(12);
    bar->addWidget(m_cut);
    bar->addWidget(m_cutAxis);
    bar->addWidget(m_cutPosition);
    bar->addWidget(m_cutFlip);
    bar->addSpacing(12);
    bar->addWidget(new QLabel(tr("Light"), this));
    bar->addWidget(m_light);
    bar->addWidget(m_ground);
    bar->addSpacing(12);
    bar->addWidget(new QLabel(tr("Offset"), this));
    bar->addWidget(m_offset);
    m_isoLabel = new QLabel(tr("Lines"), this);
    bar->addWidget(m_isoLabel);
    bar->addWidget(m_isoStep);
    bar->addSpacing(12);
    bar->addWidget(fit);
    bar->addWidget(match);
    bar->addWidget(save);
    bar->addStretch(1);
    bar->addWidget(m_status);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(bar);
    layout->addWidget(m_canvas, 1);

    for (QComboBox* c : {m_mode, m_material, m_cutAxis}) {
        connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, &RenderView::applySettings);
    }
    for (QCheckBox* c : {m_cut, m_cutFlip, m_ground}) {
        connect(c, &QCheckBox::toggled, this, &RenderView::applySettings);
    }
    for (QSlider* s : {m_cutPosition, m_light}) {
        connect(s, &QSlider::valueChanged, this, &RenderView::applySettings);
    }
    for (QDoubleSpinBox* s : {m_offset, m_isoStep}) {
        connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &RenderView::applySettings);
    }
    connect(fit, &QToolButton::clicked, m_canvas, &RenderCanvas::fitAll);
    connect(match, &QToolButton::clicked, this, &RenderView::matchModelViewRequested);
    connect(save, &QToolButton::clicked, this, &RenderView::saveImageRequested);
    connect(m_canvas, &RenderCanvas::progress, this, [this](int samples, int max) {
        if (m_canvas->error().isEmpty()) {
            m_status->setText(samples == 0 ? tr("preview") : tr("%1 / %2 samples").arg(samples).arg(max));
        }
    });
    connect(m_canvas, &RenderCanvas::errorChanged, this, [this](QString const& error) {
        m_status->setText(error.isEmpty() ? QString() : tr("shader error (see the log)"));
        m_status->setToolTip(error);
    });
    applySettings();
}

void RenderView::setSettings(RenderSettings const& s)
{
    m_updating = true;
    m_mode->setCurrentIndex(static_cast<int>(s.mode));
    m_material->setCurrentIndex(static_cast<int>(s.material));
    m_cut->setChecked(s.cut);
    m_cutAxis->setCurrentIndex(s.cutAxis);
    m_cutPosition->setValue(int(std::lround(s.cutPosition * 1000)));
    m_cutFlip->setChecked(s.cutFlip);
    m_light->setValue(int(std::lround(s.sunAzimuth)));
    m_ground->setChecked(s.ground);
    m_offset->setValue(s.offset);
    m_isoStep->setValue(s.isoStep);
    m_updating = false;
    m_canvas->setSettings(s);
}

void RenderView::applySettings()
{
    if (m_updating) {
        return;
    }
    RenderSettings s = m_canvas->settings();
    s.mode = static_cast<RenderSettings::Mode>(m_mode->currentIndex());
    s.material = static_cast<RenderSettings::Material>(m_material->currentIndex());
    s.cut = m_cut->isChecked();
    s.cutAxis = m_cutAxis->currentIndex();
    s.cutPosition = m_cutPosition->value() / 1000.0;
    s.cutFlip = m_cutFlip->isChecked();
    s.sunAzimuth = m_light->value();
    s.ground = m_ground->isChecked();
    s.offset = m_offset->value();
    s.isoStep = m_isoStep->value();
    bool field = s.mode == RenderSettings::Mode::Field;
    m_material->setEnabled(s.mode == RenderSettings::Mode::Studio);
    m_cutAxis->setEnabled(s.cut || field);
    m_cutPosition->setEnabled(s.cut || field);
    m_cutFlip->setEnabled(s.cut || field);
    m_isoLabel->setVisible(field);
    m_isoStep->setVisible(field);
    m_canvas->setSettings(s);
}

} // namespace gui

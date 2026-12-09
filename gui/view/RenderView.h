#pragma once
// View: the ray marching render view. A toolbar (mode, material, section plane, light) above an OpenGL canvas.
// Left mouse: orbit, right or middle mouse: pan, wheel: zoom, double click: fit.

#include "render/RenderEngine.h"

#include <QOpenGLWidget>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSlider;

namespace gui
{

class RenderCanvas : public QOpenGLWidget
{
    Q_OBJECT

public:
    explicit RenderCanvas(QWidget* parent = nullptr);
    ~RenderCanvas() override;

    void setScene(RenderScene const& scene);
    void setSettings(RenderSettings const& settings);
    RenderSettings const& settings() const { return m_settings; }

    /// Looks from this direction (from the target towards the eye) at the whole scene.
    void setViewDirection(sdf::V3 const& direction);
    void fitAll();

    int sampleCount() const { return m_engine.sampleCount(); }
    QString error() const { return QString::fromStdString(m_engine.error()); }
    sdf::Box3 sceneBounds() const { return m_scene.bounds(); }

signals:
    void progress(int samples, int maxSamples);
    void errorChanged(QString const& error);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void cameraChanged();

    RenderEngine m_engine;
    RenderScene m_scene;
    RenderSettings m_settings;
    RenderCamera m_camera;
    bool m_sceneDirty = true;
    bool m_cameraDirty = true;
    bool m_settingsDirty = true;
    bool m_fitPending = true;
    bool m_interacting = false;
    QPoint m_lastPos;
    QString m_lastError;
};

class RenderView : public QWidget
{
    Q_OBJECT

public:
    explicit RenderView(QWidget* parent = nullptr);

    RenderCanvas* canvas() const { return m_canvas; }
    /// Updates the toolbar to the settings and renders with them.
    void setSettings(RenderSettings const& settings);

signals:
    void matchModelViewRequested();
    void saveImageRequested();

private:
    void applySettings();

    RenderCanvas* m_canvas;
    QComboBox* m_mode;
    QComboBox* m_material;
    QCheckBox* m_cut;
    QComboBox* m_cutAxis;
    QSlider* m_cutPosition;
    QCheckBox* m_cutFlip;
    QSlider* m_light;
    QCheckBox* m_ground;
    QDoubleSpinBox* m_offset;
    QDoubleSpinBox* m_isoStep;
    QLabel* m_isoLabel = nullptr;
    QLabel* m_status;
    bool m_updating = false;
};

} // namespace gui

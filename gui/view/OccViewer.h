#pragma once
// View: a Qt widget showing an OpenCASCADE 3D view.
// Left mouse: rotate, middle mouse or Shift+left: pan, wheel: zoom, click: select.

#include <AIS_InteractiveContext.hxx>
#include <AIS_ViewController.hxx>
#include <V3d_View.hxx>

#include <QWidget>

namespace gui
{

class OccViewer : public QWidget, public AIS_ViewController
{
    Q_OBJECT

public:
    explicit OccViewer(QWidget* parent = nullptr);
    ~OccViewer() override;

    Handle(AIS_InteractiveContext) const& context() const { return m_context; }
    Handle(V3d_View) const& view() const { return m_view; }

    void fitAll();
    void setProjection(V3d_TypeOfOrientation orientation);
    void requestRedraw();

    /// Saves the current view as an image (PNG, JPG, BMP, ...).
    bool saveImage(QString const& fileName);

signals:
    /// The user clicked in the view; the selection of the context changed.
    void selectionChanged();

protected:
    QPaintEngine* paintEngine() const override { return nullptr; }
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

    // AIS_ViewController
    void OnSelectionChanged(const Handle(AIS_InteractiveContext)& context, const Handle(V3d_View)& view) override;
    void handleViewRedraw(const Handle(AIS_InteractiveContext)& context, const Handle(V3d_View)& view) override;

private:
    void initialize();

    Handle(V3d_Viewer) m_viewer;
    Handle(V3d_View) m_view;
    Handle(AIS_InteractiveContext) m_context;
    bool m_initialized = false;
    bool m_fitOnResize = false; // refit on resizes after fitAll until the user moves the view
};

} // namespace gui

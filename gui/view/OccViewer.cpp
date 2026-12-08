#include "view/OccViewer.h"

#include <Aspect_DisplayConnection.hxx>
#include <Graphic3d_RenderingParams.hxx>
#include <Image_AlienPixMap.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Prs3d_Drawer.hxx>
#include <TCollection_AsciiString.hxx>
#include <V3d_Viewer.hxx>
#include <WNT_Window.hxx>

#include <QMouseEvent>
#include <QWheelEvent>

namespace gui
{

namespace
{

Aspect_VKeyMouse mouseButtons(Qt::MouseButtons buttons)
{
    Aspect_VKeyMouse result = Aspect_VKeyMouse_NONE;
    if (buttons & Qt::LeftButton) {
        result |= Aspect_VKeyMouse_LeftButton;
    }
    if (buttons & Qt::MiddleButton) {
        result |= Aspect_VKeyMouse_MiddleButton;
    }
    if (buttons & Qt::RightButton) {
        result |= Aspect_VKeyMouse_RightButton;
    }
    return result;
}

Aspect_VKeyFlags modifiers(Qt::KeyboardModifiers mods)
{
    Aspect_VKeyFlags result = Aspect_VKeyFlags_NONE;
    if (mods & Qt::ShiftModifier) {
        result |= Aspect_VKeyFlags_SHIFT;
    }
    if (mods & Qt::ControlModifier) {
        result |= Aspect_VKeyFlags_CTRL;
    }
    if (mods & Qt::AltModifier) {
        result |= Aspect_VKeyFlags_ALT;
    }
    return result;
}

} // namespace

OccViewer::OccViewer(QWidget* parent)
    : QWidget(parent)
{
    // OpenCASCADE draws directly into the native window of this widget
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_NativeWindow);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(300, 200);

    Handle(Aspect_DisplayConnection) display = new Aspect_DisplayConnection();
    Handle(OpenGl_GraphicDriver) driver = new OpenGl_GraphicDriver(display, false);
    m_viewer = new V3d_Viewer(driver);
    m_viewer->SetDefaultLights();
    m_viewer->SetLightOn();

    m_context = new AIS_InteractiveContext(m_viewer);
    m_context->SetDisplayMode(AIS_Shaded, false);
    m_context->HighlightStyle()->SetColor(Quantity_NOC_CYAN1);
    m_context->SelectionStyle()->SetColor(Quantity_NOC_RED);
    m_context->HighlightStyle(Prs3d_TypeOfHighlight_LocalDynamic)->SetColor(Quantity_NOC_CYAN1);
    m_context->HighlightStyle(Prs3d_TypeOfHighlight_LocalSelected)->SetColor(Quantity_NOC_RED);

    // finer tessellation than the default, so that curved faces look smooth
    m_context->DefaultDrawer()->SetDeviationCoefficient(0.0005);
    m_context->DefaultDrawer()->SetDeviationAngle(0.05);

    m_view = m_viewer->CreateView();
    m_view->SetImmediateUpdate(false);
    m_view->ChangeRenderingParams().IsAntialiasingEnabled = true;
    // MSAA makes FBO blitting fail on some drivers; render at twice the resolution instead (supersampling)
    m_view->ChangeRenderingParams().NbMsaaSamples = 0;
    m_view->ChangeRenderingParams().RenderResolutionScale = 2.0f;
}

OccViewer::~OccViewer()
{
    m_context->RemoveAll(false);
    m_view->Remove();
}

void OccViewer::initialize()
{
    if (m_initialized) {
        return;
    }
    Handle(WNT_Window) window = new WNT_Window(reinterpret_cast<Aspect_Handle>(winId()));
    m_view->SetWindow(window);
    if (!window->IsMapped()) {
        window->Map();
    }
    m_view->SetBgGradientColors(Quantity_Color(0.96, 0.97, 0.99, Quantity_TOC_RGB),
                                Quantity_Color(0.80, 0.84, 0.90, Quantity_TOC_RGB), Aspect_GFM_VER, false);
    m_view->TriedronDisplay(Aspect_TOTP_LEFT_LOWER, Quantity_NOC_GRAY40, 0.05, V3d_ZBUFFER);
    m_view->SetProj(V3d_XposYnegZpos);
    m_view->MustBeResized();
    m_initialized = true;
}

void OccViewer::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    initialize();
}

void OccViewer::paintEvent(QPaintEvent*)
{
    initialize();
    m_view->InvalidateImmediate();
    FlushViewEvents(m_context, m_view, true);
}

void OccViewer::resizeEvent(QResizeEvent*)
{
    if (m_initialized) {
        m_view->MustBeResized();
        if (m_fitOnResize) {
            // the window is still settling after a fit was asked for: keep everything in view
            m_view->FitAll(0.05, false);
        }
        update();
    }
}

void OccViewer::requestRedraw()
{
    if (m_initialized) {
        m_view->Invalidate();
    }
    update();
}

void OccViewer::fitAll()
{
    m_fitOnResize = true;
    m_view->FitAll(0.05, false);
    requestRedraw();
}

void OccViewer::setProjection(V3d_TypeOfOrientation orientation)
{
    m_view->SetProj(orientation, false);
    m_view->FitAll(0.05, false);
    requestRedraw();
}

bool OccViewer::saveImage(QString const& fileName)
{
    m_view->Redraw();
    return m_view->Dump(fileName.toLocal8Bit().constData());
}

void OccViewer::mousePressEvent(QMouseEvent* event)
{
    m_fitOnResize = false;
    Graphic3d_Vec2i pos(event->pos().x(), event->pos().y());
    if (UpdateMouseButtons(pos, mouseButtons(event->buttons()), modifiers(event->modifiers()), false)) {
        update();
    }
}

void OccViewer::mouseReleaseEvent(QMouseEvent* event)
{
    Graphic3d_Vec2i pos(event->pos().x(), event->pos().y());
    if (UpdateMouseButtons(pos, mouseButtons(event->buttons()), modifiers(event->modifiers()), false)) {
        update();
    }
}

void OccViewer::mouseMoveEvent(QMouseEvent* event)
{
    Graphic3d_Vec2i pos(event->pos().x(), event->pos().y());
    if (UpdateMousePosition(pos, mouseButtons(event->buttons()), modifiers(event->modifiers()), false)) {
        update();
    }
}

void OccViewer::wheelEvent(QWheelEvent* event)
{
    m_fitOnResize = false;
    Graphic3d_Vec2i pos(event->position().toPoint().x(), event->position().toPoint().y());
    if (UpdateZoom(Aspect_ScrollDelta(pos, event->angleDelta().y() / 8.0))) {
        update();
    }
}

void OccViewer::OnSelectionChanged(const Handle(AIS_InteractiveContext)&, const Handle(V3d_View)&)
{
    emit selectionChanged();
}

void OccViewer::handleViewRedraw(const Handle(AIS_InteractiveContext)& context, const Handle(V3d_View)& view)
{
    AIS_ViewController::handleViewRedraw(context, view);
    if (myToAskNextFrame) {
        // animations (e.g. rotation inertia) need further frames
        update();
    }
}

} // namespace gui

#pragma once
// Render: an OpenGL 3.3 renderer for mixed BRep / SDF scenes.
//
// Every frame:
//   1. a raster pass draws the triangulated BRep shapes into a G-buffer (normal, color, depth),
//   2. a ray marching pass (GLSL generated from the SDF node trees) finds the SDF surfaces in front of the
//      rasterized ones and shades both: area sun light with soft shadows, sky light with occlusion, glossy
//      reflections of a studio environment, a ground plane, an optional section plane with colored caps,
//   3. a display pass tone maps (ACES) the result.
// While the view moves, frames are deterministic previews (shadow and occlusion estimators); when it rests,
// jittered Monte Carlo samples accumulate into an anti-aliased, converged image.
//
// All methods need the OpenGL context of the owner to be current.

#include "render/RenderScene.h"

#include <QMatrix4x4>
#include <QOpenGLFunctions_3_3_Core>

#include <map>
#include <memory>
#include <string>

class QOpenGLShaderProgram;

namespace gui
{

struct RenderCamera
{
    sdf::V3 target;
    double distance = 10;
    double yaw = -2.2;   // radians, the direction from the target to the eye around z
    double pitch = 0.45; // radians above the horizon
    double fovDeg = 30;

    sdf::V3 eye() const;
    /// Looks at a box from the current direction so that it fills a view with this aspect ratio.
    void fit(sdf::Box3 const& box, double aspect = 1.6);
    /// Sets yaw and pitch so that the view looks along -direction (direction points from the target to the eye).
    void setDirection(sdf::V3 const& direction);
};

class RenderEngine : protected QOpenGLFunctions_3_3_Core
{
public:
    RenderEngine();
    ~RenderEngine();

    /// Creates the GL resources. Returns false (see error()) without a usable OpenGL 3.3 context.
    bool initialize();
    /// Deletes the GL resources (call it while the context is current, before the context goes away).
    void release();

    /// Uploads meshes and grids that are new, and regenerates the ray marching shader if the structure of the
    /// SDF trees changed (changing numbers only updates uniforms).
    void setScene(RenderScene const& scene);
    void setSettings(RenderSettings const& settings);
    void setCamera(RenderCamera const& camera);
    void resize(int width, int height);

    /// Renders a frame into the framebuffer target (preview when interactive, else the next sample).
    void render(unsigned int targetFbo, bool interactive);

    /// The number of accumulated samples (0 while the preview is shown).
    int sampleCount() const { return m_samples; }
    /// Whether more frames would improve the image.
    bool needsMoreFrames() const { return !m_previewValid || m_samples < m_settings.maxSamples; }

    /// The last shader compiler error, empty if the shaders compiled.
    std::string const& error() const { return m_error; }
    /// The size of the generated ray marching code (for the status bar and tests).
    int generatedNodeFunctions() const { return m_nodeFunctions; }

    RenderCamera const& camera() const { return m_camera; }
    RenderSettings const& settings() const { return m_settings; }
    sdf::Box3 sceneBounds() const { return m_bounds; }

private:
    /// Is the section plane in use (a section, or the distance field mode)?
    bool sectionOn() const;
    /// The distance between iso-lines in the distance field mode.
    double isoStep(double radius) const;

    struct GpuMesh
    {
        std::shared_ptr<sdf::TriangleMesh const> mesh;
        unsigned int vao = 0, vbo = 0, ebo = 0;
        int indexCount = 0;
    };
    struct GpuGrid
    {
        sdf::GridPtr grid;
        unsigned int texture = 0;
    };

    void invalidate();
    bool buildTraceProgram(std::string const& sceneCode, int paramVec4s, int gridCount, int itemCount);
    std::unique_ptr<QOpenGLShaderProgram> compile(std::string const& vertex, std::string const& fragment,
                                                  std::string const& what);
    void createTargets();
    void deleteTargets();
    unsigned int gridTexture(sdf::GridPtr const& grid);
    GpuMesh& gpuMesh(std::shared_ptr<sdf::TriangleMesh const> const& mesh);
    void drawGBuffer(QMatrix4x4 const& viewProj, int w, int h);
    void trace(QMatrix4x4 const& viewProj, int w, int h, bool path);
    void display(unsigned int targetFbo);

    bool m_initialized = false;
    std::string m_error;

    RenderScene m_scene;
    RenderSettings m_settings;
    RenderCamera m_camera;
    sdf::Box3 m_bounds, m_sdfBounds, m_shadowBounds;
    double m_casterEps = 0;

    std::unique_ptr<QOpenGLShaderProgram> m_gbufferProgram, m_traceProgram, m_displayProgram;
    std::string m_traceCode;
    std::vector<float> m_params;
    std::vector<sdf::GridPtr> m_traceGrids;
    int m_nodeFunctions = 0;
    unsigned int m_emptyVao = 0;

    std::map<sdf::TriangleMesh const*, GpuMesh> m_meshes;
    std::map<sdf::Grid const*, GpuGrid> m_grids;

    int m_width = 0, m_height = 0;
    unsigned int m_gbufferFbo = 0, m_gNormal = 0, m_gAlbedo = 0, m_gDepth = 0;
    unsigned int m_accumFbo = 0, m_accum = 0;
    unsigned int m_previewFbo = 0, m_preview = 0;
    double m_previewScale = 1.0;

    bool m_previewValid = false;
    int m_samples = 0;
    int m_frame = 0;
};

} // namespace gui

#pragma once
#include "gl_api.hpp"
#include "mat4.hpp"
#include "physarum.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

struct VolumeStyle {
    float exposure = 1.7f;
    int raySteps = 96;   // samples along each ray
    bool shade = true;   // light the veins as surfaces
};

// Draws the simulation with OpenGL 3.3: the trail field ray-marched as a glowing volume,
// or the agents as additive sprites, each in a wireframe box, and a text overlay. Needs a
// current context with the gl_api functions loaded; throws std::runtime_error when a
// shader doesn't build.
class Renderer {
public:
    explicit Renderer(int gridSize);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void resize(int width, int height);
    void clear();

    // `version` must change whenever the simulation does: the data is uploaded only then.
    void drawVolume(const Field3D& field, std::uint64_t version, const OrbitCamera& camera, const VolumeStyle& style);
    void drawAgents(const Physarum& sim, std::uint64_t version, const OrbitCamera& camera);

    // Lines of text on a panel at the top left, scaled for the display (1 at 96 dpi).
    void drawHud(std::span<const std::string> lines, float dpiScale);

private:
    void drawBox(const Mat4& viewProj, float r, float g, float b);
    void release();

    int grid_;
    int width_ = 1, height_ = 1;

    struct {
        gl::GLuint program;
        gl::GLint eye, forward, right, up, tanHalf, aspect, densityScale, exposure, shade, steps;
    } volume_{};
    struct {
        gl::GLuint program;
        gl::GLint viewProj;
    } points_{};
    struct {
        gl::GLuint program;
        gl::GLint viewProj, color;
    } lines_{};
    struct {
        gl::GLuint program;
        gl::GLint color, alpha, textured;
    } hud_{};

    gl::GLuint volumeTexture_ = 0, fontTexture_ = 0;
    gl::GLuint emptyVertexArray_ = 0;   // the fullscreen triangle needs no vertex data
    gl::GLuint pointVertexArray_ = 0, positionBuffer_ = 0, trailBuffer_ = 0;
    gl::GLuint boxVertexArray_ = 0, boxBuffer_ = 0;
    gl::GLuint hudVertexArray_ = 0, hudBuffer_ = 0;
    std::vector<float> hudVertices_;

    std::uint64_t volumeVersion_ = UINT64_MAX, agentsVersion_ = UINT64_MAX;   // what was uploaded
};

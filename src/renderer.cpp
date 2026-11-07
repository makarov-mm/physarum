#include "renderer.hpp"

#include "font_atlas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

using namespace gl;

namespace {

// ---- Volume: one fullscreen triangle, a ray per pixel through the trail field ----

const char* const VolumeVertexShader = R"(#version 330 core
out vec2 vNdc;
void main() {
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    vNdc = p;
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

const char* const VolumeFragmentShader = R"(#version 330 core
in vec2 vNdc;
out vec4 frag;
uniform sampler3D uVolume;      // cell (x, y, z) at those coordinates, repeating
uniform vec3 uEye, uForward, uRight, uUp;
uniform float uTanHalf, uAspect, uGrid;
uniform float uDensityScale, uExposure;
uniform bool uShade;
uniform int uSteps;

const float Absorption = 2.5;
const vec3 Background = vec3(0.015, 0.015, 0.03);
const vec3 Light = normalize(vec3(0.4, 0.85, 0.5));
const vec3 Faint = vec3(0.00, 0.18, 0.30);   // teal
const vec3 Mid = vec3(0.05, 0.70, 0.78);     // cyan
const vec3 Hot = vec3(0.90, 1.00, 0.92);     // white-green

float density(vec3 p) { return texture(uVolume, (p + 0.5) / uGrid).r; }

void main() {
    vec3 rd = normalize(uForward + vNdc.x * uTanHalf * uAspect * uRight + vNdc.y * uTanHalf * uUp);
    vec3 ro = uEye;

    // where the ray enters and leaves the box [0, grid]^3 (slab test)
    vec3 t0 = -ro / rd;
    vec3 t1 = (vec3(uGrid) - ro) / rd;
    vec3 tMin = min(t0, t1), tMax = max(t0, t1);
    float tNear = max(max(max(tMin.x, tMin.y), tMin.z), 0.0);
    float tFar = min(min(tMax.x, tMax.y), tMax.z);
    if (tFar <= tNear) { frag = vec4(Background, 1.0); return; }

    float dt = (tFar - tNear) / float(uSteps);
    // a per-pixel random start removes the slice (wood-grain) banding
    float jitter = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
    float t = tNear + dt * jitter;

    vec3 color = vec3(0.0);
    float alpha = 0.0;
    for (int i = 0; i < uSteps; ++i, t += dt) {
        vec3 p = ro + rd * t;
        float d = clamp(density(p) * uDensityScale, 0.0, 1.0);
        if (d <= 0.002) continue;

        vec3 tint = mix(mix(Faint, Mid, smoothstep(0.0, 0.45, d)), Hot, smoothstep(0.45, 1.0, d));
        vec3 lit = tint;
        if (uShade && d > 0.04) {
            // central differences: the gradient points into the vein, the normal out of it
            vec3 gradient = vec3(density(p + vec3(1, 0, 0)) - density(p - vec3(1, 0, 0)),
                                 density(p + vec3(0, 1, 0)) - density(p - vec3(0, 1, 0)),
                                 density(p + vec3(0, 0, 1)) - density(p - vec3(0, 0, 1)));
            if (dot(gradient, gradient) > 1e-8) {
                vec3 n = normalize(-gradient);
                float diffuse = max(dot(n, Light), 0.0);
                float rim = pow(1.0 - max(dot(n, normalize(uEye - p)), 0.0), 2.0);
                lit = tint * (0.35 + 0.75 * diffuse) + vec3(0.6, 0.9, 1.0) * (rim * 0.25);
            }
        }

        // front-to-back compositing
        float a = 1.0 - exp(-d * Absorption * dt);
        color += (1.0 - alpha) * lit * d * uExposure * a;
        alpha += (1.0 - alpha) * a;
        if (alpha > 0.992) break;
    }
    frag = vec4(color + (1.0 - alpha) * Background, 1.0);
}
)";

// ---- Agents: additive point sprites, brighter where they sensed more trail ----

const char* const PointVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aTrail;
uniform mat4 uViewProj;
out float vHeat;
void main() {
    gl_Position = uViewProj * vec4(aPos, 1.0);
    gl_PointSize = clamp(520.0 / max(gl_Position.w, 0.001), 1.0, 32.0);
    vHeat = clamp(aTrail / 250.0, 0.0, 1.0);
}
)";

const char* const PointFragmentShader = R"(#version 330 core
in float vHeat;
out vec4 frag;
void main() {
    vec2 c = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(c, c);
    if (r2 > 1.0) discard;
    float a = exp(-r2 * 3.0);
    vec3 color = mix(vec3(0.10, 0.35, 0.55), vec3(0.75, 0.95, 1.00), vHeat);
    frag = vec4(color * 0.5 * a, a);
}
)";

// ---- The domain box ----

const char* const LineVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
void main() { gl_Position = uViewProj * vec4(aPos, 1.0); }
)";

const char* const LineFragmentShader = R"(#version 330 core
out vec4 frag;
uniform vec3 uColor;
void main() { frag = vec4(uColor, 1.0); }
)";

// ---- HUD: screen-space quads, a panel and bitmap text ----

const char* const HudVertexShader = R"(#version 330 core
layout(location = 0) in vec2 aPos;   // already in NDC
layout(location = 1) in vec2 aUV;
out vec2 vUV;
void main() { vUV = aUV; gl_Position = vec4(aPos, 0.0, 1.0); }
)";

const char* const HudFragmentShader = R"(#version 330 core
in vec2 vUV;
out vec4 frag;
uniform sampler2D uFont;
uniform vec3 uColor;
uniform float uAlpha;
uniform bool uTextured;
void main() {
    float coverage = uTextured ? texture(uFont, vUV).r : 1.0;
    frag = vec4(uColor, uAlpha * coverage);
}
)";

GLuint compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        std::array<char, 2048> log{};
        glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
        glDeleteShader(shader);
        throw std::runtime_error(std::string("A shader failed to compile:\n") + log.data());
    }
    return shader;
}

GLuint linkProgram(const char* vertexSource, const char* fragmentSource) {
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, vertexSource);
    GLuint fragment = 0;
    try {
        fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    } catch (...) {
        glDeleteShader(vertex);
        throw;
    }
    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);   // freed together with the program
    glDeleteShader(fragment);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        std::array<char, 2048> log{};
        glGetProgramInfoLog(program, static_cast<GLsizei>(log.size()), nullptr, log.data());
        glDeleteProgram(program);
        throw std::runtime_error(std::string("A shader program failed to link:\n") + log.data());
    }
    return program;
}

// The 12 edges of the box [0, g]^3 as line vertices.
std::array<float, 72> boxEdges(float g) {
    const float c[8][3] = {{0, 0, 0}, {g, 0, 0}, {g, g, 0}, {0, g, 0},
                           {0, 0, g}, {g, 0, g}, {g, g, g}, {0, g, g}};
    const int edges[24] = {0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7};
    std::array<float, 72> lines{};
    for (int i = 0; i < 24; ++i)
        for (int k = 0; k < 3; ++k)
            lines[i * 3 + k] = c[edges[i]][k];
    return lines;
}

}  // namespace

Renderer::Renderer(int gridSize) : grid_(gridSize) {
    try {
        volume_.program = linkProgram(VolumeVertexShader, VolumeFragmentShader);
        points_.program = linkProgram(PointVertexShader, PointFragmentShader);
        lines_.program = linkProgram(LineVertexShader, LineFragmentShader);
        hud_.program = linkProgram(HudVertexShader, HudFragmentShader);
    } catch (...) {
        release();
        throw;
    }

    auto uniform = [](GLuint program, const char* name) { return glGetUniformLocation(program, name); };
    volume_.eye = uniform(volume_.program, "uEye");
    volume_.forward = uniform(volume_.program, "uForward");
    volume_.right = uniform(volume_.program, "uRight");
    volume_.up = uniform(volume_.program, "uUp");
    volume_.tanHalf = uniform(volume_.program, "uTanHalf");
    volume_.aspect = uniform(volume_.program, "uAspect");
    volume_.densityScale = uniform(volume_.program, "uDensityScale");
    volume_.exposure = uniform(volume_.program, "uExposure");
    volume_.shade = uniform(volume_.program, "uShade");
    volume_.steps = uniform(volume_.program, "uSteps");
    points_.viewProj = uniform(points_.program, "uViewProj");
    lines_.viewProj = uniform(lines_.program, "uViewProj");
    lines_.color = uniform(lines_.program, "uColor");
    hud_.color = uniform(hud_.program, "uColor");
    hud_.alpha = uniform(hud_.program, "uAlpha");
    hud_.textured = uniform(hud_.program, "uTextured");

    // Uniforms that never change; both samplers read texture unit 0.
    glUseProgram(volume_.program);
    glUniform1i(uniform(volume_.program, "uVolume"), 0);
    glUniform1f(uniform(volume_.program, "uGrid"), static_cast<float>(grid_));
    glUseProgram(hud_.program);
    glUniform1i(uniform(hud_.program, "uFont"), 0);

    // The trail field as a 3D texture; it repeats like the field does.
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &volumeTexture_);
    glBindTexture(GL_TEXTURE_3D, volumeTexture_);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_R32F, grid_, grid_, grid_, 0, GL_RED, GL_FLOAT, nullptr);

    // The font atlas: one coverage byte per pixel.
    glGenTextures(1, &fontTexture_);
    glBindTexture(GL_TEXTURE_2D, fontTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, FONT_W, FONT_H, 0, GL_RED, GL_UNSIGNED_BYTE, FONT_PIX);

    glGenVertexArrays(1, &emptyVertexArray_);

    // Agents: positions and sensed trail from two buffers, filled while drawing.
    glGenVertexArrays(1, &pointVertexArray_);
    glGenBuffers(1, &positionBuffer_);
    glGenBuffers(1, &trailBuffer_);
    glBindVertexArray(pointVertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, positionBuffer_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, trailBuffer_);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 0, nullptr);

    const auto edges = boxEdges(static_cast<float>(grid_));
    glGenVertexArrays(1, &boxVertexArray_);
    glGenBuffers(1, &boxBuffer_);
    glBindVertexArray(boxVertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, boxBuffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(edges), edges.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    glGenVertexArrays(1, &hudVertexArray_);
    glGenBuffers(1, &hudBuffer_);
    glBindVertexArray(hudVertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, hudBuffer_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<const void*>(2 * sizeof(float)));

    glEnable(GL_PROGRAM_POINT_SIZE);
    glClearColor(0.015f, 0.015f, 0.03f, 1.0f);
}

Renderer::~Renderer() { release(); }

// Zero names, of objects not made yet, are ignored.
void Renderer::release() {
    const GLuint vertexArrays[] = {emptyVertexArray_, pointVertexArray_, boxVertexArray_, hudVertexArray_};
    const GLuint buffers[] = {positionBuffer_, trailBuffer_, boxBuffer_, hudBuffer_};
    const GLuint textures[] = {volumeTexture_, fontTexture_};
    glDeleteVertexArrays(4, vertexArrays);
    glDeleteBuffers(4, buffers);
    glDeleteTextures(2, textures);
    for (const GLuint program : {volume_.program, points_.program, lines_.program, hud_.program})
        glDeleteProgram(program);
}

void Renderer::resize(int width, int height) {
    width_ = std::max(width, 1);
    height_ = std::max(height, 1);
    glViewport(0, 0, width_, height_);
}

void Renderer::clear() { glClear(GL_COLOR_BUFFER_BIT); }

void Renderer::drawVolume(const Field3D& field, std::uint64_t version, const OrbitCamera& camera, const VolumeStyle& style) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_3D, volumeTexture_);
    if (version != volumeVersion_) {
        glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, grid_, grid_, grid_, GL_RED, GL_FLOAT, field.values().data());
        volumeVersion_ = version;
    }

    const Vec3 eye = camera.eye();
    const Vec3 forward = (camera.target - eye).normalized();
    const Vec3 right = forward.cross(Vec3{0, 1, 0}).normalized();
    const Vec3 up = right.cross(forward);

    glDisable(GL_BLEND);
    glUseProgram(volume_.program);
    glUniform3f(volume_.eye, eye.x, eye.y, eye.z);
    glUniform3f(volume_.forward, forward.x, forward.y, forward.z);
    glUniform3f(volume_.right, right.x, right.y, right.z);
    glUniform3f(volume_.up, up.x, up.y, up.z);
    glUniform1f(volume_.tanHalf, std::tan(camera.fovY * 0.5f));
    glUniform1f(volume_.aspect, camera.aspect);
    glUniform1f(volume_.densityScale, 1.0f / (0.32f * std::max(field.peak(), 1e-3f)));   // auto-exposure
    glUniform1f(volume_.exposure, style.exposure);
    glUniform1i(volume_.shade, style.shade);
    glUniform1i(volume_.steps, style.raySteps);
    glBindVertexArray(emptyVertexArray_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    drawBox(camera.viewProj(), 0.10f, 0.13f, 0.20f);
}

void Renderer::drawAgents(const Physarum& sim, std::uint64_t version, const OrbitCamera& camera) {
    if (version != agentsVersion_) {
        const auto positions = sim.positions();
        const auto trail = sim.agentTrail();
        glBindBuffer(GL_ARRAY_BUFFER, positionBuffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(positions.size_bytes()), positions.data(), GL_STREAM_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, trailBuffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(trail.size_bytes()), trail.data(), GL_STREAM_DRAW);
        agentsVersion_ = version;
    }

    const Mat4 viewProj = camera.viewProj();
    drawBox(viewProj, 0.12f, 0.16f, 0.24f);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);   // additive
    glUseProgram(points_.program);
    glUniformMatrix4fv(points_.viewProj, 1, GL_FALSE, viewProj.data());
    glBindVertexArray(pointVertexArray_);
    glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(sim.agentCount()));
}

void Renderer::drawBox(const Mat4& viewProj, float r, float g, float b) {
    glDisable(GL_BLEND);
    glUseProgram(lines_.program);
    glUniformMatrix4fv(lines_.viewProj, 1, GL_FALSE, viewProj.data());
    glUniform3f(lines_.color, r, g, b);
    glBindVertexArray(boxVertexArray_);
    glDrawArrays(GL_LINES, 0, 24);
}

void Renderer::drawHud(std::span<const std::string> lines, float dpiScale) {
    constexpr float TextScale = 1.55f;   // the font atlas is small
    const float glyphW = FONT_CW * TextScale * dpiScale, glyphH = FONT_CH * TextScale * dpiScale;
    const float corner = 4 * dpiScale, padding = 10 * dpiScale, marginX = 12 * dpiScale, marginY = 10 * dpiScale;

    std::size_t longest = 0;
    for (const std::string& line : lines)
        longest = std::max(longest, line.size());
    const float panelW = marginX + static_cast<float>(longest) * glyphW + padding;
    const float panelH = marginY + static_cast<float>(lines.size()) * glyphH + padding;

    // Two triangles per rectangle; pixel coordinates (y down) become NDC.
    hudVertices_.clear();
    const float toNdcX = 2.0f / static_cast<float>(width_), toNdcY = 2.0f / static_cast<float>(height_);
    auto quad = [&](float x0, float y0, float x1, float y1, float u0, float u1) {
        const float ax = x0 * toNdcX - 1, ay = 1 - y0 * toNdcY;
        const float bx = x1 * toNdcX - 1, by = 1 - y1 * toNdcY;
        hudVertices_.insert(hudVertices_.end(), {ax, ay, u0, 0, bx, ay, u1, 0, bx, by, u1, 1,
                                                 ax, ay, u0, 0, bx, by, u1, 1, ax, by, u0, 1});
    };

    quad(corner, corner, corner + panelW, corner + panelH, 0, 0);   // the panel: vertices [0, 6)
    for (std::size_t row = 0; row < lines.size(); ++row) {
        const float y = corner + marginY + static_cast<float>(row) * glyphH;
        for (std::size_t column = 0; column < lines[row].size(); ++column) {
            const int code = static_cast<unsigned char>(lines[row][column]);
            if (code <= FONT_FIRST || code >= FONT_FIRST + FONT_COUNT)
                continue;   // spaces and characters the font doesn't have
            const float x = corner + marginX + static_cast<float>(column) * glyphW;
            const float u = static_cast<float>((code - FONT_FIRST) * FONT_CW) / FONT_W;
            quad(x, y, x + glyphW, y + glyphH, u, u + static_cast<float>(FONT_CW) / FONT_W);
        }
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, fontTexture_);
    glBindBuffer(GL_ARRAY_BUFFER, hudBuffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(hudVertices_.size() * sizeof(float)), hudVertices_.data(), GL_STREAM_DRAW);
    glUseProgram(hud_.program);
    glBindVertexArray(hudVertexArray_);

    glUniform1i(hud_.textured, 0);
    glUniform3f(hud_.color, 0.02f, 0.03f, 0.06f);
    glUniform1f(hud_.alpha, 0.55f);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glUniform1i(hud_.textured, 1);
    glUniform3f(hud_.color, 0.86f, 0.95f, 1.0f);
    glUniform1f(hud_.alpha, 1.0f);
    glDrawArrays(GL_TRIANGLES, 6, static_cast<GLsizei>(hudVertices_.size() / 4 - 6));
}

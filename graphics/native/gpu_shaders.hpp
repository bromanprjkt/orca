#ifndef ORCA_NATIVE_GPU_SHADERS_HPP
#define ORCA_NATIVE_GPU_SHADERS_HPP

namespace orca {

inline constexpr char gpu_vertex_shader[] =
    "attribute vec2 position;\n"
    "attribute vec2 uv;\n"
    "varying highp vec2 texture_uv;\n"
    "void main() { texture_uv = uv; gl_Position = vec4(position, 0.0, 1.0); }\n";

inline constexpr char gpu_fragment_shader[] =
    "precision highp float;\n"
    "varying highp vec2 texture_uv;\n"
    "uniform sampler2D surface;\n"
    "void main() { gl_FragColor = texture2D(surface, texture_uv); }\n";

/* The first uploaded RGBA row maps to framebuffer memory row zero, which
 * simpledrm presents at the top of the panel. */
inline constexpr float gpu_vertices[] = {
    -1.0f, -1.0f, 0.0f, 0.0f,
     1.0f, -1.0f, 1.0f, 0.0f,
    -1.0f,  1.0f, 0.0f, 1.0f,
     1.0f,  1.0f, 1.0f, 1.0f
};

} // namespace orca

#endif

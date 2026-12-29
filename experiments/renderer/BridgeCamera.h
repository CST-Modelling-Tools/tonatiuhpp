#pragma once
#include "FilamentBridge.h"
#include "RendererBackend.h"

namespace visualization {
inline TppFilamentCamera bridgeCamera(const CameraState& c)
{
    validateCamera(c);
    return {{c.eye.x,c.eye.y,c.eye.z},{c.target.x,c.target.y,c.target.z},
            {c.up.x,c.up.y,c.up.z},c.verticalFovDegrees,c.nearPlane,c.farPlane,
            c.orthographicHeight,c.projection==Projection::Orthographic ? 1u : 0u};
}
inline CameraState cameraFromBridge(const TppFilamentCamera& c)
{
    if (c.orthographic>1) throw std::invalid_argument("Invalid C bridge projection");
    CameraState result{{c.eye[0],c.eye[1],c.eye[2]},
        {c.target[0],c.target[1],c.target[2]}, {c.up[0],c.up[1],c.up[2]},
        c.vertical_fov_deg,c.near_plane,c.far_plane,
        c.orthographic ? Projection::Orthographic : Projection::Perspective,
        c.orthographic_height};
    validateCamera(result);
    return result;
}
inline DrawMode drawModeFromBridge(uint32_t mode)
{
    switch(mode) {
    case TPP_DRAW_MATERIAL: return DrawMode::Material;
    case TPP_DRAW_MESH: return DrawMode::Mesh;
    case TPP_DRAW_BOTH: return DrawMode::Both;
    default: throw std::invalid_argument("Invalid C bridge draw mode");
    }
}
inline GraphicsApi apiFromBridge(uint32_t api)
{
    switch(api) {
    case TPP_API_AUTO: return GraphicsApi::Auto;
    case TPP_API_OPENGL: return GraphicsApi::OpenGL;
    case TPP_API_VULKAN: return GraphicsApi::Vulkan;
    case TPP_API_METAL: return GraphicsApi::Metal;
    default: throw std::invalid_argument("Unsupported C bridge graphics API");
    }
}
inline uint32_t bridgeApi(GraphicsApi api)
{
    switch(api) {
    case GraphicsApi::Auto: return TPP_API_AUTO;
    case GraphicsApi::OpenGL: return TPP_API_OPENGL;
    case GraphicsApi::Vulkan: return TPP_API_VULKAN;
    case GraphicsApi::Metal: return TPP_API_METAL;
    default: throw std::invalid_argument("Unsupported graphics API");
    }
}
}

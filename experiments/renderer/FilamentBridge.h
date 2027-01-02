#ifndef TONATIUHPP_FILAMENT_BRIDGE_H
#define TONATIUHPP_FILAMENT_BRIDGE_H

/* Versioned process-local C ABI. The host owns the native surface and input
 * bytes; the module copies the snapshot and owns all renderer allocations.
 * No STL, Coin, Qt objects or exceptions cross this boundary. */
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { TPP_FILAMENT_BRIDGE_VERSION = 5 };
enum { TPP_API_AUTO = 0, TPP_API_OPENGL = 1, TPP_API_VULKAN = 2, TPP_API_METAL = 3 };
enum { TPP_FRAME_ERROR = 0, TPP_FRAME_SUBMITTED = 1, TPP_FRAME_DEFERRED = 2 };
enum { TPP_REVISION_ERROR = 0, TPP_REVISION_INCREMENTAL = 1, TPP_REVISION_REBUILT = 2 };

typedef struct TppFilamentCamera {
    double eye[3], target[3], up[3];
    double vertical_fov_deg, near_plane, far_plane, orthographic_height;
    uint32_t orthographic;
} TppFilamentCamera;

typedef struct TppOverlayPoint { double x, y, z; } TppOverlayPoint;
enum { TPP_SHOW_RAYS = 1, TPP_SHOW_PHOTONS = 2 };
enum { TPP_DRAW_MATERIAL = 0, TPP_DRAW_MESH = 1, TPP_DRAW_BOTH = 2 };

typedef struct TppFilamentBridgeV5 {
    uint32_t version, struct_size;
    /* All calls must run on the same GUI thread, while native_window is alive.
     * material_directory_utf8 is NUL-terminated. snapshot_utf8 is length-delimited.
     * Error buffers belong to the caller, are NUL-terminated if capacity > 0. */
    void* (*create)(void* native_window, const char* material_directory_utf8,
                    const char* snapshot_utf8, uint64_t snapshot_size, uint32_t graphics_api,
                    char* error, uint64_t error_capacity);
    uint32_t (*resolved_api)(void* session);
    int (*render)(void* session, const TppFilamentCamera* camera,
                  uint32_t width, uint32_t height, char* error, uint64_t error_capacity);
    int (*select)(void* session, const uint64_t* ids, uint64_t count,
                  char* error, uint64_t error_capacity);
    void (*destroy)(void* session);
    /* Replace the display overlay atomically. No pointer is retained. */
    int (*overlay)(void* session, const TppOverlayPoint* points, uint64_t point_count,
                   const uint32_t* ray_lengths, uint64_t ray_count, uint32_t flags,
                   char* error, uint64_t error_capacity);
    int (*style)(void* session, uint32_t mode, uint32_t aim,
                 char* error, uint64_t error_capacity);
    /* Replace the snapshot while retaining the native render context.
     * On success selection is cleared; host republishes selection/style/overlay.
     * Any renderer-side failure closes the session; destroy remains safe. */
    int (*replace_scene)(void* session,const char* snapshot_utf8,uint64_t snapshot_size,
                         char* error,uint64_t error_capacity);
    /* Independent visual controls; never modify the scientific scene. */
    int (*atmosphere)(void* session,uint32_t sky,uint32_t haze,
                      char* error,uint64_t error_capacity);
} TppFilamentBridgeV5;

typedef const TppFilamentBridgeV5* (*TppFilamentBridgeEntryV5)(void);

#ifdef __cplusplus
}
#endif
#endif

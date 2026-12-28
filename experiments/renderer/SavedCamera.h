#pragma once
#include "RendererBackend.h"

namespace visualization {

// Read-only TCameraKit presentation values. The native camera stores no
// target or clipping distances; the viewer must derive these separately.
struct SavedCamera {
    Vec3 position;
    double azimuth=0, elevation=0;
    bool perspective=true;
    double angle=30, orthographicHeight=1000;

    void validate() const {
        if (!finite(position) || !std::isfinite(azimuth) || !std::isfinite(elevation) ||
            !std::isfinite(angle) || angle<=0 || angle>=180 ||
            !std::isfinite(orthographicHeight) || orthographicHeight<0.001 ||
            orthographicHeight>1e9)
            throw std::invalid_argument("Invalid saved native camera");
    }

    Vec3 forward() const {
        validate();
        constexpr double rad=3.14159265358979323846/180;
        const double a=std::remainder(azimuth,360.)*rad;
        const double e=std::remainder(elevation,360.)*rad;
        return {std::sin(a)*std::cos(e),std::cos(a)*std::cos(e),std::sin(e)};
    }
    Vec3 up() const {
        // Match TPerspectiveCamera's Rx(elevation+90), Rz(-azimuth).
        // Explicit basis preserves the authored orientation at both poles.
        constexpr double rad=3.14159265358979323846/180;
        const double a=std::remainder(azimuth,360.)*rad;
        return normalized(cross(Vec3{std::cos(a),-std::sin(a),0},forward()));
    }
    CameraState camera(Viewport viewport,double targetDistance,double nearPlane,double farPlane) const {
        validate();
        if (!viewport.width || !viewport.height || !std::isfinite(targetDistance) || targetDistance<=0)
            throw std::invalid_argument("Invalid saved camera viewport or target distance");
        constexpr double rad=3.14159265358979323846/180;
        // Production TPerspectiveCamera's picking convention expands the
        // longer dimension: vertical angle/height in landscape, horizontal
        // angle/height in portrait. Filament takes vertical parameters.
        const double scale=std::max(1.0,double(viewport.height)/viewport.width);
        CameraState c;
        c.eye=position;
        c.target=position+forward()*targetDistance;
        c.up=up();
        c.verticalFovDegrees=2*std::atan(std::tan(angle*rad/2)*scale)/rad;
        c.orthographicHeight=orthographicHeight*scale;
        c.nearPlane=nearPlane;
        c.farPlane=farPlane;
        c.projection=perspective ? Projection::Perspective : Projection::Orthographic;
        validateCamera(c);
        return c;
    }
};

} // namespace visualization

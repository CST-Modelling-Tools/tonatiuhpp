#pragma once

#include "../renderer/RendererBackend.h"
#include "../renderer/WorldPresentation.h"

#include <QString>
#include <functional>

// Native handle acquisition is deferred until the Qt host exposes its surface.
struct FilamentSurface {
    std::function<void*()> handle;
    QString materialDirectory;
};
namespace field_scene { class FieldScene; }

// Host/native surface and fixture-specific batching policy stay at the
// factory boundary; the neutral session never exposes Filament SDK types.
std::unique_ptr<visualization::RendererBackend>
makeFilamentBackend(FilamentSurface surface,const field_scene::FieldScene& field);

// Native snapshot adapter, without the synthetic fixture batching policy.
std::unique_ptr<visualization::RendererBackend>
makeFilamentBackend(FilamentSurface surface,visualization::Vec3 displayOrigin,
                    const visualization::TerrainGeometry& terrain,bool reflectiveMirrors);

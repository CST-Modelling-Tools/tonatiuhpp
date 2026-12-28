#pragma once

#include "../renderer/RendererBackend.h"
#include "../renderer/WorldPresentation.h"

class QWindow;
namespace field_scene { class FieldScene; }

// Host/native surface and fixture-specific batching policy stay at the
// factory boundary; the neutral session never exposes Filament SDK types.
std::unique_ptr<visualization::RendererBackend>
makeFilamentBackend(QWindow& window,const field_scene::FieldScene& field);

// Native snapshot adapter, without the synthetic fixture batching policy.
std::unique_ptr<visualization::RendererBackend>
makeFilamentBackend(QWindow& window,visualization::Vec3 displayOrigin,
                    const visualization::TerrainGeometry& terrain,bool reflectiveMirrors);

#include "PhotonsFile.h"
#include <utility>

#include "kernel/run/InstanceNode.h"

namespace {
struct LegacyPhotonSurface
{
    FilePhotonSurface operator()(quintptr id) const
    {
        const auto* node = reinterpret_cast<const InstanceNode*>(id);
        return {node->getURL(), node->getTransform().inversed()};
    }
};
}

PhotonsFile::PhotonsFile() = default;
PhotonsFile::~PhotonsFile() = default;

void PhotonsFile::setParameter(QString name, QString value)
{
    m_writer.setParameter(std::move(name), std::move(value));
}
bool PhotonsFile::startExport()
{
    m_writer.setFields({m_saveCoordinates, m_saveCoordinatesGlobal,
                        m_saveSurfaceID, m_saveSurfaceSide, m_savePhotonsID});
    return m_writer.startExport();
}
ulong PhotonsFile::savePhotons(const std::vector<Photon>& photons)
{
    std::vector<FilePhotonRecord> records;
    records.reserve(photons.size());
    for (const auto& photon : photons)
        records.push_back({photon.id, photon.pos,
            reinterpret_cast<quintptr>(photon.surface), photon.isFront});
    return m_writer.savePhotons(records, LegacyPhotonSurface{});
}
bool PhotonsFile::endExport()
{
    return m_writer.endExport();
}

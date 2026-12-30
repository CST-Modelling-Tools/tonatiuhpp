#pragma once

// M4.1: nonvisual File-export discovery and fail-closed output preflight.
// The same implementation is used by direct CLI tracing and GUI/headless
// scripts. It does not instantiate widgets or change any plugin ABI.

#include <limits>
#include <memory>
#include <QCryptographicHash>
#include <QFile>
#include <QMap>
#include <utility>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonObject>
#include <QLibrary>
#include <QPluginLoader>
#include <QString>
#include <QStringList>
#include <QTemporaryFile>

#include "kernel/photons/PhotonsAbstract.h"
#include "core/TonatiuhCore.h"

#include "libraries/project/PhotonFileOptions.h"

namespace PhotonExportFileService
{
// Exporters must die BEFORE their Qt plugin loader is released. This exact
// lifetime order is a resource-ownership contract, not a matter of field order.
struct Plugin final
{
    std::unique_ptr<QPluginLoader> loader;
    std::unique_ptr<PhotonsAbstract> exporter;
    ~Plugin() { exporter.reset(); loader.reset(); }
};

inline bool createFileExporter(const QStringList& pluginRoots,
                               std::unique_ptr<QPluginLoader>* loader,
                               std::unique_ptr<PhotonsAbstract>* exporter,
                               QString* error)
{
    if (!loader || !exporter || *loader || *exporter)
        return fail(error, "File photon exporter destination is not empty.");

    for (const QString& root : pluginRoots) {
        QDirIterator files(root, QDir::Files | QDir::NoSymLinks,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString path = files.next();
            if (!QLibrary::isLibrary(path)) continue;
            auto candidateLoader = std::make_unique<QPluginLoader>(path);
            if (candidateLoader->metaData().value("IID").toString() !=
                QStringLiteral("tonatiuh.PhotonsFactory")) continue;
            if (!TonatiuhCore::allowsPluginMetadata(candidateLoader->metaData()))
                continue;
            auto* factory = dynamic_cast<PhotonsFactory*>(candidateLoader->instance());
            if (!factory || factory->name() != QStringLiteral("File")) continue;
            std::unique_ptr<PhotonsAbstract> candidate(factory->create(0));
            if (!candidate) continue;
            *loader = std::move(candidateLoader);
            *exporter = std::move(candidate);
            if (error) error->clear();
            return true;
        }
    }
    return fail(error, "The File photon exporter plugin is unavailable.");
}
} // namespace PhotonExportFileService

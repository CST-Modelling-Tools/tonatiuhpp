#pragma once

#include <QDialog>
#include <QStringList>
#include <memory>
#include "core/NativeScientificSession.h"

class QLineEdit;
namespace Ui { class RayTracingDialog; }

// Reuses the original Qt Designer form, without the Coin scene or plugin model.
class NativeRayTracingDialog final : public QDialog
{
public:
    NativeRayTracingDialog(QWidget* parent, const QString& title, bool allowExport,
                           bool displayRays, const QStringList& surfaces,
                           const QStringList& selectedSurfaces,bool canAppend=false);
    ~NativeRayTracingDialog() override;
    SimulationConfig config() const;
    NativePhotonExportOptions photons() const;
    int screenRays() const;
    bool appendScreen() const;
    void accept() override;
private:
    void updateOutput();
    void updateSeedValidity();
    void browseDirectory();
    void addSurface();
    void deleteSurface();
    std::unique_ptr<Ui::RayTracingDialog> ui_;
    QStringList surfaces_;
    QLineEdit *directory_=nullptr, *basename_=nullptr, *fileSize_=nullptr;
    bool allowExport_,canAppend_;
};

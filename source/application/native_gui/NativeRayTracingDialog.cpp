#include "NativeRayTracingDialog.h"
#include "SurfaceSelector.h"
#include "ui_RayTracingDialog.h"
#include "run/GuiTraceSeed.h"
#include "libraries/project/PhotonFileOptions.h"
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSettings>
#include <QRandomGenerator>

NativeRayTracingDialog::NativeRayTracingDialog(QWidget* parent, const QString& title,
    bool allowExport, bool displayRays, const QStringList& surfaces, const QStringList& selectedSurfaces,bool canAppend)
    : QDialog(parent), ui_(std::make_unique<Ui::RayTracingDialog>()),
      surfaces_(surfaces), allowExport_(allowExport),canAppend_(canAppend)
{
    ui_->setupUi(this);
    setWindowTitle(title);
    QSettings settings("Tonatiuh++","NativeGUI");
    ui_->raysNumberSpin->setValue(settings.value("rayTracing/rays",10000).toInt());
    // Histories are recorded only in the first scientific worker chunk.
    ui_->raysScreenSpin->setMaximum(static_cast<int>(ScientificTraceExecutor::rayChunkSize()));
    ui_->raysScreenSpin->setValue(settings.value("rayTracing/screenRays",1000).toInt());
    ui_->raysScreenSpin->setToolTip("Maximum number of initial rays to display; up to 65,536 sampled positions. Zero hides all rays.");
    ui_->raysScreenSpin->setVisible(displayRays);
    ui_->raysScreenLabel->setVisible(displayRays);
    ui_->raysPlaneWidthSpin->setMaximum(4096);
    ui_->raysPlaneHeightSpin->setMaximum(4096);
    ui_->raysPlaneWidthSpin->setValue(settings.value("rayTracing/gridWidth",200).toInt());
    ui_->raysPlaneHeightSpin->setValue(settings.value("rayTracing/gridHeight",200).toInt());
    ui_->fixedSeedEdit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9]{1,10}")),ui_->fixedSeedEdit));
    ui_->fixedSeedEdit->setText(settings.value("rayTracing/seed","123456789").toString());
    ui_->fixedSeedCheck->setChecked(settings.value("rayTracing/fixedSeed",false).toBool());
    ui_->fixedSeedEdit->setEnabled(ui_->fixedSeedCheck->isChecked());
    connect(ui_->fixedSeedCheck,&QCheckBox::toggled,ui_->fixedSeedEdit,&QWidget::setEnabled);
    connect(ui_->fixedSeedCheck,&QCheckBox::toggled,this,&NativeRayTracingDialog::updateSeedValidity);
    connect(ui_->fixedSeedEdit,&QLineEdit::textChanged,this,&NativeRayTracingDialog::updateSeedValidity);

    // The screen sample can accumulate; file exports remain fresh and independent.
    ui_->photonBufferSizeLabel->hide();
    ui_->photonBufferSizeSpin->hide();
    ui_->photonBufferAppendRadio->setEnabled(false);
    ui_->photonBufferAppendRadio->setToolTip("Append sampled ray histories in Screen mode, using a distinct seed and unchanged scene.");
    ui_->photonBufferNewRadio->setChecked(true);
    ui_->savePhotonsCheck->setChecked(false);
    disconnect(ui_->surfaceAllRadio,&QRadioButton::toggled,ui_->savePhotonsCheck,&QWidget::setEnabled);
    ui_->savePhotonsCheck->setEnabled(false);
    ui_->savePhotonsCheck->setToolTip("Previous/next photon identifiers are not yet supported.");

    ui_->storeTypeCombo->addItem("Screen");
    ui_->storeTypeCombo->addItem("File");
    ui_->parametersWidget->addWidget(new QLabel("Display sampled rays and photons.",ui_->parametersWidget));
    auto* filePage=new QWidget(ui_->parametersWidget);
    auto* form=new QFormLayout(filePage);
    auto* pathRow=new QWidget(filePage);
    auto* pathLayout=new QHBoxLayout(pathRow);
    pathLayout->setContentsMargins(0,0,0,0);
    directory_=new QLineEdit(pathRow);
    auto* browse=new QPushButton("Browse...",pathRow);
    pathLayout->addWidget(directory_); pathLayout->addWidget(browse);
    form->addRow("Output directory",pathRow);
    basename_=new QLineEdit(settings.value("rayTracing/basename","PhotonMap").toString(),filePage);
    fileSize_=new QLineEdit(settings.value("rayTracing/fileSize","-1").toString(),filePage);
    fileSize_->setToolTip("-1 for one file, or the number of photons per file.");
    form->addRow("File name",basename_);
    form->addRow("Photons per file",fileSize_);
    auto* hint=new QLabel("Use a new, empty output directory.",filePage);
    hint->setWordWrap(true);
    form->addRow(hint);
    ui_->parametersWidget->addWidget(filePage);
    ui_->surfacesListWidget->addItems(selectedSurfaces);
    ui_->saveCoordinatesCheck->setChecked(settings.value("rayTracing/coordinates",true).toBool());
    ui_->saveGlobalRadio->setChecked(settings.value("rayTracing/globalCoordinates",true).toBool());
    ui_->saveLocalRadio->setChecked(!ui_->saveGlobalRadio->isChecked());
    ui_->saveSurfaceCheck->setChecked(settings.value("rayTracing/surfaceID",true).toBool());
    ui_->saveSideCheck->setChecked(settings.value("rayTracing/surfaceSide",true).toBool());
    connect(browse,&QPushButton::clicked,this,&NativeRayTracingDialog::browseDirectory);
    connect(ui_->storeTypeCombo,&QComboBox::currentIndexChanged,this,&NativeRayTracingDialog::updateOutput);
    connect(ui_->surfaceAddButton,&QPushButton::clicked,this,&NativeRayTracingDialog::addSurface);
    connect(ui_->surfaceDeleteButton,&QPushButton::clicked,this,&NativeRayTracingDialog::deleteSurface);
    ui_->surfaceAddButton->setCheckable(false);
    ui_->storeTypeCombo->setCurrentIndex(0);
    if (!allowExport_) {
        ui_->outputGroup->hide();
        ui_->photonGroup->hide();
    }
    updateOutput();
    updateSeedValidity();
}

NativeRayTracingDialog::~NativeRayTracingDialog()=default;

void NativeRayTracingDialog::updateSeedValidity()
{
    std::uint64_t seed=0;
    ui_->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(
        !ui_->fixedSeedCheck->isChecked() || GuiTraceSeed::parseFixedSeed(ui_->fixedSeedEdit->text(),&seed));
}

void NativeRayTracingDialog::updateOutput()
{
    ui_->parametersWidget->setCurrentIndex(ui_->storeTypeCombo->currentIndex());
    const bool append=canAppend_ && ui_->storeTypeCombo->currentIndex()==0;
    ui_->photonBufferAppendRadio->setEnabled(append);
    if (!append) ui_->photonBufferNewRadio->setChecked(true);
    ui_->tabWidget->setTabEnabled(1,allowExport_ && ui_->storeTypeCombo->currentIndex()==1);
}

void NativeRayTracingDialog::browseDirectory()
{
    const auto path=QFileDialog::getExistingDirectory(this,"Select an empty photon export directory",
        directory_->text().isEmpty()?QDir::homePath():directory_->text());
    if (!path.isEmpty()) directory_->setText(path);
}

void NativeRayTracingDialog::addSurface()
{
    if (surfaces_.isEmpty()) return;
    const auto path=selectNativeSurface(this,surfaces_);
    if (!path.isEmpty() && ui_->surfacesListWidget->findItems(path,Qt::MatchExactly).isEmpty())
        ui_->surfacesListWidget->addItem(path);
}

void NativeRayTracingDialog::deleteSurface()
{
    delete ui_->surfacesListWidget->takeItem(ui_->surfacesListWidget->currentRow());
}

SimulationConfig NativeRayTracingDialog::config() const
{
    SimulationConfig result;
    result.rays=ui_->raysNumberSpin->value();
    result.sunWidthDivisions=ui_->raysPlaneWidthSpin->value();
    result.sunHeightDivisions=ui_->raysPlaneHeightSpin->value();
    if (ui_->fixedSeedCheck->isChecked())
        GuiTraceSeed::parseFixedSeed(ui_->fixedSeedEdit->text(),&result.masterSeed);
    else result.masterSeed=std::uint64_t(QRandomGenerator::global()->generate());
    return result;
}

int NativeRayTracingDialog::screenRays() const { return ui_->raysScreenSpin->value(); }
bool NativeRayTracingDialog::appendScreen() const { return ui_->photonBufferAppendRadio->isEnabled() && ui_->photonBufferAppendRadio->isChecked(); }

NativePhotonExportOptions NativeRayTracingDialog::photons() const
{
    NativePhotonExportOptions result;
    if (!allowExport_ || ui_->storeTypeCombo->currentIndex()!=1) return result;
    result.directory=QDir::fromNativeSeparators(directory_->text().trimmed());
    result.basename=basename_->text();
    result.fileSize=fileSize_->text().trimmed();
    result.fields.coordinates=ui_->saveCoordinatesCheck->isChecked();
    result.fields.globalCoordinates=ui_->saveGlobalRadio->isChecked();
    result.fields.surfaceID=ui_->saveSurfaceCheck->isChecked();
    result.fields.surfaceSide=ui_->saveSideCheck->isChecked();
    if (ui_->surfaceSelectedRadio->isChecked())
        for (int i=0;i<ui_->surfacesListWidget->count();++i)
            result.surfaceUrls.append(ui_->surfacesListWidget->item(i)->text());
    return result;
}

void NativeRayTracingDialog::accept()
{
    std::uint64_t seed=0;
    if (ui_->fixedSeedCheck->isChecked() && !GuiTraceSeed::parseFixedSeed(ui_->fixedSeedEdit->text(),&seed))
        return;
    if (allowExport_ && ui_->storeTypeCombo->currentIndex()==1) {
        const auto output=photons();
        QString error;
        if (output.directory.isEmpty()) error="Select an output directory.";
        else if (ui_->surfaceSelectedRadio->isChecked() && output.surfaceUrls.isEmpty())
            error="Add at least one surface or select All.";
        else if (PhotonExportFileService::validateFileOptions(output.basename,output.fileSize,&error))
            PhotonExportFileService::validateFreshOutputDirectory(output.directory,&error);
        if (!error.isEmpty()) {
            QMessageBox::warning(this,"Ray tracing",error);
            return;
        }
    }
    QSettings settings("Tonatiuh++","NativeGUI");
    settings.setValue("rayTracing/rays",ui_->raysNumberSpin->value());
    settings.setValue("rayTracing/screenRays",screenRays());
    settings.setValue("rayTracing/gridWidth",ui_->raysPlaneWidthSpin->value());
    settings.setValue("rayTracing/gridHeight",ui_->raysPlaneHeightSpin->value());
    settings.setValue("rayTracing/fixedSeed",ui_->fixedSeedCheck->isChecked());
    settings.setValue("rayTracing/seed",ui_->fixedSeedEdit->text());
    settings.setValue("rayTracing/basename",basename_->text());
    settings.setValue("rayTracing/fileSize",fileSize_->text());
    settings.setValue("rayTracing/coordinates",ui_->saveCoordinatesCheck->isChecked());
    settings.setValue("rayTracing/globalCoordinates",ui_->saveGlobalRadio->isChecked());
    settings.setValue("rayTracing/surfaceID",ui_->saveSurfaceCheck->isChecked());
    settings.setValue("rayTracing/surfaceSide",ui_->saveSideCheck->isChecked());
    QDialog::accept();
}

#include "PowerDialog.h"
#include <QJsonArray>
#include <utility>
#include "core/TraceResult.h"
#include "run/GuiTraceSeed.h"
#include "run/SurfacePowerResultsModel.h"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <limits>

NativePowerDialog::NativePowerDialog(QWidget* parent):QDialog(parent)
{
    setWindowTitle("Integrated Surface Power Analysis");
    setWindowModality(Qt::NonModal); resize(1000,700);
    auto* layout=new QVBoxLayout(this);
    scene_=new QLabel(this); scene_->setWordWrap(true); scene_->setTextFormat(Qt::PlainText); layout->addWidget(scene_);
    controls_=new QWidget(this); auto* controlsLayout=new QVBoxLayout(controls_);
    controlsLayout->setContentsMargins(0,0,0,0);
    auto* form=new QFormLayout;
    rays_=new QLineEdit("20001",controls_); seed_=new QLineEdit("123456789",controls_);
    form->addRow("Number of rays",rays_); form->addRow("Seed",seed_);
    auto* row=new QWidget(controls_); auto* rowLayout=new QHBoxLayout(row); rowLayout->setContentsMargins(0,0,0,0);
    output_=new QLineEdit(row); auto* choose=new QPushButton("Browse...",row);
    rowLayout->addWidget(output_,1); rowLayout->addWidget(choose);
    form->addRow("New result directory",row); controlsLayout->addLayout(form);
    suggestOutput(QDir::homePath());
    auto* jobs=new QHBoxLayout;
    auto* load=new QPushButton("Open experiment...",controls_);
    auto* save=new QPushButton("Save experiment as...",controls_);
    jobs->addWidget(load); jobs->addWidget(save); jobs->addStretch();
    controlsLayout->addLayout(jobs); layout->addWidget(controls_);
    tabs_=new QTabWidget(this);
    auto* select=new QWidget(tabs_); auto* selection=new QVBoxLayout(select);
    auto* guidance=new QLabel("Select objects or groups in the main scene, then add their front or back sides.",select);
    guidance->setWordWrap(true); selection->addWidget(guidance);
    auto* addRow=new QHBoxLayout;
    auto* front=new QPushButton("Add selected front sides",select);
    auto* back=new QPushButton("Add selected back sides",select);
    addRow->addWidget(front); addRow->addWidget(back); addRow->addStretch();
    selection->addLayout(addRow);
    surfaces_=new QTableWidget(0,2,select);
    surfaces_->setHorizontalHeaderLabels({"Surface URL","Side"});
    surfaces_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    surfaces_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    surfaces_->setSelectionBehavior(QAbstractItemView::SelectRows);
    surfaces_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    selection->addWidget(surfaces_);
    auto* removeRow=new QHBoxLayout;
    auto* remove=new QPushButton("Remove selected",select); auto* clear=new QPushButton("Remove all",select);
    removeRow->addWidget(remove); removeRow->addWidget(clear); removeRow->addStretch();
    selection->addLayout(removeRow);
    tabs_->addTab(select,"Selected surfaces");
    auto* resultPage=new QWidget(tabs_); auto* resultLayout=new QVBoxLayout(resultPage);
    summary_=new QLabel("No completed run.",resultPage); summary_->setWordWrap(true); resultLayout->addWidget(summary_);
    filter_=new QLineEdit(resultPage); filter_->setPlaceholderText("Filter surface or side"); resultLayout->addWidget(filter_);
    model_=new SurfacePowerResultsModel(resultPage); proxy_=new SurfacePowerResultsProxy(resultPage);
    proxy_->setSourceModel(model_);
    results_=new QTableView(resultPage); results_->setModel(proxy_); results_->setSortingEnabled(true);
    results_->setSelectionBehavior(QAbstractItemView::SelectRows); results_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    results_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    results_->horizontalHeader()->resizeSection(0,350); resultLayout->addWidget(results_);
    auto* resultActions=new QHBoxLayout;
    open_=new QPushButton("Open results folder",resultPage); open_->setEnabled(false);
    auto* copy=new QPushButton("Copy selected rows",resultPage); auto* reset=new QPushButton("Reset view",resultPage);
    resultActions->addWidget(open_); resultActions->addWidget(copy); resultActions->addWidget(reset); resultActions->addStretch();
    resultLayout->addLayout(resultActions); tabs_->addTab(resultPage,"Last result"); layout->addWidget(tabs_,1);
    status_=new QLabel(this); status_->setWordWrap(true); status_->setTextFormat(Qt::PlainText); layout->addWidget(status_);
    auto* bottom=new QHBoxLayout; auto* runButton=new QPushButton("Run analysis",this); auto* closeButton=new QPushButton("Close",this);
    bottom->addStretch(); bottom->addWidget(runButton); bottom->addWidget(closeButton); layout->addLayout(bottom);
    connect(front,&QPushButton::clicked,this,&NativePowerDialog::addFront);
    connect(back,&QPushButton::clicked,this,&NativePowerDialog::addBack);
    connect(remove,&QPushButton::clicked,this,&NativePowerDialog::removeSelected);
    connect(clear,&QPushButton::clicked,this,&NativePowerDialog::clearTargets);
    connect(choose,&QPushButton::clicked,this,&NativePowerDialog::browse);
    connect(load,&QPushButton::clicked,this,&NativePowerDialog::loadJob);
    connect(save,&QPushButton::clicked,this,&NativePowerDialog::saveJob);
    connect(open_,&QPushButton::clicked,this,&NativePowerDialog::openFolder);
    connect(copy,&QPushButton::clicked,this,&NativePowerDialog::copyRows);
    connect(reset,&QPushButton::clicked,this,&NativePowerDialog::resetResultView);
    connect(filter_,&QLineEdit::textChanged,proxy_,&QSortFilterProxyModel::setFilterFixedString);
    connect(runButton,&QPushButton::clicked,this,&NativePowerDialog::run);
    connect(closeButton,&QPushButton::clicked,this,&QDialog::close);
}
void NativePowerDialog::setContext(const QString& source,bool inMemory,const QMap<QString,int>& catalog,bool reset)
{
    source_=source; inMemory_=inMemory; catalog_=catalog;
    scene_->setText(QString("Scene: %1%2").arg(source.isEmpty()?"Untitled":source,inMemory?" (live, not independently replayable)":""));
    if (reset) {
        targets_.clear();
        model_->setResults(QJsonArray{}); resultDirectory_.clear(); open_->setEnabled(false);
        summary_->setText("No completed run for this project."); status_->clear(); tabs_->setCurrentIndex(0);
    }
    refreshTargets();
}
void NativePowerDialog::appendSelected(const QStringList& paths,bool front)
{
    if (busy_) return;
    for (const auto& path:paths) if (catalog_.value(path)==1) targets_[path]|=front?1:2;
    refreshTargets(); tabs_->setCurrentIndex(0);
}
void NativePowerDialog::addFront() { if (!busy_) emit addSelectedRequested(true); }
void NativePowerDialog::addBack() { if (!busy_) emit addSelectedRequested(false); }
void NativePowerDialog::refreshTargets()
{
    surfaces_->setRowCount(0);
    for (auto it=targets_.cbegin();it!=targets_.cend();++it) for (int bit:{1,2}) {
        if (!(it.value()&bit)) continue;
        const int row=surfaces_->rowCount(); surfaces_->insertRow(row);
        auto* item=new QTableWidgetItem(it.key());
        if (catalog_.value(it.key())!=1) item->setToolTip("Missing or ambiguous in current scene");
        surfaces_->setItem(row,0,item);
        auto* side=new QTableWidgetItem(bit==1?"front":"back"); side->setData(Qt::UserRole,bit);
        surfaces_->setItem(row,1,side);
    }
}
void NativePowerDialog::removeSelected()
{
    if (busy_) return;
    const auto rows=surfaces_->selectionModel()->selectedRows();
    for (const auto& row:rows) {
        const auto path=surfaces_->item(row.row(),0)->text();
        targets_[path]&=~surfaces_->item(row.row(),1)->data(Qt::UserRole).toInt();
        if (!targets_.value(path)) targets_.remove(path);
    }
    refreshTargets();
}
void NativePowerDialog::clearTargets() { if (!busy_) { targets_.clear(); refreshTargets(); } }
void NativePowerDialog::suggestOutput(const QString& parent)
{
    output_->setText(QDir(parent).filePath("TonatiuhPP-Power-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmsszzz")));
}
void NativePowerDialog::browse()
{
    const auto folder=QFileDialog::getExistingDirectory(this,"Select parent directory",QFileInfo(output_->text()).absolutePath());
    if (!folder.isEmpty()) suggestOutput(folder);
}
bool NativePowerDialog::makeJob(SurfacePowerFiles::Job& job,QString* error) const
{
    bool ok=false; const auto count=rays_->text().trimmed().toULongLong(&ok);
    if (!ok || count==0 || count>std::numeric_limits<ulong>::max()) { *error="Invalid ray count."; return false; }
    job.configuration.rays=static_cast<ulong>(count);
    if (!GuiTraceSeed::parseFixedSeed(seed_->text(),&job.configuration.masterSeed)) { *error="Invalid fixed seed."; return false; }
    for (auto it=targets_.cbegin();it!=targets_.cend();++it) {
        if (catalog_.value(it.key())!=1) { *error="Missing or ambiguous target: "+it.key(); return false; }
        if (it.value()&1) job.configuration.surfacePowerTargets.emplace_back(it.key(),true);
        if (it.value()&2) job.configuration.surfacePowerTargets.emplace_back(it.key(),false);
    }
    if (job.configuration.surfacePowerTargets.empty()) { *error="Add at least one oriented surface."; return false; }
    if (!QFileInfo(output_->text()).isAbsolute()) { *error="Specify an absolute result directory."; return false; }
    job.sceneFile=source_; job.sourceSceneFile=source_; job.inMemoryScene=inMemory_;
    job.outputDirectory=QDir::cleanPath(output_->text()); job.updateTrackers=true;
    return true;
}
void NativePowerDialog::loadJob()
{
    if (busy_) return;
    const auto path=QFileDialog::getOpenFileName(this,"Open experiment",{},"Experiment (*.json)");
    if (path.isEmpty()) return;
    SurfacePowerFiles::Job job; QString error;
    if (!SurfacePowerFiles::readJob(path,&job,&error,true)) { failed(error); return; }
    if ((!job.inMemoryScene && (inMemory_ || QFileInfo(job.sceneFile).absoluteFilePath()!=QFileInfo(source_).absoluteFilePath())) ||
        (job.inMemoryScene && !job.sourceSceneFile.isEmpty() && job.sourceSceneFile!=source_)) {
        failed("Open the experiment's source scene first."); return;
    }
    QMap<QString,int> next;
    for (const auto& target:job.configuration.surfacePowerTargets) {
        if (catalog_.value(target.surfaceUrl)!=1) { failed("Missing or ambiguous target: "+target.surfaceUrl); return; }
        next[target.surfaceUrl]|=target.isFront?1:2;
    }
    if (!job.updateTrackers && QMessageBox::question(this,"Tracker policy",
        "This experiment uses stored tracker placements rather than automatic tracking. Open it using the current GUI tracker policy? To reproduce the stored policy, run the original experiment with the command-line application.",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
    targets_=std::move(next); rays_->setText(QString::number(qulonglong(job.configuration.rays)));
    seed_->setText(QString::number(qulonglong(job.configuration.masterSeed)));
    if (QFileInfo::exists(job.outputDirectory)) suggestOutput(QFileInfo(job.outputDirectory).absolutePath());
    else output_->setText(job.outputDirectory);
    refreshTargets(); tabs_->setCurrentIndex(0); status_->clear();
}
void NativePowerDialog::saveJob()
{
    if (busy_) return;
    SurfacePowerFiles::Job job; QString error;
    if (!makeJob(job,&error)) { failed(error); return; }
    const auto path=QFileDialog::getSaveFileName(this,"Save experiment",{},"Experiment (*.json)");
    if (!path.isEmpty() && !SurfacePowerFiles::writeNewJson(path,SurfacePowerFiles::jobJson(job),&error)) failed(error);
}
void NativePowerDialog::run()
{
    if (busy_) return;
    SurfacePowerFiles::Job job; QString error;
    if (!makeJob(job,&error) || !SurfacePowerFiles::validateNewResultDirectory(job.outputDirectory,&error)) { failed(error); return; }
    emit runRequested(job.configuration,job.outputDirectory);
}
void NativePowerDialog::setBusy(bool busy)
{
    busy_=busy; controls_->setEnabled(!busy); tabs_->setTabEnabled(0,!busy);
    if (busy) status_->setText("Tracing current scene...");
}
void NativePowerDialog::completed(const RayTraceExecutorResult& result,const QString& directory,const QString& error)
{
    setBusy(false); resultDirectory_=directory; open_->setEnabled(!directory.isEmpty());
    model_->setResults(SurfacePowerFiles::integratedSurfacePowerJson(result).value("surfaces").toArray());
    summary_->setText(QString("Last run: %1 | %2 rays | %3 s | Input solar power: %4 W")
        .arg(source_.isEmpty()?QStringLiteral("Untitled"):source_).arg(result.raysTraced).arg(result.elapsedSeconds,0,'g',9).arg(result.inputPowerWatts(),0,'g',12));
    status_->setText(error.isEmpty()?"Analysis complete.":error); tabs_->setCurrentIndex(1);
    if (!directory.isEmpty()) suggestOutput(QFileInfo(directory).absolutePath());
}
void NativePowerDialog::failed(const QString& error) { setBusy(false); status_->setText(error); }
void NativePowerDialog::openFolder() { if (!resultDirectory_.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(resultDirectory_)); }
void NativePowerDialog::copyRows()
{
    const auto text=SurfacePowerPresentation::selectedRowsTsv(*results_->selectionModel());
    if (!text.isEmpty()) QApplication::clipboard()->setText(text);
}
void NativePowerDialog::resetResultView() { filter_->clear(); results_->sortByColumn(0,Qt::AscendingOrder); }

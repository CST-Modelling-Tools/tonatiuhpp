#include "SurfacePowerDialog.h"
#include "SurfacePowerResultsModel.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QScreen>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSet>
#include <QItemSelectionModel>
#include <QSettings>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QUrl>
#include <QUuid>

#include "core/GuiTraceSessionExecution.h"
#include "main/MainWindow.h"
#include "kernel/air/AirTransmission.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/trackers/TrackerKit.h"
#include "kernel/run/InstanceNode.h"

namespace
{
constexpr auto resultsParentKey = "analysis/surfacePower/resultsParent";

using SurfacePowerPresentation::displayLocale;
using SurfacePowerPresentation::displayPower;

bool availableParent(const QString& path)
{
    const QFileInfo info(path);
    return QDir::isAbsolutePath(path) && info.isDir() && info.isWritable();
}

QString freshOutputDirectory(const QString& parent)
{
    // Use filesystem/GUI naming entropy, never the scientific random stream.
    // The writer still exclusively creates the directory and rejects collisions.
    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    return QDir(parent).filePath("surface-power-" + stamp + "-" + id);
}

// Opening a saved GUI scene may already have updated tracker transforms.
// Do not advertise standalone replay for such an unarchived live state.
bool containsTrackers(const InstanceNode* node)
{
    if (!node || !node->getNode())
        return false;
    if (node->getNode()->getTypeId().isDerivedFrom(TrackerKit::getClassTypeId()))
        return true;
    for (const InstanceNode* child : node->children())
        if (containsTrackers(child))
            return true;
    return false;
}

struct TraceProgress
{
    QWidget* parent;
    void operator()(const QFuture<void>& future) const
    {
        QProgressDialog dialog(QObject::tr("Tracing selected surfaces..."),
                               QObject::tr("Cancel"), 0, 0, parent);
        dialog.setWindowTitle(QObject::tr("Integrated Surface Power Analysis"));
        dialog.setWindowModality(Qt::ApplicationModal);
        dialog.setMinimumDuration(0);
        // A maximum progress value can precede the future's finished signal.
        // Do not mistake auto-close at that point for user cancellation.
        dialog.setAutoClose(false);
        dialog.setAutoReset(false);
        QFutureWatcher<void> watcher;
        QObject::connect(&watcher, &QFutureWatcher<void>::finished, &dialog, &QDialog::accept);
        QObject::connect(&dialog, &QProgressDialog::canceled, &watcher, &QFutureWatcher<void>::cancel);
        QObject::connect(&watcher, &QFutureWatcher<void>::progressRangeChanged, &dialog, &QProgressDialog::setRange);
        QObject::connect(&watcher, &QFutureWatcher<void>::progressValueChanged, &dialog, &QProgressDialog::setValue);
        watcher.setFuture(future);
        if (!future.isFinished())
            dialog.exec();
        // Closing the progress dialog before completion is cancellation, too.
        if (!future.isFinished())
            watcher.cancel();
    }
};

QTableWidgetItem* textItem(const QString& text)
{
    auto* item = new QTableWidgetItem(text);
    item->setToolTip(text);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    return item;
}

bool fail(QString* error, const QString& message)
{
    if (error)
        *error = message;
    return false;
}
}

SurfacePowerDialog::SurfacePowerDialog(MainWindow* window):
    QDialog(window), m_window(window)
{
    setObjectName("SurfacePowerDialog");
    setWindowModality(Qt::NonModal);
    setWindowTitle(tr("Integrated Surface Power Analysis"));
    setSizeGripEnabled(true);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(6);
    m_sceneLabel = new QLabel(this);
    m_sceneLabel->setObjectName("surfacePowerSceneSource");
    m_sceneLabel->setTextFormat(Qt::PlainText);
    m_sceneLabel->setWordWrap(true);
    m_sceneLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_sceneLabel);
    m_sceneNote = new QLabel(tr("Experiment files do not contain the scene. CLI replay requires a saved scene."), this);
    m_sceneNote->setWordWrap(true);
    layout->addWidget(m_sceneNote);
    auto* form = new QFormLayout;
    m_rays = new QLineEdit(displayLocale().toString(qulonglong(20001)), this);
    m_rays->setObjectName("surfacePowerRays");
    m_seed = new QLineEdit("123456789", this);
    m_seed->setObjectName("surfacePowerSeed");
    m_trackers = new QCheckBox(tr("Update trackers before tracing"), this);
    m_trackers->setObjectName("surfacePowerTrackers");
    auto* parameters = new QHBoxLayout;
    m_rays->setMaximumWidth(160);
    m_seed->setMaximumWidth(160);
    parameters->addWidget(m_rays);
    parameters->addWidget(new QLabel(tr("Seed"), this));
    parameters->addWidget(m_seed);
    parameters->addStretch();
    form->addRow(tr("Rays"), parameters);
    connect(m_rays, &QLineEdit::editingFinished, this, &SurfacePowerDialog::formatRays);
    form->addRow(m_trackers);
    m_output = new QLineEdit(this);
    m_output->setObjectName("surfacePowerResultsParent");
    m_output->setReadOnly(true);
    m_output->setPlaceholderText(tr("Choose an existing folder"));
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
    const QString remembered = settings.value(resultsParentKey).toString();
    if (availableParent(remembered))
        m_output->setText(remembered);
    auto* outputRow = new QHBoxLayout;
    outputRow->addWidget(m_output, 1);
    auto* parentButton = new QPushButton(tr("Browse..."), this);
    parentButton->setObjectName("surfacePowerBrowseParent");
    outputRow->addWidget(parentButton);
    form->addRow(tr("Results location"), outputRow);
    m_output->setToolTip(tr("A new experiment folder is created automatically for each analysis."));
    layout->addLayout(form);

    m_tabs = new QTabWidget(this);
    auto* selection = new QWidget(m_tabs);
    auto* selectionLayout = new QVBoxLayout(selection);
    auto* selectionHint = new QLabel(tr("Select objects or groups in the 3D view or scene tree (Ctrl-click to toggle; Shift-click for a tree range), then add their front or back sides."), selection);
    selectionHint->setWordWrap(true);
    selectionLayout->addWidget(selectionHint);
    auto* addActions = new QHBoxLayout;
    auto* addFront = new QPushButton(tr("Add selected front sides"), selection);
    addFront->setObjectName("surfacePowerAddFront");
    auto* addBack = new QPushButton(tr("Add selected back sides"), selection);
    addBack->setObjectName("surfacePowerAddBack");
    addActions->addWidget(addFront);
    addActions->addWidget(addBack);
    addActions->addStretch();
    selectionLayout->addLayout(addActions);
    connect(addFront, &QPushButton::clicked, this, &SurfacePowerDialog::addSelectedFront);
    connect(addBack, &QPushButton::clicked, this, &SurfacePowerDialog::addSelectedBack);
    m_surfaces = new QTableWidget(0, 2, selection);
    m_surfaces->setObjectName("surfacePowerSurfaces");
    m_surfaces->setHorizontalHeaderLabels({tr("Surface URL"), tr("Side")});
    m_surfaces->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_surfaces->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_surfaces->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_surfaces->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_surfaces->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_surfaces->setWordWrap(false);
    m_surfaces->setTextElideMode(Qt::ElideMiddle);
    selectionLayout->addWidget(m_surfaces, 1);
    m_selectionCount = new QLabel(selection);
    m_selectionCount->setObjectName("surfacePowerSelectionCount");
    auto* selectionActions = new QHBoxLayout;
    auto* remove = new QPushButton(tr("Remove selected"), selection);
    remove->setObjectName("surfacePowerRemoveSelected");
    auto* removeAll = new QPushButton(tr("Remove all"), selection);
    removeAll->setObjectName("surfacePowerRemoveAll");
    selectionActions->addWidget(remove);
    selectionActions->addWidget(removeAll);
    selectionActions->addStretch();
    selectionActions->addWidget(m_selectionCount);
    selectionLayout->addLayout(selectionActions);
    connect(remove, &QPushButton::clicked, this, &SurfacePowerDialog::removeSelected);
    connect(removeAll, &QPushButton::clicked, this, &SurfacePowerDialog::removeAll);
    m_tabs->addTab(selection, tr("Selected surfaces"));
    updateSelectionCount();

    auto* results = new QWidget(m_tabs);
    auto* resultLayout = new QVBoxLayout(results);
    m_resultSummary = new QLabel(tr("No completed run."), results);
    m_resultSummary->setObjectName("surfacePowerResultSummary");
    m_resultSummary->setTextFormat(Qt::PlainText);
    m_resultSummary->setWordWrap(true);
    m_resultSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    resultLayout->addWidget(m_resultSummary);
    auto* filterRow = new QHBoxLayout;
    m_resultFilter = new QLineEdit(results);
    m_resultFilter->setObjectName("surfacePowerResultFilter");
    m_resultFilter->setPlaceholderText(tr("Filter by surface URL or side"));
    m_resultFilter->setAccessibleName(tr("Filter results by surface URL or side"));
    m_resultFilter->setClearButtonEnabled(true);
    m_resultCount = new QLabel(results);
    m_resultCount->setObjectName("surfacePowerResultCount");
    filterRow->addWidget(m_resultFilter, 1);
    filterRow->addWidget(m_resultCount);
    resultLayout->addLayout(filterRow);

    m_results = new QTableView(results);
    m_results->setObjectName("surfacePowerResults");
    m_resultModel = new SurfacePowerResultsModel(m_results);
    m_resultProxy = new SurfacePowerResultsProxy(m_results);
    m_resultProxy->setSourceModel(m_resultModel);
    m_results->setModel(m_resultProxy);
    m_results->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    m_results->setSortingEnabled(true);
    connect(m_resultFilter, &QLineEdit::textChanged, this, &SurfacePowerDialog::updateResultFilter);
    updateResultFilter();
    m_results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_results->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_results->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_results->setWordWrap(false);
    m_results->setTextElideMode(Qt::ElideMiddle);
    // Keep a useful URL column even at compact dialog widths. Full URLs
    // remain in the tooltips, and the table can scroll horizontally.
    m_results->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_results->setColumnWidth(0, 210);
    for (int col = 1; col < 6; ++col)
        m_results->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    resultLayout->addWidget(m_results, 1);
    auto* editSelection = new QPushButton(tr("Edit selection"), results);
    editSelection->setObjectName("surfacePowerEditSelection");
    auto* resultActions = new QHBoxLayout;
    resultActions->addWidget(editSelection);
    m_openResults = new QPushButton(tr("Open results folder"), results);
    m_openResults->setObjectName("surfacePowerOpenResults");
    m_openResults->setEnabled(false);
    resultActions->addWidget(m_openResults);
    m_copyResults = new QPushButton(tr("Copy selected rows"), results);
    m_copyResults->setObjectName("surfacePowerCopyResults");
    m_copyResults->setToolTip(tr("Copy selected result rows and column headings as tab-separated text at full precision."));
    resultActions->addWidget(m_copyResults);
    auto* resetView = new QPushButton(tr("Reset view"), results);
    resetView->setObjectName("surfacePowerResetResults");
    resetView->setToolTip(tr("Clear the filter and restore the original result order."));
    resultActions->addWidget(resetView);
    connect(m_copyResults, &QPushButton::clicked, this, &SurfacePowerDialog::copySelectedResults);
    connect(resetView, &QPushButton::clicked, this, &SurfacePowerDialog::resetResultView);
    connect(m_results->selectionModel(), &QItemSelectionModel::selectionChanged,
        this, &SurfacePowerDialog::updateCopyAvailability);
    connect(m_resultProxy, &QAbstractItemModel::modelReset,
        this, &SurfacePowerDialog::updateCopyAvailability);
    updateCopyAvailability();
    resultActions->addStretch();
    resultLayout->addLayout(resultActions);
    connect(editSelection, &QPushButton::clicked, this, &SurfacePowerDialog::editSelection);
    connect(m_openResults, &QPushButton::clicked, this, &SurfacePowerDialog::openResultsFolder);
    m_tabs->addTab(results, tr("Last result"));
    layout->addWidget(m_tabs, 1);

    auto* jobRow = new QHBoxLayout;
    auto* load = new QPushButton(tr("Open experiment..."), this);
    load->setObjectName("surfacePowerLoadJob");
    auto* save = new QPushButton(tr("Save experiment as..."), this);
    save->setObjectName("surfacePowerSaveJob");
    jobRow->addWidget(load);
    jobRow->addWidget(save);
    jobRow->addStretch();
    m_status = new QLabel(this);
    m_status->setObjectName("surfacePowerStatus");
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_status);
    auto* run = new QPushButton(tr("Run analysis"), this);
    run->setObjectName("surfacePowerRun");
    auto* close = new QPushButton(tr("Close"), this);
    close->setObjectName("surfacePowerClose");
    jobRow->addWidget(run);
    jobRow->addWidget(close);
    layout->addLayout(jobRow);
    connect(parentButton, &QPushButton::clicked, this, &SurfacePowerDialog::chooseOutputParent);
    connect(load, &QPushButton::clicked, this, &SurfacePowerDialog::loadJob);
    connect(save, &QPushButton::clicked, this, &SurfacePowerDialog::saveJob);
    connect(run, &QPushButton::clicked, this, &SurfacePowerDialog::runAnalysis);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);

}

QSize SurfacePowerDialog::sizeHint() const
{
    // Let Qt choose the native window's initial geometry using this compact
    // preferred size. Do not resize a visible dialog in a queued callback:
    // on Windows that could leave stale pixels from the first layout.
    // The main window updates scene information before showing the dialog.
    QSize initial(720, 500);
    if (QScreen* display = m_window->screen()) {
        const QSize work = display->availableGeometry().size();
        if (work.isValid())
            initial = initial.boundedTo(QSize(work.width() * 3 / 4, work.height() * 4 / 5));
    }
    return initial.expandedTo(QDialog::minimumSizeHint()).expandedTo(minimumSize());
}

void SurfacePowerDialog::formatRays()
{
    bool ok = false;
    const qulonglong rays = displayLocale().toULongLong(m_rays->text().trimmed(), &ok);
    if (ok)
        m_rays->setText(displayLocale().toString(rays));
}

void SurfacePowerDialog::refreshSceneInformation()
{
    const auto context = m_window->surfacePowerSceneContext();
    m_sceneFile = context.sceneFile.isEmpty() ? QString() : QFileInfo(context.sceneFile).absoluteFilePath();
    m_inMemoryScene = context.modified || !QFileInfo(m_sceneFile).isFile() || containsTrackers(context.layoutRoot);
    m_sceneLabel->setText(m_inMemoryScene
        ? (m_sceneFile.isEmpty()
            ? tr("Current scene in memory (unsaved). No scene file is required.")
            : tr("Current scene in memory (unarchived state). Source: %1").arg(m_sceneFile))
        : tr("Current scene in memory. Saved-file reference: %1").arg(m_sceneFile));
    m_sceneNote->setVisible(m_inMemoryScene);
}

void SurfacePowerDialog::setSelectedSurfaces(const std::vector<SurfacePowerTarget>& selected)
{
    m_selectedSides.clear();
    m_surfaces->setRowCount(0);
    m_surfaces->setRowCount(static_cast<int>(selected.size()));
    int row = 0;
    for (const auto& target : selected) {
        m_selectedSides[target.surfaceUrl] |= target.isFront ? 1 : 2;
        m_surfaces->setItem(row, 0, textItem(target.surfaceUrl));
        m_surfaces->setItem(row++, 1, textItem(target.isFront ? "front" : "back"));
    }
    updateSelectionCount();
}

void SurfacePowerDialog::addSelectedFront()
{
    addSelectedSides(true);
}

void SurfacePowerDialog::addSelectedBack()
{
    addSelectedSides(false);
}

void SurfacePowerDialog::addSelectedSides(bool front)
{
    if (m_busy)
        return;
    refreshSceneInformation();
    const auto context = m_window->surfacePowerSceneContext();
    const auto roots = m_window->surfacePowerSelection();
    if (roots.isEmpty() || !context.layoutRoot) {
        m_status->setText(tr("Select an object or group in the 3D view or symbolic scene tree first."));
        return;
    }
    // Resolve only the chosen subtrees; validate against the current full
    // catalog once so shared/ambiguous URLs never silently select an occurrence.
    const auto catalog = SurfacePowerFiles::catalog(context.layoutRoot);
    QSet<QString> urls;
    for (const InstanceNode* root : roots) {
        const auto subtree = SurfacePowerFiles::catalog(root);
        for (auto it = subtree.cbegin(); it != subtree.cend(); ++it)
            urls.insert(it.key());
    }
    QStringList ordered = urls.values();
    ordered.sort();
    QStringList added;
    const int bit = front ? 1 : 2;
    for (const QString& url : ordered) {
        if (url.isEmpty() || catalog.value(url) != 1) {
            // Reject the whole action rather than silently omit ambiguous
            // descendants from a selected optical group.
            m_status->setText(tr("Cannot add selection: missing or ambiguous surface URL %1").arg(url));
            return;
        }
        if (!(m_selectedSides.value(url) & bit))
            added.append(url);
    }
    if (ordered.isEmpty()) {
        m_status->setText(tr("The selected objects contain no optical surfaces."));
        return;
    }
    int row = m_surfaces->rowCount();
    m_surfaces->setRowCount(row + static_cast<int>(added.size()));
    for (const QString& url : added) {
        m_selectedSides[url] |= bit;
        m_surfaces->setItem(row, 0, textItem(url));
        m_surfaces->setItem(row++, 1, textItem(front ? "front" : "back"));
    }
    updateSelectionCount();
    m_status->setText(tr("Added %1 %2 sides; %3 already included.")
        .arg(displayLocale().toString(qulonglong(added.size())))
        .arg(front ? tr("front") : tr("back"))
        .arg(displayLocale().toString(qulonglong(ordered.size() - added.size()))));
}

void SurfacePowerDialog::updateSelectionCount()
{
    m_selectionCount->setText(tr("%1 oriented surfaces included.")
        .arg(displayLocale().toString(m_surfaces->rowCount())));
}

void SurfacePowerDialog::removeSelected()
{
    if (m_busy)
        return;
    QSet<int> rows;
    for (const QModelIndex& index : m_surfaces->selectionModel()->selectedRows())
        rows.insert(index.row());
    if (rows.isEmpty())
        return;
    // Rebuild only the experiment list in one pass; avoid repeated row
    // shifting when removing thousands of selected oriented surfaces.
    std::vector<SurfacePowerTarget> retained;
    retained.reserve(m_surfaces->rowCount() - rows.size());
    for (int row = 0; row < m_surfaces->rowCount(); ++row) {
        if (!rows.contains(row))
            retained.emplace_back(m_surfaces->item(row, 0)->text(),
                                  m_surfaces->item(row, 1)->text() == "front");
    }
    setSelectedSurfaces(retained);
}

void SurfacePowerDialog::removeAll()
{
    if (!m_busy)
        setSelectedSurfaces({});
}

void SurfacePowerDialog::editSelection()
{
    m_tabs->setCurrentIndex(0);
    m_status->setText(tr("Edit the selected sides for the next run."));
}

bool SurfacePowerDialog::matchesCatalog(const SurfacePowerFiles::Job& job, QString* error) const
{
    if (!job.inMemoryScene &&
        (m_sceneFile.isEmpty() || QFileInfo(job.sceneFile).canonicalFilePath() != QFileInfo(m_sceneFile).canonicalFilePath() ||
         !QFileInfo(job.sceneFile).isFile()))
        return fail(error, tr("Job refers to another scene. Open that saved scene before loading its job."));
    const auto context = m_window->surfacePowerSceneContext();
    if (!context.scene || !context.layoutRoot)
        return fail(error, tr("Scene has no layout."));
    const auto catalog = SurfacePowerFiles::catalog(context.layoutRoot);
    for (const auto& target : job.configuration.surfacePowerTargets)
        if (catalog.value(target.surfaceUrl) != 1)
            return fail(error, tr("Missing or ambiguous surface URL: %1").arg(target.surfaceUrl));
    return true;
}

bool SurfacePowerDialog::buildJob(SurfacePowerFiles::Job* job, QString* error)
{
    QJsonArray rows;
    for (int row = 0; row < m_surfaces->rowCount(); ++row) {
        rows.append(QJsonObject{{"surface_url", m_surfaces->item(row, 0)->text()},
                                {"side", m_surfaces->item(row, 1)->text()}});
    }
    if (rows.isEmpty())
        return fail(error, tr("Select at least one oriented surface."));
    bool raysOk = false;
    const qulonglong rayCount = displayLocale().toULongLong(m_rays->text().trimmed(), &raysOk);
    if (!raysOk || rayCount == 0)
        return fail(error, tr("Enter a positive integer number of rays."));
    // Convert back to the existing exact, ungrouped job representation.
    m_rays->setText(displayLocale().toString(rayCount));
    if (!availableParent(m_output->text()))
        chooseOutputParent();
    if (!availableParent(m_output->text()))
        return fail(error, tr("Choose an available, writable results location."));
    refreshSceneInformation();
    // Save-as and the next run use the same proposed destination unless an
    // intervening load/location change or another process consumes that name.
    if (m_nextOutputDirectory.isEmpty() ||
        !SurfacePowerFiles::validateNewResultDirectory(m_nextOutputDirectory, nullptr))
        m_nextOutputDirectory = freshOutputDirectory(m_output->text());
    QJsonObject document{{"schema_version", 1}, {"scene_file", m_sceneFile},
        {"rays", QString::number(rayCount)}, {"seed", m_seed->text().trimmed()},
        {"update_trackers", m_trackers->isChecked()}, {"surfaces", rows},
        {"output_dir", m_nextOutputDirectory}};
    // If the original file disappeared while the dialog was open, still
    // analyze the live scene; never require a save just to run.
    if (m_inMemoryScene || !QFileInfo(m_sceneFile).isFile()) {
        document.insert("schema_version", 2);
        document.insert("scene_source", "in_memory");
        document.insert("scene_file", QJsonValue(QJsonValue::Null));
        document.insert("source_scene_file", m_sceneFile.isEmpty()
            ? QJsonValue(QJsonValue::Null) : QJsonValue(m_sceneFile));
        document.insert("cli_replayable", false);
    }
    return SurfacePowerFiles::parseJob(document, QDir::currentPath(), job, error, true)
        && matchesCatalog(*job, error)
        && SurfacePowerFiles::validateNewResultDirectory(job->outputDirectory, error);
}

void SurfacePowerDialog::chooseOutputParent()
{
    QScopedValueRollback<bool> busy(m_busy, true);
    const QString initial = availableParent(m_output->text()) ? m_output->text() : QDir::homePath();
    const QString parent = QFileDialog::getExistingDirectory(this, tr("Choose results location"), initial);
    if (parent.isEmpty())
        return;
    if (!availableParent(parent)) {
        m_status->setText(tr("Choose an available, writable results location."));
        return;
    }
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(parent));
    if (m_output->text() != path)
        m_nextOutputDirectory.clear();
    m_output->setText(path);
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "Tonatiuh", "Cyprus");
    settings.setValue(resultsParentKey, path);
    settings.sync();
    m_status->setText(settings.status() == QSettings::NoError
        ? tr("Results location selected: %1").arg(path)
        : tr("Results location selected, but the preference could not be saved."));
}

void SurfacePowerDialog::loadJob()
{
    if (m_busy)
        return;
    QScopedValueRollback<bool> busy(m_busy, true);
    refreshSceneInformation();
    const QString initial = !m_lastJobPath.isEmpty() ? QFileInfo(m_lastJobPath).absolutePath()
        : (availableParent(m_output->text()) ? m_output->text() : QFileInfo(m_sceneFile).absolutePath());
    const QString path = QFileDialog::getOpenFileName(this, tr("Open experiment"), initial, tr("JSON experiments (*.json)"));
    if (path.isEmpty())
        return;
    SurfacePowerFiles::Job job;
    QString error;
    if (!SurfacePowerFiles::readJob(path, &job, &error, true) || !matchesCatalog(job, &error)) {
        m_status->setText(error);
        return;
    }
    m_lastJobPath = path;
    m_nextOutputDirectory.clear();
    m_rays->setText(displayLocale().toString(qulonglong(job.configuration.rays)));
    m_seed->setText(QString::number(static_cast<qulonglong>(job.configuration.masterSeed)));
    m_trackers->setChecked(job.updateTrackers);
    // Keep the user's selected results location, never redirect a GUI run to
    // the archived job's output directory (it may already contain results).
    setSelectedSurfaces(job.configuration.surfacePowerTargets);
    m_tabs->setCurrentIndex(0);
    m_status->setText(job.inMemoryScene || m_inMemoryScene
        ? tr("Parameters restored for the current live scene; the original scene is not embedded in the experiment.")
        : tr("Experiment opened. A new results folder will be created on the next run."));
}

void SurfacePowerDialog::saveJob()
{
    if (m_busy)
        return;
    QScopedValueRollback<bool> busy(m_busy, true);
    SurfacePowerFiles::Job job;
    QString error;
    if (!buildJob(&job, &error)) {
        m_status->setText(error);
        return;
    }
    const QString initial = !m_lastJobPath.isEmpty() ? QFileInfo(m_lastJobPath).absolutePath()
        : m_output->text();
    QString path = QFileDialog::getSaveFileName(this, tr("Save experiment as"),
        QDir(initial).filePath("experiment.json"), tr("JSON experiments (*.json)"),
        nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty())
        return;
    if (QFileInfo(path).suffix().isEmpty())
        path += ".json";
    if (!SurfacePowerFiles::writeNewJson(path, SurfacePowerFiles::jobJson(job), &error)) {
        m_status->setText(error);
        return;
    }
    m_lastJobPath = path;
    m_status->setText(tr("Experiment saved: %1").arg(path));
}

void SurfacePowerDialog::runAnalysis()
{
    if (m_busy)
        return;
    QScopedValueRollback<bool> busy(m_busy, true);
    SurfacePowerFiles::Job job;
    QString error;
    if (!buildJob(&job, &error)) {
        m_status->setText(error);
        return;
    }
    // Each run consumes the proposed name, even if preparation or tracing fails.
    m_nextOutputDirectory.clear();
    m_status->setText(tr("Preparing current scene in memory..."));
    // Obtain fresh pointers only now. Preparation and worker joining are
    // synchronous on the GUI thread; the progress dialog is application-modal
    // so the otherwise modeless configuration window and all scene editors
    // are blocked during execution. MainWindow also rejects scene replacement
    // and close while this operation is busy.
    const auto context = m_window->surfacePowerSceneContext();
    if (!context.scene || !context.layoutRoot) {
        m_status->setText(tr("Scene has no layout."));
        return;
    }
    if (job.updateTrackers) {
        context.scene->updateParents();
        context.scene->updateTrackers();
    }
    InstanceNode sunInstance(nullptr);
    SimulationSession session;
    GuiTracePreparationInput input;
    input.scene = context.scene;
    input.layoutRoot = context.layoutRoot;
    input.sunInstance = &sunInstance;
    input.configuration = job.configuration;
    input.tracingAir = TracePreparation::effectiveTracingAir(static_cast<AirTransmission*>(
        context.scene->getPart("world.air.transmission", false)));
    if (!session.prepareGui(input, &error)) {
        m_status->setText(error);
        return;
    }
    const auto execution = GuiTraceSessionExecution::runPrepared(session, TraceProgress{this});
    if (!execution.completed || session.state() != SimulationSession::State::Completed) {
        m_status->setText(execution.error.isEmpty() ? tr("Trace did not complete.") : execution.error);
        return;
    }
    const auto& result = session.result();
    if (!SurfacePowerFiles::saveSurfacePowerResults(job.outputDirectory, job.sceneFile,
        static_cast<ulong>(job.configuration.masterSeed), job.updateTrackers, false, result, &error,
        true, job.inMemoryScene, job.sourceSceneFile)) {
        m_status->setText(error);
        return;
    }
    showResults(job, result);
    m_status->setText(tr("Results saved: %1").arg(QFileInfo(job.outputDirectory).fileName()));
}

void SurfacePowerDialog::showResults(const SurfacePowerFiles::Job& job, const RayTraceExecutorResult& result)
{
    const auto json = SurfacePowerFiles::integratedSurfacePowerJson(result);
    // A successful new result starts in original result order with every row visible.
    // The filter and sorting are purely presentation state.
    resetResultView();
    m_resultModel->setResults(json.value("surfaces").toArray());
    updateResultFilter();
    m_resultSummary->setText(tr("Input power: %1 W; power per ray: %2 W")
        .arg(displayPower(result.inputPowerWatts()))
        .arg(displayPower(result.powerPerRay, 4)));
    m_resultSummary->setToolTip(tr("Input power: %1 W; power per ray: %2 W\n%3")
        .arg(result.inputPowerWatts(), 0, 'g', 17)
        .arg(result.powerPerRay, 0, 'g', 17).arg(job.outputDirectory));
    m_openResults->setToolTip(job.outputDirectory);
    m_lastResultDirectory = job.outputDirectory;
    m_openResults->setEnabled(true);
    m_tabs->setCurrentIndex(1);
}

void SurfacePowerDialog::updateResultFilter()
{
    m_resultProxy->setFilterFixedString(m_resultFilter->text().trimmed());
    m_resultCount->setText(tr("%1 of %2 sides")
        .arg(displayLocale().toString(m_resultProxy->rowCount()))
        .arg(displayLocale().toString(m_resultModel->rowCount())));
    updateCopyAvailability();
}

void SurfacePowerDialog::resetResultView()
{
    m_results->clearSelection();
    m_resultFilter->clear();
    m_results->sortByColumn(-1, Qt::AscendingOrder);
    updateCopyAvailability();
}

void SurfacePowerDialog::updateCopyAvailability()
{
    if (m_copyResults)
        m_copyResults->setEnabled(m_results->selectionModel()->hasSelection());
}

void SurfacePowerDialog::copySelectedResults()
{
    const QString text = SurfacePowerPresentation::selectedRowsTsv(*m_results->selectionModel());
    if (!text.isEmpty())
        QApplication::clipboard()->setText(text);
}

void SurfacePowerDialog::openResultsFolder()
{
    if (!QFileInfo(m_lastResultDirectory).isDir() ||
        !QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastResultDirectory)))
        m_status->setText(tr("Cannot open results folder: %1").arg(m_lastResultDirectory));
}

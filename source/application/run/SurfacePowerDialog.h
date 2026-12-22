#pragma once

#include <QDialog>
#include <QMap>
#include <QString>

#include "core/SurfacePowerFiles.h"

class MainWindow;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTableView;
class SurfacePowerResultsModel;
class SurfacePowerResultsProxy;
class QTabWidget;

class SurfacePowerDialog final : public QDialog
{
public:
    explicit SurfacePowerDialog(MainWindow* window);
    void refreshSceneInformation();
    bool isBusy() const { return m_busy; }
    QSize sizeHint() const override;

private:
    void setSelectedSurfaces(const std::vector<SurfacePowerTarget>& selected);
    void addSelectedFront();
    void addSelectedBack();
    void addSelectedSides(bool front);
    void removeSelected();
    void removeAll();
    bool matchesCatalog(const SurfacePowerFiles::Job& job, QString* error) const;
    bool buildJob(SurfacePowerFiles::Job* job, QString* error);
    void chooseOutputParent();
    void loadJob();
    void saveJob();
    void updateSelectionCount();
    void formatRays();
    void editSelection();
    void runAnalysis();
    void showResults(const SurfacePowerFiles::Job& job, const RayTraceExecutorResult& result);
    void openResultsFolder();
    void updateResultFilter();
    void resetResultView();
    void updateCopyAvailability();
    void copySelectedResults();

    // Only the owning window survives across user events. Current scene and
    // tree pointers are obtained immediately before a synchronous operation.
    MainWindow* m_window;
    bool m_busy = false;
    QString m_sceneFile;
    bool m_inMemoryScene = true;
    QLabel* m_sceneLabel;
    QLabel* m_sceneNote;
    QMap<QString, int> m_selectedSides;
    QLineEdit* m_rays;
    QLineEdit* m_seed;
    QCheckBox* m_trackers;
    QTableWidget* m_surfaces;
    QLabel* m_selectionCount;
    QLineEdit* m_output;
    QString m_nextOutputDirectory;
    QString m_lastResultDirectory;
    QString m_lastJobPath;
    QPushButton* m_openResults;
    QPushButton* m_copyResults = nullptr;
    QTabWidget* m_tabs;
    QTableView* m_results;
    SurfacePowerResultsModel* m_resultModel;
    SurfacePowerResultsProxy* m_resultProxy;
    QLineEdit* m_resultFilter;
    QLabel* m_resultCount;
    QLabel* m_resultSummary;
    QLabel* m_status;
};

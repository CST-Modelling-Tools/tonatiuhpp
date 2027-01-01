#pragma once
#include <QDialog>
#include <QMap>
#include "core/SurfacePowerFiles.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTableView;
class QTabWidget;
class SurfacePowerResultsModel;
class SurfacePowerResultsProxy;

// A modeless experiment composer, with explicit oriented occurrence targets.
// The main window owns the trace session and resolves the current revision.
class NativePowerDialog final : public QDialog {
    Q_OBJECT
public:
    explicit NativePowerDialog(QWidget* parent);
    void setContext(const QString& source,bool inMemory,const QMap<QString,int>& catalog,bool reset);
    void appendSelected(const QStringList& paths,bool front);
    void setBusy(bool busy);
    void completed(const RayTraceExecutorResult& result,const QString& directory,const QString& error);
    void failed(const QString& error);
signals:
    void addSelectedRequested(bool front);
    void runRequested(const SimulationConfig& configuration,const QString& output);
private:
    void addFront();
    void addBack();
    void removeSelected();
    void clearTargets();
    void browse();
    void loadJob();
    void saveJob();
    void run();
    void openFolder();
    void copyRows();
    void resetResultView();
    void refreshTargets();
    bool makeJob(SurfacePowerFiles::Job& job,QString* error) const;
    void suggestOutput(const QString& parent);
    QString source_,resultDirectory_;
    bool inMemory_=true,busy_=false;
    QMap<QString,int> catalog_,targets_;
    QLabel *scene_=nullptr,*summary_=nullptr,*status_=nullptr;
    QLineEdit *rays_=nullptr,*seed_=nullptr,*output_=nullptr,*filter_=nullptr;
    QTableWidget* surfaces_=nullptr;
    QTableView* results_=nullptr;
    QTabWidget* tabs_=nullptr;
    QWidget* controls_=nullptr;
    QPushButton* open_=nullptr;
    SurfacePowerResultsModel* model_=nullptr;
    SurfacePowerResultsProxy* proxy_=nullptr;
};

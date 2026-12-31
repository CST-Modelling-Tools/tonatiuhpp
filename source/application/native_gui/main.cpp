#include "NativePresentation.h"
#include "BridgeCamera.h"
#include "embedded/Navigation.h"
#include <QLineEdit>
#include "core/NativeScientificSession.h"
#include <QApplication>
#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLibrary>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPlatformSurfaceEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QTreeWidget>
#include <QVariant>
#include <QWindow>

namespace {
using namespace visualization;
class NativeWindow;
class ViewportWindow final : public QWindow
{
public:
    explicit ViewportWindow(NativeWindow* owner): owner_(owner) {}
    void detach() { owner_=nullptr; }
protected:
    bool event(QEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
private:
    NativeWindow* owner_;
    QPointF start_,last_;
    bool dragging_=false;
};
class NativeWindow final : public QMainWindow
{
public:
    NativeWindow()
    {
        resize(1280,800);
        auto* splitter=new QSplitter(this);
        window_=new ViewportWindow(this);
        splitter->addWidget(QWidget::createWindowContainer(window_,splitter));
        auto* inspector=new QSplitter(Qt::Vertical,splitter);
        tree_=new QTreeWidget(inspector);
        tree_->setHeaderLabel("Scene occurrences");
        body_=new QPlainTextEdit(inspector);
        body_->setReadOnly(true);
        inspector->addWidget(tree_); inspector->addWidget(body_);
        splitter->addWidget(inspector); splitter->setStretchFactor(0,5); splitter->setStretchFactor(1,2);
        setCentralWidget(splitter);
        auto* file=menuBar()->addMenu("&File");
        file->addAction("&New",this,&NativeWindow::newProject);
        file->addAction("&Open...",this,&NativeWindow::open);
        file->addAction("&Save",this,&NativeWindow::save);
        file->addAction("Save &As...",this,&NativeWindow::saveAs);
        auto* edit=menuBar()->addMenu("&Edit");
        edit->addAction("Edit node body...",this,&NativeWindow::editBody);
        edit->addAction("Edit translation...",this,&NativeWindow::translate);
        edit->addAction("Insert group...",this,&NativeWindow::insertGroup);
        edit->addAction("Insert planar surface...",this,&NativeWindow::insertSurface);
        edit->addAction("Copy node",this,&NativeWindow::copyNode);
        edit->addAction("Paste node...",this,&NativeWindow::pasteNode);
        edit->addAction("Delete node",this,&NativeWindow::deleteNode);
        edit->addAction("Undo last edit",this,&NativeWindow::undo);
        auto* view=menuBar()->addMenu("&View");
        view->addAction("Fit all",this,&NativeWindow::fit);
        view->addAction("Saved camera",this,&NativeWindow::savedCamera);
        view->addAction("Store current camera",this,&NativeWindow::storeCamera);
        view->addAction("Retry renderer",this,&NativeWindow::retryRenderer);
        skyAction_=view->addAction("Daylight sky",this,&NativeWindow::atmosphere);
        skyAction_->setCheckable(true); skyAction_->setChecked(true);
        hazeAction_=view->addAction("Illustrative haze",this,&NativeWindow::atmosphere);
        hazeAction_->setCheckable(true);
        auto* run=menuBar()->addMenu("&Run");
        run->addAction("Trace saved placements...",this,&NativeWindow::trace);
        run->addAction("Trace and export photons...",this,&NativeWindow::traceWithExport);
        run->addAction("Cancel trace",this,&NativeWindow::cancel);
        connect(tree_,&QTreeWidget::itemSelectionChanged,this,&NativeWindow::selection);
        connect(&timer_,&QTimer::timeout,this,&NativeWindow::tick);
        timer_.start(16);
        newProject();
    }
    ~NativeWindow() override
    {
        timer_.stop();
        if (trace_.isRunning()) { trace_.cancel(); QString error; trace_.waitForFinished(&error); }
        release();
        window_->detach();
    }
    void release() {
        if (session_) { api_->destroy(session_); session_=nullptr; }
        displayed_=false;
    }
    void openPath(const QString& path)
    {
        if (!canDiscard()) return;
        auto candidate=std::make_unique<NativeProjectEditor>();
        QString error;
        if (!candidate->load(path,&error)) { warn(error); return; }
        publish(std::move(candidate),false,true);
    }
    void drag(double dx,double dy)
    {
        if (!view_) return;
        try {
            saved_=embedded_filament::dragCamera(saved_,view_->center(),viewport(),dx,dy,
                embedded_filament::DragMode::Orbit);
            displayed_=false;
        } catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what())); }
    }
    void zoom(double steps) {
        if (!view_) return;
        try {
            saved_=embedded_filament::zoomCamera(saved_,view_->center(),steps);
            displayed_=false;
        } catch (const std::exception& e) { statusBar()->showMessage(QString::fromUtf8(e.what())); }
    }
    void pick(QPointF p)
    {
        if (!view_ || !displayed_ || displayedWidth_!=window_->width() || displayedHeight_!=window_->height()) return;
        const Viewport viewport{uint32_t(window_->width()),uint32_t(window_->height())};
        if (!viewport.width || !viewport.height) return;
        try {
            const auto ray=cameraPickRay(camera_,viewport,p.x(),p.y());
            const auto id=view_->pick(ray);
            if (id && *id<items_.size()) tree_->setCurrentItem(items_[*id]);
            else tree_->clearSelection();
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); }
    }
protected:
    void closeEvent(QCloseEvent* e) override { if (canDiscard()) e->accept(); else e->ignore(); }
private:
    void warn(const QString& error) { QMessageBox::warning(this,"Tonatiuh++ native GUI",error); }
    bool canDiscard() {
        if (trace_.isRunning()) { warn("Cancel or finish the scientific trace first."); return false; }
        if (!dirty_) return true;
        const auto choice=QMessageBox::question(this,"Unsaved project","Save changes?",
            QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
        if (choice==QMessageBox::Cancel) return false;
        if (choice==QMessageBox::Save) save();
        return choice==QMessageBox::Discard || !dirty_;
    }
    void newProject() {
        if (!canDiscard()) return;
        auto candidate=std::make_unique<NativeProjectEditor>();
        QString error;
        if (!candidate->loadBytes("#Inventor V2.1 ascii\nTSceneKit { version \"2020\" group DEF Node TSeparatorKit { group Group {} } }\n",&error))
            { warn(error); return; }
        publish(std::move(candidate),false,true);
    }
    void open() {
        const auto path=QFileDialog::getOpenFileName(this,"Open project",{},"Tonatiuh++ (*.tnhpp)");
        if (!path.isEmpty()) openPath(path);
    }
    void save() { if (editor_ && !trace_.isRunning()) { if (editor_->sourcePath().isEmpty()) saveAs(); else saveTo(editor_->sourcePath()); } }
    void saveAs() {
        if (!editor_ || trace_.isRunning()) return;
        const auto path=QFileDialog::getSaveFileName(this,"Save project",editor_->sourcePath(),"Tonatiuh++ (*.tnhpp)");
        if (!path.isEmpty()) saveTo(path);
    }
    void saveTo(const QString& path) {
        QString error;
        if (!editor_->save(path,&error)) { warn(error); return; }
        dirty_=false; previous_.reset(); title();
    }
    void title() {
        const auto name=editor_ && !editor_->sourcePath().isEmpty()?QFileInfo(editor_->sourcePath()).fileName():QStringLiteral("Untitled");
        setWindowTitle(name+(dirty_?"*":"")+" - Tonatiuh++ | Native scientific GUI");
    }
    void addTree(std::size_t i,QTreeWidgetItem* parent) {
        const auto& n=editor_->scientific()->layout().node(i);
        auto* item=parent?new QTreeWidgetItem(parent):new QTreeWidgetItem(tree_);
        items_[i]=item;
        item->setText(0,n.path.section('/',-1));
        item->setToolTip(0,n.path);
        item->setData(0,Qt::UserRole,QVariant::fromValue(qulonglong(i)));
        for (auto child:n.children) addTree(child,item);
    }
    bool publish(std::unique_ptr<NativeProjectEditor> candidate,bool dirty,bool resetCamera) {
        try {
            auto next=std::make_unique<NativePresentation>(makeNativePresentation(*candidate));
            const auto bounds=next->snapshot.editorBounds();
            auto view=std::make_unique<SnapshotView>(next->snapshot.scene,next->snapshot.authoredCount,&bounds);
            if (session_) {
                char error[1024]{};
                if (!api_->replace_scene(session_,next->bytes.constData(),uint64_t(next->bytes.size()),error,sizeof(error))) {
                    release(); throw std::runtime_error(error[0]?error:"Renderer rejected revision.");
                }
            }
            if (dirty) previous_=std::move(editor_); else previous_.reset();
            editor_=std::move(candidate); view_=std::move(view); presentation_=std::move(next);
            dirty_=dirty; displayed_=false; atmosphereDirty_=true;
            tree_->blockSignals(true); tree_->clear(); items_.assign(editor_->scientific()->layout().size(),nullptr);
            addTree(0,nullptr); tree_->expandToDepth(1); tree_->blockSignals(false);
            selection(); title();
            if (resetCamera) { saved_={{0,-10,10},45,-35,true,30,1000}; fit(); if (presentation_->snapshot.world.camera) savedCamera(); }
            return true;
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); return false; }
    }
    std::optional<std::size_t> selected() const {
        const auto selected=tree_->selectedItems();
        if (selected.isEmpty()) return {};
        return std::size_t(selected.first()->data(0,Qt::UserRole).toULongLong());
    }
    void selectedSurfaces(std::size_t i,std::vector<uint64_t>& ids) {
        const auto& n=editor_->scientific()->layout().node(i);
        if (n.kind==ScientificLayout::Kind::Surface) ids.push_back(i);
        for (auto child:n.children) selectedSurfaces(child,ids);
    }
    QByteArray selectedBody(std::size_t i) const {
        const auto& info=presentation_->metadata.occurrences.at(i);
        return editor_->project().bytes().mid(info.begin,info.end-info.begin);
    }
    void selection() {
        if (!editor_) return;
        ids_.clear(); body_->clear();
        if (auto i=selected()) {
            selectedSurfaces(*i,ids_);
            const auto& meta=presentation_->metadata.occurrences.at(*i);
            if (meta.end-meta.begin<=256000) body_->setPlainText(QString::fromUtf8(selectedBody(*i)));
            else body_->setPlainText("Large subtree: edit a smaller occurrence.");
        }
        selectionDirty_=true;
    }
    void editBody() {
        const auto i=selected();
        if (!i || !editor_ || trace_.isRunning()) return;
        const auto& meta=presentation_->metadata.occurrences.at(*i);
        if (meta.end-meta.begin>256000) { warn("Select a smaller subtree."); return; }
        bool ok=false;
        const auto value=QInputDialog::getMultiLineText(this,"Edit authored node body","Complete brace-delimited body:",QString::fromUtf8(selectedBody(*i)),&ok);
        if (!ok) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->replaceNodeBody(editor_->scientific()->layout().node(*i).path,value.toUtf8(),&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
    }
    void translate() {
        const auto i=selected();
        if (!i || !editor_ || trace_.isRunning()) return;
        const auto& n=editor_->scientific()->layout().node(*i);
        if (n.kind!=ScientificLayout::Kind::Group) { warn("Select a transform group."); return; }
        const auto p=n.localTransform.value_or(Transform::Identity).transformPoint({0,0,0});
        bool ok=false;
        const auto value=QInputDialog::getText(this,"Translation","Local X Y Z (metres)",QLineEdit::Normal,
            QString("%1 %2 %3").arg(p.x,0,'g',17).arg(p.y,0,'g',17).arg(p.z,0,'g',17),&ok);
        if (!ok) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->setTransformField(n.path,"translation",value,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
    }
    void insertChild(const QByteArray& type,const QByteArray& body) {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected().value_or(0);
        const auto& parent=editor_->scientific()->layout().node(i);
        if (parent.kind!=ScientificLayout::Kind::Group) { warn("Select a parent group."); return; }
        bool ok=false;
        const auto name=QInputDialog::getText(this,"Insert node","Unique child name",QLineEdit::Normal,
            type=="TSeparatorKit"?"Group":"Shape",&ok);
        if (!ok) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->appendChild(parent.path,name,type,body,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
    }
    void insertGroup() { insertChild("TSeparatorKit","{ group Group {} }"); }
    void insertSurface() {
        insertChild("TShapeKit","{ shapeRT ShapePlanar {} profileRT ProfileBox { uSize 1 vSize 1 } materialRT MaterialAbsorber {} }");
    }
    void copyNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        QString error;
        QByteArray type,body;
        if (!editor_->copyNode(editor_->scientific()->layout().node(*i).path,type,body,&error)) { warn(error); return; }
        copiedType_=std::move(type); copiedBody_=std::move(body);
    }
    void pasteNode() {
        if (copiedType_.isEmpty()) { warn("Copy a node first."); return; }
        insertChild(copiedType_,copiedBody_);
    }
    void deleteNode() {
        if (!editor_ || trace_.isRunning()) return;
        const auto i=selected();
        if (!i || *i==0) return;
        if (QMessageBox::question(this,"Delete node","Delete the selected occurrence and its children?")!=QMessageBox::Yes) return;
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->removeNode(editor_->scientific()->layout().node(*i).path,&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
    }
    void storeCamera() {
        if (!editor_ || trace_.isRunning() || !view_) return;
        const auto body=QStringLiteral("{ position %1 %2 %3 rotation %4 %5 perspective %6 angle %7 orthographicHeight %8 }")
            .arg(saved_.position.x,0,'g',17).arg(saved_.position.y,0,'g',17).arg(saved_.position.z,0,'g',17)
            .arg(saved_.azimuth,0,'g',17).arg(saved_.elevation,0,'g',17)
            .arg(saved_.perspective?"TRUE":"FALSE").arg(saved_.angle,0,'g',17).arg(saved_.orthographicHeight,0,'g',17);
        auto candidate=editor_->clone();
        QString error;
        if (!candidate->setWorldCamera(body.toUtf8(),&error)) { warn(error); return; }
        publish(std::move(candidate),true,false);
    }
    void undo() { if (previous_ && !trace_.isRunning()) publish(previous_->clone(),true,false); }
    Viewport viewport() const {
        return {uint32_t(std::max(1,window_->width())),uint32_t(std::max(1,window_->height()))};
    }
    void fit() {
        if (!view_) return;
        try {
            saved_=embedded_filament::fitCamera(saved_,view_->bounds(),viewport());
            displayed_=false;
        } catch (const std::exception& e) { warn(QString::fromUtf8(e.what())); }
    }
    void savedCamera() {
        if (!view_ || !presentation_->snapshot.world.camera) return;
        saved_=*presentation_->snapshot.world.camera;
        displayed_=false;
    }
    QString bridgePath() const {
        const auto path=qEnvironmentVariable("TONATIUHPP_FILAMENT_BRIDGE");
        if (!path.isEmpty()) return path;
#if defined(Q_OS_WIN)
        const QString name="tonatiuhpp-filament-bridge.dll";
#elif defined(Q_OS_MACOS)
        const QString name="libtonatiuhpp-filament-bridge.dylib";
#else
        const QString name="libtonatiuhpp-filament-bridge.so";
#endif
        return QDir(QCoreApplication::applicationDirPath()).filePath("filament/"+name);
    }
    void initialize() {
        const auto platform=QGuiApplication::platformName();
        if (platform!="windows" && platform!="cocoa" && platform!="xcb") throw std::runtime_error("Native Filament window requires Windows, Cocoa or X11/xcb.");
        const QFileInfo file(bridgePath());
        if (!file.isFile()) throw std::runtime_error(("Missing Filament bridge: "+file.absoluteFilePath()).toStdString());
        if (!library_.isLoaded()) {
            library_.setFileName(file.absoluteFilePath()); library_.setLoadHints(QLibrary::PreventUnloadHint);
            if (!library_.load()) throw std::runtime_error(library_.errorString().toStdString());
        }
        const auto entry=reinterpret_cast<TppFilamentBridgeEntryV5>(library_.resolve("tpp_filament_bridge_v5"));
        api_=entry?entry():nullptr;
        if (!api_ || api_->version!=TPP_FILAMENT_BRIDGE_VERSION || api_->struct_size!=sizeof(TppFilamentBridgeV5) ||
            !api_->create || !api_->destroy || !api_->render || !api_->select || !api_->replace_scene || !api_->resolved_api || !api_->atmosphere)
            throw std::runtime_error("Incompatible Filament bridge.");
        const auto backend=qEnvironmentVariable("TONATIUHPP_FILAMENT_BACKEND").toLower();
        uint32_t requested=TPP_API_AUTO;
        if (backend=="opengl") requested=TPP_API_OPENGL;
        else if (backend=="vulkan") requested=TPP_API_VULKAN;
        else if (backend=="metal") requested=TPP_API_METAL;
        else if (!backend.isEmpty() && backend!="auto") throw std::runtime_error("Unsupported Filament backend request.");
        char error[1024]{};
        session_=api_->create(reinterpret_cast<void*>(window_->winId()),file.absolutePath().toUtf8().constData(),
            presentation_->bytes.constData(),uint64_t(presentation_->bytes.size()),requested,error,sizeof(error));
        if (!session_) throw std::runtime_error(error[0]?error:"Filament initialization failed.");
        const auto resolved=api_->resolved_api(session_);
        if (!resolved || (requested && requested!=resolved)) throw std::runtime_error("Unexpected Filament backend.");
        selectionDirty_=true; atmosphereDirty_=true;
        statusBar()->showMessage(QString("Filament %1 | %2 authored surfaces | saved placements")
            .arg(resolved==TPP_API_VULKAN?"Vulkan":resolved==TPP_API_OPENGL?"OpenGL":"Metal").arg(qulonglong(presentation_->snapshot.authoredCount)));
    }
    void retryRenderer() { release(); failed_=false; }
    void atmosphere() { atmosphereDirty_=true; }
    void trace() { traceImpl(false); }
    void traceWithExport() { traceImpl(true); }
    void traceImpl(bool exportPhotons) {
        if (!editor_ || trace_.isRunning()) return;
        bool ok=false;
        SimulationConfig config;
        config.rays=QInputDialog::getInt(this,"Scientific ray tracing","Rays (saved placements)",100000,1,1000000000,1,&ok);
        if (!ok) return;
        config.masterSeed=QInputDialog::getInt(this,"Scientific ray tracing","Master seed",12345,0,2147483647,1,&ok);
        if (!ok) return;
        if (auto i=selected(); i && editor_->scientific()->layout().node(*i).kind==ScientificLayout::Kind::Surface) {
            const auto path=editor_->scientific()->layout().node(*i).path;
            config.surfacePowerTargets.emplace_back(path,true);
            config.surfacePowerTargets.emplace_back(path,false);
        }
        NativePhotonExportOptions photons;
        if (exportPhotons) {
            photons.directory=QFileDialog::getExistingDirectory(this,"Select an empty photon export directory");
            if (photons.directory.isEmpty()) return;
        }
        QString error;
        auto document=editor_->snapshot(false,&error);
        if (!document || !trace_.prepare(std::move(document),config,&error,{},photons) || !trace_.start(&error))
            { warn(error); return; }
        statusBar()->showMessage("Scientific ray tracing (saved placements)...");
    }
    void cancel() { if (trace_.isRunning()) trace_.cancel(); }
    void tick() {
        if (trace_.isRunning() && trace_.hasFinished()) {
            QString error;
            if (!trace_.waitForFinished(&error)) statusBar()->showMessage(error);
            else {
                const auto& r=trace_.result();
                QString summary=QString("Rays: %1\nTime: %2 s\nInput solar power: %3 W")
                    .arg(r.raysTraced).arg(r.elapsedSeconds,0,'g',9).arg(r.inputPowerWatts(),0,'g',16);
                for (const auto& target:r.surfacePower) {
                    const auto p=r.powerWatts(target.counts);
                    summary+=QString("\n%1 (%2): incident %3 W, absorbed %4 W, reflected %5 W, transmitted %6 W")
                        .arg(target.surfaceUrl,target.isFront?"front":"back").arg(p.incident,0,'g',16).arg(p.absorbed,0,'g',16)
                        .arg(p.reflected,0,'g',16).arg(p.transmitted,0,'g',16);
                }
                QMessageBox::information(this,"Scientific trace completed",summary);
            }
        }
        if (failed_ || !view_ || !window_->isExposed()) return;
        try {
            if (!session_) initialize();
            char error[1024]{};
            if (selectionDirty_) {
                if (!api_->select(session_,ids_.data(),uint64_t(ids_.size()),error,sizeof(error)))
                    throw std::runtime_error(error[0]?error:"Selection failed.");
                selectionDirty_=false;
            }
            if (atmosphereDirty_) {
                if (!api_->atmosphere(session_,skyAction_->isChecked(),hazeAction_->isChecked(),error,sizeof(error)))
                    throw std::runtime_error(error[0]?error:"Atmosphere display update failed.");
                atmosphereDirty_=false;
            }
            const auto nextCamera=view_->savedCamera(saved_,viewport());
            const auto camera=bridgeCamera(nextCamera);
            const auto width=uint32_t(std::max(1,qRound(window_->width()*window_->devicePixelRatio())));
            const auto height=uint32_t(std::max(1,qRound(window_->height()*window_->devicePixelRatio())));
            const auto result=api_->render(session_,&camera,width,height,error,sizeof(error));
            if (result==TPP_FRAME_ERROR) throw std::runtime_error(error[0]?error:"Filament render failed.");
            if (result==TPP_FRAME_SUBMITTED) { camera_=nextCamera; displayedWidth_=window_->width(); displayedHeight_=window_->height(); displayed_=true; }
        } catch (const std::exception& e) {
            release(); failed_=true;
            statusBar()->showMessage(QString("Filament unavailable: %1").arg(QString::fromUtf8(e.what())));
        }
    }
    QByteArray copiedType_,copiedBody_;
    QAction* skyAction_=nullptr;
    QAction* hazeAction_=nullptr;
    bool atmosphereDirty_=true;
    QTreeWidget* tree_=nullptr;
    QPlainTextEdit* body_=nullptr;
    ViewportWindow* window_=nullptr;
    QTimer timer_;
    QLibrary library_;
    const TppFilamentBridgeV5* api_=nullptr;
    void* session_=nullptr;
    std::unique_ptr<NativeProjectEditor> editor_,previous_;
    std::unique_ptr<NativePresentation> presentation_;
    std::unique_ptr<SnapshotView> view_;
    std::vector<QTreeWidgetItem*> items_;
    std::vector<uint64_t> ids_;
    CameraState camera_{};
    int displayedWidth_=0, displayedHeight_=0;
    SavedCamera saved_{{0,-10,10},45,-35,true,30,1000};
    bool dirty_=false,selectionDirty_=true,failed_=false,displayed_=false;
    NativeScientificSession trace_;
};
bool ViewportWindow::event(QEvent* e) {
    if (owner_ && e->type()==QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(e)->surfaceEventType()==QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) owner_->release();
    return QWindow::event(e);
}
void ViewportWindow::mousePressEvent(QMouseEvent* e) { if (e->button()==Qt::LeftButton) { start_=last_=e->position(); dragging_=false; } }
void ViewportWindow::mouseMoveEvent(QMouseEvent* e) {
    if (!owner_ || !(e->buttons()&Qt::LeftButton)) return;
    if (!dragging_ && (e->position()-start_).manhattanLength()<QApplication::startDragDistance()) return;
    dragging_=true; const auto delta=e->position()-last_; last_=e->position(); owner_->drag(delta.x(),delta.y());
}
void ViewportWindow::mouseReleaseEvent(QMouseEvent* e) { if (owner_ && e->button()==Qt::LeftButton && !dragging_) owner_->pick(e->position()); }
void ViewportWindow::wheelEvent(QWheelEvent* e) { if (owner_) owner_->zoom(e->angleDelta().y()/120.); }
}

int main(int argc,char** argv)
{
    QApplication app(argc,argv);
    app.setApplicationName("Tonatiuh++");
    NativeWindow window;
    window.show();
    if (argc>1) window.openPath(QString::fromLocal8Bit(argv[1]));
    return app.exec();
}

#pragma once

#include <QObject>
#include <QJsonObject>
#include <QTimer>
#include <QVariant>
#include <Inventor/sensors/SoNodeSensor.h>
#include <functional>

class TSceneKit;

// Experimental one-way publication from the application's GUI thread.
// No scientific fields, tracker targets, undo stack or document files are written.
namespace native_extraction {
class LiveSnapshotPublisher final : public QObject {
public:
    LiveSnapshotPublisher(QObject* parent,std::function<TSceneKit*()> scene,
                          const QString& path,bool startTimer=true,
                          std::function<bool()> ready={});
    static constexpr const char* publisherName="tonatiuhppExperimentalLiveSnapshot";
    void pause() { ++pauses_; }
    void resume() { --pauses_; dirty_=true; }
    void poll();
private:
    static void changed(void* data,SoSensor*);
    static bool attach(SoNodeSensor& sensor,SoNode* node);
    void publish(const QJsonObject& object);
    std::function<TSceneKit*()> scene_;
    std::function<bool()> ready_;
    unsigned pauses_=0;
    QString path_,document_;
    QTimer timer_;
    SoNodeSensor layout_,sun_,terrain_;
    TSceneKit* lastScene_=nullptr; // compared only; never dereferenced
    bool dirty_=true, usable_=false, retry_=false;
    QJsonObject cached_;
    QByteArray published_;
};
class LiveSnapshotPause {
public:
    explicit LiveSnapshotPause(QObject* owner)
        : owner_(owner),publisher_(static_cast<LiveSnapshotPublisher*>(owner->findChild<QObject*>(
              QString::fromLatin1(LiveSnapshotPublisher::publisherName),Qt::FindDirectChildrenOnly)))
    {
        owner_->setProperty("tonatiuhppExperimentalSceneReadPauses",
            owner_->property("tonatiuhppExperimentalSceneReadPauses").toUInt()+1);
        if (publisher_) publisher_->pause();
    }
    ~LiveSnapshotPause() {
        if (publisher_) publisher_->resume();
        owner_->setProperty("tonatiuhppExperimentalSceneReadPauses",
            owner_->property("tonatiuhppExperimentalSceneReadPauses").toUInt()-1);
    }
    LiveSnapshotPause(const LiveSnapshotPause&)=delete;
    LiveSnapshotPause& operator=(const LiveSnapshotPause&)=delete;
private:
    QObject* owner_;
    LiveSnapshotPublisher* publisher_;
};
}

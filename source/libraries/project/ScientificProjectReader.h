#pragma once

#include <memory>
#include <array>
#include <QString>
#include <QByteArray>
#include <QMap>
#include "libraries/TonatiuhLibraries.h"
#include "libraries/simulation/ScientificDocument.h"

class ProjectDocument;

// Authored presentation metadata; not part of scientific execution.
struct NativePresentationInfo
{
    struct ComponentSpan {
        QByteArray type;
        qsizetype begin=0,end=0;
        QByteArray text(const QByteArray& bytes) const {
            return type.isEmpty()?QByteArray{}:type+" "+bytes.mid(begin,end-begin);
        }
    };
    struct Occurrence {
        qsizetype begin = 0, end = 0;
        QString shapeType;
        // Slots correspond to shape/profile/optical/display, or group
        // transform, or tracker armature/target. No copied component bodies.
        std::array<ComponentSpan,4> components;
        QByteArray meshKey, profileKey;
        vec3d ambient{.3,.4,.5}, diffuse{.3,.3,.3}, specular{.1,.1,.1}, emissive{0,0,0};
        double shininess=.1, transparency=0;
        bool reverseNormals=false, mirror=false, trackerEnabled=false;
    };
    std::vector<Occurrence> occurrences;
    QMap<QByteArray,ComponentSpan> worldComponents;
    double azimuth=0, elevation=90;
    bool fill=true, grid=true;
    vec3d min{-10,-10,0}, max{10,10,0}, steps{1,1,1};
    std::array<int,3> divisions{5,5,5};
    bool hasCamera=false, perspective=true;
    vec3d position{0,-10,10};
    double cameraAzimuth=0, cameraElevation=-45, angle=30, orthographicHeight=10;
};

// Independent interpreter for the supported scientific project
// subset. Unsupported or ambiguous scientific input fails explicitly;
// this interface never falls back to Coin or changes the authored file.
class TONATIUH_LIBRARIES ScientificProjectReader
{
public:
    // The usual legacy headless operation traces saved placements unless
    // tracker updates are explicitly requested. Make that choice explicit
    // at this boundary; never silently ignore a tracker. UpdateTrackers
    // interprets supported tracker inputs and aims once using the saved sun;
    // callers may subsequently update the world and call updateTrackers().
    enum class TrackerPolicy { Reject, UseStoredPlacements, UpdateTrackers };

    static bool usesRelativeAssets(const ProjectDocument&);
    // Canonical native component metadata used by script authoring. Values
    // are in authored ASCII syntax, including implicit scientific defaults.
    static QMap<QByteArray,QByteArray> authoredDefaults(const QByteArray& type);
    static QMap<QByteArray,int> authoredSchema(const QByteArray& type);
    static QByteArray defaultProfile(const QByteArray& geometry);
    // Inspect and edit a detached component using the existing project parser.
    // Field arities: positive scalar count, -1 nested component, -2 list.
    // A changed field is replaced in place; untouched authored text survives.
    // Optional effective output includes implicit model defaults without
    // materializing them in the stored/authored values map.
    static bool componentFields(const QByteArray& text,const QMap<QByteArray,int>& schema,
                                QMap<QByteArray,QByteArray>& values,QString* error,
                                QMap<QByteArray,QByteArray>* effective=nullptr);
    static bool changeComponentFields(QByteArray& text,const QMap<QByteArray,int>& schema,
                                      const QMap<QByteArray,QByteArray>& changes,QString* error);

    static bool presentation(const ProjectDocument& project, NativePresentationInfo& result, QString* error);
    static std::unique_ptr<ScientificDocument> interpret(
        const ProjectDocument& project, QString* error = nullptr,
        TrackerPolicy trackers = TrackerPolicy::Reject, bool recordTrackerAngles = false);
    // Transactional authored editing: reject ambiguous/shared occurrences,
    // revalidate with the same interpreter, and preserve unrelated bytes.
    static std::unique_ptr<ScientificDocument> replaceNodeBody(
        ProjectDocument& project, const QString& path, const QByteArray& body, QString* error = nullptr);
    static std::unique_ptr<ScientificDocument> setTransformField(
        ProjectDocument& project, const QString& path, const QString& field,
        const QString& value, QString* error = nullptr);
    static std::unique_ptr<ScientificDocument> appendChild(ProjectDocument&,const QString& parent,
        const QString& name,const QByteArray& type,const QByteArray& body,QString* error);
    static std::unique_ptr<ScientificDocument> linkSurface(ProjectDocument&,const QString& source,const QString& parent,QString* error);
    static std::unique_ptr<ScientificDocument> unlinkSurface(ProjectDocument& project,const QString& path,const QString& name,QString* error=nullptr);
    static std::unique_ptr<ScientificDocument> removeNode(ProjectDocument&,const QString& path,QString* error);
    static bool copyNode(const ProjectDocument&,const QString& path,QByteArray& type,QByteArray& body,QString* error,bool* hasRelativeAssets=nullptr);
    static std::unique_ptr<ScientificDocument> renameNode(ProjectDocument&,const QString& path,const QString& name,QString* error);
    static std::unique_ptr<ScientificDocument> moveNode(ProjectDocument&,const QString& path,const QString& parent,const QString& before,QString* error);
    static bool readComponent(const ProjectDocument&,QByteArray& type,QByteArray& body,bool& relative,QString* error);
    // A component is a complete named node part; empty occurrence means the world.
    static bool componentText(const ProjectDocument&,const QString& occurrence,const QByteArray& part,
                              QByteArray& text,QString* error);
    static std::unique_ptr<ScientificDocument> replaceComponent(ProjectDocument&,const QString& occurrence,
        const QByteArray& part,const QByteArray& text,QString* error);
    static std::unique_ptr<ScientificDocument> setWorldCamera(ProjectDocument&,const QByteArray& body,QString* error);
    static std::unique_ptr<ScientificDocument> read(
        const QString& fileName, QString* error = nullptr,
        TrackerPolicy trackers = TrackerPolicy::Reject);
};

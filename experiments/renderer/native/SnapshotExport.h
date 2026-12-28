#pragma once
#include "../WorldPresentation.h"
#include <QJsonObject>
class TSceneKit;
namespace native_extraction {
struct Extraction;
std::optional<visualization::SavedCamera> readCamera(TSceneKit& scene);
QJsonValue cameraJson(const std::optional<visualization::SavedCamera>& value);
QJsonObject snapshotJson(const Extraction& extraction,TSceneKit& scene);
}

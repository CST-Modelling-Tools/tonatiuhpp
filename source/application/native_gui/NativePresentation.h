#pragma once
#include "libraries/project/NativeProjectEditor.h"
#include "SnapshotFile.h"

struct NativePresentation
{
    QByteArray bytes;
    NativePresentationInfo metadata;
    SnapshotFile snapshot;
    std::unique_ptr<ScientificDocument> document;
};
NativePresentation makeNativePresentation(const NativeProjectEditor& editor,bool updateTrackers=false);

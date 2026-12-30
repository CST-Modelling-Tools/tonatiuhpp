#pragma once
#include "libraries/project/NativeProjectEditor.h"
#include "SnapshotFile.h"

struct NativePresentation
{
    QByteArray bytes;
    NativePresentationInfo metadata;
    SnapshotFile snapshot;
};
NativePresentation makeNativePresentation(const NativeProjectEditor& editor);

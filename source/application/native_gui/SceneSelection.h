#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>
#include <QSet>
#include <QByteArray>
#include "libraries/simulation/ScientificLayout.h"
#include "libraries/project/ScientificProjectReader.h"

// Occurrence identity is distinct from a possibly shared geometry resource.
// Visit each selected subtree once, even when both parent and child are
// selected; preserve document order for the renderer and scientific targets.
inline std::vector<std::size_t> selectedSurfaceOccurrences(
    const ScientificLayout& layout,const std::vector<std::size_t>& roots)
{
    std::vector<bool> visited(layout.size(),false);
    std::vector<std::size_t> stack=roots,surfaces;
    while (!stack.empty()) {
        const auto i=stack.back(); stack.pop_back();
        if (i>=layout.size() || visited[i]) continue;
        visited[i]=true;
        const auto& node=layout.node(i);
        if (node.kind==ScientificLayout::Kind::Surface) surfaces.push_back(i);
        stack.insert(stack.end(),node.children.begin(),node.children.end());
    }
    std::sort(surfaces.begin(),surfaces.end());
    return surfaces;
}

// The original scene tree names new siblings Node, Node_1, etc.
inline QString uniqueSceneChildName(const ScientificLayout& layout,std::size_t parent,const QString& base)
{
    QSet<QString> names;
    for (const auto child:layout.node(parent).children) names.insert(layout.node(child).path.section('/',-1));
    QString name=base;
    for (int n=1;names.contains(name);++n) name=base+"_"+QString::number(n);
    return name;
}

// Original ShapeRT::getDefaultProfile overrides. A geometry change resets
// the parameter domain, not the optical material or the node placement.
inline QByteArray defaultSceneProfile(const QByteArray& geometry)
{
    return ScientificProjectReader::defaultProfile(geometry);
}

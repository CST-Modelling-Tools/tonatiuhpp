#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>
#include "libraries/simulation/ScientificLayout.h"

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

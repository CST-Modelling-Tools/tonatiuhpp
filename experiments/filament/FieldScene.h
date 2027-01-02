#pragma once

#include "../renderer/SceneSnapshot.h"
#include "FieldGeometry.h"
#include <optional>

namespace field_scene {

inline visualization::Vec3 canonical(field::Vec p)
{
    return visualization::fromYUp({p.x,p.y,p.z});
}
inline field::Vec renderVector(visualization::Vec3 p)
{
    const auto v = visualization::toYUp(p);
    return {v.x,v.y,v.z};
}

// Producer for the existing M2 synthetic fixture. Only the snapshot and
// batching metadata survive construction; no second mutable scene is kept.
class FieldScene {
public:
    static FieldScene grid(int count) { return FieldScene(field::Field::grid(count)); }
    static FieldScene fixture() { return FieldScene(field::Field::fixture()); }

    const visualization::SceneSnapshot& snapshot() const { return snapshot_; }
    std::size_t panelCount() const { return snapshot_.instances().size()-1; }
    const visualization::Instance& panel(std::size_t index) const
    {
        if (index>=panelCount()) throw std::out_of_range("Panel index");
        return snapshot_.instances()[index];
    }
    const visualization::Instance& ground() const { return snapshot_.instances().back(); }
    double span() const { return span_; }

    // Keep the accepted M2 spatial batching and order; batch indices are
    // transient indices into the immutable snapshot, not occurrence IDs.
    std::vector<std::vector<std::size_t>> batches(std::size_t capacity) const
    {
        if (!capacity) throw std::invalid_argument("Zero batch capacity");
        const auto maxEdge = std::size_t(std::max(rows_,columns_));
        const int edge = std::max(1,int(std::sqrt(double(std::min(capacity,maxEdge*maxEdge)))));
        std::vector<std::vector<std::size_t>> result;
        for (int r=0;r<rows_;r+=edge)
            for (int c=0;c<columns_;c+=edge) {
                std::vector<std::size_t> ids;
                for (int y=r;y<std::min(r+edge,rows_);++y)
                    for (int x=c;x<std::min(c+edge,columns_);++x) {
                        const auto i = std::size_t(y)*columns_+x;
                        if (i<panelCount()) ids.push_back(i);
                    }
                if (!ids.empty()) result.push_back(std::move(ids));
            }
        return result;
    }

    // This is the same two-sided planar visualization pick as M2, evaluated
    // in the canonical snapshot. Return the occurrence ID, not an index.
    // The ground is not selectable. Never feed these results to ray tracing.
    std::optional<visualization::OccurrenceId> pick(field::Vec origin,field::Vec direction) const
    {
        const auto o = canonical(origin), d = canonical(direction);
        std::optional<visualization::OccurrenceId> hit;
        double nearest = std::numeric_limits<double>::infinity();
        for (const auto& i : snapshot_.instances()) {
            if (!i.selectable) continue;
            const auto& a = i.transform;
            const double den = visualization::dot(d,a.z);
            if (std::abs(den)<1e-12) continue;
            const double t = visualization::dot(a.origin-o,a.z)/den;
            if (t<=0 || t>=nearest) continue;
            const auto local = o+d*t-a.origin;
            if (std::abs(visualization::dot(local,a.x))<=field::halfWidth &&
                std::abs(visualization::dot(local,a.y))<=field::halfHeight) {
                nearest = t;
                hit = i.id;
            }
        }
        return hit;
    }

private:
    explicit FieldScene(const field::Field& source)
        : snapshot_(makeSnapshot(source)), rows_(source.rows),
          columns_(source.columns), span_(source.span) {}

    static visualization::SceneSnapshot makeSnapshot(const field::Field& f)
    {
        using namespace visualization;
        std::vector<Mesh> meshes;
        meshes.push_back({{{-field::halfWidth,-field::halfHeight,0},
                           {field::halfWidth,-field::halfHeight,0},
                           {field::halfWidth,field::halfHeight,0},
                           {-field::halfWidth,field::halfHeight,0}},
                          {0,1,2,0,2,3}});
        std::vector<Appearance> appearances{{{0.25f,0.48f,0.72f,1}},
                                           {{0.38f,0.32f,0.22f,1}}};
        std::vector<Instance> instances;
        instances.reserve(f.panels.size()+1);
        for (std::size_t i=0;i<f.panels.size();++i) {
            const auto& p = f.panels[i];
            instances.push_back({OccurrenceId(i),0,0,
                                 {{1,0,0},canonical(p.tangent()),canonical(p.normal()),canonical(p.center)},
                                 true,true,true});
        }
        // Ground uses the same local quad and existing 1.2*span square.
        // Ground is an ordinary shadow receiver, but not a caster or a pick.
        instances.push_back({OccurrenceId(f.panels.size()),0,1,
                             {{f.span*1.2/6,0,0},{0,f.span*1.2/4.28,0},{0,0,1},{0,0,0}},
                             false,false,true});
        return SceneSnapshot(std::move(meshes),std::move(appearances),std::move(instances));
    }

    visualization::SceneSnapshot snapshot_;
    int rows_,columns_;
    double span_;
};

} // namespace field_scene

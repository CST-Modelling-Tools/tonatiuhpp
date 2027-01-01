#pragma once
#include <cmath>
#include <limits>
#include <utility>
#include <QString>
#include "libraries/geometry/SurfaceGeometry.h"
#include "libraries/math/2D/Box2D.h"
#include "libraries/math/2D/Matrix2D.h"
#include "libraries/math/2D/vec2i.h"
#include "libraries/math/3D/Transform.h"

struct FluxGridComputationResult
{
    Matrix2D<int> binsPhotons;
    Matrix2D<double> binsFlux;
    Box2D box;
    int photonsMax = 0;
    vec2i photonsMaxPos{0, 0};
    int photonsError = 0;
    double powerTotal = 0.;
    // Statistics describing the very same numerical UV grid as binsFlux.
    // Area is the sum of the existing faceted cell areas, not necessarily
    // the exact analytical area or the clipped optical profile area.
    double gridArea = 0.;
    double minimumFlux = 0.;
    double maximumFlux = 0.;
    double averageFlux = 0.;
    vec2i maximumFluxPos{0, 0};
};

namespace FluxGridComputation
{
inline bool fail(QString* error, const QString& message)
{
    if (error)
        *error = message;
    return false;
}

// Shared bounded-memory UV binning and cell-area normalization. The caller
// serializes add() calls (or uses one accumulator per worker). No scene graph,
// render geometry, random draws or exported photons are required.
class Accumulator {
public:
    bool initialize(const SurfaceGeometry& shape,const Box2D& box,const Transform& placement,
                    int rows,int cols,QString* error=nullptr)
    {
        if (rows<2 || cols<2 || static_cast<qint64>(rows)*cols>std::numeric_limits<int>::max())
            return fail(error,"Invalid flux grid dimensions.");
        numericalShape=&shape;
        toWorld=placement;
        toObject=toWorld.inversed();
        result={};
        photonsTotal=0;
        result.box=box;
        boxSize=box.size();
        if (!box.isValid() || !std::isfinite(boxSize.x) || !std::isfinite(boxSize.y) || boxSize.x<=0 || boxSize.y<=0)
            return fail(error,"Flux grid profile bounds are invalid.");
        result.binsPhotons.resize(rows,cols);
        result.binsPhotons.fill(0);
        binErrors.resize(rows-1,cols-1);
        binErrors.fill(0);
        return true;
    }
    bool add(const vec3d& position,QString* error=nullptr)
    {
        const int rows=result.binsPhotons.rows(),cols=result.binsPhotons.cols();
        if (!numericalShape || rows<2 || cols<2) return fail(error,"Flux grid is not initialized.");
        const vec3d p = toObject.transformPoint(position);
        const vec2d uv = numericalShape->getUV(p);
        const vec2d q = (uv - result.box.min()) / boxSize;
        if (!std::isfinite(q.x) || !std::isfinite(q.y))
            return fail(error, "Flux grid photon has non-finite UV coordinates.");
        if (q.x < 0. || q.x > 1. || q.y < 0. || q.y > 1.)
            return fail(error, "Flux grid photon lies outside selected profile bounds.");
        int r = static_cast<int>(std::floor(q.x * rows));
        int c = static_cast<int>(std::floor(q.y * cols));
        if (r == rows) --r;
        if (c == cols) --c;
        if (r < 0 || r >= rows || c < 0 || c >= cols)
            return fail(error, "Flux grid photon lies outside selected profile bounds.");
        if (photonsTotal == std::numeric_limits<int>::max())
            return fail(error, "Flux grid photon count exceeds integer range.");
        ++photonsTotal;
        int& bin = result.binsPhotons(r, c);
        ++bin;
        if (result.photonsMax < bin) {
            result.photonsMax = bin;
            result.photonsMaxPos = vec2i(r, c);
        }

        int rE = static_cast<int>(std::floor(q.x * binErrors.rows()));
        int cE = static_cast<int>(std::floor(q.y * binErrors.cols()));
        if (rE == binErrors.rows()) --rE;
        if (cE == binErrors.cols()) --cE;
        if (rE < 0 || rE >= binErrors.rows() || cE < 0 || cE >= binErrors.cols())
            return fail(error, "Flux grid reduced-grid coordinate is invalid.");
        int& binE = binErrors(rE, cE);
        ++binE;
        if (result.photonsError < binE)
            result.photonsError = binE;
        return true;
    }
    int hits() const { return photonsTotal; }
    // Merge independently sampled hit counts before normalization. The caller
    // must establish identical illumination and distinct random streams.
    bool merge(const Accumulator& other,QString* error=nullptr)
    {
        if (!numericalShape || numericalShape!=other.numericalShape ||
            !(toWorld==other.toWorld) ||
            result.box.min().x!=other.result.box.min().x || result.box.min().y!=other.result.box.min().y ||
            result.box.max().x!=other.result.box.max().x || result.box.max().y!=other.result.box.max().y ||
            result.binsPhotons.rows()!=other.result.binsPhotons.rows() ||
            result.binsPhotons.cols()!=other.result.binsPhotons.cols() ||
            other.photonsTotal>std::numeric_limits<int>::max()-photonsTotal)
            return fail(error,"Flux grids are incompatible or combined hit count exceeds integer range.");
        photonsTotal+=other.photonsTotal;
        result.binsPhotons+=other.result.binsPhotons;
        binErrors+=other.binErrors;
        result.photonsMax=0; result.photonsError=0; result.photonsMaxPos={0,0};
        for (int r=0;r<result.binsPhotons.rows();++r)
            for (int c=0;c<result.binsPhotons.cols();++c)
                if (result.binsPhotons(r,c)>result.photonsMax) {
                    result.photonsMax=result.binsPhotons(r,c); result.photonsMaxPos={r,c};
                }
        for (const int count:binErrors.data())
            if (count>result.photonsError) result.photonsError=count;
        return true;
    }
    bool finish(double powerPhoton,FluxGridComputationResult* output,QString* error=nullptr)
    {
        if (!output || !numericalShape || !std::isfinite(powerPhoton) || powerPhoton<0.)
            return fail(error,"Invalid flux grid normalization.");
        const int rows=result.binsPhotons.rows(),cols=result.binsPhotons.cols();
        result.gridArea=0.;
        result.powerTotal = photonsTotal * powerPhoton;
        if (!std::isfinite(result.powerTotal))
            return fail(error, "Flux grid total power is non-finite.");
        result.binsFlux.resize(rows, cols);
        result.minimumFlux = std::numeric_limits<double>::infinity();
        const double uStep = boxSize.x / rows;
        const double vStep = boxSize.y / cols;
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                const double u0 = result.box.min().x + r * uStep;
                const double v0 = result.box.min().y + c * vStep;
                const double area = numericalShape->findArea(u0, v0, u0 + uStep, v0 + vStep, toWorld);
                if (!std::isfinite(area) || area <= 0.)
                    return fail(error, "Flux grid cell area is not positive and finite.");
                const double flux = result.binsPhotons(r, c) * powerPhoton / area;
                if (!std::isfinite(flux))
                    return fail(error, "Flux grid cell value is non-finite.");
                result.binsFlux(r, c) = flux;
                result.gridArea += area;
                if (flux < result.minimumFlux)
                    result.minimumFlux = flux;
                // Keep the first row-major cell in a tie, including a zero grid.
                if ((r == 0 && c == 0) || flux > result.maximumFlux) {
                    result.maximumFlux = flux;
                    result.maximumFluxPos = vec2i(r, c);
                }
            }
        }
        if (!std::isfinite(result.gridArea) || result.gridArea <= 0.)
            return fail(error, "Flux grid total area is not positive and finite.");
        result.averageFlux = result.powerTotal / result.gridArea;
        if (!std::isfinite(result.averageFlux))
            return fail(error, "Flux grid average is non-finite.");
        *output=std::move(result);
        numericalShape=nullptr;
        return true;
    }
private:
    const SurfaceGeometry* numericalShape=nullptr;
    Transform toWorld=Transform::Identity,toObject=Transform::Identity;
    FluxGridComputationResult result;
    vec2d boxSize;
    Matrix2D<int> binErrors;
    int photonsTotal=0;
};
}

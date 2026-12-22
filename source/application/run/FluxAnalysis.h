#pragma once

#include <QObject>
#include <QString>
#include <cstdint>
#include "core/FluxGridComputation.h"
#include "libraries/math/2D/Box2D.h"
#include "libraries/math/2D/vec2i.h"

class TSceneKit;
class SceneTreeModel;
class InstanceNode;
class PhotonsBuffer;

class FluxAnalysis: public QObject
{
Q_OBJECT

public:
    FluxAnalysis(TSceneKit* sceneKit, SceneTreeModel* sceneModel, int sunWidthDivisions, int sunHeightDivisions, std::uint64_t masterSeed);
    ~FluxAnalysis();

    QString getShapeType(QString nodeURL);
    bool run(QString nodeURL, QString surfaceSide, ulong nRays, bool increasePhotonMap, int uDivs, int vDivs, bool silent = false);
    bool setBins(int rows, int cols);
    bool write(QString fileName, bool withCoords, QString* error = nullptr);
    void clear();

    Matrix2D<int>& getBinsPhotons() {return m_grid.binsPhotons;}
    Matrix2D<double>& getBinsFlux() {return m_grid.binsFlux;}
    const Box2D& box() const {return m_grid.box;}
    int photonsMax() {return m_grid.photonsMax;} // photons in bin with maximal photons
    const vec2i& getPhotonMaxPos() const {return m_grid.photonsMaxPos;} //  bin with maximal photons
    int photonsError() {return m_grid.photonsError;} //?
    double powerPhoton() {return m_powerPhoton;}
    double powerTotal() {return m_grid.powerTotal;}

    const FluxGridComputationResult& grid() const {return m_grid;}

    PhotonsBuffer* getPhotonsBuffer() {return m_photons;}

signals:
    void stopSignal();

private slots:
    void processEvents();
    void stop();

private:
    bool fillBins(int rows, int cols);

    TSceneKit* m_sceneKit;
    SceneTreeModel* m_sceneModel;
    InstanceNode* m_instanceLayout;
    vec2i m_sunDivs;
    std::uint64_t m_masterSeed;

    PhotonsBuffer* m_photons;

    QString m_surfaceURL;
    QString m_surfaceSide;

    ulong m_tracedRays;
    double m_powerPhoton; // power per photon
    FluxGridComputationResult m_grid;
};

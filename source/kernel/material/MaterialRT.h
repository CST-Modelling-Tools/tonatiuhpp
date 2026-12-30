#pragma once

#include "kernel/node/TNode.h"
#include "libraries/optics/OpticalMaterial.h"
#include <memory>
#include "libraries/math/3D/vec3d.h"

struct DifferentialGeometry;
class Random;
class Ray;

class TONATIUH_KERNEL MaterialRT: public TNode
{
    SO_NODE_ABSTRACT_HEADER(MaterialRT);

public:
    static void initClass();

    // Legacy callers use the same prepared optical model as the BVH.
    MaterialInteraction interact(const Ray& incoming, const DifferentialGeometry& geometry,
                                 Random& random, Ray& outgoing) const;
    virtual std::unique_ptr<const OpticalMaterial> prepareMaterial() const = 0;

    NAME_ICON_FUNCTIONS("X", ":/MaterialX.png")

};


#include "kernel/node/TFactory.h"

class MaterialFactory: public TFactory
{
public:
    virtual MaterialRT* create() const = 0;
};

Q_DECLARE_INTERFACE(MaterialFactory, "tonatiuh.MaterialFactory")


template<class T>
class MaterialFactoryT: public MaterialFactory
{
public:
    QString name() const {return T::getClassName();}
    QIcon icon() const {return QIcon(T::getClassIcon());}
    void init() const {T::initClass();}
    T* create() const {return new T;}
};

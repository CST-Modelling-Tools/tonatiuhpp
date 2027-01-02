#include "SunShapePillbox.h"

#include <Inventor/sensors/SoNodeSensor.h>

#include "libraries/math/gcf.h"

SO_NODE_SOURCE(SunShapePillbox)


void SunShapePillbox::initClass()
{
    SO_NODE_INIT_CLASS(SunShapePillbox, SunShape, "SunShape");
}

SunShapePillbox::SunShapePillbox()
{
    SO_NODE_CONSTRUCTOR(SunShapePillbox);
    SO_NODE_ADD_FIELD( thetaMax, (4.65e-3) );
    onSensor(this, 0);

    m_sensor = new SoNodeSensor(onSensor, this);
    m_sensor->setPriority(0);
    m_sensor->attach(this);
}

SunShapePillbox::~SunShapePillbox()
{
    delete m_sensor;
}

vec3d SunShapePillbox::generateRay(Random& rand) const
{
    return PillboxDistribution(thetaMax.getValue(), m_sinThetaMax).generateRay(rand);
}

double SunShapePillbox::getThetaMax() const
{
    return thetaMax.getValue();
}

double SunShapePillbox::shape(double theta) const
{
    return PillboxDistribution(thetaMax.getValue(), m_sinThetaMax).shape(theta);
}

SoNode* SunShapePillbox::copy(SbBool copyConnections) const
{
    // Use the standard version of the copy method to create
    // a copy of this instance, including its field data
    SunShapePillbox* sun = dynamic_cast<SunShapePillbox*>(SoNode::copy(copyConnections));
    sun->m_sinThetaMax = m_sinThetaMax;
    return sun;
}

void SunShapePillbox::onSensor(void* data, SoSensor*)
{
    SunShapePillbox* sun = (SunShapePillbox*) data;
    sun->m_sinThetaMax = sin(sun->thetaMax.getValue());
}

std::unique_ptr<const SolarDistribution> SunShapePillbox::prepareDistribution() const
{
    return std::make_unique<PillboxDistribution>(thetaMax.getValue(), m_sinThetaMax);
}

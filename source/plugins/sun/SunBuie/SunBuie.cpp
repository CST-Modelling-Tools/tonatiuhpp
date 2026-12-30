#include "SunBuie.h"

#include <Inventor/sensors/SoNodeSensor.h>
#include "libraries/math/gcf.h"


const double SunBuie::s_csrMin = 0.000001;
const double SunBuie::s_csrMax = 0.849;


SO_NODE_SOURCE(SunBuie)

void SunBuie::initClass()
{
    SO_NODE_INIT_CLASS(SunBuie, SunShape, "SunShape");
}

SunBuie::SunBuie()
{
    SO_NODE_CONSTRUCTOR(SunBuie);
    SO_NODE_ADD_FIELD( csr, (0.02) );

    m_sensor = new SoNodeSensor(onSensor, this);
    m_sensor->setPriority(0); // does not help?
    m_sensor->attach(this);

	double csrValue = csr.getValue();
    if (csrValue >= s_csrMin && csrValue <= s_csrMax)
        updateState(csrValue);
}

void SunBuie::updateState(double csrValue)
{
    m_distribution.updateState(csrValue);
}

SunBuie::~SunBuie()
{
    delete m_sensor;
}

vec3d SunBuie::generateRay(Random& rand) const
{
    return m_distribution.generateRay(rand);
}

double SunBuie::getThetaMax() const
{
    return m_distribution.getThetaMax();
}

double SunBuie::shape(double theta) const
{
    return m_distribution.shape(theta);
}

SoNode* SunBuie::copy(SbBool copyConnections) const
{
    SunBuie* sun = dynamic_cast<SunBuie*>(SoNode::copy(copyConnections));

    sun->csr = csr;

    sun->m_distribution = m_distribution;
    return sun;
}


void SunBuie::onSensor(void* data, SoSensor*)
{
    SunBuie* sun = (SunBuie*) data;
    double csrValue = sun->csr.getValue();
    if (csrValue >= s_csrMin && csrValue <= s_csrMax)
        sun->updateState(csrValue);
}

std::unique_ptr<const SolarDistribution> SunBuie::prepareDistribution() const
{
    return std::make_unique<BuieDistribution>(m_distribution);
}

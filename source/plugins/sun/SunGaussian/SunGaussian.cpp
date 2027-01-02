#include "SunGaussian.h"

#include <Inventor/sensors/SoNodeSensor.h>
#include "libraries/math/gcf.h"


SO_NODE_SOURCE(SunGaussian)

void SunGaussian::initClass()
{
    SO_NODE_INIT_CLASS(SunGaussian, SunShape, "SunShape");
}

SunGaussian::SunGaussian()
{
    SO_NODE_CONSTRUCTOR(SunGaussian);
    SO_NODE_ADD_FIELD( sigma, (2.51e-3) );

    updateSigma();

    m_sensor = new SoNodeSensor(onSensor, this);
    m_sensor->setPriority(0); // does not help?
    m_sensor->attach(this);
}

SunGaussian::~SunGaussian()
{
    delete m_sensor;
}

SoNode* SunGaussian::copy(SbBool copyConnections) const
{
    SunGaussian* sun = dynamic_cast<SunGaussian*>(SoNode::copy(copyConnections));
    sun->m_distribution = m_distribution;
    return sun;
}

vec3d SunGaussian::generateRay(Random& rand) const
{
    return m_distribution.withSigma(sigma.getValue()).generateRay(rand);
}

double SunGaussian::getThetaMax() const
{
    return m_distribution.withSigma(sigma.getValue()).getThetaMax();
}

double SunGaussian::shape(double theta) const
{
    return m_distribution.withSigma(sigma.getValue()).shape(theta);
}

void SunGaussian::updateSigma()
{
    m_distribution.updateSigma(sigma.getValue());
}


void SunGaussian::onSensor(void* data, SoSensor*)
{
    SunGaussian* sun = (SunGaussian*) data;
    double sigma = sun->sigma.getValue();
    if (sigma < 0.) sun->sigma = 2.51e-3;
    sun->updateSigma();
}

std::unique_ptr<const SolarDistribution> SunGaussian::prepareDistribution() const
{
    return std::make_unique<GaussianDistribution>(m_distribution.withSigma(sigma.getValue()));
}

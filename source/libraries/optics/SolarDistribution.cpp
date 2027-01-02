#include "SolarDistribution.h"
#include "libraries/math/gcf.h"
#include <cmath>

vec3d PillboxDistribution::generateRay(Random& rand) const
{
    double phi = gcf::TwoPi*rand.RandomDouble();
    double sinTheta = m_sinThetaMax*sqrt(rand.RandomDouble());
    double cosTheta = sqrt(1. - sinTheta*sinTheta);
    double cosPhi = cos(phi);
    double sinPhi = sin(phi);

    return vec3d(
        sinTheta*cosPhi,
        sinTheta*sinPhi,
        cosTheta
    );
}

double PillboxDistribution::shape(double theta) const
{
    if (std::abs(theta) > m_thetaMax)
        return 0;
    return 1.;
}

vec3d GaussianDistribution::generateRay(Random& rand) const
{
    double phi = gcf::TwoPi*rand.RandomDouble();
    double theta = zenithAngle(rand);
    double sinTheta = sin(theta);
    double cosTheta = cos(theta);
    double cosPhi = cos(phi);
    double sinPhi = sin(phi);

    return vec3d(
        sinTheta*cosPhi,
        sinTheta*sinPhi,
        cosTheta
    );
}

double GaussianDistribution::getThetaMax() const
{
    return m_thetaMax;
}

double GaussianDistribution::shape(double theta) const
{
    double q = theta/m_sigma;
    return exp(-q*q/2.);
}

void GaussianDistribution::updateSigma(double sigma)
{
    m_sigma = sigma;
    double s = m_sigma;
    m_thetaMax = 10.*s;
    double xMax = s; // first-order approximation
    m_h = 1.01*pdfTheta(xMax);
}

double GaussianDistribution::zenithAngle(Random& rand) const
{
    double theta;
    double value;

    // acceptance-rejection method
    // split in two rects like Buie
    do {
        theta = rand.RandomDouble()*m_thetaMax;
        value = rand.RandomDouble()*m_h;
    } while (value > pdfTheta(theta));

    return theta;
}

double GaussianDistribution::pdfTheta(double theta) const
{
    return shape(theta)*sin(theta)*cos(theta);
}

GaussianDistribution GaussianDistribution::withSigma(double sigma) const
{
    GaussianDistribution result = *this;
    result.m_sigma = sigma;
    return result;
}

void BuieDistribution::updateState(double csrValue)
{
    m_thetaSD = 4.65e-3;
    m_thetaCS = 43.6e-3;
    m_deltaThetaCSSD = m_thetaCS - m_thetaSD;

    m_chi = chiValue(csrValue);
    m_k = 0.9*log(13.5*m_chi)*pow(m_chi, -0.3);
    m_gamma = 2.2*log(0.52*m_chi)*pow(m_chi, 0.43) - 0.1;
    m_exp = exp(m_k)*pow(1000, m_gamma);

    double m_integralA = 9.224724736098827e-6;
    double gammaPlusTwo = m_gamma + 2.;
    double m_integralB = (exp(m_k)*pow(1000, m_gamma)/gammaPlusTwo) * ( pow(m_thetaCS, gammaPlusTwo) - pow(m_thetaSD, gammaPlusTwo) );
    m_alpha = 1./(m_integralA + m_integralB);

    m_heightSD = 1.001*pdfTheta(0.0038915695846209047);
    m_heightCS = pdfTheta(m_thetaSD);

    double areaA = m_thetaSD*m_heightSD;
    double areaB = m_deltaThetaCSSD*m_heightCS;
    m_probabilitySD = areaA/(areaA + areaB);
}

vec3d BuieDistribution::generateRay(Random& rand) const
{
    double phi = gcf::TwoPi*rand.RandomDouble();
    double theta = zenithAngle(rand);
    double sinTheta = sin(theta);
    double cosTheta = cos(theta);
    double cosPhi = cos(phi);
    double sinPhi = sin(phi);

    return vec3d(
        sinTheta*cosPhi,
        sinTheta*sinPhi,
        cosTheta
    );
}

double BuieDistribution::getThetaMax() const
{
    return m_thetaCS;
}

double BuieDistribution::shape(double theta) const
{
    if (std::abs(theta) > m_thetaCS)
        return 0;
    return phi(theta);
}

double BuieDistribution::zenithAngle(Random& rand) const
{
	double theta;
	double value;

    do {
        if (rand.RandomDouble() < m_probabilitySD) {
            theta = rand.RandomDouble()*m_thetaSD;
            value = rand.RandomDouble()*m_heightSD;
        } else {
            theta = m_thetaSD + rand.RandomDouble()*m_deltaThetaCSSD;
            value = rand.RandomDouble()*m_heightCS;
		}
    } while (value > pdfTheta(theta));

	return theta;
}

double BuieDistribution::chiValue(double csr) const
{
    if (csr > 0.145)
        return -0.04419909985804843 + csr*(
                1.401323894233574 + csr*(
                -0.3639746714505299 + csr*(
                -0.9579768560161194 + 1.1550475450828657*csr)));
    else if (csr > 0.035)
        return 0.022652077593662934 + csr*(
               0.5252380349996234 + csr*(
               2.5484334534423887 - 0.8763755326550412*csr));
    else
        return 0.004733749294807862 + csr*(
               4.716738065192151 + csr*(
               -463.506669149804 + csr*(
               24745.88727411664 + csr*(
               -606122.7511711778 + 5521693.445014727*csr))));
}

double BuieDistribution::phi(double theta) const
{
    if (theta < m_thetaSD)
        return cos(326.*theta)/cos(308.*theta);
    else
        return m_exp*pow(theta, m_gamma);
}

double BuieDistribution::pdfTheta(double theta) const
{
    return m_alpha*phi(theta)*sin(theta);
}

// References:
// F. J. Collado and J. Guallar, "Fast and reliable flux map on cylindrical receivers," Solar Energy 169, 556–564 (2018).

// References:
// D. Buie, C.J. Dey, S. Bosi. "The effective size of the solar cone for solar concentrating systems". Solar Energy 74 (2003) 417–427.
// D. Buie, A.G. Monger, C.J. Dey. "Sunshape distributions for terrestrial solar simulations". Solar Energy 74 (2003) 113–122.

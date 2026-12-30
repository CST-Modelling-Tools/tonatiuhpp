#include "AtmosphericTransmission.h"
#include <cmath>

double ExponentialTransmission::transmission(double distance) const
{
    return exp(-m_constant*distance);
}

double PolynomialTransmission::transmission(double distance) const
{
    double d = distance/1000.;
    double t = m_a0 + m_a1*d + m_a2*d*d + m_a3*d*d*d;
    return t;
}

double MirvalTransmission::transmission(double distance) const
{
    double d = distance/1000.;
	double t;
    if (d <= 1.)
        t = 0.99321 - 0.1176*d + 0.0197*d*d;
	else
        t = exp(-0.1106*d);
    return t;
}

// Reference:
// Leary, P.L., Hankins, J.D., 1979. A user's guide for MIRVAL - a computer code for programming designs of heliostat-receiver optics for central receiver solar power plants. Sandia Laboratories Report, SAND77-8280. pp. 14.

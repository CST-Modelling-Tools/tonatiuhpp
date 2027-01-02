#pragma once
#include "libraries/TonatiuhLibraries.h"
#include "libraries/math/3D/vec3d.h"
#include "libraries/random/Random.h"

class TONATIUH_LIBRARIES SolarDistribution
{
public:
    virtual ~SolarDistribution() = default;
    virtual vec3d generateRay(Random& rand) const = 0;
    virtual double getThetaMax() const = 0;
    virtual double shape(double theta) const = 0;
};

class TONATIUH_LIBRARIES PillboxDistribution : public SolarDistribution
{
public:
    PillboxDistribution(double thetaMax, double sinThetaMax):
        m_thetaMax(thetaMax), m_sinThetaMax(sinThetaMax) {}
    vec3d generateRay(Random& rand) const override;
    double getThetaMax() const override { return m_thetaMax; }
    double shape(double theta) const override;
private:
    double m_thetaMax, m_sinThetaMax;
};

class TONATIUH_LIBRARIES GaussianDistribution : public SolarDistribution
{
public:
    explicit GaussianDistribution(double sigma = 2.51e-3) { updateSigma(sigma); }
    void updateSigma(double sigma);
    // Preserve the cached rejection envelope and current authored parameter.
    GaussianDistribution withSigma(double sigma) const;
    vec3d generateRay(Random& rand) const override;
    double getThetaMax() const override;
    double shape(double theta) const override;
private:
    double zenithAngle(Random& rand) const;
    double pdfTheta(double theta) const;
    double m_sigma, m_thetaMax, m_h;
};

class TONATIUH_LIBRARIES BuieDistribution : public SolarDistribution
{
public:
    explicit BuieDistribution(double csr = 0.02) { updateState(csr); }
    void updateState(double csrValue);
    vec3d generateRay(Random& rand) const override;
    double getThetaMax() const override;
    double shape(double theta) const override;
private:
    double chiValue(double csr) const;
    double phi(double theta) const;
    double pdfTheta(double theta) const;
    double zenithAngle(Random& rand) const;
    double m_chi, m_k, m_gamma, m_exp;
    double m_thetaSD, m_thetaCS, m_deltaThetaCSSD;
    double m_alpha, m_heightSD, m_heightCS, m_probabilitySD;
};

#pragma once
#include "libraries/TonatiuhLibraries.h"

// Physical transmission as a function of distance in metres.
class TONATIUH_LIBRARIES AtmosphericTransmission
{
public:
    virtual ~AtmosphericTransmission() = default;
    virtual double transmission(double distance) const = 0;
};

class TONATIUH_LIBRARIES VacuumTransmission : public AtmosphericTransmission
{
public:
    double transmission(double) const override { return 1.; }
};

class TONATIUH_LIBRARIES ExponentialTransmission : public AtmosphericTransmission
{
public:
    explicit ExponentialTransmission(double constant): m_constant(constant) {}
    double transmission(double distance) const override;
private:
    double m_constant;
};

class TONATIUH_LIBRARIES PolynomialTransmission : public AtmosphericTransmission
{
public:
    PolynomialTransmission(double a0, double a1, double a2, double a3):
        m_a0(a0), m_a1(a1), m_a2(a2), m_a3(a3) {}
    double transmission(double distance) const override;
private:
    double m_a0, m_a1, m_a2, m_a3;
};

class TONATIUH_LIBRARIES MirvalTransmission : public AtmosphericTransmission
{
public:
    double transmission(double distance) const override;
};

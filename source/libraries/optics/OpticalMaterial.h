#pragma once

#include "libraries/TonatiuhLibraries.h"
#include "libraries/math/3D/vec3d.h"
#include "libraries/optics/MaterialInteraction.h"

class Random;
class Ray;

// View of the analytical hit frame. No shape identity, scene node or
// renderer geometry is needed by optical material models.
struct OpticalSurfaceFrame
{
    const vec3d& point;
    const vec3d& dpdu;
    const vec3d& dpdv;
    const vec3d& normal;
};

struct MaterialProbabilities {
    double specular = 0.;
    double diffuse = 0.;
    double transmission = 0.;
    // Physical absorptivity is the nonnegative remainder.
};

struct MaterialInteractionState {
    vec3d microfacetNormal;
    double incidentIndex = 1.;
    double transmittedIndex = 1.;
    double cosineTransmitted = 0.;
};

// One nonvirtual interaction contract for all optical models.
class TONATIUH_LIBRARIES OpticalMaterial
{
public:
    virtual ~OpticalMaterial() = default;
    MaterialInteraction interact(const Ray& incoming, const OpticalSurfaceFrame& geometry,
                                 Random& random, Ray& outgoing) const;
protected:
    virtual MaterialProbabilities probabilities(
        const Ray&, const OpticalSurfaceFrame&, Random&, MaterialInteractionState&) const = 0;
    virtual void scatter(MaterialInteraction, const Ray&, const OpticalSurfaceFrame&,
                         Random&, const MaterialInteractionState&, Ray&) const = 0;
};

// Ordinals match the two existing authored Coin enums. Unknown values
// still reach the original integrity checks rather than being clamped.
enum class RoughScatterDistribution { Beckmann, Trowbridge };
enum class SlopeDistribution { pillbox, Gaussian };

class TONATIUH_LIBRARIES AbsorbingMaterial final : public OpticalMaterial
{
public:
    AbsorbingMaterial() = default;
protected:
    MaterialProbabilities probabilities(const Ray&, const OpticalSurfaceFrame&,
        Random&, MaterialInteractionState&) const override;
    void scatter(MaterialInteraction, const Ray&, const OpticalSurfaceFrame&,
        Random&, const MaterialInteractionState&, Ray&) const override;
};

class TONATIUH_LIBRARIES PassThroughMaterial final : public OpticalMaterial
{
public:
    PassThroughMaterial() = default;
protected:
    MaterialProbabilities probabilities(const Ray&, const OpticalSurfaceFrame&,
        Random&, MaterialInteractionState&) const override;
    void scatter(MaterialInteraction, const Ray&, const OpticalSurfaceFrame&,
        Random&, const MaterialInteractionState&, Ray&) const override;
};

class TONATIUH_LIBRARIES RoughOpticalMaterial final : public OpticalMaterial
{
public:
    RoughOpticalMaterial(double specular, double diffuse, int distribution, double roughness):
        m_specular(specular), m_diffuse(diffuse), m_distribution(distribution), m_roughness(roughness) {}
protected:
    MaterialProbabilities probabilities(const Ray&, const OpticalSurfaceFrame&,
        Random&, MaterialInteractionState&) const override;
    void scatter(MaterialInteraction, const Ray&, const OpticalSurfaceFrame&,
        Random&, const MaterialInteractionState&, Ray&) const override;
private:
    double m_specular, m_diffuse;
    int m_distribution;
    double m_roughness;
};

class TONATIUH_LIBRARIES FresnelOpticalMaterial final : public OpticalMaterial
{
public:
    FresnelOpticalMaterial(double nFront, double nBack, int distribution, double slope):
        m_nFront(nFront), m_nBack(nBack), m_distribution(distribution), m_slope(slope) {}
protected:
    MaterialProbabilities probabilities(const Ray&, const OpticalSurfaceFrame&,
        Random&, MaterialInteractionState&) const override;
    void scatter(MaterialInteraction, const Ray&, const OpticalSurfaceFrame&,
        Random&, const MaterialInteractionState&, Ray&) const override;
private:
    double m_nFront, m_nBack;
    int m_distribution;
    double m_slope;
};

class TONATIUH_LIBRARIES SpecularOpticalMaterial final : public OpticalMaterial
{
public:
    SpecularOpticalMaterial(double reflectivity, int distribution, double slope):
        m_reflectivity(reflectivity), m_distribution(distribution), m_slope(slope) {}
protected:
    MaterialProbabilities probabilities(const Ray&, const OpticalSurfaceFrame&,
        Random&, MaterialInteractionState&) const override;
    void scatter(MaterialInteraction, const Ray&, const OpticalSurfaceFrame&,
        Random&, const MaterialInteractionState&, Ray&) const override;
private:
    double m_reflectivity;
    int m_distribution;
    double m_slope;
};

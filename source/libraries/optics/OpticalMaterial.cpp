#include "OpticalMaterial.h"

#include "libraries/math/3D/Ray.h"
#include "libraries/random/Random.h"
#include "libraries/random/RussianRoulette.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
vec3d sampleSlopeNormal(double sigma, int distribution, const OpticalSurfaceFrame& dg,
                         Random& rand, const char* invalidDistribution)
{
    vec3d normal;
    if (sigma > 0.) {
        if (distribution == static_cast<int>(SlopeDistribution::pillbox)) {
            const double phi = gcf::TwoPi*rand.RandomDouble();
            const double sinTheta = std::sin(sigma)*std::sqrt(rand.RandomDouble());
            const double cosTheta = std::sqrt(1. - sinTheta*sinTheta);
            normal = vec3d(sinTheta*std::cos(phi), sinTheta*std::sin(phi), cosTheta);
        } else if (distribution == static_cast<int>(SlopeDistribution::Gaussian)) {
            double u, v, s;
            do {
                u = 2.*rand.RandomDouble() - 1.;
                v = 2.*rand.RandomDouble() - 1.;
                s = u*u + v*v;
            } while (s > 1. || s == 0.);
            const double scale = sigma*std::sqrt(-2.*std::log(s)/s);
            normal = vec3d(scale*u, scale*v, 1.);
        } else {
            throw std::domain_error(
                invalidDistribution);
        }
        const vec3d vx = dg.dpdu.normalized();
        const vec3d vy = dg.dpdv.normalized();
        const vec3d vz = dg.normal.normalized();
        normal = vx*normal.x + vy*normal.y + vz*normal.z;
        normal.normalize();
    } else {
        normal = dg.normal.normalized();
    }
    return normal;
}
}

MaterialInteraction OpticalMaterial::interact(
    const Ray& incoming, const OpticalSurfaceFrame& geometry,
    Random& random, Ray& outgoing) const
{
    MaterialInteractionState state;
    const MaterialProbabilities p = probabilities(incoming, geometry, random, state);
    const auto chosen = RussianRoulette::sample(
        random, p.specular, p.diffuse, p.transmission);
    if (chosen == RussianRoulette::Outcome::Absorbed)
        return MaterialInteraction::Absorbed;

    MaterialInteraction event = MaterialInteraction::Transmission;
    if (chosen == RussianRoulette::Outcome::First)
        event = MaterialInteraction::SpecularReflection;
    else if (chosen == RussianRoulette::Outcome::Second)
        event = MaterialInteraction::DiffuseReflection;

    // The physical surface hit sets origin, not a plugin-specific convention.
    outgoing.origin = geometry.point;
    scatter(event, incoming, geometry, random, state, outgoing);
    outgoing.origin = geometry.point;

    const vec3d& d = outgoing.direction();
    const vec3d& o = outgoing.origin;
    const double normSquared = dot(d, d);
    if (!std::isfinite(o.x) || !std::isfinite(o.y) || !std::isfinite(o.z)
        || !std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.z)
        || !std::isfinite(normSquared) || normSquared <= 0.)
        throw std::domain_error(
            "Scientific integrity failure: material produced an invalid outgoing ray.");
    return event;
}

MaterialProbabilities AbsorbingMaterial::probabilities(
    const Ray&, const OpticalSurfaceFrame&, Random&, MaterialInteractionState&) const
{
    return {};
}

void AbsorbingMaterial::scatter(MaterialInteraction, const Ray&,
    const OpticalSurfaceFrame&, Random&, const MaterialInteractionState&, Ray&) const
{
    // Shared selection can never reach scattering for an ideal absorber.
    throw std::logic_error("Scientific integrity failure: absorber cannot scatter.");
}

MaterialProbabilities PassThroughMaterial::probabilities(
    const Ray&, const OpticalSurfaceFrame&, Random&, MaterialInteractionState&) const
{
    return {0., 0., 1.};
}

void PassThroughMaterial::scatter(MaterialInteraction event, const Ray& incoming,
    const OpticalSurfaceFrame&, Random&, const MaterialInteractionState&, Ray& outgoing) const
{
    if (event != MaterialInteraction::Transmission)
        throw std::logic_error("Scientific integrity failure: invalid pass-through material event.");
    outgoing.setDirection(incoming.direction());
}

// Beckmann and Trowbridge-Reitz are sampled only after the centralized
// categorical event has selected a specular reflection.
MaterialProbabilities RoughOpticalMaterial::probabilities(
    const Ray&, const OpticalSurfaceFrame&, Random&, MaterialInteractionState&) const
{
    const double alpha = m_roughness;
    if (!std::isfinite(alpha) || alpha < 0.)
        throw std::domain_error(
            "Scientific integrity failure: invalid rough-material roughness.");
    // The kernel validates diffuse + specular <= 1. The remainder absorbs.
    return {m_specular, m_diffuse, 0.};
}

void RoughOpticalMaterial::scatter(MaterialInteraction event, const Ray& rayIn,
    const OpticalSurfaceFrame& dg, Random& rand,
    const MaterialInteractionState&, Ray& rayOut) const
{
    if (event == MaterialInteraction::DiffuseReflection) {
        const double phi = gcf::TwoPi * rand.RandomDouble();
        const double sinTheta = std::sqrt(rand.RandomDouble());
        const double cosTheta = std::sqrt(1. - sinTheta*sinTheta);
        vec3d diffuseDirection(
            sinTheta*std::cos(phi), sinTheta*std::sin(phi), cosTheta);
        const vec3d vx = dg.dpdu.normalized();
        const vec3d vy = dg.dpdv.normalized();
        const vec3d vz = dg.normal.normalized();
        diffuseDirection = vx*diffuseDirection.x
            + vy*diffuseDirection.y + vz*diffuseDirection.z;
        diffuseDirection.normalize();
        if (dot(rayIn.direction(), vz) > 0.)
            diffuseDirection = -diffuseDirection;
        rayOut.setDirection(diffuseDirection);
        return;
    }
    if (event != MaterialInteraction::SpecularReflection)
        throw std::domain_error("Scientific integrity failure: invalid rough material event.");

    const double alpha = m_roughness;
    const bool incomingBelow = dot(rayIn.direction(), dg.normal) < 0.;
    // A rough-surface angular sample can point into the solid. Rejection
    // sampling conditions the scattering distribution on geometrically
    // admissible directions without changing the roulette event or R.
    // This is a phenomenological rough-scatter model, not a microfacet BRDF.
    for (int attempt = 0; attempt < 256; ++attempt) {
        vec3d normal;
        if (alpha > 0.) {
            const double phi = gcf::TwoPi * rand.RandomDouble();
            double tan2Theta = 0.;
            if (m_distribution == static_cast<int>(RoughScatterDistribution::Beckmann)) {
                tan2Theta = -gcf::pow2(alpha) * std::log(rand.RandomDouble());
            } else if (m_distribution == static_cast<int>(RoughScatterDistribution::Trowbridge)) {
                const double u = rand.RandomDouble();
                tan2Theta = gcf::pow2(alpha)*u/(1. - u);
            } else {
                throw std::domain_error(
                    "Scientific integrity failure: unsupported rough distribution.");
            }
            if (!std::isfinite(tan2Theta) || tan2Theta < 0.)
                throw std::domain_error(
                    "Scientific integrity failure: invalid rough microfacet normal.");
            const double cosTheta = 1./std::sqrt(1. + tan2Theta);
            const double sinTheta = std::sqrt(1. - cosTheta*cosTheta);
            normal = vec3d(sinTheta*std::cos(phi), sinTheta*std::sin(phi), cosTheta);
            const vec3d vx = dg.dpdu.normalized();
            const vec3d vy = dg.dpdv.normalized();
            const vec3d vz = dg.normal.normalized();
            normal = vx*normal.x + vy*normal.y + vz*normal.z;
            normal.normalize();
        } else {
            normal = dg.normal.normalized();
        }
        const vec3d reflected = rayIn.direction().reflected(normal);
        const bool outgoingBelow = dot(reflected, dg.normal) < 0.;
        if (incomingBelow != outgoingBelow) {
            rayOut.setDirection(reflected);
            return;
        }
        if (alpha == 0.)
            break;
    }
    throw std::domain_error(
        "Scientific integrity failure: no admissible rough reflection direction.");
}

MaterialProbabilities FresnelOpticalMaterial::probabilities(
    const Ray& incoming, const OpticalSurfaceFrame& dg, Random& rand,
    MaterialInteractionState& state) const
{
    const double frontIndex = m_nFront;
    const double backIndex = m_nBack;
    const double sigma = m_slope;
    if (!std::isfinite(frontIndex) || !std::isfinite(backIndex)
        || frontIndex <= 0. || backIndex <= 0.
        || !std::isfinite(sigma) || sigma < 0.)
        throw std::domain_error(
            "Scientific integrity failure: invalid Fresnel refractive index or slope.");

    vec3d normal;
    normal = sampleSlopeNormal(sigma, m_distribution, dg, rand,
        "Scientific integrity failure: unsupported Fresnel distribution.");
    const vec3d& direction = incoming.direction();
    double cosine = dot(direction, normal);
    double incidentIndex = frontIndex;
    double transmittedIndex = backIndex;
    if (cosine > 0.) {
        std::swap(incidentIndex, transmittedIndex);
        normal = -normal;
    }
    cosine = std::fabs(cosine);
    if (!std::isfinite(cosine) || cosine > 1. + 1e-10)
        throw std::domain_error(
            "Scientific integrity failure: invalid Fresnel incident cosine.");
    cosine = std::min(1., cosine);
    const double ratio = incidentIndex/transmittedIndex;
    const double sinTransmittedSquared = ratio*ratio*(1. - cosine*cosine);
    double reflectedFraction = 1.;
    double cosineTransmitted = 0.;

    if (incidentIndex == transmittedIndex) {
        // Index-matched media do not reflect even at exact grazing incidence.
        reflectedFraction = 0.;
        cosineTransmitted = cosine;
    } else if (sinTransmittedSquared < 1.) {
        cosineTransmitted = std::sqrt(1. - sinTransmittedSquared);
        const double rs =
            (incidentIndex*cosine - transmittedIndex*cosineTransmitted)
            /(incidentIndex*cosine + transmittedIndex*cosineTransmitted);
        const double rp =
            (transmittedIndex*cosine - incidentIndex*cosineTransmitted)
            /(transmittedIndex*cosine + incidentIndex*cosineTransmitted);
        reflectedFraction = (rs*rs + rp*rp)*0.5;
    }
    state.microfacetNormal = normal;
    state.incidentIndex = incidentIndex;
    state.transmittedIndex = transmittedIndex;
    state.cosineTransmitted = cosineTransmitted;
    return {reflectedFraction, 0., 1. - reflectedFraction};
}

void FresnelOpticalMaterial::scatter(MaterialInteraction event,
    const Ray& incoming, const OpticalSurfaceFrame&, Random&,
    const MaterialInteractionState& state, Ray& outgoing) const
{
    if (event == MaterialInteraction::SpecularReflection) {
        outgoing.setDirection(incoming.direction().reflected(state.microfacetNormal));
    } else if (event == MaterialInteraction::Transmission) {
        const double ratio = state.incidentIndex/state.transmittedIndex;
        outgoing.setDirection(ratio*incoming.direction().projected(state.microfacetNormal)
            - state.cosineTransmitted*state.microfacetNormal);
    } else {
        throw std::domain_error("Scientific integrity failure: invalid Fresnel event.");
    }
}

MaterialProbabilities SpecularOpticalMaterial::probabilities(
    const Ray&, const OpticalSurfaceFrame&, Random&, MaterialInteractionState&) const
{
    const double sigma = m_slope;
    if (!std::isfinite(sigma) || sigma < 0.)
        throw std::domain_error("Scientific integrity failure: invalid specular slope.");
    return {m_reflectivity, 0., 0.};
}

void SpecularOpticalMaterial::scatter(MaterialInteraction event, const Ray& incoming,
    const OpticalSurfaceFrame& dg, Random& rand,
    const MaterialInteractionState&, Ray& outgoing) const
{
    if (event != MaterialInteraction::SpecularReflection)
        throw std::domain_error("Scientific integrity failure: invalid specular event.");
    vec3d normal;
    const double sigma = m_slope;
    normal = sampleSlopeNormal(sigma, m_distribution, dg, rand,
        "Scientific integrity failure: unsupported specular distribution.");
    const vec3d reflected = incoming.direction().reflected(normal);
    const bool incomingBelow = dot(incoming.direction(), dg.normal) < 0.;
    const bool outgoingBelow = dot(reflected, dg.normal) < 0.;
    if (incomingBelow == outgoingBelow)
        throw std::domain_error(
            "Scientific integrity failure: specular reflection exits wrong hemisphere.");
    outgoing.setDirection(reflected);
}

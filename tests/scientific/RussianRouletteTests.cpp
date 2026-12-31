#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <initializer_list>
#include <vector>

#include <gtest/gtest.h>

#include "libraries/optics/OpticalMaterial.h"
#include "libraries/random/Random.h"
#include "libraries/random/StandardRandom.h"
#include "libraries/random/RussianRoulette.h"
#include "libraries/project/NativeProjectEditor.h"
#include "libraries/math/3D/Ray.h"

namespace
{
class FixedRandom final : public Random
{
public:
    explicit FixedRandom(double value): m_value(value) {}
    double RandomDouble() override { ++draws; return m_value; }
    int draws = 0;
private:
    double m_value;
};

class SequenceRandom final : public Random
{
public:
    explicit SequenceRandom(std::initializer_list<double> values): m_values(values) {}
    double RandomDouble() override
    {
        if (m_position >= m_values.size())
            throw std::logic_error("Unexpected extra random draw.");
        return m_values[m_position++];
    }
    std::size_t draws() const { return m_position; }
private:
    std::vector<double> m_values;
    std::size_t m_position = 0;
};

OpticalSurfaceFrame planarHit()
{
    static const vec3d point{2.,3.,0.}, du{1.,0.,0.}, dv{0.,1.,0.}, normal{0.,0.,1.};
    return {point,du,dv,normal};
}

Ray normalIncoming()
{
    return Ray(vec3d(2., 3., 1.), vec3d(0., 0., -1.));
}
}

TEST(RussianRouletteScience, CategoricalIntervalsUseOneDraw)
{
    FixedRandom a(0.199999), b(0.2), c(0.499999), d(0.5);
    FixedRandom e(0.599999), f(0.6);
    EXPECT_EQ(RussianRoulette::sample(a, 0.2, 0.3, 0.1), RussianRoulette::Outcome::First);
    EXPECT_EQ(RussianRoulette::sample(b, 0.2, 0.3, 0.1), RussianRoulette::Outcome::Second);
    EXPECT_EQ(RussianRoulette::sample(c, 0.2, 0.3, 0.1), RussianRoulette::Outcome::Second);
    EXPECT_EQ(RussianRoulette::sample(d, 0.2, 0.3, 0.1), RussianRoulette::Outcome::Third);
    EXPECT_EQ(RussianRoulette::sample(e, 0.2, 0.3, 0.1), RussianRoulette::Outcome::Third);
    EXPECT_EQ(RussianRoulette::sample(f, 0.2, 0.3, 0.1), RussianRoulette::Outcome::Absorbed);
    EXPECT_EQ(a.draws+b.draws+c.draws+d.draws+e.draws+f.draws, 6);
}

TEST(RussianRouletteScience, ZeroAndUnitProbabilitiesRemainExact)
{
    FixedRandom zero(0.), half(0.5);
    EXPECT_EQ(RussianRoulette::sample(zero, 0.), RussianRoulette::Outcome::Absorbed);
    EXPECT_EQ(RussianRoulette::sample(half, 1.), RussianRoulette::Outcome::First);
    EXPECT_EQ(RussianRoulette::sample(half, 0., 1.), RussianRoulette::Outcome::Second);
    EXPECT_EQ(RussianRoulette::sample(half, 0., 0., 1.), RussianRoulette::Outcome::Third);
    EXPECT_EQ(zero.draws, 1);
    EXPECT_EQ(half.draws, 3);
}

TEST(RussianRouletteScience, InvalidProbabilitiesRejectedBeforeRngUse)
{
    FixedRandom rng(0.5);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_THROW(RussianRoulette::sample(rng, -0.1), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(rng, 1.1), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(rng, nan), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(rng, inf), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(rng, 0.6, 0.5), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(rng, 0.1, 0.3, 0.7), std::domain_error);
    EXPECT_EQ(rng.draws, 0);
}

TEST(RussianRouletteScience, InvalidRandomDrawIsRejected)
{
    FixedRandom neg(-0.01), one(1.), nan(std::numeric_limits<double>::quiet_NaN());
    EXPECT_THROW(RussianRoulette::sample(neg, 0.9), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(one, 0.9), std::domain_error);
    EXPECT_THROW(RussianRoulette::sample(nan, 0.9), std::domain_error);
}

TEST(RussianRouletteScience, NinetyPercentReflectionMatchesBernoulliStatistics)
{
    StandardRandom rng(123456789ULL);
    constexpr int n = 200000;
    int reflections = 0;
    for (int k = 0; k < n; ++k)
        if (RussianRoulette::sample(rng, 0.9) == RussianRoulette::Outcome::First)
            ++reflections;
    EXPECT_NEAR(static_cast<double>(reflections)/n, 0.9, 0.004);
}

TEST(RussianRouletteScience, ThreeWayFrequenciesMatchPrescribedProbabilities)
{
    StandardRandom rng(987654321ULL);
    constexpr int n = 200000;
    std::array<int, 4> events{};
    for (int k = 0; k < n; ++k)
        ++events[static_cast<int>(RussianRoulette::sample(rng, 0.3, 0.4, 0.2))];
    EXPECT_NEAR(static_cast<double>(events[0])/n, 0.3, 0.005);
    EXPECT_NEAR(static_cast<double>(events[1])/n, 0.4, 0.005);
    EXPECT_NEAR(static_cast<double>(events[2])/n, 0.2, 0.004);
    EXPECT_NEAR(static_cast<double>(events[3])/n, 0.1, 0.004);
    EXPECT_EQ(events[0]+events[1]+events[2]+events[3], n);
}

TEST(RussianRouletteScience, RoughSpecularEventUsesOneSelectionAndCorrectOrigin)
{
    RoughOpticalMaterial rough(.2,.6,int(RoughScatterDistribution::Beckmann),0.);
    FixedRandom rng(0.1);
    Ray outgoing;
    EXPECT_EQ(rough.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::SpecularReflection);
    EXPECT_EQ(rng.draws, 1);
    EXPECT_EQ(outgoing.origin, planarHit().point);
    EXPECT_EQ(outgoing.direction(), vec3d(0., 0., 1.));
}

TEST(RussianRouletteScience, RoughDiffuseEventHasCorrectOriginAndHemisphere)
{
    RoughOpticalMaterial rough(.2,.6,int(RoughScatterDistribution::Beckmann),0.);
    FixedRandom rng(0.5);
    Ray outgoing;
    EXPECT_EQ(rough.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::DiffuseReflection);
    EXPECT_EQ(rng.draws, 3);
    EXPECT_EQ(outgoing.origin, planarHit().point);
    EXPECT_GT(dot(outgoing.direction(), planarHit().normal), 0.);
}

TEST(RussianRouletteScience, RoughAbsorptionIsAnExplicitEvent)
{
    RoughOpticalMaterial rough(.2,.6,int(RoughScatterDistribution::Beckmann),0.);
    FixedRandom rng(0.95);
    Ray outgoing;
    EXPECT_EQ(rough.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::Absorbed);
    EXPECT_EQ(rng.draws, 1);
}

TEST(RussianRouletteScience, RoughGeometricRejectionResamplesWithoutExtraRoulette)
{
    RoughOpticalMaterial rough(1.,0.,int(RoughScatterDistribution::Trowbridge),.2);
    // Categorical draw, then an inadmissible and an admissible Trowbridge
    // microfacet. The optical event remains specular throughout.
    SequenceRandom rng({0.5, 0., 0.99, 0., 0.1});
    Ray outgoing;
    EXPECT_EQ(rough.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::SpecularReflection);
    EXPECT_GT(dot(outgoing.direction(), planarHit().normal), 0.);
    EXPECT_EQ(outgoing.origin, planarHit().point);
    EXPECT_EQ(rng.draws(), 5U);
}

TEST(RussianRouletteScience, InvalidRoughParametersRejectBeforeRngUse)
{
    RoughOpticalMaterial badProbability(.3,.8,int(RoughScatterDistribution::Beckmann),0.);
    RoughOpticalMaterial badRoughness(.5,.5,int(RoughScatterDistribution::Beckmann),-.1);
    FixedRandom rng(0.5);
    Ray outgoing;
    EXPECT_THROW(badProbability.interact(normalIncoming(), planarHit(), rng, outgoing),
                 std::domain_error);
    EXPECT_THROW(badRoughness.interact(normalIncoming(), planarHit(), rng, outgoing),
                 std::domain_error);
    EXPECT_EQ(rng.draws, 0);
}

TEST(RussianRouletteScience, FresnelNormalIncidenceFourPercentAndTransmit)
{
    FresnelOpticalMaterial f(1.,1.5,int(SlopeDistribution::Gaussian),0.);
    FixedRandom reflect(0.03), transmit(0.05);
    Ray reflected, transmitted;
    EXPECT_EQ(f.interact(normalIncoming(), planarHit(), reflect, reflected),
              MaterialInteraction::SpecularReflection);
    EXPECT_EQ(f.interact(normalIncoming(), planarHit(), transmit, transmitted),
              MaterialInteraction::Transmission);
    EXPECT_EQ(reflect.draws, 1);
    EXPECT_EQ(transmit.draws, 1);
    EXPECT_EQ(reflected.direction(), vec3d(0., 0., 1.));
    EXPECT_EQ(transmitted.direction(), vec3d(0., 0., -1.));
}

TEST(RussianRouletteScience, FresnelTotalInternalReflectionIsCertain)
{
    FresnelOpticalMaterial f(1.5,1.,int(SlopeDistribution::Gaussian),0.);
    FixedRandom rng(0.99);
    Ray outgoing;
    const Ray incoming(vec3d(2., 3., 1.), vec3d(0.8, 0., -0.6));
    EXPECT_EQ(f.interact(incoming, planarHit(), rng, outgoing),
              MaterialInteraction::SpecularReflection);
    EXPECT_NEAR(outgoing.direction().x, 0.8, 1e-12);
    EXPECT_NEAR(outgoing.direction().z, 0.6, 1e-12);
}

TEST(RussianRouletteScience, IndexMatchedFresnelHasZeroReflection)
{
    FresnelOpticalMaterial f(1.,1.,int(SlopeDistribution::Gaussian),0.);
    FixedRandom rng(0.);
    Ray outgoing;
    EXPECT_EQ(f.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::Transmission);
}

TEST(RussianRouletteScience, InvalidFresnelIndexRejectsBeforeSelection)
{
    FresnelOpticalMaterial f(1.,0.,int(SlopeDistribution::Gaussian),0.);
    FixedRandom rng(0.5);
    Ray outgoing;
    EXPECT_THROW(f.interact(normalIncoming(), planarHit(), rng, outgoing),
                 std::domain_error);
    EXPECT_EQ(rng.draws, 0);
}

TEST(RussianRouletteScience, AbsorberIsAlwaysPhysicallyAbsorbed)
{
    AbsorbingMaterial absorber;
    FixedRandom rng(0.5);
    Ray outgoing;
    EXPECT_EQ(absorber.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::Absorbed);
    EXPECT_EQ(rng.draws, 1);
}

TEST(RussianRouletteScience, VirtualMaterialExplicitlyTransmits)
{
    PassThroughMaterial material;
    FixedRandom rng(0.5);
    Ray outgoing;
    EXPECT_EQ(material.interact(normalIncoming(), planarHit(), rng, outgoing),
              MaterialInteraction::Transmission);
    EXPECT_EQ(outgoing.origin, planarHit().point);
    EXPECT_EQ(outgoing.direction(), normalIncoming().direction());
}

TEST(RussianRouletteScience, TransparentAuthoredSurfaceIsExcludedFromScientificIntersections)
{
    NativeProjectEditor editor;
    QString error;
    ASSERT_TRUE(editor.loadBytes(
        "#Inventor V2.1 ascii\nTSceneKit { version \"2020\" group DEF Node TSeparatorKit { group Group { DEF Shape TShapeKit { materialRT MaterialTransparent {} } } } }",
        &error)) << error.toStdString();
    const auto& layout=editor.scientific()->layout();
    ASSERT_EQ(layout.size(),2u);
    EXPECT_FALSE(layout.node(1).material);
    auto doc=editor.snapshot(false,&error);
    ASSERT_TRUE(doc);
    doc->layout().resolvePlacements(Transform::Identity);
    auto scene=doc->prepareResolvedScene();
    PreparedIntersection hit;
    EXPECT_FALSE(scene->findNearestHit(Ray(vec3d(0.,0.,1.),vec3d(0.,0.,-1.)),hit));
}

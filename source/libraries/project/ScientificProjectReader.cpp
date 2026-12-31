#include "ScientificProjectReader.h"
#include "ProjectDocument.h"

#include <QHash>
#include <QSet>
#include <QList>
#include <QRegularExpression>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <utility>
#include "libraries/math/gcf.h"
#include "libraries/optics/OpticalMaterial.h"

namespace {
[[noreturn]] void reject(const QString& message)
{
    throw std::invalid_argument(message.toStdString());
}

enum class Kind { Word, String, Open, Close, List, End };
struct Token { Kind kind; QByteArray value; qsizetype begin = -1; qsizetype end = -1; };

struct Node;
using NodePtr = std::shared_ptr<const Node>;
struct Item {
    Token token;
    NodePtr node;
};
struct Node {
    QByteArray type;
    QByteArray name;
    std::vector<Item> items;
    qsizetype begin = -1;
    qsizetype bodyBegin = -1;
    qsizetype bodyEnd = -1;
};

// Consume the already validated project bytes, preserving quoted-vs-bare
// values. The supported grammar is intentionally smaller than Inventor.
class Parser
{
public:
    explicit Parser(const ProjectDocument& project): m_bytes(project.bytes())
    {
        for (const auto& block : project.blocks())
            if (block.delimiter == '[')
                m_listEnds.insert(block.begin, block.end);
    }
    NodePtr parse()
    {
        auto root = node(0);
        if (peek().kind != Kind::End)
            reject("Unexpected data following project root.");
        return root;
    }

private:
    Token next()
    {
        while (m_pos < m_bytes.size()) {
            const qsizetype begin = m_pos;
            const char c = m_bytes.at(m_pos++);
            if (c == '#') {
                while (m_pos < m_bytes.size() && m_bytes.at(m_pos) != '\n' && m_bytes.at(m_pos) != '\r')
                    ++m_pos;
            } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',') {
                continue;
            } else if (c == '{' || c == '}') {
                return {c == '{' ? Kind::Open : Kind::Close, QByteArray(1, c), begin, m_pos};
            } else if (c == '[') {
                // Reuse the validated structural block index; only field
                // declaration lists are accepted by the semantic schema.
                const auto end = m_listEnds.constFind(m_pos-1);
                if (end == m_listEnds.cend()) reject("Missing list block index.");
                const QByteArray raw=m_bytes.mid(m_pos,end.value()-m_pos-1);
                m_pos = end.value();
                return {Kind::List, raw, begin, m_pos};
            } else if (c == '"') {
                QByteArray value;
                while (m_pos < m_bytes.size()) {
                    const char d = m_bytes.at(m_pos++);
                    if (d == '"') return {Kind::String, value, begin, m_pos};
                    if (d == '\\') {
                        if (m_pos == m_bytes.size()) reject("Incomplete quoted value.");
                        const char e = m_bytes.at(m_pos++);
                        if (e != '"' && e != '\\')
                            reject("Unsupported string escape in authored project.");
                        value.append(e);
                    } else value.append(d);
                }
                reject("Incomplete quoted value.");
            } else if (c == ']') {
                reject("Unexpected list delimiter.");
            } else {
                const auto start = m_pos - 1;
                while (m_pos < m_bytes.size()) {
                    const char d = m_bytes.at(m_pos);
                    if (d == ' ' || d == '\t' || d == '\r' || d == '\n' ||
                        d == ',' || d == '#' || d == '{' || d == '}' ||
                        d == '[' || d == ']' || d == '"') break;
                    ++m_pos;
                }
                return {Kind::Word, m_bytes.mid(start, m_pos - start), begin, m_pos};
            }
        }
        return {Kind::End, {}};
    }

    const Token& peek()
    {
        if (!m_pending) m_pending = next();
        return *m_pending;
    }
    Token take()
    {
        if (!m_pending) return next();
        Token result = std::move(*m_pending);
        m_pending.reset();
        return result;
    }
    QByteArray word()
    {
        Token t = take();
        if (t.kind != Kind::Word) reject("Expected authored identifier.");
        return t.value;
    }

    NodePtr node(int depth)
    {
        Token first = take();
        return nodeFrom(std::move(first), depth);
    }
    NodePtr nodeFrom(Token first, int depth)
    {
        if (depth > 256 || first.kind != Kind::Word)
            reject("Invalid or excessively nested authored node.");
        if (first.value == "USE") {
            const auto name = word();
            if (m_ambiguous.contains(name) || !m_definitions.contains(name))
                reject("Unresolved or ambiguous USE: " + QString::fromUtf8(name));
            return m_definitions.value(name);
        }
        auto n = std::make_shared<Node>();
        n->begin = first.begin;
        if (first.value == "DEF") {
            n->name = word();
            n->type = word();
        } else n->type = first.value;
        const Token opening = take();
        if (opening.kind != Kind::Open)
            reject("Expected node opening brace for " + QString::fromUtf8(n->type));
        n->bodyBegin = opening.begin;
        while (peek().kind != Kind::Close) {
            Token t = take();
            if (t.kind == Kind::End || t.kind == Kind::Open)
                reject("Malformed body for " + QString::fromUtf8(n->type));
            if (t.kind == Kind::Word &&
                (t.value == "DEF" || t.value == "USE" || peek().kind == Kind::Open)) {
                n->items.push_back({{}, nodeFrom(std::move(t), depth + 1)});
            } else n->items.push_back({std::move(t), {}});
        }
        n->bodyEnd = take().end;
        if (!n->name.isEmpty()) {
            if (m_definitions.contains(n->name)) m_ambiguous.insert(n->name);
            m_definitions.insert(n->name, n);
        }
        return n;
    }

    const QByteArray& m_bytes;
    QHash<qsizetype,qsizetype> m_listEnds;
    qsizetype m_pos = 0;
    std::optional<Token> m_pending;
    QHash<QByteArray, NodePtr> m_definitions;
    QSet<QByteArray> m_ambiguous;
};

void expectType(const NodePtr& node, const QByteArray& type)
{
    if (!node || node->type != type)
        reject("Expected " + QString::fromUtf8(type));
}

// Known fields and their exact arities. -1 denotes a node, -2 a metadata
// list. An extra field is never silently discarded from a scientific node.
class Fields
{
public:
    using Schema = QHash<QByteArray, int>;
    Fields(const NodePtr& node, Schema schema)
    {
        schema.insert("fields", -2);
        for (std::size_t i = 0; i < node->items.size();) {
            const auto& key = node->items[i++];
            if (key.node || key.token.kind != Kind::Word)
                reject("Expected field name in " + QString::fromUtf8(node->type));
            const auto k = key.token.value;
            if (!schema.contains(k) || m_values.contains(k))
                reject("Unsupported or duplicate field " + QString::fromUtf8(node->type + "." + k));
            const int arity = schema.value(k);
            const auto count = static_cast<std::size_t>(arity < 0 ? 1 : arity);
            if (count > node->items.size() - i)
                reject("Missing value for " + QString::fromUtf8(k));
            std::vector<Item> values;
            for (std::size_t j = 0; j < count; ++j) {
                const auto& v = node->items[i++];
                if ((arity == -1 && !v.node) ||
                    (arity == -2 && (v.node || v.token.kind != Kind::List)) ||
                    (arity >= 0 && (v.node || (v.token.kind != Kind::Word && v.token.kind != Kind::String))))
                    reject("Unexpected value type for " + QString::fromUtf8(k));
                values.push_back(v);
            }
            m_values.insert(k, std::move(values));
        }
    }

    bool has(const QByteArray& key) const { return m_values.contains(key); }
    std::pair<qsizetype, qsizetype> scalarRange(const QByteArray& key) const
    {
        const auto values = m_values.value(key);
        if (values.empty() || values.front().node || values.back().node)
            reject("Cannot replace a non-scalar field.");
        return {values.front().token.begin, values.back().token.end};
    }
    NodePtr child(const QByteArray& key) const
    {
        if (!has(key)) return {};
        return m_values.value(key).front().node;
    }
    QByteArray atom(const QByteArray& key, const QByteArray& fallback, Kind kind = Kind::Word) const
    {
        if (!has(key)) return fallback;
        const auto v = m_values.value(key).front().token;
        if (v.kind != kind) reject("Invalid scalar type for " + QString::fromUtf8(key));
        return v.value;
    }
    double number(const QByteArray& key, double fallback, bool units = false, std::size_t index = 0) const
    {
        if (!has(key)) return fallback;
        const auto v = m_values.value(key).at(index).token;
        if (v.kind != Kind::Word) reject("Expected numeric field " + QString::fromUtf8(key));
        QByteArray value = v.value;
        double scale = 1.;
        if (units && value.endsWith('d')) { scale = gcf::degree; value.chop(1); }
        bool ok = false;
        const double result = value.toDouble(&ok)*scale;
        if (!ok || !std::isfinite(result)) reject("Invalid numeric field " + QString::fromUtf8(key));
        return result;
    }
    double floatNumber(const QByteArray& key, double fallback, std::size_t index = 0) const
    {
        const float value=static_cast<float>(number(key,fallback,false,index));
        if (!std::isfinite(value)) reject("Invalid float-authored field "+QString::fromUtf8(key));
        return value;
    }
    QByteArray list(const QByteArray& key) const
    {
        if (!has(key)) return {};
        const auto v=m_values.value(key).front().token;
        if (v.kind!=Kind::List) reject("Expected bracketed list for "+QString::fromUtf8(key));
        return v.value;
    }
    vec3d vector(const QByteArray& key, vec3d fallback) const
    {
        return {floatNumber(key, fallback.x, 0), floatNumber(key, fallback.y, 1),
                floatNumber(key, fallback.z, 2)};
    }
private:
    QHash<QByteArray, std::vector<Item>> m_values;
};

int choice(const QByteArray& value, std::initializer_list<QByteArray> names)
{
    int i = 0;
    for (const auto& name : names) {
        if (value == name) return i;
        ++i;
    }
    reject("Unsupported enumeration: " + QString::fromUtf8(value));
}

double positive(double number)
{
    if (!(number > 0.)) reject("Expected a positive scientific parameter.");
    return number;
}
double nonnegative(double number)
{
    if (number < 0.) reject("Expected a nonnegative scientific parameter.");
    return number;
}

Fields::Schema transformSchema() { return {{"translation",3},{"rotation",4},{"scale",3}}; }

Transform placement(const NodePtr& node, vec3d* authoredScale = nullptr)
{
    if (authoredScale) *authoredScale={1.,1.,1.};
    if (!node) return Transform::Identity;
    expectType(node, "TTransform");
    Fields f(node, transformSchema());
    const auto t = f.vector("translation", {0.,0.,0.});
    const auto s = f.vector("scale", {1.,1.,1.});
    if (authoredScale) *authoredScale=s;
    if (s.x == 0. || s.y == 0. || s.z == 0.) reject("Singular authored scale.");
    const auto axis = f.vector("rotation", {0.,0.,1.});
    const auto angle = f.floatNumber("rotation", 0., 3)*gcf::degree;
    if (angle != 0. && (!(axis.norm2() > 0.) || !std::isfinite(axis.norm2())))
        reject("Invalid authored rotation axis.");
    const auto r = angle == 0. ? Transform::Identity : Transform::rotate(angle, axis);
    const Transform result=Transform::translate(t)*r*Transform::scale(s.x,s.y,s.z);
    const auto direct=result.getMatrix(), inverse=result.inversed().getMatrix();
    for (int i=0;i<4;++i)
        for (int j=0;j<4;++j)
            if (!std::isfinite(direct->m[i][j]) || !std::isfinite(inverse->m[i][j]))
                reject("Nonfinite authored placement matrix.");
    return result;
}

std::shared_ptr<const SurfaceGeometry> shape(const NodePtr& n)
{
    if (!n) return std::make_shared<SurfaceGeometry>();
    if (n->type == "ShapePlanar") { Fields f(n, {}); return std::make_shared<SurfaceGeometry>(); }
    if (n->type == "ShapeSphere") { Fields f(n, {}); return std::make_shared<SphereSurfaceGeometry>(); }
    if (n->type == "ShapeCube") { Fields f(n, {}); return std::make_shared<CubeSurfaceGeometry>(); }
    if (n->type == "ShapeCylinder") {
        Fields f(n, {{"caps",1}});
        return std::make_shared<CylinderSurfaceGeometry>(choice(f.atom("caps","none"), {"none","bottom","top","both"}));
    }
    if (n->type == "ShapeCone") {
        Fields f(n, {{"dr",1}});
        return std::make_shared<ConeSurfaceGeometry>(f.number("dr",-1.));
    }
    if (n->type == "ShapeParabolic") {
        Fields f(n, {{"fX",1},{"fY",1}});
        const double x = f.number("fX",1.), y = f.number("fY",1.);
        if (x == 0. || y == 0.) reject("Zero parabolic focal length.");
        return std::make_shared<ParabolicSurfaceGeometry>(x,y);
    }
    if (n->type == "ShapeElliptic" || n->type == "ShapeHyperbolic") {
        Fields f(n, {{"aX",1},{"aY",1},{"aZ",1}});
        const double x = positive(f.number("aX",1.)), y = positive(f.number("aY",1.)), z = positive(f.number("aZ",1.));
        if (n->type == "ShapeElliptic") return std::make_shared<EllipticSurfaceGeometry>(x,y,z);
        return std::make_shared<HyperbolicSurfaceGeometry>(x,y,z);
    }
    reject("Unsupported scientific shape: " + QString::fromUtf8(n->type));
}

std::shared_ptr<const ProfileGeometry> profile(const NodePtr& n)
{
    if (!n) return std::make_shared<BoxProfileGeometry>(1.,1.);
    if (n->type == "ProfileBox") {
        Fields f(n, {{"uSize",1},{"vSize",1}});
        return std::make_shared<BoxProfileGeometry>(positive(f.number("uSize",1.,true)),positive(f.number("vSize",1.,true)));
    }
    if (n->type == "ProfileRectangular") {
        Fields f(n, {{"uMin",1},{"uMax",1},{"vMin",1},{"vMax",1}});
        double u0=f.number("uMin",-.5,true), u1=f.number("uMax",.5,true);
        double v0=f.number("vMin",-.5,true), v1=f.number("vMax",.5,true);
        if (!(u0 < u1 && v0 < v1)) reject("Invalid rectangular profile limits.");
        return std::make_shared<RectangularProfileGeometry>(u0,u1,v0,v1);
    }
    if (n->type == "ProfileCircular") {
        Fields f(n, {{"rMin",1},{"rMax",1},{"phiMin",1},{"phiMax",1}});
        double r0=nonnegative(f.number("rMin",0.)), r1=positive(f.number("rMax",1.));
        double p0=f.number("phiMin",-180.*gcf::degree,true), p1=f.number("phiMax",180.*gcf::degree,true);
        if (!(r0 < r1 && p0 < p1)) reject("Invalid circular profile limits.");
        return std::make_shared<CircularProfileGeometry>(r0,r1,p0,p1);
    }
    if (n->type == "ProfileRegular") {
        Fields f(n, {{"r",1},{"n",1}});
        double count = f.number("n",6.);
        if (count < 3. || count > 100000. || std::floor(count) != count) reject("Invalid polygon side count.");
        return std::make_shared<RegularProfileGeometry>(positive(f.number("r",1.)),static_cast<int>(count));
    }
    if (n->type == "ProfileTriangle") {
        Fields f(n, {{"a",2},{"b",2},{"c",2}});
        const vec2d a(f.floatNumber("a",.5,0),f.floatNumber("a",-.5,1));
        const vec2d b(f.floatNumber("b",-.5,0),f.floatNumber("b",.5,1));
        const vec2d c(f.floatNumber("c",-.5,0),f.floatNumber("c",-.5,1));
        const vec2d ac=a-c, bc=b-c;
        const double determinant=cross(ac,bc);
        if (!std::isfinite(determinant) || determinant==0.) reject("Degenerate triangle profile.");
        Box2D box;
        box.expand(a); box.expand(b); box.expand(c);
        return std::make_shared<TriangleProfileGeometry>(ac,bc,c,determinant,box);
    }
    if (n->type == "ProfilePolygon") {
        Fields f(n, {{"points",-2}});
        QPolygonF polygon;
        if (f.has("points")) {
            // MFVec2f is a float-authored field. Preserve its storage precision.
            const auto values=QString::fromUtf8(f.list("points")).split(
                QRegularExpression("[,\\s]+"),Qt::SkipEmptyParts);
            if (values.size()<6 || values.size()%2!=0 || values.size()>200000)
                reject("Invalid polygon point list.");
            for (qsizetype i=0;i<values.size();i+=2) {
                bool xOk=false,yOk=false;
                const float x=values[i].toFloat(&xOk), y=values[i+1].toFloat(&yOk);
                if (!xOk || !yOk || !std::isfinite(x) || !std::isfinite(y))
                    reject("Unsupported or invalid polygon point value.");
                polygon.append(QPointF(x,y));
            }
        } else {
            polygon << QPointF(0.,0.) << QPointF(.5,0.) << QPointF(.5,.5)
                    << QPointF(-.5,.5) << QPointF(-.5,-.5) << QPointF(0.,-.5);
        }
        Box2D box;
        for (const auto& point : polygon) box.expand(vec2d(point.x(),point.y()));
        if (!(box.area()>0.)) reject("Degenerate polygon profile bounds.");
        return std::make_shared<PolygonProfileGeometry>(polygon,box);
    }
    reject("Unsupported scientific profile: " + QString::fromUtf8(n->type));
}

std::shared_ptr<const OpticalMaterial> material(const NodePtr& n)
{
    if (!n) return std::make_shared<AbsorbingMaterial>();
    if (n->type == "MaterialAbsorber") { Fields f(n, {}); return std::make_shared<AbsorbingMaterial>(); }
    if (n->type == "MaterialTransparent") { Fields f(n, {}); return {}; } // legacy non-intersecting leaf
    if (n->type == "MaterialVirtual") { Fields f(n, {}); return std::make_shared<PassThroughMaterial>(); }
    if (n->type == "MaterialSpecular") {
        Fields f(n, {{"reflectivity",1},{"distribution",1},{"slope",1}});
        const double reflectivity = nonnegative(f.number("reflectivity",.95));
        if (reflectivity > 1.) reject("Invalid specular reflectivity.");
        return std::make_shared<SpecularOpticalMaterial>(reflectivity,
            choice(f.atom("distribution","Gaussian"), {"pillbox","Gaussian"}),nonnegative(f.number("slope",.002)));
    }
    if (n->type == "MaterialFresnelUnpolarized") {
        Fields f(n, {{"nFront",1},{"nBack",1},{"distribution",1},{"slope",1}});
        return std::make_shared<FresnelOpticalMaterial>(positive(f.number("nFront",1.)),positive(f.number("nBack",1.5)),
            choice(f.atom("distribution","Gaussian"), {"pillbox","Gaussian"}),nonnegative(f.number("slope",.002)));
    }
    if (n->type == "MaterialRough") {
        Fields f(n, {{"specular",1},{"diffuse",1},{"distribution",1},{"roughness",1}});
        double s=nonnegative(f.number("specular",0.)), d=nonnegative(f.number("diffuse",1.));
        if (s+d > 1.) reject("Invalid rough material probabilities.");
        return std::make_shared<RoughOpticalMaterial>(s,d,choice(f.atom("distribution","Beckmann"),{"Beckmann","Trowbridge"}),nonnegative(f.number("roughness",0.)));
    }
    reject("Unsupported optical material: " + QString::fromUtf8(n->type));
}

std::shared_ptr<const SolarDistribution> solar(const NodePtr& n)
{
    if (!n || n->type == "SunShapePillbox") {
        double theta=4.65e-3;
        if (n) { Fields f(n, {{"thetaMax",1}}); theta=nonnegative(f.number("thetaMax",theta)); }
        if (theta > gcf::pi/2.) reject("Invalid sun angular radius.");
        return std::make_shared<PillboxDistribution>(theta,std::sin(theta));
    }
    if (n->type == "SunGaussian") {
        Fields f(n, {{"sigma",1}});
        double sigma=positive(f.number("sigma",2.51e-3));
        if (sigma>gcf::pi/20.) reject("Gaussian solar extent exceeds a hemisphere.");
        return std::make_shared<GaussianDistribution>(sigma);
    }
    if (n->type == "SunBuie") {
        Fields f(n, {{"csr",1}});
        const double csr=positive(f.number("csr",.02));
        if (csr < .000001 || csr > .849) reject("Circumsolar ratio outside the legacy Buie range.");
        return std::make_shared<BuieDistribution>(csr);
    }
    reject("Unsupported sun distribution: " + QString::fromUtf8(n->type));
}

std::shared_ptr<const AtmosphericTransmission> air(const NodePtr& n)
{
    if (!n) return {};
    if (n->type == "AirVacuum") { Fields f(n, {}); return {}; }
    if (n->type == "AirExponential") {
        Fields f(n, {{"constant",1}});
        return std::make_shared<ExponentialTransmission>(nonnegative(f.number("constant",.001)));
    }
    if (n->type == "AirMirval") { Fields f(n, {}); return std::make_shared<MirvalTransmission>(); }
    if (n->type == "AirPolynomial") {
        Fields f(n, {{"coefficients",1},{"a0",1},{"a1",1},{"a2",1},{"a3",1}});
        if (f.atom("coefficients","Custom") != "Custom")
            reject("Polynomial preset evaluation is not supported by the independent reader.");
        return std::make_shared<PolynomialTransmission>(f.number("a0",1.),f.number("a1",0.),f.number("a2",0.),f.number("a3",0.));
    }
    reject("Unsupported atmospheric transmission: " + QString::fromUtf8(n->type));
}

ScientificWorld world(const NodePtr& n)
{
    ScientificWorld result;
    double azimuth=0., elevation=90.;
    NodePtr sun;
    if (n) {
        expectType(n,"WorldKit");
        Fields f(n, {{"sun",-1},{"air",-1},{"location",-1},{"terrain",-1},{"camera",-1}});
        if (auto location=f.child("location")) expectType(location,"LocationNode");
        if (auto terrain=f.child("terrain")) expectType(terrain,"TerrainKit");
        if (auto camera=f.child("camera")) expectType(camera,"TCameraKit");
        sun=f.child("sun");
        if (auto a=f.child("air")) {
            expectType(a,"AirKit");
            Fields af(a, {{"transmission",-1}});
            result.air=air(af.child("transmission"));
        }
    }
    NodePtr distribution;
    if (sun) {
        expectType(sun,"SunKit");
        Fields f(sun, {{"position",-1},{"shape",-1},{"aperture",-1}});
        distribution=f.child("shape");
        if (auto p=f.child("position")) {
            expectType(p,"SunPosition");
            Fields pf(p, {{"azimuth",1},{"elevation",1},{"irradiance",1},{"trackable",1}});
            azimuth=pf.number("azimuth",0.);
            elevation=pf.number("elevation",90.);
            result.irradiance=nonnegative(pf.number("irradiance",1000.));
            result.trackable=choice(pf.atom("trackable","TRUE"), {"FALSE","TRUE"})!=0;
        }
        if (auto a=f.child("aperture")) {
            expectType(a,"SunAperture");
            Fields af(a, {{"disabledNodes",1}});
            result.disabledPaths=QString::fromUtf8(af.atom("disabledNodes",{},Kind::String)).split(';',Qt::SkipEmptyParts);
        }
    }
    if (elevation < -90. || elevation > 90.) reject("Invalid solar elevation.");
    // Native double-precision transforms using the existing numerical
    // implementation, not a reconstruction of Coin's quaternion arithmetic.
    result.worldToSun=(Transform::rotateZ(-azimuth*gcf::degree)*
                       Transform::rotateX((90.+elevation)*gcf::degree)).inversed();
    result.solar=solar(distribution);
    return result;
}

vec2d pair(const Fields& f, const QByteArray& key, const vec2d& fallback)
{
    return {f.floatNumber(key,fallback.x,0), f.floatNumber(key,fallback.y,1)};
}

vec3d validDirection(const vec3d& direction)
{
    if (!(direction.norm2()>0.) || !std::isfinite(direction.norm2()))
        reject("Invalid tracker axis or facet normal.");
    return direction;
}

ArmatureJoint joint(const Fields& f, const QByteArray& prefix,
                    const vec3d& shiftDefault, const vec3d& axisDefault)
{
    const vec2d limits=pair(f,prefix+"Angles",{-90.,90.})*gcf::degree;
    return ArmatureJoint(f.vector(prefix+"Shift",shiftDefault),
        validDirection(f.vector(prefix+"Axis",axisDefault)),
        IntervalPeriodic(limits.x,limits.y));
}

ScientificTrackerInput trackerInput(const Fields& f, std::size_t occurrence)
{
    ScientificTrackerInput input;
    input.occurrence=occurrence;
    input.enabled=choice(f.atom("enabled","TRUE"), {"FALSE","TRUE"})!=0;
    f.atom("shape",{},Kind::String); // visual mesh, not scientific geometry
    auto armature=f.child("armature");
    input.primary=ArmatureJoint({0.,0.,1.},{0.,0.,-1.});
    input.secondary=ArmatureJoint({0.,0.,0.},{1.,0.,0.});
    // A present secondary binding indicates the two-axis solver. The
    // occurrence itself is bound only after the parent group is built.
    input.secondaryGroup=0;
    if (armature) {
        const bool oneAxis=armature->type=="TrackerArmature1A";
        const bool drives=armature->type=="TrackerArmature2AwD";
        if (!oneAxis && !drives && armature->type!="TrackerArmature2A")
            reject("Unsupported tracker armature: "+QString::fromUtf8(armature->type));
        Fields::Schema schema={{"primaryShift",3},{"primaryAxis",3},{"primaryAngles",2},
                               {"facetShift",3},{"facetNormal",3}};
        if (oneAxis) schema.insert("angleDefault",1);
        else {
            schema.insert("secondaryShift",3);
            schema.insert("secondaryAxis",3);
            schema.insert("secondaryAngles",2);
            schema.insert("anglesDefault",2);
        }
        if (drives) {
            schema.insert("drivePrimaryR",3);
            schema.insert("drivePrimaryP",3);
            schema.insert("driveSecondaryP",3);
            schema.insert("driveSecondaryS",3);
        }
        Fields a(armature,std::move(schema));
        input.primary=joint(a,"primary",{0.,0.,1.},oneAxis?vec3d::UnitY:-vec3d::UnitZ);
        input.facet=ArmatureVertex(a.vector("facetShift",vec3d::Zero),
            validDirection(a.vector("facetNormal",vec3d::UnitZ)));
        if (oneAxis) {
            input.secondaryGroup.reset();
            input.defaults={a.floatNumber("angleDefault",0.),0.};
            if (!(cross(input.primary.axis,input.facet.normal).norm2()>1e-20))
                reject("Degenerate one-axis facet normal.");
        } else {
            input.secondary=joint(a,"secondary",vec3d::Zero,vec3d::UnitX);
            input.defaults=pair(a,"anglesDefault",{0.,0.});
        }
        // Drive endpoints affect only the hidden presentation mesh in the
        // legacy implementation. Validate their scalar data, but do not
        // insert the presentation mesh into the ray-tracing hierarchy.
        if (drives) {
            a.vector("drivePrimaryR",{0.,0.,1.});
            a.vector("drivePrimaryP",{0.,.1,1.});
            a.vector("driveSecondaryP",{0.,.2,1.});
            a.vector("driveSecondaryS",{0.,.3,1.});
        }
    }
    if (auto t=f.child("target")) {
        expectType(t,"TrackerTarget");
        Fields target(t,{{"aimingType",1},{"aimingPoint",3},{"angles",2}});
        input.aim=choice(target.atom("aimingType","global"),{"local","global"})==0?
            TrackerAim::Local:TrackerAim::Global;
        input.aimingPoint=target.vector("aimingPoint",{0.,0.,100.});
        pair(target,"angles",{0.,0.}); // validate persisted result, not a solver seed
    }
    return input;
}

class LayoutImporter
{
public:
    explicit LayoutImporter(ScientificProjectReader::TrackerPolicy trackers, QString target = {}):
        m_trackers(trackers), m_target(std::move(target)) {}
    const std::vector<NodePtr>& matches() const { return m_matches; }
    std::vector<ScientificLayout::Node> build(const NodePtr& root)
    {
        expectType(root,"TSeparatorKit");
        if (root->name.isEmpty())
            reject("Explicitly named scientific layout root required.");
        append(root, "/", true, 0);
        return std::move(m_nodes);
    }
    std::optional<std::vector<ScientificTrackerInput>> takeTrackerInputs()
    {
        if (m_storedTrackers) return std::nullopt;
        return std::move(m_inputs);
    }
private:
    std::size_t firstGroup(std::size_t parent) const
    {
        for (auto child : m_nodes[parent].children)
            if (m_nodes[child].kind==ScientificLayout::Kind::Group) return child;
        reject("Enabled tracker requires an authored joint group.");
    }

    void bindTrackers(std::size_t parent)
    {
        bool enabled=false;
        for (auto child : m_nodes[parent].children) {
            const auto found=m_trackerIndices.constFind(child);
            if (found==m_trackerIndices.cend()) continue;
            auto& tracker=m_inputs[found.value()];
            if (tracker.enabled && enabled)
                reject("Multiple enabled trackers bound to the same parent are unsupported.");
            enabled=enabled || tracker.enabled;
            tracker.primaryGroup=firstGroup(parent);
            tracker.primaryScale=m_scales.value(tracker.primaryGroup);
            if (tracker.secondaryGroup) {
                tracker.secondaryGroup=firstGroup(tracker.primaryGroup);
                tracker.secondaryScale=m_scales.value(*tracker.secondaryGroup);
            }
        }
    }

    template<class Resource, class Factory>
    std::shared_ptr<const Resource> resource(const NodePtr& n,
        QHash<const Node*, std::shared_ptr<const Resource>>& cache, Factory factory)
    {
        if (cache.contains(n.get())) return cache.value(n.get());
        auto r=factory(n);
        cache.insert(n.get(),r);
        return r;
    }
    std::size_t append(const NodePtr& n, const QString& parent, bool root, int depth)
    {
        if (depth > 256 || m_nodes.size() >= 1000000)
            reject("Scientific hierarchy exceeds supported expansion budget.");
        ScientificLayout::Node item;
        if (n->name.contains('+'))
            reject("Generated DEF aliases in scientific occurrence names are not yet supported.");
        const QString defaultName = root ? "Node" : n->type == "TShapeKit" ? "Shape" : "";
        item.path=parent+"/"+(n->name.isEmpty()?defaultName:QString::fromUtf8(n->name));
        const auto index=m_nodes.size();
        if (!m_target.isEmpty() && item.path == m_target) m_matches.push_back(n);
        if (n->type == "TShapeKit") {
            Fields f(n, {{"shapeRT",-1},{"profileRT",-1},{"materialRT",-1},{"material",-1}});
            if (auto visual=f.child("material")) expectType(visual,"MaterialGL");
            item.kind=ScientificLayout::Kind::Surface;
            item.shape=resource(f.child("shapeRT"), m_shapes, shape);
            item.profile=resource(f.child("profileRT"),m_profiles,profile);
            item.material=resource(f.child("materialRT"),m_materials,material);
            item.localBox=item.shape->getBox(item.profile.get());
            if (!isFinitePreparedBox(item.localBox)) reject("Invalid analytical bounds.");
            item.apertureEligible=true;
            m_nodes.push_back(std::move(item));
            return index;
        }
        if (n->type == "TrackerKit" &&
            m_trackers != ScientificProjectReader::TrackerPolicy::Reject) {
            if (m_trackers == ScientificProjectReader::TrackerPolicy::UpdateTrackers) {
                if (m_seenMutable.contains(n.get()))
                    reject("Shared tracker occurrences require legacy loading for an active update.");
                m_seenMutable.insert(n.get());
                Fields tracker(n,{{"armature",-1},{"target",-1},{"enabled",1},{"shape",1}});
                if (auto target=tracker.child("target")) {
                    if (m_seenMutable.contains(target.get()))
                        reject("Shared tracker targets require legacy loading for an active update.");
                    m_seenMutable.insert(target.get());
                }
                m_trackerIndices.insert(index,m_inputs.size());
                m_inputs.push_back(trackerInput(tracker,index));
            } else {
                // Stored-placement policy retains compatibility with the
                // preceding milestone; tracker semantics are not interpreted.
                Fields f(n, {{"armature",-1},{"target",-1},{"enabled",1},{"shape",1}});
                choice(f.atom("enabled","TRUE"), {"FALSE","TRUE"});
                f.atom("shape",{},Kind::String);
                m_storedTrackers=true;
            }
            item.kind=ScientificLayout::Kind::Other;
            m_nodes.push_back(std::move(item));
            return index;
        }
        if (n->type != "TSeparatorKit")
            reject("Unsupported scientific layout node (tracker updates, arrays or extensions require legacy loading): "+QString::fromUtf8(n->type));
        Fields f(n, {{"transform",-1},{"group",-1}});
        item.kind=ScientificLayout::Kind::Group;
        if (m_trackers==ScientificProjectReader::TrackerPolicy::UpdateTrackers) {
            if (m_seenMutable.contains(n.get()))
                reject("Shared group occurrences require legacy loading for an active update.");
            m_seenMutable.insert(n.get());
            auto transform=f.child("transform");
            if (transform) {
                if (m_seenMutable.contains(transform.get()))
                    reject("Shared authored transforms require legacy loading for an active update.");
                m_seenMutable.insert(transform.get());
            }
            vec3d scale;
            item.localTransform=placement(transform,&scale);
            m_scales.insert(index,scale);
        } else item.localTransform=placement(f.child("transform"));
        m_nodes.push_back(std::move(item));
        if (auto group=f.child("group")) {
            expectType(group,"Group");
            for (std::size_t i=0; i<group->items.size(); ++i) {
                const auto& child=group->items[i];
                if (!child.node && i==0 && child.token.kind==Kind::Word &&
                    child.token.value=="fields" && group->items.size()>1 &&
                    !group->items[1].node && group->items[1].token.kind==Kind::List) {
                    ++i;
                    continue;
                }
                if (!child.node) reject("Unsupported group metadata or non-node child.");
                const auto childIndex=append(child.node,m_nodes[index].path,false,depth+1);
                m_nodes[index].children.push_back(childIndex);
            }
        }
        if (m_trackers==ScientificProjectReader::TrackerPolicy::UpdateTrackers)
            bindTrackers(index);
        return index;
    }

    ScientificProjectReader::TrackerPolicy m_trackers;
    QString m_target;
    std::vector<NodePtr> m_matches;
    bool m_storedTrackers=false;
    QSet<const Node*> m_seenMutable;
    QHash<std::size_t,std::size_t> m_trackerIndices;
    QHash<std::size_t,vec3d> m_scales;
    std::vector<ScientificTrackerInput> m_inputs;
    std::vector<ScientificLayout::Node> m_nodes;
    QHash<const Node*,std::shared_ptr<const SurfaceGeometry>> m_shapes;
    QHash<const Node*,std::shared_ptr<const ProfileGeometry>> m_profiles;
    QHash<const Node*,std::shared_ptr<const OpticalMaterial>> m_materials;
};
// Edits never implicitly modify shared definitions. The supported parser
// resolves USE references to the original node; count expanded references
// (including a shared ancestor) before touching its authored bytes.
int occurrencesOf(const NodePtr& root, const Node* target, int& budget)
{
    if (--budget < 0) reject("Authored edit exceeds reference traversal budget.");
    int count = root.get() == target ? 1 : 0;
    for (const auto& item : root->items) {
        if (item.node) count += occurrencesOf(item.node, target, budget);
        if (count > 1) return count;
    }
    return count;
}
void countReferences(const NodePtr& root, QHash<const Node*,int>& counts, int& budget)
{
    if (--budget < 0) reject("Authored edit exceeds reference traversal budget.");
    auto& count = counts[root.get()];
    if (count < 2) ++count;
    for (const auto& item : root->items)
        if (item.node) countReferences(item.node, counts, budget);
}
void checkUniqueSubtree(const NodePtr& node, const QHash<const Node*,int>& counts)
{
    if (counts.value(node.get()) != 1)
        reject("Cannot replace a body containing shared definitions or references.");
    for (const auto& item : node->items)
        if (item.node) checkUniqueSubtree(item.node, counts);
}
NodePtr editableNode(const NodePtr& root, const QString& path)
{
    Fields scene(root, {{"version",1},{"world",-1},{"group",-1}});
    LayoutImporter importer(ScientificProjectReader::TrackerPolicy::UseStoredPlacements, path);
    importer.build(scene.child("group"));
    if (importer.matches().size() != 1)
        reject("Expected one unambiguous authored occurrence: " + path);
    const auto node = importer.matches().front();
    int budget = 4000000;
    if (occurrencesOf(root, node.get(), budget) != 1)
        reject("Shared definition cannot be edited implicitly; make the occurrence unique first.");
    return node;
}
std::unique_ptr<ScientificDocument> commitEdit(ProjectDocument& project,
    QByteArray bytes, QString* error)
{
    ProjectDocument candidate;
    if (!candidate.parse(bytes, error)) return {};
    auto document = ScientificProjectReader::interpret(candidate, error,
        ScientificProjectReader::TrackerPolicy::UseStoredPlacements);
    if (!document) return {};
    // Also resolve physical placements, validating the composed hierarchy.
    document->layout().resolvePlacements(Transform::Identity);
    project = std::move(candidate);
    return document;
}
} // namespace

std::unique_ptr<ScientificDocument> ScientificProjectReader::interpret(
    const ProjectDocument& project, QString* error, TrackerPolicy trackers)
{
    try {
        if (!project.isValid()) reject("No validated ASCII project.");
        auto root=Parser(project).parse();
        expectType(root,"TSceneKit");
        if (!root->name.isEmpty()) reject("Named top-level scene roots require legacy loading.");
        Fields f(root, {{"version",1},{"world",-1},{"group",-1}});
        if (f.atom("version","2020",Kind::String)!="2020") reject("Unsupported project version.");
        LayoutImporter importer(trackers);
        auto document=std::make_unique<ScientificDocument>(importer.build(f.child("group")));
        document->setWorld(world(f.child("world")));
        document->setTrackerInputs(importer.takeTrackerInputs());
        if (trackers==TrackerPolicy::UpdateTrackers) document->updateTrackers();
        if (error) error->clear();
        return document;
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}

std::unique_ptr<ScientificDocument> ScientificProjectReader::read(
    const QString& fileName, QString* error, TrackerPolicy trackers)
{
    ProjectDocument project;
    if (!project.read(fileName,error)) return {};
    return interpret(project,error,trackers);
}


std::unique_ptr<ScientificDocument> ScientificProjectReader::replaceNodeBody(
    ProjectDocument& project, const QString& path, const QByteArray& body, QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        const auto root = Parser(project).parse();
        const auto target = editableNode(root, path);
        QHash<const Node*,int> counts;
        int budget = 4000000;
        countReferences(root, counts, budget);
        checkUniqueSubtree(target, counts);
        // Use the lossless structural block replacement contract, including
        // exact single-block validation; do not allow edits outside the node.
        ProjectDocument candidate = project;
        std::optional<std::size_t> block;
        for (std::size_t i = 0; i < project.blocks().size(); ++i)
            if (project.blocks()[i].begin == target->bodyBegin) { block = i; break; }
        if (!block || !candidate.replaceBlock(*block, body, error)) return {};
        return commitEdit(project, candidate.bytes(), error);
    } catch (const std::exception& e) {
        if (error) *error = QString::fromUtf8(e.what());
        return {};
    }
}

std::unique_ptr<ScientificDocument> ScientificProjectReader::setTransformField(
    ProjectDocument& project, const QString& path, const QString& field,
    const QString& value, QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        const auto key = field.toUtf8();
        const auto schema = transformSchema();
        if (!schema.contains(key)) reject("Unknown native transform field: " + field);
        const auto parts = value.simplified().split(' ', Qt::SkipEmptyParts);
        if (parts.size() != schema.value(key)) reject("Incorrect transform field arity.");
        for (const auto& part : parts) {
            bool ok = false;
            const double n = part.toDouble(&ok);
            if (!ok || !std::isfinite(n)) reject("Expected finite numeric transform components.");
        }
        const auto root = Parser(project).parse();
        const auto node = editableNode(root, path);
        expectType(node, "TSeparatorKit");
        Fields group(node, {{"transform",-1},{"group",-1}});
        const QByteArray numeric = parts.join(' ').toUtf8();
        QByteArray bytes = project.bytes();
        if (const auto transform = group.child("transform")) {
            int budget = 4000000;
            if (occurrencesOf(root, transform.get(), budget) != 1)
                reject("Shared transform cannot be edited implicitly.");
            expectType(transform, "TTransform");
            Fields fields(transform, schema);
            if (fields.has(key)) {
                const auto [begin,end] = fields.scalarRange(key);
                bytes.replace(begin, end - begin, numeric);
            } else bytes.insert(transform->bodyEnd - 1, " " + key + " " + numeric + " ");
        } else bytes.insert(node->bodyEnd - 1, " transform TTransform { " + key + " " + numeric + " } ");
        return commitEdit(project, std::move(bytes), error);
    } catch (const std::exception& e) {
        if (error) *error = QString::fromUtf8(e.what());
        return {};
    }
}

namespace {
QByteArray presentationKey(const ProjectDocument& project,const NodePtr& node)
{
    if (!node) return {};
    return node->type + project.bytes().mid(node->bodyBegin,node->bodyEnd-node->bodyBegin);
}
void presentationNodes(const ProjectDocument& project,const NodePtr& node,NativePresentationInfo& result)
{
    NativePresentationInfo::Occurrence entry;
    entry.begin=node->bodyBegin;
    entry.end=node->bodyEnd;
    if (node->type=="TShapeKit") {
        Fields f(node,{{"shapeRT",-1},{"profileRT",-1},{"materialRT",-1},{"material",-1}});
        const auto shape=f.child("shapeRT"), profile=f.child("profileRT"), material=f.child("materialRT");
        entry.shapeType=shape ? QString::fromUtf8(shape->type) : QStringLiteral("ShapePlanar");
        entry.profileKey=presentationKey(project,profile);
        entry.meshKey=presentationKey(project,shape)+'\0'+entry.profileKey;
        if (auto visual=f.child("material")) {
            Fields style(visual,{{"ambientColor",3},{"diffuseColor",3},{"specularColor",3},
                {"emissiveColor",3},{"shininess",1},{"transparency",1},{"reverseNormals",1}});
            entry.ambient=style.vector("ambientColor",entry.ambient);
            entry.diffuse=style.vector("diffuseColor",entry.diffuse);
            entry.specular=style.vector("specularColor",entry.specular);
            entry.emissive=style.vector("emissiveColor",entry.emissive);
            entry.shininess=style.floatNumber("shininess",entry.shininess);
            entry.transparency=style.floatNumber("transparency",0);
            entry.reverseNormals=choice(style.atom("reverseNormals","FALSE"),{"FALSE","TRUE"})!=0;
        }
        entry.mirror=material && material->type=="MaterialSpecular" && entry.transparency==0;
        entry.meshKey.append(entry.reverseNormals?'R':'F');
    } else if (node->type=="TrackerKit") {
        Fields f(node,{{"armature",-1},{"target",-1},{"enabled",1},{"shape",1}});
        if (!f.atom("shape",{},Kind::String).isEmpty()) reject("Tracker display mesh requires compatibility GUI.");
        entry.trackerEnabled=choice(f.atom("enabled","TRUE"),{"FALSE","TRUE"})!=0;
    }
    result.occurrences.push_back(std::move(entry));
    if (node->type=="TSeparatorKit") {
        Fields f(node,{{"transform",-1},{"group",-1}});
        if (auto group=f.child("group"))
            for (const auto& child:group->items)
                if (child.node) presentationNodes(project,child.node,result);
    }
}
vec3d doubleVector(const Fields& f,const QByteArray& key,vec3d defaults)
{
    return {f.number(key,defaults.x,false,0),f.number(key,defaults.y,false,1),f.number(key,defaults.z,false,2)};
}
}
bool ScientificProjectReader::presentation(const ProjectDocument& project, NativePresentationInfo& result, QString* error)
{
    try {
        if (!project.isValid()) reject("No validated project.");
        NativePresentationInfo candidate;
        auto root=Parser(project).parse();
        expectType(root,"TSceneKit");
        Fields f(root,{{"version",1},{"world",-1},{"group",-1}});
        if (auto n=f.child("world")) {
            Fields w(n,{{"sun",-1},{"air",-1},{"location",-1},{"terrain",-1},{"camera",-1}});
            if (auto sun=w.child("sun")) {
                Fields sf(sun,{{"position",-1},{"shape",-1},{"aperture",-1}});
                if (auto pos=sf.child("position")) {
                    Fields p(pos,{{"azimuth",1},{"elevation",1},{"irradiance",1},{"trackable",1}});
                    candidate.azimuth=p.number("azimuth",0);
                    candidate.elevation=p.number("elevation",90);
                }
            }
            if (auto terrain=w.child("terrain")) {
                Fields t(terrain,{{"grid",-1}});
                if (auto node=t.child("grid")) {
                    Fields g(node,{{"min",3},{"max",3},{"steps",3},{"divisions",3},{"file",1},{"fill",1},{"grid",1}});
                    if (!g.atom("file",{},Kind::String).isEmpty()) reject("File-backed terrain requires compatibility GUI.");
                    candidate.min=doubleVector(g,"min",candidate.min);
                    candidate.max=doubleVector(g,"max",candidate.max);
                    candidate.steps=doubleVector(g,"steps",candidate.steps);
                    candidate.fill=choice(g.atom("fill","TRUE"),{"FALSE","TRUE"})!=0;
                    candidate.grid=choice(g.atom("grid","TRUE"),{"FALSE","TRUE"})!=0;
                    for (int i=0;i<3;++i) {
                        const double v=g.number("divisions",5,false,i);
                        if (v<1 || v>2147483647. || std::floor(v)!=v) reject("Invalid grid divisions.");
                        candidate.divisions[i]=int(v);
                    }
                }
            }
            if (auto camera=w.child("camera")) {
                Fields c(camera,{{"position",3},{"rotation",2},{"perspective",1},{"angle",1},{"orthographicHeight",1}});
                candidate.hasCamera=true;
                candidate.position=c.vector("position",{0,0,10});
                candidate.cameraAzimuth=c.floatNumber("rotation",0,0);
                candidate.cameraElevation=c.floatNumber("rotation",0,1);
                candidate.perspective=choice(c.atom("perspective","TRUE"),{"FALSE","TRUE"})!=0;
                candidate.angle=c.floatNumber("angle",30);
                candidate.orthographicHeight=c.floatNumber("orthographicHeight",1000);
            }
        }
        const auto layout=f.child("group");
        if (!layout) reject("Missing layout.");
        presentationNodes(project,layout,candidate);
        result=std::move(candidate);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return false;
    }
}

std::unique_ptr<ScientificDocument> ScientificProjectReader::appendChild(
    ProjectDocument& project,const QString& parent,const QString& name,
    const QByteArray& type,const QByteArray& body,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        if (!QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(name).hasMatch())
            reject("Use a nonempty identifier for the node name.");
        if (type!="TSeparatorKit" && type!="TShapeKit" && type!="TrackerKit")
            reject("Unsupported authored child type.");
        const QByteArray source="DEF "+name.toUtf8()+" "+type+" "+body;
        // Parse the proposed complete node in isolation so an extra sibling
        // or a reference to a foreign definition cannot enter through body text.
        ProjectDocument fragment;
        if (!fragment.parse("#Inventor V2.1 ascii\n"+source,error)) return {};
        const auto fragmentNode=Parser(fragment).parse();
        expectType(fragmentNode,type);
        const auto root=Parser(project).parse();
        const auto parentNode=editableNode(root,parent);
        expectType(parentNode,"TSeparatorKit");
        Fields f(parentNode,{{"transform",-1},{"group",-1}});
        QByteArray bytes=project.bytes();
        if (const auto group=f.child("group")) {
            int budget=4000000;
            if (occurrencesOf(root,group.get(),budget)!=1) reject("Shared child list cannot be edited.");
            for (const auto& item:group->items) {
                if (!item.node) continue;
                const auto existing=item.node->name.isEmpty() && item.node->type=="TShapeKit" ?
                    QByteArray("Shape") : item.node->name;
                if (existing==name.toUtf8()) reject("A child with this name already exists.");
            }
            bytes.insert(group->bodyEnd-1,"\n"+source+"\n");
        } else bytes.insert(parentNode->bodyEnd-1,"\n group Group {\n"+source+"\n }\n");
        return commitEdit(project,std::move(bytes),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}
std::unique_ptr<ScientificDocument> ScientificProjectReader::removeNode(
    ProjectDocument& project,const QString& path,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        const auto root=Parser(project).parse();
        const auto target=editableNode(root,path);
        Fields scene(root,{{"version",1},{"world",-1},{"group",-1}});
        if (target==scene.child("group")) reject("The layout root cannot be removed.");
        QHash<const Node*,int> counts;
        int budget=4000000;
        countReferences(root,counts,budget);
        checkUniqueSubtree(target,counts);
        QByteArray bytes=project.bytes();
        bytes.remove(target->begin,target->bodyEnd-target->begin);
        return commitEdit(project,std::move(bytes),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}
bool ScientificProjectReader::copyNode(const ProjectDocument& project,const QString& path,
    QByteArray& type,QByteArray& body,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        const auto root=Parser(project).parse();
        const auto target=editableNode(root,path);
        QHash<const Node*,int> counts;
        int budget=4000000;
        countReferences(root,counts,budget);
        checkUniqueSubtree(target,counts);
        type=target->type;
        body=project.bytes().mid(target->bodyBegin,target->bodyEnd-target->bodyBegin);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return false;
    }
}
std::unique_ptr<ScientificDocument> ScientificProjectReader::setWorldCamera(
    ProjectDocument& project,const QByteArray& body,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        ProjectDocument fragment;
        if (!fragment.parse("#Inventor V2.1 ascii\nTCameraKit "+body,error)) return {};
        const auto candidate=Parser(fragment).parse();
        expectType(candidate,"TCameraKit");
        Fields camera(candidate,{{"position",3},{"rotation",2},{"angle",1},{"perspective",1},{"orthographicHeight",1}});
        camera.vector("position",{0,0,10});
        camera.floatNumber("rotation",0,0);
        camera.floatNumber("rotation",0,1);
        choice(camera.atom("perspective","TRUE"),{"FALSE","TRUE"});
        const double angle=camera.floatNumber("angle",30);
        const double height=camera.floatNumber("orthographicHeight",1000);
        if (angle<=0 || angle>=180 || height<0.001 || height>1e9) reject("Invalid saved camera dimensions.");
        const auto root=Parser(project).parse();
        Fields scene(root,{{"version",1},{"world",-1},{"group",-1}});
        QByteArray bytes=project.bytes();
        if (auto world=scene.child("world")) {
            int worldBudget=4000000;
            if (occurrencesOf(root,world.get(),worldBudget)!=1) reject("Shared world cannot be edited.");
            Fields fields(world,{{"sun",-1},{"air",-1},{"location",-1},{"terrain",-1},{"camera",-1}});
            if (auto previous=fields.child("camera")) {
                int budget=4000000;
                if (occurrencesOf(root,previous.get(),budget)!=1) reject("Shared camera cannot be edited.");
                bytes.replace(previous->bodyBegin,previous->bodyEnd-previous->bodyBegin,body);
            } else bytes.insert(world->bodyEnd-1,"\n camera TCameraKit "+body+"\n");
        } else bytes.insert(root->bodyEnd-1,"\n world WorldKit { camera TCameraKit "+body+" }\n");
        return commitEdit(project,std::move(bytes),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}

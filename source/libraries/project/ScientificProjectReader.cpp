#include "ScientificProjectReader.h"
#include "ProjectDocument.h"

#include <QHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <sstream>
#include <QJSEngine>
#include "libraries/DistMesh/PolygonMesh.h"
#include "libraries/geometry/TriangleMeshGeometry.h"
#include "libraries/auxiliary/tiny_obj_loader.h"
#include <QSet>
#include <QList>
#include <QRegularExpression>
#include <algorithm>
#include <array>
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
    qsizetype referenceBegin=-1, referenceEnd=-1;
};
struct Node {
    QByteArray type;
    QByteArray name;
    std::vector<Item> items;
    qsizetype begin = -1;
    qsizetype typeBegin = -1;
    qsizetype nameBegin = -1, nameEnd = -1;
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
            const auto name=take();
            if (name.kind!=Kind::Word) reject("Expected DEF name.");
            n->name=name.value;
            n->nameBegin=name.begin; n->nameEnd=name.end;
            n->typeBegin = peek().begin;
            n->type = word();
        } else {
            n->typeBegin = first.begin;
            n->type = first.value;
        }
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
                const auto referenceBegin=t.value=="USE"?t.begin:qsizetype(-1);
                const auto child=nodeFrom(std::move(t), depth + 1);
                n->items.push_back({{},child,referenceBegin,referenceBegin>=0?m_pos:qsizetype(-1)});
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

// Canonical authored defaults for supported native components. The project
// interpreter and property editor read the same values; absent fields remain
// absent in saved documents. Values use the existing ASCII field syntax.
using DefaultFields = QMap<QByteArray,QByteArray>;
const DefaultFields& componentDefaults(const QByteArray& type)
{
    static const DefaultFields primary={{"primaryShift","0 0 1"},{"primaryAxis","0 0 -1"},{"primaryAngles","-90 90"},
        {"facetShift","0 0 0"},{"facetNormal","0 0 1"},{"secondaryShift","0 0 0"},{"secondaryAxis","1 0 0"},
        {"secondaryAngles","-90 90"},{"anglesDefault","0 0"}};
    static const QHash<QByteArray,DefaultFields> defaults={
        {"TSeparatorKit",{{"transform","TTransform {}"}}},
        {"TShapeKit",{{"shapeRT","ShapePlanar {}"},{"profileRT","ProfileBox {}"},{"materialRT","MaterialAbsorber {}"},{"material","MaterialGL {}"}}},
        {"TrackerKit",{{"enabled","TRUE"},{"shape","\"\""},{"armature","TrackerArmature2A {}"},{"target","TrackerTarget {}"}}},
        {"WorldKit",{{"sun","SunKit {}"},{"air","AirKit {}"},{"location","LocationNode {}"},{"terrain","TerrainKit {}"},{"camera","TCameraKit {}"}}},
        {"TTransform",{{"translation","0 0 0"},{"rotation","0 0 1 0"},{"scale","1 1 1"}}},
        {"ShapeCylinder",{{"caps","none"}}},
        {"ShapeCone",{{"dr","-1"}}},
        {"ShapeParabolic",{{"fX","1"},{"fY","1"}}},
        {"ShapeElliptic",{{"aX","1"},{"aY","1"},{"aZ","1"}}},
        {"ShapeHyperbolic",{{"aX","1"},{"aY","1"},{"aZ","1"}}},
        {"ShapeMesh",{{"file","\"\""},{"group","\"\""}}},
        {"ShapeFunctionXYZ",{{"functionX","\"u\""},{"functionY","\"v\""},{"functionZ","\"(u*u+v*v)/4\""},{"dims","10 10"}}},
        {"ShapeFunctionZ",{{"functionZ","\"(x*x+y*y)/4\""},{"dims","10 10"}}},
        {"ShapeMapN",{{"dims","2 2"},{"xLimits","-0.5 0.5"},{"yLimits","-0.5 0.5"},{"normals","[ 0 0 1, 0 0 1, 0 0 1, 0 0 1 ]"}}},
        {"ProfileBox",{{"uSize","1"},{"vSize","1"}}},
        {"ProfileRectangular",{{"uMin","-0.5"},{"uMax","0.5"},{"vMin","-0.5"},{"vMax","0.5"}}},
        {"ProfileCircular",{{"rMin","0"},{"rMax","1"},{"phiMin","-180d"},{"phiMax","180d"}}},
        {"ProfileRegular",{{"r","1"},{"n","6"}}},
        {"ProfileTriangle",{{"a","0.5 -0.5"},{"b","-0.5 0.5"},{"c","-0.5 -0.5"}}},
        {"ProfilePolygon",{{"points","[ 0 0, 0.5 0, 0.5 0.5, -0.5 0.5, -0.5 -0.5, 0 -0.5 ]"}}},
        {"MaterialSpecular",{{"reflectivity","0.95"},{"distribution","Gaussian"},{"slope","0.002"}}},
        {"MaterialFresnelUnpolarized",{{"nFront","1"},{"nBack","1.5"},{"distribution","Gaussian"},{"slope","0.002"}}},
        {"MaterialRough",{{"specular","0"},{"diffuse","1"},{"distribution","Beckmann"},{"roughness","0"}}},
        {"MaterialGL",{{"ambientColor","0.3 0.4 0.5"},{"diffuseColor","0.3 0.3 0.3"},{"specularColor","0.1 0.1 0.1"},
            {"emissiveColor","0 0 0"},{"shininess","0.1"},{"transparency","0"},{"reverseNormals","FALSE"}}},
        {"TrackerTarget",{{"aimingType","global"},{"aimingPoint","0 0 100"},{"angles","0 0"}}},
        {"TrackerArmature1A",{{"primaryShift","0 0 1"},{"primaryAxis","0 1 0"},{"primaryAngles","-90 90"},
            {"facetShift","0 0 0"},{"facetNormal","0 0 1"},{"angleDefault","0"}}},
        {"TrackerArmature2A",primary},
        {"TrackerArmature2AwD",{{"primaryShift","0 0 1"},{"primaryAxis","0 0 -1"},{"primaryAngles","-90 90"},
            {"facetShift","0 0 0"},{"facetNormal","0 0 1"},{"secondaryShift","0 0 0"},{"secondaryAxis","1 0 0"},
            {"secondaryAngles","-90 90"},{"anglesDefault","0 0"},{"drivePrimaryR","0 0 1"},{"drivePrimaryP","0 0.1 1"},
            {"driveSecondaryP","0 0.2 1"},{"driveSecondaryS","0 0.3 1"}}},
        {"SunKit",{{"position","SunPosition {}"},{"shape","SunShapePillbox {}"},{"aperture","SunAperture {}"}}},
        {"SunPosition",{{"azimuth","0"},{"elevation","90"},{"irradiance","1000"},{"trackable","TRUE"}}},
        {"SunAperture",{{"disabledNodes","\"\""}}},
        {"SunShapePillbox",{{"thetaMax","0.00465"}}},
        {"SunGaussian",{{"sigma","0.00251"}}},
        {"SunBuie",{{"csr","0.02"}}},
        {"AirKit",{{"transmission","AirVacuum {}"}}},
        {"AirExponential",{{"constant","0.001"}}},
        {"AirPolynomial",{{"coefficients","Custom"},{"a0","1"},{"a1","0"},{"a2","0"},{"a3","0"}}},
        {"LocationNode",{{"name","\"\""},{"longitude","0"},{"latitude","0"}}},
        {"TerrainKit",{{"grid","GridNode {}"}}},
        {"GridNode",{{"min","-10 -10 0"},{"max","10 10 0"},{"steps","1 1 1"},{"divisions","5 5 5"},
            {"file","\"\""},{"fill","TRUE"},{"grid","TRUE"}}},
        {"TCameraKit",{{"position","0 0 10"},{"rotation","0 0"},{"perspective","TRUE"},{"angle","30"},{"orthographicHeight","1000"}}}
    };
    static const DefaultFields empty;
    const auto it=defaults.constFind(type);
    return it==defaults.cend()?empty:it.value();
}

// Known fields and their exact arities. -1 denotes a node, -2 a metadata
// list. An extra field is never silently discarded from a scientific node.
class Fields
{
public:
    using Schema = QHash<QByteArray, int>;
    Fields(const NodePtr& node, Schema schema): m_type(node->type)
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
    static double parseNumber(QByteArray value,bool units,const QByteArray& key)
    {
        double scale = 1.;
        if (units && value.endsWith('d')) { scale = gcf::degree; value.chop(1); }
        bool ok = false;
        const double result = value.toDouble(&ok)*scale;
        if (!ok || !std::isfinite(result)) reject("Invalid numeric field " + QString::fromUtf8(key));
        return result;
    }
    QByteArray list(const QByteArray& key) const
    {
        if (!has(key)) return {};
        const auto v=m_values.value(key).front().token;
        if (v.kind!=Kind::List) reject("Expected bracketed list for "+QString::fromUtf8(key));
        return v.value;
    }
    QByteArray parameterDefault(const QByteArray& key) const
    {
        const auto value=componentDefaults(m_type).value(key);
        if (value.isEmpty()) reject("Missing native component default: "+QString::fromUtf8(m_type+"."+key));
        return value;
    }
    double parameterNumber(const QByteArray& key,bool units=false,std::size_t index=0) const
    {
        if (has(key)) {
            const auto v=m_values.value(key).at(index).token;
            if (v.kind!=Kind::Word) reject("Expected numeric field "+QString::fromUtf8(key));
            return parseNumber(v.value,units,key);
        }
        const auto values=parameterDefault(key).split(' ');
        if (index>=std::size_t(values.size())) reject("Invalid native default arity.");
        return parseNumber(values.at(qsizetype(index)),units,key);
    }
    double parameterFloat(const QByteArray& key,std::size_t index=0) const
    {
        const float value=static_cast<float>(parameterNumber(key,false,index));
        if (!std::isfinite(value)) reject("Invalid float-authored field "+QString::fromUtf8(key));
        return value;
    }
    vec3d parameterVector(const QByteArray& key) const
    {
        return {parameterFloat(key,0),parameterFloat(key,1),parameterFloat(key,2)};
    }
    QByteArray parameterAtom(const QByteArray& key,Kind kind=Kind::Word) const
    {
        if (has(key)) return atom(key,{},kind);
        const auto value=parameterDefault(key);
        if (kind==Kind::String) {
            if (value.size()<2 || !value.startsWith('"') || !value.endsWith('"'))
                reject("Invalid string default.");
            return value.mid(1,value.size()-2);
        }
        return value;
    }
    QByteArray parameterList(const QByteArray& key) const
    {
        if (has(key)) return list(key);
        const auto value=parameterDefault(key);
        if (!value.startsWith('[') || !value.endsWith(']')) reject("Invalid list default.");
        return value.mid(1,value.size()-2);
    }
private:
    QByteArray m_type;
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
    const auto t = f.parameterVector("translation");
    const auto s = f.parameterVector("scale");
    if (authoredScale) *authoredScale=s;
    if (s.x == 0. || s.y == 0. || s.z == 0.) reject("Singular authored scale.");
    const auto axis = f.parameterVector("rotation");
    const auto angle = f.parameterFloat("rotation",3)*gcf::degree;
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

// Use the existing OBJ parser and numerical mesh; no graphical scene
// participates in scientific intersections. Qt file IO handles Unicode paths.
std::shared_ptr<const SurfaceGeometry> objShape(const NodePtr& node,const QString& assetDirectory)
{
    Fields f(node,{{"file",1},{"group",1}});
    const auto name=QString::fromUtf8(f.parameterAtom("file",Kind::String));
    const auto group=f.parameterAtom("group",Kind::String);
    if (name.isEmpty() || (QDir::isRelativePath(name) && assetDirectory.isEmpty()))
        reject("OBJ geometry needs an existing project-relative or absolute file.");
    const auto path=QDir(assetDirectory).absoluteFilePath(name);
    QFile file(path);
    if (QFileInfo(path).suffix().compare("obj",Qt::CaseInsensitive)!=0 ||
        !file.open(QIODevice::ReadOnly) || file.size()>512LL*1024*1024)
        reject("Cannot read OBJ geometry: "+path);
    const auto data=file.readAll();
    if (file.error()!=QFileDevice::NoError) reject("Cannot read OBJ data: "+path);
    std::istringstream input(std::string(data.constData(),std::size_t(data.size())));
    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warning,error;
    if (!tinyobj::LoadObj(&attrib,&shapes,&materials,&warning,&error,&input,nullptr,true))
        reject("Invalid OBJ geometry: "+QString::fromStdString(error));
    std::vector<MeshTriangle> triangles;
    for (const auto& shape:shapes) {
        if (!group.isEmpty() && group!=QByteArray::fromStdString(shape.name)) continue;
        std::size_t offset=0;
        for (auto count:shape.mesh.num_face_vertices) {
            if (count!=3 || offset+3>shape.mesh.indices.size()) reject("OBJ triangulation failed.");
            vec3d points[3],normals[3];
            for (int j=0;j<3;++j) {
                const auto index=shape.mesh.indices[offset+j];
                if (index.vertex_index<0 || index.normal_index<0 ||
                    (std::size_t(index.vertex_index)+1)*3>attrib.vertices.size() ||
                    (std::size_t(index.normal_index)+1)*3>attrib.normals.size())
                    reject("OBJ requires valid per-vertex normals and vertex indices.");
                points[j]=vec3d(&attrib.vertices[3*index.vertex_index]);
                normals[j]=vec3d(&attrib.normals[3*index.normal_index]);
                if (!std::isfinite(points[j].x)||!std::isfinite(points[j].y)||!std::isfinite(points[j].z)||
                    !std::isfinite(normals[j].x)||!std::isfinite(normals[j].y)||!std::isfinite(normals[j].z)||
                    normals[j].norm()==0.) reject("OBJ contains invalid positions or normals.");
            }
            if (cross(points[1]-points[0],points[2]-points[0]).norm()==0.)
                reject("Degenerate OBJ triangle.");
            triangles.emplace_back(points[0],points[1],points[2],normals[0],normals[1],normals[2]);
            offset+=3;
        }
    }
    if (triangles.empty()) reject("OBJ group has no triangles.");
    return std::make_shared<TriangleMeshGeometry>(std::move(triangles));
}
std::shared_ptr<const SurfaceGeometry> normalMapShape(const NodePtr& node)
{
    Fields f(node,{{"normals",-2},{"dims",2},{"xLimits",2},{"yLimits",2}});
    const auto nx=f.parameterNumber("dims",false,0),ny=f.parameterNumber("dims",false,1);
    if (nx<2 || ny<2 || nx*ny>10000000 || std::floor(nx)!=nx || std::floor(ny)!=ny)
        reject("Invalid normal map dimensions.");
    const auto x0=f.parameterFloat("xLimits",0),x1=f.parameterFloat("xLimits",1);
    const auto y0=f.parameterFloat("yLimits",0),y1=f.parameterFloat("yLimits",1);
    if (!(x0<x1 && y0<y1)) reject("Invalid normal map limits.");
    Matrix2D<vec3d> normals{int(nx),int(ny)};
    if (!f.has("normals") && (nx!=2 || ny!=2)) reject("Missing normal map values.");
    {
        const auto values=QString::fromUtf8(f.parameterList("normals")).split(QRegularExpression("[,\\s]+"),Qt::SkipEmptyParts);
        if (values.size()!=3*qsizetype(nx*ny)) reject("Normal map size does not match dimensions.");
        for (qsizetype i=0;i<normals.data().size();++i) {
            bool ok[3];
            vec3d n{values[3*i].toFloat(&ok[0]),values[3*i+1].toFloat(&ok[1]),values[3*i+2].toFloat(&ok[2])};
            if (!ok[0] || !ok[1] || !ok[2] || !std::isfinite(n.x)||!std::isfinite(n.y)||!std::isfinite(n.z)||n.norm()==0.)
                reject("Invalid normal map vector.");
            normals.data()[i]=n;
        }
    }
    return std::make_shared<MapNSurfaceGeometry>(normals,Grid(Interval(x0,x1),int(nx)-1),Grid(Interval(y0,y1),int(ny)-1));
}
// The previous expression shapes sampled their authored profile in float
// storage, built finite-difference normals and traced the resulting triangles.
// Retain that numerical contract with the existing Qt expression engine and
// existing mesh/BVH, rather than inventing a new intersection algorithm.
vec3d authoredFloat(vec3d v) {
    const vec3d result{float(v.x),float(v.y),float(v.z)};
    if (!std::isfinite(result.x)||!std::isfinite(result.y)||!std::isfinite(result.z))
        reject("Nonfinite evaluated surface geometry.");
    return result;
}
struct FunctionSurfaceEvaluator {
    QJSValue x,y,z;
    bool xyz=false;
    static double evaluate(QJSValue& function,double u,double v) {
        const auto value=function.call({QJSValue(u),QJSValue(v)});
        if (value.isError() || !value.isNumber() || !std::isfinite(value.toNumber()))
            reject("Invalid evaluated surface function.");
        return value.toNumber();
    }
    vec3d point(double u,double v) {
        return {xyz?evaluate(x,u,v):u,xyz?evaluate(y,u,v):v,evaluate(z,u,v)};
    }
};
std::shared_ptr<const SurfaceGeometry> functionShape(const NodePtr& node,const ProfileGeometry& profile,const NodePtr& visual)
{
    const bool xyz=node->type=="ShapeFunctionXYZ";
    Fields f(node,xyz?Fields::Schema{{"functionX",1},{"functionY",1},{"functionZ",1},{"dims",2}}:
        Fields::Schema{{"functionZ",1},{"dims",2}});
    const auto nx=f.parameterNumber("dims",false,0),ny=f.parameterNumber("dims",false,1);
    if (nx<2 || ny<2 || nx*ny>1000000 || std::floor(nx)!=nx || std::floor(ny)!=ny)
        reject("Invalid function surface mesh dimensions.");
    int ni=int(nx),nj=int(ny);
    const auto bounds=profile.getBox();
    const auto extent=bounds.size();
    const double ru=extent.x/(nx-1),rv=extent.y/(ny-1);
    double resolution=std::min(ru,rv);
    if (!(ru>0 && rv>0)) reject("Invalid function profile extent.");
    std::vector<vec2d> uv;
    std::vector<std::array<std::size_t,3>> faces;
    if (const auto* polygon=dynamic_cast<const PolygonProfileGeometry*>(&profile)) {
        const auto& p=polygon->polygon();
        for (qsizetype i=0;i<p.size();++i) {
            const auto edge=p[i]-p[(i+1)%p.size()];
            resolution=std::min(resolution,0.3*std::hypot(edge.x(),edge.y()));
        }
        if (!(resolution>0) || extent.x*extent.y/(resolution*resolution)>1000000)
            reject("Function polygon mesh exceeds supported resolution.");
        PolygonMesh mesh(p);
        if (!mesh.makeMesh(resolution)) reject("Function polygon meshing failed.");
        for (const auto& v:mesh.getPoints()) uv.push_back(v);
        for (const auto& t:mesh.getTriangles()) faces.push_back({std::size_t(t.a),std::size_t(t.b),std::size_t(t.c)});
    } else {
        const auto* circle=dynamic_cast<const CircularProfileGeometry*>(&profile);
        const auto* regular=dynamic_cast<const RegularProfileGeometry*>(&profile);
        const auto* triangleProfile=dynamic_cast<const TriangleProfileGeometry*>(&profile);
        if (circle) { nj=ni; ni=1+int(std::ceil(48*(circle->endAngle()-circle->startAngle())/gcf::TwoPi)); }
        else if (regular) { nj=ni; ni=regular->sides()+1; }
        if (ni<2 || nj<2 || std::size_t(ni)*nj>1000000) reject("Function profile mesh exceeds supported resolution.");
        for (int i=0;i<ni;++i) for (int j=0;j<nj;++j) {
            const double u=double(i)/(ni-1),v=double(j)/(nj-1);
            vec2d p;
            if (circle) {
                const double angle=gcf::lerp(circle->startAngle(),circle->endAngle(),u);
                const double r=gcf::lerp(circle->innerRadius(),circle->outerRadius(),v);
                p={r*std::cos(angle),r*std::sin(angle)};
            } else if (regular) {
                const double step=gcf::TwoPi/regular->sides();
                const double angle=i*step-(step/2+90*gcf::degree);
                const double r=j*regular->radius()/(nj-1);
                p={r*std::cos(angle),r*std::sin(angle)};
            } else if (triangleProfile) {
                const auto c=triangleProfile->vertexC();
                p=c+u*(triangleProfile->vertexA()-c)+v*(1-u)*(triangleProfile->vertexB()-c);
            } else if (dynamic_cast<const BoxProfileGeometry*>(&profile)) p={(u-.5)*extent.x,(v-.5)*extent.y};
            else p={gcf::lerp(bounds.min().x,bounds.max().x,u),gcf::lerp(bounds.min().y,bounds.max().y,v)};
            uv.push_back(p);
        }
        for (int i=0;i<ni-1;++i) for (int j=0;j<nj-1;++j) {
            const std::size_t a=std::size_t(i)*nj+j,b=a+nj;
            faces.push_back({a,b,b+1}); faces.push_back({a,b+1,a+1});
        }
    }
    bool reverse=false;
    if (visual) {
        Fields style(visual,{{"ambientColor",3},{"diffuseColor",3},{"specularColor",3},{"emissiveColor",3},
            {"shininess",1},{"transparency",1},{"reverseNormals",1}});
        reverse=choice(style.parameterAtom("reverseNormals"),{"FALSE","TRUE"})!=0;
    }
    QJSEngine engine;
    FunctionSurfaceEvaluator evaluator;
    evaluator.xyz=xyz;
    if (xyz) {
        evaluator.x=engine.evaluate("(function(u,v){return "+QString::fromUtf8(f.parameterAtom("functionX",Kind::String))+";})");
        evaluator.y=engine.evaluate("(function(u,v){return "+QString::fromUtf8(f.parameterAtom("functionY",Kind::String))+";})");
    }
    evaluator.z=engine.evaluate(QString("(function(%1){return %2;})")
        .arg(QString::fromLatin1(xyz?"u,v":"x,y")).arg(QString::fromUtf8(f.parameterAtom("functionZ",Kind::String))));
    if (!evaluator.z.isCallable() || (xyz && (!evaluator.x.isCallable() || !evaluator.y.isCallable())))
        reject("Invalid authored surface function.");
    std::vector<vec3d> points,normals;
    points.reserve(uv.size()); normals.reserve(uv.size());
    const double hu=xyz?ru/100:resolution/100,hv=xyz?rv/100:resolution/100;
    for (const auto& p:uv) {
        const double u=float(p.x),v=float(p.y);
        points.push_back(authoredFloat(evaluator.point(u,v)));
        vec3d normal;
        if (xyz) {
            const auto du=(evaluator.point(u+hu,v)-evaluator.point(u-hu,v))/(2*hu);
            const auto dv=(evaluator.point(u,v+hv)-evaluator.point(u,v-hv))/(2*hv);
            normal=cross(du,dv);
        } else {
            const double dx=(FunctionSurfaceEvaluator::evaluate(evaluator.z,u+hu,v)-FunctionSurfaceEvaluator::evaluate(evaluator.z,u-hu,v))/(2*hu);
            const double dy=(FunctionSurfaceEvaluator::evaluate(evaluator.z,u,v+hv)-FunctionSurfaceEvaluator::evaluate(evaluator.z,u,v-hv))/(2*hv);
            normal={-dx,-dy,1};
        }
        if (!(normal.norm()>0)) reject("Degenerate surface function normal.");
        normal.normalize();
        normals.push_back(authoredFloat(reverse?-normal:normal));
    }
    std::vector<MeshTriangle> triangles;
    for (const auto& t:faces) {
        const auto a=t[0],b=t[1],c=t[2];
        if (a>=points.size() || b>=points.size() || c>=points.size()) reject("Invalid function mesh topology.");
        if (cross(points[b]-points[a],points[c]-points[a]).norm()==0) continue;
        triangles.emplace_back(points[a],points[b],points[c],normals[a],normals[b],normals[c]);
    }
    if (triangles.empty()) reject("Function mesh contains no nondegenerate triangles.");
    return std::make_shared<TriangleMeshGeometry>(std::move(triangles));
}
std::shared_ptr<const SurfaceGeometry> shape(const NodePtr& n)
{
    if (!n) return std::make_shared<SurfaceGeometry>();
    if (n->type == "ShapePlanar") { Fields f(n, {}); return std::make_shared<SurfaceGeometry>(); }
    if (n->type == "ShapeSphere") { Fields f(n, {}); return std::make_shared<SphereSurfaceGeometry>(); }
    if (n->type == "ShapeCube") { Fields f(n, {}); return std::make_shared<CubeSurfaceGeometry>(); }
    if (n->type == "ShapeCylinder") {
        Fields f(n, {{"caps",1}});
        return std::make_shared<CylinderSurfaceGeometry>(choice(f.parameterAtom("caps"), {"none","bottom","top","both"}));
    }
    if (n->type == "ShapeCone") {
        Fields f(n, {{"dr",1}});
        return std::make_shared<ConeSurfaceGeometry>(f.parameterNumber("dr"));
    }
    if (n->type == "ShapeParabolic") {
        Fields f(n, {{"fX",1},{"fY",1}});
        const double x = f.parameterNumber("fX"), y = f.parameterNumber("fY");
        if (x == 0. || y == 0.) reject("Zero parabolic focal length.");
        return std::make_shared<ParabolicSurfaceGeometry>(x,y);
    }
    if (n->type == "ShapeElliptic" || n->type == "ShapeHyperbolic") {
        Fields f(n, {{"aX",1},{"aY",1},{"aZ",1}});
        const double x = positive(f.parameterNumber("aX")), y = positive(f.parameterNumber("aY")), z = positive(f.parameterNumber("aZ"));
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
        return std::make_shared<BoxProfileGeometry>(positive(f.parameterNumber("uSize",true)),positive(f.parameterNumber("vSize",true)));
    }
    if (n->type == "ProfileRectangular") {
        Fields f(n, {{"uMin",1},{"uMax",1},{"vMin",1},{"vMax",1}});
        double u0=f.parameterNumber("uMin",true), u1=f.parameterNumber("uMax",true);
        double v0=f.parameterNumber("vMin",true), v1=f.parameterNumber("vMax",true);
        if (!(u0 < u1 && v0 < v1)) reject("Invalid rectangular profile limits.");
        return std::make_shared<RectangularProfileGeometry>(u0,u1,v0,v1);
    }
    if (n->type == "ProfileCircular") {
        Fields f(n, {{"rMin",1},{"rMax",1},{"phiMin",1},{"phiMax",1}});
        double r0=nonnegative(f.parameterNumber("rMin")), r1=positive(f.parameterNumber("rMax"));
        double p0=f.parameterNumber("phiMin",true), p1=f.parameterNumber("phiMax",true);
        if (!(r0 < r1 && p0 < p1)) reject("Invalid circular profile limits.");
        return std::make_shared<CircularProfileGeometry>(r0,r1,p0,p1);
    }
    if (n->type == "ProfileRegular") {
        Fields f(n, {{"r",1},{"n",1}});
        double count = f.parameterNumber("n");
        if (count < 3. || count > 100000. || std::floor(count) != count) reject("Invalid polygon side count.");
        return std::make_shared<RegularProfileGeometry>(positive(f.parameterNumber("r")),static_cast<int>(count));
    }
    if (n->type == "ProfileTriangle") {
        Fields f(n, {{"a",2},{"b",2},{"c",2}});
        const vec2d a(f.parameterFloat("a",0),f.parameterFloat("a",1));
        const vec2d b(f.parameterFloat("b",0),f.parameterFloat("b",1));
        const vec2d c(f.parameterFloat("c",0),f.parameterFloat("c",1));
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
        {
            // MFVec2f is a float-authored field. Preserve its storage precision.
            const auto values=QString::fromUtf8(f.parameterList("points")).split(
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
        const double reflectivity = nonnegative(f.parameterNumber("reflectivity"));
        if (reflectivity > 1.) reject("Invalid specular reflectivity.");
        return std::make_shared<SpecularOpticalMaterial>(reflectivity,
            choice(f.parameterAtom("distribution"), {"pillbox","Gaussian"}),nonnegative(f.parameterNumber("slope")));
    }
    if (n->type == "MaterialFresnelUnpolarized") {
        Fields f(n, {{"nFront",1},{"nBack",1},{"distribution",1},{"slope",1}});
        return std::make_shared<FresnelOpticalMaterial>(positive(f.parameterNumber("nFront")),positive(f.parameterNumber("nBack")),
            choice(f.parameterAtom("distribution"), {"pillbox","Gaussian"}),nonnegative(f.parameterNumber("slope")));
    }
    if (n->type == "MaterialRough") {
        Fields f(n, {{"specular",1},{"diffuse",1},{"distribution",1},{"roughness",1}});
        double s=nonnegative(f.parameterNumber("specular")), d=nonnegative(f.parameterNumber("diffuse"));
        if (s+d > 1.) reject("Invalid rough material probabilities.");
        return std::make_shared<RoughOpticalMaterial>(s,d,choice(f.parameterAtom("distribution"),{"Beckmann","Trowbridge"}),nonnegative(f.parameterNumber("roughness")));
    }
    reject("Unsupported optical material: " + QString::fromUtf8(n->type));
}

std::shared_ptr<const SolarDistribution> solar(const NodePtr& n)
{
    if (!n || n->type == "SunShapePillbox") {
        double theta=4.65e-3;
        if (n) { Fields f(n, {{"thetaMax",1}}); theta=nonnegative(f.parameterNumber("thetaMax")); }
        if (theta > gcf::pi/2.) reject("Invalid sun angular radius.");
        return std::make_shared<PillboxDistribution>(theta,std::sin(theta));
    }
    if (n->type == "SunGaussian") {
        Fields f(n, {{"sigma",1}});
        double sigma=positive(f.parameterNumber("sigma"));
        if (sigma>gcf::pi/20.) reject("Gaussian solar extent exceeds a hemisphere.");
        return std::make_shared<GaussianDistribution>(sigma);
    }
    if (n->type == "SunBuie") {
        Fields f(n, {{"csr",1}});
        const double csr=positive(f.parameterNumber("csr"));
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
        return std::make_shared<ExponentialTransmission>(nonnegative(f.parameterNumber("constant")));
    }
    if (n->type == "AirMirval") { Fields f(n, {}); return std::make_shared<MirvalTransmission>(); }
    if (n->type == "AirPolynomial") {
        Fields f(n, {{"coefficients",1},{"a0",1},{"a1",1},{"a2",1},{"a3",1}});
        if (f.parameterAtom("coefficients") != "Custom")
            reject("Polynomial preset evaluation is not supported by the independent reader.");
        return std::make_shared<PolynomialTransmission>(f.parameterNumber("a0"),f.parameterNumber("a1"),f.parameterNumber("a2"),f.parameterNumber("a3"));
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
            azimuth=pf.parameterNumber("azimuth");
            elevation=pf.parameterNumber("elevation");
            result.irradiance=nonnegative(pf.parameterNumber("irradiance"));
            result.trackable=choice(pf.parameterAtom("trackable"), {"FALSE","TRUE"})!=0;
        }
        if (auto a=f.child("aperture")) {
            expectType(a,"SunAperture");
            Fields af(a, {{"disabledNodes",1}});
            result.disabledPaths=QString::fromUtf8(af.parameterAtom("disabledNodes",Kind::String)).split(';',Qt::SkipEmptyParts);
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

vec2d pair(const Fields& f, const QByteArray& key)
{
    return {f.parameterFloat(key,0), f.parameterFloat(key,1)};
}

vec3d validDirection(const vec3d& direction)
{
    if (!(direction.norm2()>0.) || !std::isfinite(direction.norm2()))
        reject("Invalid tracker axis or facet normal.");
    return direction;
}

ArmatureJoint joint(const Fields& f, const QByteArray& prefix)
{
    const vec2d limits=pair(f,prefix+"Angles")*gcf::degree;
    return ArmatureJoint(f.parameterVector(prefix+"Shift"),
        validDirection(f.parameterVector(prefix+"Axis")),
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
        input.primary=joint(a,"primary");
        input.facet=ArmatureVertex(a.parameterVector("facetShift"),
            validDirection(a.parameterVector("facetNormal")));
        if (oneAxis) {
            input.secondaryGroup.reset();
            input.defaults={a.parameterFloat("angleDefault"),0.};
            if (!(cross(input.primary.axis,input.facet.normal).norm2()>1e-20))
                reject("Degenerate one-axis facet normal.");
        } else {
            input.secondary=joint(a,"secondary");
            input.defaults=pair(a,"anglesDefault");
        }
        // Drive endpoints affect only the hidden presentation mesh in the
        // legacy implementation. Validate their scalar data, but do not
        // insert the presentation mesh into the ray-tracing hierarchy.
        if (drives) {
            a.parameterVector("drivePrimaryR");
            a.parameterVector("drivePrimaryP");
            a.parameterVector("driveSecondaryP");
            a.parameterVector("driveSecondaryS");
        }
    }
    if (auto t=f.child("target")) {
        expectType(t,"TrackerTarget");
        Fields target(t,{{"aimingType",1},{"aimingPoint",3},{"angles",2}});
        input.aim=choice(target.parameterAtom("aimingType"),{"local","global"})==0?
            TrackerAim::Local:TrackerAim::Global;
        input.aimingPoint=target.parameterVector("aimingPoint");
        pair(target,"angles"); // validate persisted result, not a solver seed
    }
    return input;
}

class LayoutImporter
{
public:
    explicit LayoutImporter(ScientificProjectReader::TrackerPolicy trackers, QStringList targets = {},QString assetDirectory = {}):
        m_trackers(trackers), m_targets(std::move(targets)),m_assetDirectory(std::move(assetDirectory)) {}
    std::vector<NodePtr> matches(const QString& path) const { return m_matches.value(path); }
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
            // Disabled trackers may be inserted before their joint groups.
            // They do not participate in placement resolution.
            if (!tracker.enabled) continue;
            if (enabled)
                reject("Multiple enabled trackers bound to the same parent are unsupported.");
            enabled=true;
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
        if (m_targets.contains(item.path)) m_matches[item.path].push_back(n);
        if (n->type == "TShapeKit") {
            Fields f(n, {{"shapeRT",-1},{"profileRT",-1},{"materialRT",-1},{"material",-1}});
            if (auto visual=f.child("material")) expectType(visual,"MaterialGL");
            item.kind=ScientificLayout::Kind::Surface;
            item.profile=resource(f.child("profileRT"),m_profiles,profile);
            const auto shapeNode=f.child("shapeRT");
            if (shapeNode && (shapeNode->type=="ShapeMesh" || shapeNode->type=="ShapeMapN")) {
                if (!m_shapes.contains(shapeNode.get()))
                    m_shapes.insert(shapeNode.get(),shapeNode->type=="ShapeMesh"?objShape(shapeNode,m_assetDirectory):normalMapShape(shapeNode));
                item.shape=m_shapes.value(shapeNode.get());
            } else if (shapeNode && (shapeNode->type=="ShapeFunctionXYZ" || shapeNode->type=="ShapeFunctionZ"))
                item.shape=functionShape(shapeNode,*item.profile,f.child("material"));
            else item.shape=resource(shapeNode,m_shapes,shape);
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
    QStringList m_targets;
    QString m_assetDirectory;
    QHash<QString,std::vector<NodePtr>> m_matches;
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
QHash<QString,NodePtr> editableNodes(const NodePtr& root,const QStringList& paths,const QString& assetDirectory)
{
    Fields scene(root, {{"version",1},{"world",-1},{"group",-1}});
    LayoutImporter importer(ScientificProjectReader::TrackerPolicy::UseStoredPlacements, paths,assetDirectory);
    importer.build(scene.child("group"));
    QHash<QString,NodePtr> result;
    for (const auto& path:paths) {
        if (result.contains(path)) continue;
        const auto matches=importer.matches(path);
        if (matches.size()!=1) reject("Expected one unambiguous authored occurrence: "+path);
        const auto node=matches.front();
        int budget=4000000;
        if (occurrencesOf(root,node.get(),budget)!=1)
            reject("Shared definition cannot be edited implicitly; make the occurrence unique first.");
        result.insert(path,node);
    }
    return result;
}
NodePtr editableNode(const NodePtr& root,const QString& path,const QString& assetDirectory)
{
    return editableNodes(root,{path},assetDirectory).value(path);
}
std::unique_ptr<ScientificDocument> commitEdit(ProjectDocument& project,
    QByteArray bytes, QString* error)
{
    ProjectDocument candidate=project;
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
    const ProjectDocument& project, QString* error, TrackerPolicy trackers,bool recordTrackerAngles)
{
    try {
        if (!project.isValid()) reject("No validated ASCII project.");
        auto root=Parser(project).parse();
        expectType(root,"TSceneKit");
        if (!root->name.isEmpty()) reject("Named top-level scene roots require legacy loading.");
        Fields f(root, {{"version",1},{"world",-1},{"group",-1}});
        if (f.atom("version","2020",Kind::String)!="2020") reject("Unsupported project version.");
        LayoutImporter importer(trackers,{},project.assetDirectory());
        auto document=std::make_unique<ScientificDocument>(importer.build(f.child("group")));
        document->setWorld(world(f.child("world")));
        document->setTrackerInputs(importer.takeTrackerInputs());
        if (trackers==TrackerPolicy::UpdateTrackers) document->updateTrackers(Transform::Identity,recordTrackerAngles);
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
        const auto target = editableNode(root, path,project.assetDirectory());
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
        const auto node = editableNode(root, path,project.assetDirectory());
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
NativePresentationInfo::ComponentSpan componentSpan(const NodePtr& node)
{
    if (!node) return {};
    return {node->type,node->bodyBegin,node->bodyEnd};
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
        entry.components={componentSpan(shape),componentSpan(profile),componentSpan(material),componentSpan(f.child("material"))};
        entry.profileKey=presentationKey(project,profile);
        entry.meshKey=presentationKey(project,shape)+'\0'+entry.profileKey;
        if (auto visual=f.child("material")) {
            Fields style(visual,{{"ambientColor",3},{"diffuseColor",3},{"specularColor",3},
                {"emissiveColor",3},{"shininess",1},{"transparency",1},{"reverseNormals",1}});
            entry.ambient=style.parameterVector("ambientColor");
            entry.diffuse=style.parameterVector("diffuseColor");
            entry.specular=style.parameterVector("specularColor");
            entry.emissive=style.parameterVector("emissiveColor");
            entry.shininess=style.parameterFloat("shininess");
            entry.transparency=style.parameterFloat("transparency");
            entry.reverseNormals=choice(style.parameterAtom("reverseNormals"),{"FALSE","TRUE"})!=0;
        }
        entry.mirror=material && material->type=="MaterialSpecular" && entry.transparency==0;
        entry.meshKey.append(entry.reverseNormals?'R':'F');
    } else if (node->type=="TrackerKit") {
        Fields f(node,{{"armature",-1},{"target",-1},{"enabled",1},{"shape",1}});
        if (!f.atom("shape",{},Kind::String).isEmpty()) reject("External tracker display mesh is not yet supported by the native viewport.");
        entry.trackerEnabled=choice(f.atom("enabled","TRUE"),{"FALSE","TRUE"})!=0;
        entry.components[0]=componentSpan(f.child("armature"));
        entry.components[1]=componentSpan(f.child("target"));
    } else if (node->type=="TSeparatorKit") {
        Fields f(node,{{"transform",-1},{"group",-1}});
        entry.components[0]=componentSpan(f.child("transform"));
    }
    result.occurrences.push_back(std::move(entry));
    if (node->type=="TSeparatorKit") {
        Fields f(node,{{"transform",-1},{"group",-1}});
        if (auto group=f.child("group"))
            for (const auto& child:group->items)
                if (child.node) presentationNodes(project,child.node,result);
    }
}
vec3d doubleVector(const Fields& f,const QByteArray& key)
{
    return {f.parameterNumber(key,false,0),f.parameterNumber(key,false,1),f.parameterNumber(key,false,2)};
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
            for (const QByteArray& part: {QByteArray("location"),QByteArray("sun"),QByteArray("air"),QByteArray("terrain"),QByteArray("camera")})
                candidate.worldComponents.insert(part,componentSpan(w.child(part)));
            if (auto sun=w.child("sun")) {
                Fields sf(sun,{{"position",-1},{"shape",-1},{"aperture",-1}});
                if (auto pos=sf.child("position")) {
                    Fields p(pos,{{"azimuth",1},{"elevation",1},{"irradiance",1},{"trackable",1}});
                    candidate.azimuth=p.parameterNumber("azimuth");
                    candidate.elevation=p.parameterNumber("elevation");
                }
            }
            if (auto terrain=w.child("terrain")) {
                Fields t(terrain,{{"grid",-1}});
                if (auto node=t.child("grid")) {
                    Fields g(node,{{"min",3},{"max",3},{"steps",3},{"divisions",3},{"file",1},{"fill",1},{"grid",1}});
                    if (!g.parameterAtom("file",Kind::String).isEmpty()) reject("File-backed terrain is not yet supported by the native viewport.");
                    candidate.min=doubleVector(g,"min");
                    candidate.max=doubleVector(g,"max");
                    candidate.steps=doubleVector(g,"steps");
                    candidate.fill=choice(g.parameterAtom("fill"),{"FALSE","TRUE"})!=0;
                    candidate.grid=choice(g.parameterAtom("grid"),{"FALSE","TRUE"})!=0;
                    for (int i=0;i<3;++i) {
                        const double v=g.parameterNumber("divisions",false,i);
                        if (v<1 || v>2147483647. || std::floor(v)!=v) reject("Invalid grid divisions.");
                        candidate.divisions[i]=int(v);
                    }
                }
            }
            if (auto camera=w.child("camera")) {
                Fields c(camera,{{"position",3},{"rotation",2},{"perspective",1},{"angle",1},{"orthographicHeight",1}});
                candidate.hasCamera=true;
                candidate.position=c.parameterVector("position");
                candidate.cameraAzimuth=c.parameterFloat("rotation",0);
                candidate.cameraElevation=c.parameterFloat("rotation",1);
                candidate.perspective=choice(c.parameterAtom("perspective"),{"FALSE","TRUE"})!=0;
                candidate.angle=c.parameterFloat("angle");
                candidate.orthographicHeight=c.parameterFloat("orthographicHeight");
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

namespace {
bool relativeAssets(const NodePtr& node,QSet<const Node*>& visited);

QByteArray childName(const NodePtr& child)
{
    return child->name.isEmpty() && child->type=="TShapeKit" ? QByteArray("Shape") : child->name;
}
NodePtr childList(const NodePtr& root,const NodePtr& parent)
{
    expectType(parent,"TSeparatorKit");
    Fields fields(parent,{{"transform",-1},{"group",-1}});
    const auto list=fields.child("group");
    int budget=4000000;
    if (list && occurrencesOf(root,list.get(),budget)!=1)
        reject("Shared child list cannot be edited.");
    return list;
}
void requireAvailableName(const NodePtr& list,const QByteArray& name,const NodePtr& except)
{
    if (!list) return;
    for (const auto& item:list->items)
        if (item.node && item.node!=except && childName(item.node)==name)
            reject("A child with this name already exists.");
}
void requireIndependent(const NodePtr& root,const NodePtr& target)
{
    QHash<const Node*,int> counts;
    int budget=4000000;
    countReferences(root,counts,budget);
    checkUniqueSubtree(target,counts);
}
void requireUntrackedList(const NodePtr& list)
{
    if (!list) return;
    for (const auto& item:list->items)
        if (item.node && item.node->type=="TrackerKit")
            reject("Reordering or moving children of a tracker-bearing group could change joint bindings.");
}
QString parentPath(const QString& path)
{
    return path.left(path.lastIndexOf('/'));
}
bool isBelow(const QString& path,const QString& ancestor)
{
    return path==ancestor || path.startsWith(ancestor+"/");
}
// Paths stored in the scientific solar aperture are part of the authored
// revision, not presentation metadata. Update them in the same transaction.
QByteArray remapExclusions(const ProjectDocument& project,QByteArray bytes,
                          const QString& oldPath,const QString& newPath)
{
    if (oldPath==newPath) return bytes;
    ProjectDocument edited=project;
    QString error;
    if (!edited.parse(bytes,&error)) reject(error);
    const auto root=Parser(edited).parse();
    Fields scene(root,{{"version",1},{"world",-1},{"group",-1}});
    const auto world=scene.child("world");
    if (!world) return bytes;
    Fields w(world,{{"sun",-1},{"air",-1},{"location",-1},{"terrain",-1},{"camera",-1}});
    const auto sun=w.child("sun");
    if (!sun) return bytes;
    Fields s(sun,{{"position",-1},{"shape",-1},{"aperture",-1}});
    const auto aperture=s.child("aperture");
    if (!aperture) return bytes;
    Fields a(aperture,{{"disabledNodes",1}});
    if (!a.has("disabledNodes")) return bytes;
    const auto paths=QString::fromUtf8(a.parameterAtom("disabledNodes",Kind::String)).split(';',Qt::KeepEmptyParts);
    QStringList result;
    bool changed=false;
    for (const auto& path:paths) {
        if (!isBelow(path,oldPath)) result.append(path);
        else {
            changed=true;
            if (!newPath.isEmpty()) result.append(newPath+path.mid(oldPath.size()));
        }
    }
    if (!changed) return bytes;
    int budget=4000000;
    if (occurrencesOf(root,aperture.get(),budget)!=1) reject("Shared solar aperture cannot be edited.");
    auto encoded=result.join(';').toUtf8();
    encoded.replace("\\","\\\\"); encoded.replace("\"","\\\"");
    const auto [begin,end]=a.scalarRange("disabledNodes");
    bytes.replace(begin,end-begin,"\""+encoded+"\"");
    return bytes;
}
}

std::unique_ptr<ScientificDocument> ScientificProjectReader::renameNode(
    ProjectDocument& project,const QString& path,const QString& name,QString* error)
{
    try {
        if (!QRegularExpression("^[A-Za-z_][A-Za-z0-9_-]*$").match(name).hasMatch())
            reject("Use a nonempty identifier for the node name.");
        const auto root=Parser(project).parse();
        if (parentPath(path)=="/") reject("The layout root cannot be renamed.");
        const auto nodes=editableNodes(root,{path,parentPath(path)},project.assetDirectory());
        const auto target=nodes.value(path);
        requireIndependent(root,target);
        const auto parent=nodes.value(parentPath(path));
        requireAvailableName(childList(root,parent),name.toUtf8(),target);
        auto bytes=project.bytes();
        if (target->nameBegin<0) bytes.insert(target->begin,"DEF "+name.toUtf8()+" ");
        else bytes.replace(target->nameBegin,target->nameEnd-target->nameBegin,name.toUtf8());
        return commitEdit(project,remapExclusions(project,std::move(bytes),path,parentPath(path)+"/"+name),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}

std::unique_ptr<ScientificDocument> ScientificProjectReader::moveNode(
    ProjectDocument& project,const QString& path,const QString& parent,const QString& before,QString* error)
{
    try {
        if (isBelow(parent,path)) reject("A node cannot be moved inside itself.");
        const auto root=Parser(project).parse();
        if (parentPath(path)=="/") reject("The layout root cannot be moved.");
        if (!before.isEmpty() && (parentPath(before)!=parent || before==path))
            reject("Choose another child of the destination group as the insertion point.");
        QStringList paths{path,parentPath(path),parent};
        if (!before.isEmpty()) paths.append(before);
        const auto nodes=editableNodes(root,paths,project.assetDirectory());
        const auto target=nodes.value(path);
        if (childName(target).isEmpty()) reject("Name the occurrence before moving it.");
        requireIndependent(root,target);
        const auto oldParent=nodes.value(parentPath(path));
        const auto newParent=nodes.value(parent);
        const auto source=childList(root,oldParent);
        const auto destination=childList(root,newParent);
        requireUntrackedList(source); requireUntrackedList(destination);
        requireAvailableName(destination,childName(target),target);
        qsizetype insertAt=destination ? destination->bodyEnd-1 : newParent->bodyEnd-1;
        if (!before.isEmpty()) {
            const auto sibling=nodes.value(before);
            insertAt=sibling->begin;
        }
        auto bytes=project.bytes();
        const auto length=target->bodyEnd-target->begin;
        const auto body=bytes.mid(target->begin,length);
        if (insertAt>=target->begin && insertAt<target->bodyEnd) reject("Invalid insertion point.");
        bytes.remove(target->begin,length);
        if (insertAt>=target->bodyEnd) insertAt-=length;
        bytes.insert(insertAt,destination ? "\n"+body+"\n" : "\n group Group {\n"+body+"\n }\n");
        return commitEdit(project,remapExclusions(project,std::move(bytes),path,parent+"/"+QString::fromUtf8(childName(target))),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}

std::unique_ptr<ScientificDocument> ScientificProjectReader::linkSurface(
    ProjectDocument& project,const QString& source,const QString& parent,QString* error)
{
    try {
        const auto root=Parser(project).parse();
        const auto nodes=editableNodes(root,{source,parent},project.assetDirectory());
        const auto target=nodes.value(source);
        const auto destination=nodes.value(parent);
        expectType(target,"TShapeKit");
        if (target->name.isEmpty()) reject("Name the source surface before linking it.");
        const auto list=childList(root,destination);
        requireAvailableName(list,target->name,{});
        const auto insertion=list?list->bodyEnd-1:destination->bodyEnd-1;
        if (insertion<target->bodyEnd) reject("The linked surface must follow its original definition in the document.");
        auto bytes=project.bytes();
        const auto reference="USE "+target->name;
        bytes.insert(insertion,list?"\n"+reference+"\n":"\n group Group {\n"+reference+"\n }\n");
        return commitEdit(project,std::move(bytes),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}
std::unique_ptr<ScientificDocument> ScientificProjectReader::unlinkSurface(
    ProjectDocument& project,const QString& path,const QString& name,QString* error)
{
    try {
        if (!QRegularExpression("^[A-Za-z_][A-Za-z0-9_-]*$").match(name).hasMatch())
            reject("Use a nonempty identifier for the independent surface.");
        const auto root=Parser(project).parse();
        const auto parent=parentPath(path);
        const auto list=childList(root,editableNode(root,parent,project.assetDirectory()));
        if (!list) reject("Missing child list.");
        requireAvailableName(list,name.toUtf8(),{});
        const Item* link=nullptr;
        for (const auto& item:list->items) {
            if (!item.node || childName(item.node)!=path.section('/',-1).toUtf8()) continue;
            if (link || item.referenceBegin<0 || item.node->type!="TShapeKit")
                reject("Select an unambiguous linked surface (USE), not its original definition.");
            link=&item;
        }
        if (!link) reject("No linked surface selected.");
        auto bytes=project.bytes();
        const auto original=bytes.mid(link->node->bodyBegin,link->node->bodyEnd-link->node->bodyBegin);
        // Parse and validate the entire resulting document before committing;
        // existing remaining USE references must continue to resolve uniquely.
        bytes.replace(link->referenceBegin,link->referenceEnd-link->referenceBegin,
            "DEF "+name.toUtf8()+" TShapeKit "+original);
        return commitEdit(project,remapExclusions(project,std::move(bytes),path,parent+"/"+name),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}
std::unique_ptr<ScientificDocument> ScientificProjectReader::appendChild(
    ProjectDocument& project,const QString& parent,const QString& name,
    const QByteArray& type,const QByteArray& body,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        if (!QRegularExpression("^[A-Za-z_][A-Za-z0-9_-]*$").match(name).hasMatch())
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
        const auto parentNode=editableNode(root,parent,project.assetDirectory());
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
        const auto target=editableNode(root,path,project.assetDirectory());
        Fields scene(root,{{"version",1},{"world",-1},{"group",-1}});
        if (target==scene.child("group")) reject("The layout root cannot be removed.");
        QHash<const Node*,int> counts;
        int budget=4000000;
        countReferences(root,counts,budget);
        checkUniqueSubtree(target,counts);
        QByteArray bytes=project.bytes();
        bytes.remove(target->begin,target->bodyEnd-target->begin);
        return commitEdit(project,remapExclusions(project,std::move(bytes),path,{}),error);
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return {};
    }
}
bool ScientificProjectReader::copyNode(const ProjectDocument& project,const QString& path,
    QByteArray& type,QByteArray& body,QString* error,bool* hasRelativeAssets)
{
    try {
        if (!project.isValid()) reject("No validated authored document.");
        const auto root=Parser(project).parse();
        const auto target=editableNode(root,path,project.assetDirectory());
        QHash<const Node*,int> counts;
        int budget=4000000;
        countReferences(root,counts,budget);
        checkUniqueSubtree(target,counts);
        if (hasRelativeAssets) {
            QSet<const Node*> visited;
            *hasRelativeAssets=relativeAssets(target,visited);
        }
        type=target->type;
        body=project.bytes().mid(target->bodyBegin,target->bodyEnd-target->bodyBegin);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        if (error) *error=QString::fromUtf8(e.what());
        return false;
    }
}
bool ScientificProjectReader::readComponent(const ProjectDocument& project,QByteArray& type,
    QByteArray& body,bool& relative,QString* error)
{
    try {
        const auto node=Parser(project).parse();
        if (node->type!="TSeparatorKit" && node->type!="TShapeKit" && node->type!="TrackerKit")
            reject("Expected a standalone Tonatiuh group, surface or tracker.");
        QSet<const Node*> visited;
        relative=relativeAssets(node,visited);
        type=node->type;
        body=project.bytes().mid(node->bodyBegin,node->bodyEnd-node->bodyBegin);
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
        camera.parameterVector("position");
        camera.parameterFloat("rotation",0);
        camera.parameterFloat("rotation",1);
        choice(camera.parameterAtom("perspective"),{"FALSE","TRUE"});
        const double angle=camera.parameterFloat("angle");
        const double height=camera.parameterFloat("orthographicHeight");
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

namespace {
struct EditableComponent {
    NodePtr owner;
    NodePtr existing;
};
EditableComponent component(const NodePtr& root,const QString& occurrence,const QByteArray& part,const QString& assetDirectory)
{
    NodePtr owner;
    Fields::Schema schema;
    if (occurrence.isEmpty()) {
        Fields scene(root,{{"version",1},{"world",-1},{"group",-1}});
        owner=scene.child("world");
        schema={{"sun",-1},{"air",-1},{"location",-1},{"terrain",-1},{"camera",-1}};
    } else {
        owner=editableNode(root,occurrence,assetDirectory);
        if (owner->type=="TShapeKit") schema={{"shapeRT",-1},{"profileRT",-1},{"materialRT",-1},{"material",-1}};
        else if (owner->type=="TSeparatorKit") schema={{"transform",-1}};
        else if (owner->type=="TrackerKit") schema={{"armature",-1},{"target",-1}};
        else reject("Unsupported component owner.");
    }
    if (!schema.contains(part)) reject("Unknown editable component.");
    if (!owner) return {};
    int budget=4000000;
    if (occurrencesOf(root,owner.get(),budget)!=1) reject("Shared component owner cannot be edited.");
    // Include the other authored fields when parsing the owner, but not in
    // the set of writable components above.
    if (owner->type=="TSeparatorKit") schema.insert("group",-1);
    if (owner->type=="TrackerKit") { schema.insert("enabled",1); schema.insert("shape",1); }
    Fields fields(owner,schema);
    return {owner,fields.child(part)};
}
}
namespace {
Fields::Schema formSchema(const QMap<QByteArray,int>& schema)
{
    Fields::Schema result;
    for (auto it=schema.cbegin();it!=schema.cend();++it) result.insert(it.key(),it.value());
    return result;
}
struct ComponentChange {
    qsizetype begin,end;
    QByteArray value;
};
bool laterField(const ComponentChange& a,const ComponentChange& b) { return a.begin>b.begin; }
}
QMap<QByteArray,QByteArray> ScientificProjectReader::authoredDefaults(const QByteArray& type)
{
    return componentDefaults(type);
}
QMap<QByteArray,int> ScientificProjectReader::authoredSchema(const QByteArray& type)
{
    QMap<QByteArray,int> schema;
    const auto& defaults=componentDefaults(type);
    for (auto it=defaults.cbegin();it!=defaults.cend();++it) {
        const auto& v=it.value();
        int arity=1;
        if (v.endsWith(" {}")) arity=-1;
        else if (v.startsWith('[')) arity=-2;
        else if (!v.startsWith('"')) arity=v.simplified().split(' ').size();
        schema.insert(it.key(),arity);
    }
    return schema;
}
QByteArray ScientificProjectReader::defaultProfile(const QByteArray& geometry)
{
    if (geometry=="ShapeSphere") return "ProfileBox { uSize 360d vSize 180d }";
    if (geometry=="ShapeCylinder" || geometry=="ShapeCone") return "ProfileBox { uSize 360d vSize 1 }";
    return "ProfileBox { uSize 1 vSize 1 }";
}
bool ScientificProjectReader::componentFields(const QByteArray& text,const QMap<QByteArray,int>& schema,
    QMap<QByteArray,QByteArray>& values,QString* error,QMap<QByteArray,QByteArray>* effective)
{
    try {
        ProjectDocument fragment;
        if (!fragment.parse("#Inventor V2.1 ascii\n"+text,error)) return false;
        const auto node=Parser(fragment).parse();
        Fields fields(node,formSchema(schema));
        QMap<QByteArray,QByteArray> result;
        for (auto it=schema.cbegin();it!=schema.cend();++it) {
            if (!fields.has(it.key())) continue;
            if (it.value()==-1) {
                const auto child=fields.child(it.key());
                result.insert(it.key(),child->type+" "+fragment.bytes().mid(
                    child->bodyBegin,child->bodyEnd-child->bodyBegin));
            } else {
                const auto [begin,end]=fields.scalarRange(it.key());
                result.insert(it.key(),fragment.bytes().mid(begin,end-begin));
            }
        }
        if (effective) {
            *effective=result;
            const auto& defaults=componentDefaults(node->type);
            for (auto it=schema.cbegin();it!=schema.cend();++it)
                if (!effective->contains(it.key()) && defaults.contains(it.key()))
                    effective->insert(it.key(),defaults.value(it.key()));
        }
        values=std::move(result);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) { if (error) *error=QString::fromUtf8(e.what()); return false; }
}
bool ScientificProjectReader::changeComponentFields(QByteArray& text,const QMap<QByteArray,int>& schema,
    const QMap<QByteArray,QByteArray>& changes,QString* error)
{
    try {
        const QByteArray prefix="#Inventor V2.1 ascii\n";
        ProjectDocument fragment;
        if (!fragment.parse(prefix+text,error)) return false;
        const auto node=Parser(fragment).parse();
        Fields fields(node,formSchema(schema));
        std::vector<ComponentChange> edits;
        QByteArray additions;
        for (auto it=changes.cbegin();it!=changes.cend();++it) {
            if (!schema.contains(it.key()) || it.value().trimmed().isEmpty()) reject("Invalid empty or unknown field change.");
            ProjectDocument single;
            if (!single.parse(prefix+node->type+" { "+it.key()+" "+it.value()+" }",error)) return false;
            Fields checkSingle(Parser(single).parse(),{{it.key(),schema.value(it.key())}});
            if (!checkSingle.has(it.key()) || checkSingle.has("fields")) reject("Invalid single field value.");
            if (!fields.has(it.key())) {
                additions+="\n "+it.key()+" "+it.value()+" ";
                continue;
            }
            if (schema.value(it.key())==-1) {
                const auto child=fields.child(it.key());
                QHash<const Node*,int> counts;
                int budget=4000000;
                countReferences(node,counts,budget);
                checkUniqueSubtree(child,counts);
                if (!child->name.isEmpty() && !checkSingle.child(it.key())->name.isEmpty())
                    reject("A field replacement must preserve the existing definition name.");
                // Keep the DEF prefix of a uniquely owned nested component.
                edits.push_back({child->typeBegin,child->bodyEnd,it.value()});
            } else {
                const auto [begin,end]=fields.scalarRange(it.key());
                edits.push_back({begin,end,it.value()});
            }
        }
        if (!additions.isEmpty()) edits.push_back({node->bodyEnd-1,node->bodyEnd-1,additions+"\n"});
        std::sort(edits.begin(),edits.end(),laterField);
        QByteArray result=fragment.bytes();
        for (const auto& edit:edits) result.replace(edit.begin,edit.end-edit.begin,edit.value);
        ProjectDocument updated;
        if (!updated.parse(result,error)) return false;
        const auto next=Parser(updated).parse();
        if (next->type!=node->type || next->name!=node->name) reject("Field edit changed component identity.");
        Fields checked(next,formSchema(schema));
        // Validation of the complete scientific document follows in
        // NativeProjectEditor::replaceComponent.
        text=result.mid(prefix.size());
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) { if (error) *error=QString::fromUtf8(e.what()); return false; }
}

bool ScientificProjectReader::componentText(const ProjectDocument& project,const QString& occurrence,
    const QByteArray& part,QByteArray& text,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated document.");
        const auto root=Parser(project).parse();
        const auto selected=component(root,occurrence,part,project.assetDirectory());
        text=selected.existing ? selected.existing->type+" "+project.bytes().mid(
            selected.existing->bodyBegin,selected.existing->bodyEnd-selected.existing->bodyBegin) : QByteArray{};
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) { if (error) *error=QString::fromUtf8(e.what()); return false; }
}
std::unique_ptr<ScientificDocument> ScientificProjectReader::replaceComponent(ProjectDocument& project,
    const QString& occurrence,const QByteArray& part,const QByteArray& text,QString* error)
{
    try {
        if (!project.isValid()) reject("No validated document.");
        ProjectDocument fragment;
        if (!fragment.parse("#Inventor V2.1 ascii\n"+text,error)) return {};
        const auto value=Parser(fragment).parse();
        if (!value->name.isEmpty()) reject("Component replacement must not introduce a named definition.");
        const auto root=Parser(project).parse();
        const auto selected=component(root,occurrence,part,project.assetDirectory());
        QByteArray bytes=project.bytes();
        if (selected.existing) {
            QHash<const Node*,int> counts;
            int budget=4000000;
            countReferences(root,counts,budget);
            checkUniqueSubtree(selected.existing,counts);
            // A DEF is not necessarily shared. Keep its authored identity;
            // the uniqueness check above still rejects shared USE subtrees.
            bytes.replace(selected.existing->typeBegin,selected.existing->bodyEnd-selected.existing->typeBegin,text);
        } else if (selected.owner) bytes.insert(selected.owner->bodyEnd-1,"\n "+part+" "+text+"\n");
        else bytes.insert(root->bodyEnd-1,"\n world WorldKit { "+part+" "+text+" }\n");
        return commitEdit(project,std::move(bytes),error);
    } catch (const std::exception& e) { if (error) *error=QString::fromUtf8(e.what()); return {}; }
}

namespace {
bool relativeAssets(const NodePtr& node,QSet<const Node*>& visited)
{
    if (!node || visited.contains(node.get())) return false;
    visited.insert(node.get());
    if (node->type=="ShapeMesh") {
        Fields fields(node,{{"file",1},{"group",1}});
        const auto name=QString::fromUtf8(fields.parameterAtom("file",Kind::String));
        if (!name.isEmpty() && QDir::isRelativePath(name)) return true;
    }
    for (const auto& item:node->items)
        if (item.node && relativeAssets(item.node,visited)) return true;
    return false;
}
}
bool ScientificProjectReader::usesRelativeAssets(const ProjectDocument& project)
{
    try {
        QSet<const Node*> visited;
        return relativeAssets(Parser(project).parse(),visited);
    } catch (const std::exception&) {
        return true; // do not silently change the meaning of an unresolved path
    }
}

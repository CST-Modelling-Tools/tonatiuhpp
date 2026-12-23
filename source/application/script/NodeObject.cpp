#include "NodeObject.h"
#include "libraries/ConstructionTiming.h"

#include <QJSEngine>

#include <Inventor/SbString.h>
#include <Inventor/fields/SoField.h>
#include <Inventor/fields/SoSFNode.h>
#include <Inventor/fields/SoSFString.h>
#include <Inventor/nodekits/SoBaseKit.h>
#include <Inventor/nodes/SoGroup.h>
#include <Inventor/nodes/SoSeparator.h>
#include <Inventor/nodes/SoTransform.h>

#include "kernel/scene/TSeparatorKit.h"
#include "kernel/scene/TShapeKit.h"
#include "kernel/scene/TSceneKit.h"
#include "kernel/shape/ShapeRT.h"
#include "kernel/profiles/ProfileRT.h"
#include "kernel/material/MaterialRT.h"
#include "kernel/trackers/TrackerArmature.h"
#include "kernel/trackers/TrackerKit.h"
#include "kernel/sun/SunKit.h"
#include "kernel/air/AirKit.h"
#include "kernel/sun/SunShape.h"
#include "kernel/air/AirTransmission.h"

#include "script/ScriptSceneServices.h"

NodeObject::NodeObject(QObject* parent):
    QObject(parent),
    m_node(new TSeparatorKit)
{
    m_node->ref();
}

NodeObject::NodeObject(SoNode* node):
    QObject(nullptr),
    m_node(node)
{
    if (m_node)
        m_node->ref();
}

NodeObject::~NodeObject()
{
    if (m_node)
        m_node->unref();
}

QJSValue NodeObject::wrapNode(SoNode* node) const
{
    QJSEngine* engine = qjsEngine(this);
    if (!engine || !node)
        return QJSValue();
    auto* wrapper = new NodeObject(node);
    QJSEngine::setObjectOwnership(wrapper, QJSEngine::JavaScriptOwnership);
    return engine->newQObject(wrapper);
}

QJSValue NodeObject::reportError(const QString& message) const
{
    if (QJSEngine* engine = qjsEngine(this))
        engine->throwError(message);
    return QJSValue();
}

QJSValue NodeObject::getScene()
{
    const ScriptSceneServices* services = ScriptSceneServices::forObject(this);
    return services ? wrapNode(services->scene())
                    : reportError("NodeObject.getScene requires a script scene context.");
}

QJSValue NodeObject::getRoot()
{
    const ScriptSceneServices* services = ScriptSceneServices::forObject(this);
    TSceneKit* scene = services ? services->scene() : nullptr;
    return scene ? wrapNode(scene->getLayout())
                 : reportError("NodeObject.getRoot requires a loaded scene.");
}

QJSValue NodeObject::createNode(const QString& name)
{
    TONATIUHPP_CONSTRUCTION_BATCH(timing, "script_create_node");
    if (!m_node || m_node->getTypeId() != TSeparatorKit::getClassTypeId())
        return QJSValue();
    auto* kit = new TSeparatorKit;
    auto* parent = static_cast<TSeparatorKit*>(m_node);
    auto* group = static_cast<SoGroup*>(parent->getPart("group", true));
    group->addChild(kit);
    NodeObject* answer = new NodeObject(kit);
    if (!name.isEmpty()) answer->setName(name);
    if (QJSEngine* engine = qjsEngine(this)) {
        QJSEngine::setObjectOwnership(answer, QJSEngine::JavaScriptOwnership);
        return engine->newQObject(answer);
    }
    delete answer;
    return QJSValue();
}

QJSValue NodeObject::createShape()
{
    TONATIUHPP_CONSTRUCTION_BATCH(timing, "script_create_shape");
    if (!m_node || m_node->getTypeId() != TSeparatorKit::getClassTypeId())
        return QJSValue();
    TONATIUHPP_CONSTRUCTION_BATCH(allocate, "script_shape_allocate");
    auto* kit = new TShapeKit;
    TONATIUHPP_CONSTRUCTION_END(allocate);
    TONATIUHPP_CONSTRUCTION_BATCH(attach, "script_shape_attach");
    auto* parent = static_cast<TSeparatorKit*>(m_node);
    auto* group = static_cast<SoGroup*>(parent->getPart("group", true));
    group->addChild(kit);
    TONATIUHPP_CONSTRUCTION_END(attach);
    TONATIUHPP_CONSTRUCTION_BATCH(wrap, "script_shape_wrap");
    return wrapNode(kit);
}

QJSValue NodeObject::createTracker()
{
    if (!m_node || m_node->getTypeId() != TSeparatorKit::getClassTypeId())
        return QJSValue();
    auto* kit = new TrackerKit;
    auto* parent = static_cast<TSeparatorKit*>(m_node);
    auto* group = static_cast<SoGroup*>(parent->getPart("group", true));
    kit->m_parent = parent;
    group->addChild(kit);
    return wrapNode(kit);
}

QJSValue NodeObject::getPart(const QString& name)
{
    if (!m_node || !m_node->getTypeId().isDerivedFrom(SoBaseKit::getClassTypeId()))
        return QJSValue(0);

    auto* kit = static_cast<SoBaseKit*>(m_node);
    SoNode* node = kit->getPart(name.toLatin1().data(), false);
    if (!node) {
        SoField* field = m_node->getField(name.toLatin1().data());
        auto* fieldNode = dynamic_cast<SoSFNode*>(field);
        if (fieldNode) node = fieldNode->getValue();
    }
    return node ? wrapNode(node) : QJSValue(0);
}

QJSValue NodeObject::getParameter(const QString& name)
{
    if (!m_node)
        return reportError("NodeObject.getParameter requires a scene node.");
    if (name.trimmed().isEmpty())
        return reportError("NodeObject.getParameter requires a non-empty field name.");

    // Mirror setParameter's legacy convention for TSeparatorKit: transform
    // fields belong to the transform part, not to the separator itself.
    SoNode* node = m_node;
    if (m_node->getTypeId() == TSeparatorKit::getClassTypeId())
        node = static_cast<TSeparatorKit*>(m_node)->getPart("transform", true);
    SoField* field = node ? node->getField(name.toLatin1().constData()) : nullptr;
    if (!field)
        return reportError(QString("NodeObject.getParameter: unknown field '%1'.").arg(name));

    if (field->getTypeId() == SoSFString::getClassTypeId()) {
        const SbString& raw = static_cast<SoSFString*>(field)->getValue();
        return QJSValue(QString::fromUtf8(raw.getString()));
    }
    SbString encoded;
    field->get(encoded); // Coin's existing Inventor-field representation.
    return QJSValue(QString::fromUtf8(encoded.getString()));
}

void NodeObject::setPart(const QString& name, QJSValue node)
{
    if (!m_node || m_node->getTypeId() != TrackerKit::getClassTypeId() || name != "armature")
        return;
    auto* wrapper = qobject_cast<NodeObject*>(node.toQObject());
    if (!wrapper || !wrapper->m_node ||
        !wrapper->m_node->getTypeId().isDerivedFrom(TrackerArmature::getClassTypeId()) ||
        qjsEngine(wrapper) != qjsEngine(this)) {
        reportError("NodeObject.setPart requires a tracker armature NodeObject from this script host.");
        return;
    }
    static_cast<TrackerKit*>(m_node)->armature = wrapper->m_node;
}

QJSValue NodeObject::insertSurface(const QString& name)
{
    TONATIUHPP_CONSTRUCTION_BATCH(timing, "script_insert_surface");
    if (!m_node || m_node->getTypeId() != TShapeKit::getClassTypeId())
        return QJSValue(0);
    TONATIUHPP_CONSTRUCTION_BATCH(lookup, "script_surface_services");
    const auto* services = ScriptSceneServices::forObject(this);
    TONATIUHPP_CONSTRUCTION_END(lookup);
    TONATIUHPP_CONSTRUCTION_BATCH(factory, "script_surface_factory");
    auto* shape = services ? dynamic_cast<ShapeRT*>(services->create(
        ScriptSceneServices::FactoryKind::Shape, name)) : nullptr;
    TONATIUHPP_CONSTRUCTION_END(factory);
    if (!shape)
        return reportError(QString("NodeObject.insertSurface: unknown shape '%1'.").arg(name));
    auto* parent = static_cast<TShapeKit*>(m_node);
    TONATIUHPP_CONSTRUCTION_BATCH(assignShape, "script_surface_assign_shape");
    parent->shapeRT = shape;
    TONATIUHPP_CONSTRUCTION_END(assignShape);
    TONATIUHPP_CONSTRUCTION_BATCH(defaultProfile, "script_surface_default_profile");
    auto* profile = shape->getDefaultProfile();
    TONATIUHPP_CONSTRUCTION_END(defaultProfile);
    TONATIUHPP_CONSTRUCTION_BATCH(assignProfile, "script_surface_assign_profile");
    parent->profileRT = profile;
    TONATIUHPP_CONSTRUCTION_END(assignProfile);
    TONATIUHPP_CONSTRUCTION_BATCH(wrap, "script_surface_wrap");
    return wrapNode(shape);
}

QJSValue NodeObject::insertProfile(const QString& name)
{
    TONATIUHPP_CONSTRUCTION_BATCH(timing, "script_insert_profile");
    if (!m_node || m_node->getTypeId() != TShapeKit::getClassTypeId())
        return QJSValue(0);
    const auto* services = ScriptSceneServices::forObject(this);
    auto* profile = services ? dynamic_cast<ProfileRT*>(services->create(
        ScriptSceneServices::FactoryKind::Profile, name)) : nullptr;
    if (!profile)
        return reportError(QString("NodeObject.insertProfile: unknown profile '%1'.").arg(name));
    static_cast<TShapeKit*>(m_node)->profileRT = profile;
    return wrapNode(profile);
}

QJSValue NodeObject::insertMaterial(const QString& name)
{
    TONATIUHPP_CONSTRUCTION_BATCH(timing, "script_insert_material");
    if (!m_node || m_node->getTypeId() != TShapeKit::getClassTypeId())
        return QJSValue(0);
    const auto* services = ScriptSceneServices::forObject(this);
    auto* material = services ? dynamic_cast<MaterialRT*>(services->create(
        ScriptSceneServices::FactoryKind::Material, name)) : nullptr;
    if (!material)
        return reportError(QString("NodeObject.insertMaterial: unknown material '%1'.").arg(name));
    static_cast<TShapeKit*>(m_node)->materialRT = material;
    return wrapNode(material);
}

QJSValue NodeObject::insertArmature(const QString& name)
{
    if (!m_node || m_node->getTypeId() != TrackerKit::getClassTypeId())
        return QJSValue(0);
    const auto* services = ScriptSceneServices::forObject(this);
    auto* armature = services ? dynamic_cast<TrackerArmature*>(services->create(
        ScriptSceneServices::FactoryKind::Tracker, name)) : nullptr;
    if (!armature)
        return reportError(QString("NodeObject.insertArmature: unknown tracker armature '%1'.").arg(name));
    static_cast<TrackerKit*>(m_node)->armature = armature;
    return wrapNode(armature);
}

void NodeObject::setName(const QString& name)
{
    if (m_node)
        m_node->setName(name.toLatin1().data());
}

void NodeObject::setParameter(const QString& name, const QString& value)
{
    TONATIUHPP_CONSTRUCTION_BATCH(timing, "script_set_parameter");
    if (!m_node)
        return;
    SoNode* node = m_node;
    if (m_node->getTypeId() == TSeparatorKit::getClassTypeId()) {
        node = static_cast<TSeparatorKit*>(m_node)->getPart("transform", true);
    } else if (m_node->getTypeId() == SunKit::getClassTypeId() && name == "shape") {
        const auto* services = ScriptSceneServices::forObject(this);
        auto* shape = services ? dynamic_cast<SunShape*>(services->create(
            ScriptSceneServices::FactoryKind::Sun, value)) : nullptr;
        if (!shape) {
            reportError(QString("NodeObject.setParameter: unknown sun shape '%1'.").arg(value));
            return;
        }
        if (auto* field = dynamic_cast<SoSFNode*>(m_node->getField(name.toLatin1().data())))
            field->setValue(shape);
        return;
    } else if (m_node->getTypeId() == AirKit::getClassTypeId() && name == "transmission") {
        const auto* services = ScriptSceneServices::forObject(this);
        auto* transmission = services ? dynamic_cast<AirTransmission*>(services->create(
            ScriptSceneServices::FactoryKind::Air, value)) : nullptr;
        if (!transmission) {
            reportError(QString("NodeObject.setParameter: unknown air transmission '%1'.").arg(value));
            return;
        }
        if (auto* field = dynamic_cast<SoSFNode*>(m_node->getField(name.toLatin1().data())))
            field->setValue(transmission);
        return;
    }

    SoField* field = node ? node->getField(name.toLatin1().data()) : nullptr;
    if (!field)
        return;
    if (field->getTypeId() == SoSFString::getClassTypeId())
        static_cast<SoSFString*>(field)->setValue(value.toLatin1().data());
    else
        field->set(value.toLatin1().data());
}

QJSValue NodeObject::FindInterception(QJSValue surface, QJSValue rays)
{
    auto* services = ScriptSceneServices::forObject(this);
    return services ? services->FindInterception(surface, rays)
                    : reportError("NodeObject.FindInterception is unavailable in this script context.");
}

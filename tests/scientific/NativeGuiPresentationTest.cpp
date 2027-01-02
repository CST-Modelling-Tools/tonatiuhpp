#include "NativePresentation.h"
#include "SceneSelection.h"
#include "core/NativeFluxCapture.h"
#include "core/NativeScientificSession.h"
#include "run/GuiTraceSeed.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>

namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    try {
        NativeProjectEditor editor;
        QString error;
        const QByteArray fixture=R"(#Inventor V2.1 ascii
TSceneKit {
 version "2020"
 world WorldKit {
   sun DEF Sun SunKit { position DEF SolarPosition SunPosition { azimuth 180 elevation 45 } }
   terrain TerrainKit { grid GridNode { min -10 -10 0 max 10 10 0 } }
 }
 group DEF Node TSeparatorKit {
   group Group {
     DEF Mirror TSeparatorKit {
       transform TTransform { translation 3 4 5 }
       group Group {
         DEF Shape TShapeKit {
           shapeRT ShapePlanar {}
           profileRT ProfileBox { uSize 2 vSize 4 }
           materialRT MaterialSpecular { reflectivity 1 }
           material MaterialGL { diffuseColor 0.2 0.3 0.4 }
         }
       }
     }
   }
 }
}
)";
        require(editor.loadBytes(fixture,&error),qPrintable(error));
        require(uniqueSceneChildName(editor.scientific()->layout(),0,"Mirror")=="Mirror_1" &&
            uniqueSceneChildName(editor.scientific()->layout(),0,"Node")=="Node" &&
            uniqueSceneChildName(editor.scientific()->layout(),1,"Shape")=="Shape_1",
            "Automatic names must be unique among siblings");
        auto linked=editor.clone();
        require(linked->appendChild("//Node","Destination","TSeparatorKit",
            "{ transform TTransform { translation 10 0 0 } group Group {} }",&error),qPrintable(error));
        require(linked->linkSurface("//Node/Mirror/Shape","//Node/Destination",&error),qPrintable(error));
        const auto& sharedLayout=linked->scientific()->layout();
        const auto& leaves=sharedLayout.traceLeaves();
        require(leaves.size()==2 && sharedLayout.node(leaves[0]).shape==sharedLayout.node(leaves[1]).shape &&
            sharedLayout.node(leaves[0]).path!=sharedLayout.node(leaves[1]).path,"Linked surfaces must share geometry but not occurrence identity");
        require(!linked->unlinkSurface("//Node/Mirror/Shape","Independent",&error),"Original definition must not be unlinked");
        require(linked->unlinkSurface("//Node/Destination/Shape","Independent",&error),qPrintable(error));
        require(!linked->project().bytes().contains("USE Shape") && linked->project().bytes().contains("DEF Independent TShapeKit"),
            "Independent surface must replace only the chosen USE reference");
        require(linked->scientific()->layout().traceLeaves().size()==2,"Unlink must preserve both scientific surfaces");
        // A named component reused by USE is still protected, even if its
        // owning surface itself has only one occurrence.
        auto sharedOpticsBytes=fixture;
        sharedOpticsBytes.replace("materialRT MaterialSpecular { reflectivity 1 }",
            "materialRT DEF MirrorOptics MaterialSpecular { reflectivity 1 }");
        sharedOpticsBytes.replace("material MaterialGL { diffuseColor 0.2 0.3 0.4 }\n         }",
            "material MaterialGL { diffuseColor 0.2 0.3 0.4 }\n         }\n"
            "         DEF Second TShapeKit { shapeRT ShapePlanar {} profileRT ProfileBox { uSize 1 vSize 1 } materialRT USE MirrorOptics }");
        NativeProjectEditor sharedOptics;
        require(sharedOptics.loadBytes(sharedOpticsBytes,&error),qPrintable(error));
        auto sharedOpticsSnapshot=sharedOptics.snapshot(false,&error);
        require(bool(sharedOpticsSnapshot),qPrintable(error));
        auto& sharedOpticsLayout=sharedOpticsSnapshot->layout();
        sharedOpticsLayout.resolvePlacements(Transform::Identity);
        const auto sharedOpticsLeaves=sharedOpticsLayout.traceLeaves();
        require(sharedOpticsLeaves.size()==2 &&
            sharedOpticsLayout.node(sharedOpticsLeaves[0]).material==sharedOpticsLayout.node(sharedOpticsLeaves[1]).material,
            "Shared optical fixture must contain two surfaces using the same optical material");
        const auto sharedOpticsBefore=sharedOptics.project().bytes();
        require(!sharedOptics.replaceComponent("//Node/Mirror/Shape","materialRT",
            "MaterialSpecular { reflectivity 0.8 }",&error) &&
            error.contains("shared definitions or references") &&
            sharedOptics.project().bytes()==sharedOpticsBefore,
            "Replacing genuinely shared optical material must not mutate the document");
        auto generatedField=editor.clone();
        require(generatedField->appendPlanarHeliostatField("//Node","Field",{{12,20,0},{22,20,0}},
            6.,4.,3.,.95,.002,{0,0,100},&error),qPrintable(error));
        auto trackedField=generatedField->snapshot(true,&error);
        require(bool(trackedField),qPrintable(error));
        require(trackedField->layout().traceLeaves().size()==3,"Generated field must add two actual optical surfaces");
        // A freshly opened field uses the same solution as the scientific
        // tracker policy, without an operator having to enable a GUI switch.
        NativeProjectEditor reopenedField;
        require(reopenedField.loadBytes(generatedField->project().bytes(),&error),qPrintable(error));
        const auto automatic=makeNativePresentation(reopenedField);
        require(automatic.snapshot.authoredCount==3,"Automatic field presentation lost surfaces");
        const auto mirrorIndex=trackedField->layout().traceLeaves().at(1);
        const auto normal=trackedField->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1});
        const auto autoNormal=automatic.document->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1});
        auto storedField=reopenedField.snapshot(false,&error);
        require(bool(storedField),qPrintable(error));
        storedField->layout().resolvePlacements(Transform::Identity);
        const auto storedNormal=storedField->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1});
        require((normal-autoNormal).norm()<1e-10 && (autoNormal-storedNormal).norm()>1e-4,
            "GUI did not resolve the loaded tracker placements");
        const auto& displayedNormal=automatic.snapshot.scene.instances().at(1).transform.z;
        require((autoNormal-vec3d(displayedNormal.x,displayedNormal.y,displayedNormal.z)).norm()<1e-6,
            "Displayed and scientific tracker placements differ");
        const auto originalBytes=reopenedField.project().bytes();
        // The calculator and inspector edit component text without its DEF
        // prefix, as in named Sun definitions in existing heliostat fields.
        auto editedSun=automatic.metadata.worldComponents.value("sun").text(originalBytes);
        const QMap<QByteArray,int> sunParts{{"position",-1},{"shape",-1},{"aperture",-1}};
        QMap<QByteArray,QByteArray> authoredSunParts;
        require(ScientificProjectReader::componentFields(editedSun,sunParts,authoredSunParts,&error),qPrintable(error));
        auto editedPosition=authoredSunParts.value("position");
        require(ScientificProjectReader::changeComponentFields(editedPosition,
            {{"azimuth",1},{"elevation",1},{"irradiance",1},{"trackable",1}},
            {{"azimuth","95"},{"elevation","30"}},&error),qPrintable(error));
        require(ScientificProjectReader::changeComponentFields(editedSun,sunParts,
            {{"position",editedPosition}},&error),qPrintable(error));
        require(reopenedField.replaceComponent({},"sun",editedSun,&error),qPrintable(error));
        auto expectedSunBytes=originalBytes;
        expectedSunBytes.replace("azimuth 180 elevation 45","azimuth 95 elevation 30");
        require(reopenedField.project().bytes()==expectedSunBytes,
            "Sun editing must retain both named definitions and all unrelated authored bytes");
        const auto changedSun=makeNativePresentation(reopenedField);
        const auto changedNormal=changedSun.document->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1});
        require((changedNormal-autoNormal).norm()>1e-4,"Changed sun did not update tracker");
        require(reopenedField.restoreRevision(originalBytes,&error),qPrintable(error));
        const auto restored=makeNativePresentation(reopenedField);
        require((restored.document->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1})-autoNormal).norm()<1e-10,
            "Undo did not restore tracker placement");
        require(reopenedField.replaceComponent("//Node/Field/H_1/Tracker","target",
            "TrackerTarget { aimingType global aimingPoint 45 30 80 }",&error),qPrintable(error));
        const auto changedAim=makeNativePresentation(reopenedField);
        require((changedAim.document->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1})-autoNormal).norm()>1e-4,
            "Changed aiming point did not update tracker");
        require(reopenedField.restoreRevision(originalBytes,&error),qPrintable(error));
        require(reopenedField.replaceComponent({},"sun",
            "SunKit { position SunPosition { azimuth 95 elevation 30 trackable FALSE } }",&error),qPrintable(error));
        const auto nonTrackable=makeNativePresentation(reopenedField);
        require((nonTrackable.document->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1})-storedNormal).norm()<1e-10,
            "Non-trackable sun changed authored placement");
        require(reopenedField.restoreRevision(originalBytes,&error),qPrintable(error));
        // Disable one real tracker: its saved joint orientations must be
        // retained, while the other mirror remains automatically tracked.
        QByteArray disabledTracker="TrackerKit";
        const QString trackerPath="//Node/Field/H_1/Tracker";
        QByteArray trackerType,trackerBody;
        require(reopenedField.copyNode(trackerPath,trackerType,trackerBody,&error),qPrintable(error));
        disabledTracker+=" "+trackerBody;
        require(ScientificProjectReader::changeComponentFields(disabledTracker,
            {{"armature",-1},{"target",-1},{"enabled",1},{"shape",1}},{{"enabled","FALSE"}},&error),qPrintable(error));
        require(reopenedField.replaceNodeBody(trackerPath,disabledTracker.mid(disabledTracker.indexOf('{')),&error),qPrintable(error));
        const auto disabledField=makeNativePresentation(reopenedField);
        require((disabledField.document->layout().node(mirrorIndex).worldTransform.transformVector({0,0,1})-storedNormal).norm()<1e-10,
            "Disabled tracker did not retain authored placement");
        const auto secondMirror=trackedField->layout().traceLeaves().at(2);
        require((disabledField.document->layout().node(secondMirror).worldTransform.transformVector({0,0,1})-
            trackedField->layout().node(secondMirror).worldTransform.transformVector({0,0,1})).norm()<1e-10,
            "Disabling one tracker changed another");
        auto unattached=editor.clone();
        require(unattached->appendChild("//Node/Mirror","Tracker","TrackerKit",
            "{ enabled FALSE armature TrackerArmature2A {} target TrackerTarget {} }",&error),qPrintable(error));
        require(makeNativePresentation(*unattached).snapshot.authoredCount==1,
            "Cannot insert a disabled tracker before creating its joints");
        auto beforeInvalidField=generatedField->project().bytes();
        require(!generatedField->appendPlanarHeliostatField("//Node","Invalid",{{12,20,0},{12,20,0}},
            6.,4.,3.,.95,.002,{0,0,100},&error) && generatedField->project().bytes()==beforeInvalidField,
            "Duplicate heliostat locations must not change the document");
        // Verify a legacy angular profile can be installed together with
        // its new geometry while retaining all unrelated authored fields.
        auto sphereEditor=editor.clone();
        const auto spherePath=editor.scientific()->layout().node(2).path;
        QByteArray sphereKit,sphereBody;
        require(sphereEditor->copyNode(spherePath,sphereKit,sphereBody,&error),qPrintable(error));
        QByteArray sphereComponent=sphereKit+" "+sphereBody;
        require(ScientificProjectReader::changeComponentFields(sphereComponent,{{"shapeRT",-1},{"profileRT",-1},{"materialRT",-1},{"material",-1}},
            {{"shapeRT","ShapeSphere {}"},{"profileRT",defaultSceneProfile("ShapeSphere")}},&error),qPrintable(error));
        require(sphereEditor->replaceNodeBody(spherePath,sphereComponent.mid(sphereComponent.indexOf('{')),&error),qPrintable(error));
        require(makeNativePresentation(*sphereEditor).snapshot.authoredCount==1 &&
            sphereEditor->project().bytes().contains("MaterialSpecular { reflectivity 1 }") &&
            sphereEditor->project().bytes().contains("uSize 360d vSize 180d"),
            "Geometry type change must retain optics and use the original angular domain");

        // Effective values are returned separately from stored source.
        // Querying an omitted default must not materialize it in the document.
        QMap<QByteArray,QByteArray> storedDefaults,resolvedDefaults;
        const QMap<QByteArray,int> transformFields{{"translation",3},{"rotation",4},{"scale",3}};
        require(ScientificProjectReader::componentFields("TTransform { translation 3 4 5 }",
            transformFields,storedDefaults,&error,&resolvedDefaults),qPrintable(error));
        require(storedDefaults.size()==1 && resolvedDefaults.value("translation")=="3 4 5" &&
            resolvedDefaults.value("rotation")=="0 0 1 0" && resolvedDefaults.value("scale")=="1 1 1",
            "Incorrect effective transform values");
        const QMap<QByteArray,int> opticalFields{{"reflectivity",1},{"slope",1},{"distribution",1}};
        require(ScientificProjectReader::componentFields("MaterialSpecular {}",opticalFields,
            storedDefaults,&error,&resolvedDefaults),qPrintable(error));
        require(storedDefaults.isEmpty() && resolvedDefaults.value("reflectivity")=="0.95" &&
            resolvedDefaults.value("slope")=="0.002" && resolvedDefaults.value("distribution")=="Gaussian",
            "Incorrect effective optical defaults");
        QByteArray oneFieldEdit="MaterialSpecular {}";
        require(ScientificProjectReader::changeComponentFields(oneFieldEdit,opticalFields,{{"reflectivity","0.9"}},&error),qPrintable(error));
        require(ScientificProjectReader::componentFields(oneFieldEdit,opticalFields,storedDefaults,&error,&resolvedDefaults),qPrintable(error));
        require(storedDefaults.size()==1 && resolvedDefaults.value("reflectivity")=="0.9" &&
            resolvedDefaults.value("slope")=="0.002","Editing one value authored unrelated defaults");
        require(ScientificProjectReader::componentFields("SunKit {}",{{"position",-1},{"shape",-1},{"aperture",-1}},
            storedDefaults,&error,&resolvedDefaults),qPrintable(error));
        require(storedDefaults.isEmpty() && resolvedDefaults.value("position")=="SunPosition {}" &&
            resolvedDefaults.value("shape")=="SunShapePillbox {}","Incorrect implicit sun components");
        require(ScientificProjectReader::componentFields("TrackerArmature1A {}",{{"primaryAxis",3}},
            storedDefaults,&error,&resolvedDefaults) && resolvedDefaults.value("primaryAxis")=="0 1 0",
            "Incorrect one-axis tracker default");
        require(ScientificProjectReader::componentFields("TrackerArmature2A {}",{{"primaryAxis",3}},
            storedDefaults,&error,&resolvedDefaults) && resolvedDefaults.value("primaryAxis")=="0 0 -1",
            "Incorrect two-axis tracker default");
        require(editor.project().bytes()==fixture,"Inspector read changed authored project");
        // A structural edit changes the authoritative paths, not just GUI labels.
        NativeProjectEditor authoring;
        auto exclusions=fixture;
        exclusions.replace("elevation 45 } }","elevation 45 } aperture SunAperture { disabledNodes \"//Node/Mirror/Shape;//Node/MirrorOther\" } }");
        require(authoring.loadBytes(exclusions,&error),qPrintable(error));
        require(authoring.appendChild("//Node","Destination","TSeparatorKit",
            "{ transform TTransform { translation 10 0 0 } group Group {} }",&error),qPrintable(error));
        require(authoring.renameNode("//Node/Mirror","Reflector",&error),qPrintable(error));
        require(authoring.scientific()->world().disabledPaths==QStringList{"//Node/Reflector/Shape","//Node/MirrorOther"},
            "Rename changed or lost an unrelated aperture exclusion");
        const auto renamed=authoring.project().bytes();
        require(!authoring.renameNode("//Node/Reflector","Destination",&error) && authoring.project().bytes()==renamed,
            "Duplicate name was accepted or candidate was changed");
        require(!authoring.moveNode("//Node/Reflector","//Node/Reflector",{},&error) && authoring.project().bytes()==renamed,
            "Cyclic move was accepted or candidate was changed");
        require(authoring.moveNode("//Node/Destination","//Node","//Node/Reflector",&error),qPrintable(error));
        require(authoring.scientific()->layout().node(1).path=="//Node/Destination","Sibling order not retained");
        require(authoring.moveNode("//Node/Reflector","//Node/Destination",{},&error),qPrintable(error));
        require(authoring.scientific()->world().disabledPaths==QStringList{"//Node/Destination/Reflector/Shape","//Node/MirrorOther"},
            "Move did not remap disabled subtree paths");
        const auto moved=makeNativePresentation(authoring);
        require(moved.snapshot.scene.instances().front().transform.origin.x==13,
            "Move did not retain local placement and compose the new parent");
        QTemporaryDir components;
        require(components.isValid(),"Cannot create temporary component directory");
        const auto componentPath=QDir(components.path()).filePath("reflector.tcmp");
        require(authoring.exportComponent("//Node/Destination/Reflector",componentPath,&error),qPrintable(error));
        require(authoring.importComponent("//Node","Imported",componentPath,&error),qPrintable(error));
        const auto imported=makeNativePresentation(authoring);
        require(imported.snapshot.authoredCount==2 &&
                imported.snapshot.scene.instances().at(1).transform.origin.x==3,
            "Component import did not preserve independent geometry and local placement");
        require(authoring.removeNode("//Node/Destination/Reflector",&error),qPrintable(error));
        require(authoring.scientific()->world().disabledPaths==QStringList{"//Node/MirrorOther"},
            "Deletion retained an exclusion for a removed occurrence");
        require(authoring.restoreRevision(renamed,&error),qPrintable(error));
        require(authoring.scientific()->world().disabledPaths==QStringList{"//Node/Reflector/Shape","//Node/MirrorOther"},
            "Undo revision did not restore scientific exclusions");
        const auto initial=makeNativePresentation(editor);
        require(initial.snapshot.authoredCount==1,"Incorrect authored count");
        const auto& instance=initial.snapshot.scene.instances().front();
        require(instance.id==2 && instance.transform.origin.x==3 &&
            instance.transform.origin.y==4 && instance.transform.origin.z==5,"Incorrect scientific placement");
        const auto& appearance=initial.snapshot.scene.appearances().at(instance.appearance);
        require(appearance.finish==visualization::DisplayFinish::Mirror,"Mirror style lost");
        require(initial.snapshot.world.azimuth==180 && initial.snapshot.world.elevation==45,"Sun angles lost");
        const auto& mesh=initial.snapshot.scene.meshes().at(instance.mesh);
        require(mesh.triangles.size()==6 && mesh.positions.size()==4,"Invalid planar presentation mesh");
        auto edited=editor.clone();
        const auto path=editor.scientific()->layout().node(1).path;
        require(edited->setTransformField(path,"translation","8 9 10",&error),qPrintable(error));
        // A ground-level optical surface remains exactly at its authored
        // height. The renderer gives the separate terrain lower depth priority;
        // it must not move scientific vertices or share the optical appearance.
        auto groundLevel=editor.clone();
        require(groundLevel->setTransformField(path,"translation","3 4 0",&error),qPrintable(error));
        const auto groundScene=makeNativePresentation(*groundLevel);
        const auto& optical=groundScene.snapshot.scene.instances().front();
        const auto& terrain=groundScene.snapshot.scene.instances().back();
        require(groundScene.snapshot.authoredCount==1 && groundScene.snapshot.scene.instances().size()==2,
            "Incorrect ground instance count");
        require(optical.transform.origin.z==0 && terrain.transform.origin.z==0 && optical.selectable && !terrain.selectable,
            "Ground-level authored geometry changed");
        require(optical.appearance!=terrain.appearance && !terrain.castsShadows && terrain.receivesShadows,
            "Terrain must have a separate display-only material");
        const auto next=makeNativePresentation(*edited);
        require(selectedSurfaceOccurrences(editor.scientific()->layout(),{0,1,2,2})==std::vector<std::size_t>{2},
            "Overlapping selected groups and surfaces duplicated occurrence identity");
        require(selectedSurfaceOccurrences(editor.scientific()->layout(),{}).empty(),"Empty selection included surfaces");
        require(next.snapshot.scene.instances().front().transform.origin.x==8,"Edited pose not published");
        require(initial.snapshot.scene.instances().front().transform.origin.x==3 &&
            editor.project().bytes()==fixture,"Previous authored revision mutated");
        require(initial.snapshot.scene.meshes().front().triangles==next.snapshot.scene.meshes().front().triangles,
            "Placement changed presentation topology");
        require(!edited->setTransformField(path,"scale","0 1 1",&error),"Singular placement accepted");
        const auto root=edited->scientific()->layout().node(0).path;
        require(edited->appendChild(root,"Extra","TSeparatorKit","{ group Group {} }",&error),qPrintable(error));
        QByteArray type,body;
        require(edited->copyNode(path,type,body,&error),qPrintable(error));
        const auto beforeCopy=edited->project().bytes();
        require(!edited->appendChild(root,"Mirror",type,body,&error),"Duplicate accepted");
        require(beforeCopy==edited->project().bytes(),"Rejected edit mutated project");
        require(edited->appendChild(root,"Copy",type,body,&error),qPrintable(error));
        require(makeNativePresentation(*edited).snapshot.authoredCount==2,"Copy not published");
        const auto both=selectedSurfaceOccurrences(edited->scientific()->layout(),{0,1});
        require(both.size()==2 && both.front()!=both.back(),"Multiple surfaces not independently selected");
        require(edited->removeNode(root+"/Copy",&error),qPrintable(error));
        require(makeNativePresentation(*edited).snapshot.authoredCount==1,"Delete not published");
        require(edited->setWorldCamera("{ position 2 -10 8 rotation 0 -35 perspective TRUE angle 45 orthographicHeight 32 }",&error),qPrintable(error));
        const auto camera=makeNativePresentation(*edited).snapshot.world.camera;
        require(camera && camera->angle==45 && camera->position.x==2,"Saved camera not published");
        const auto shapePath=edited->scientific()->layout().node(2).path;
        QByteArray component;
        require(edited->componentText(shapePath,"material",component,&error),qPrintable(error));
        require(component.startsWith("MaterialGL"),"Missing authored display component");
        require(edited->replaceComponent(shapePath,"material","MaterialGL { diffuseColor 0.1 0.5 0.8 }",&error),qPrintable(error));
        const auto colored=makeNativePresentation(*edited);
        require(colored.metadata.occurrences.at(2).diffuse.y==0.5,"Display color not restored");
        const auto beforeRejected=edited->project().bytes();
        require(!edited->replaceComponent(shapePath,"shapeRT","UnknownShape {}",&error),"Unsupported scientific shape accepted");
        require(edited->project().bytes()==beforeRejected,"Failed component edit changed authored project");
        // A form edit changes only one authored field, including nested
        // components, and undo reconstruction uses the original asset base.
        QByteArray form="MaterialGL { diffuseColor 0.1 0.5 0.8 # keep comment\n transparency 0.25 }";
        const QMap<QByteArray,int> schema{{"diffuseColor",3},{"transparency",1}};
        QMap<QByteArray,QByteArray> values;
        require(ScientificProjectReader::componentFields(form,schema,values,&error),qPrintable(error));
        require(values.value("transparency")=="0.25","Missing field value");
        require(ScientificProjectReader::changeComponentFields(form,schema,{{"diffuseColor","0.2 0.6 0.9"}},&error),qPrintable(error));
        require(form.contains("# keep comment") && form.contains("transparency 0.25"),"Unrelated authored fields were overwritten");
        const auto formBefore=form;
        require(!ScientificProjectReader::changeComponentFields(form,schema,{{"diffuseColor","0.2"}},&error),"Invalid arity accepted");
        require(form==formBefore,"Rejected field edit mutated component");
        QByteArray sun="SunKit { position SunPosition { irradiance 900 } shape SunShapePillbox { thetaMax 0.00465 } }";
        require(ScientificProjectReader::changeComponentFields(sun,{{"position",-1},{"shape",-1},{"aperture",-1}},
            {{"position","SunPosition { irradiance 900 azimuth 42 }"}},&error),qPrintable(error));
        require(sun.contains("thetaMax 0.00465"),"Sunshape lost during solar position edit");
        require(edited->replaceComponent(shapePath,"material",form,&error),qPrintable(error));
        const auto formScene=makeNativePresentation(*edited);
        require(formScene.metadata.occurrences.at(2).components[3].text(edited->project().bytes()).contains("transparency 0.25"),
            "Inspector component offset not restored");
        auto history=edited->clone();
        require(history->restoreRevision(fixture,&error),qPrintable(error));
        require(history->project().bytes()==fixture && history->scientific()->layout().size()==editor.scientific()->layout().size(),
            "Revision restoration failed");
        // Use the actual native scientific executor to compare every binned
        // incident event with its oriented surface tally. The planar target
        // has 8 square metres, split into eight equal-area cells.
        auto flux=std::make_shared<NativeFluxCapture>();
        const auto& node=initial.document->layout().node(2);
        flux->id=2; flux->front=true; flux->path=node.path; flux->shape=node.shape;
        require(flux->grid.initialize(*node.shape,node.profile->getBox(),node.worldTransform,2,4,&error),qPrintable(error));
        SimulationConfig config; config.rays=12000; config.masterSeed=12345;
        config.surfacePowerTargets.emplace_back(node.path,true);
        NativeScientificSession session;
        require(session.prepare(std::make_unique<ScientificDocument>(*initial.document),config,&error,CaptureFluxHit{flux}),qPrintable(error));
        require(session.start(&error) && session.waitForFinished(&error),qPrintable(error));
        require(flux->error.isEmpty(),qPrintable(flux->error));
        const auto& traced=session.result();
        require(traced.surfacePower.size()==1 && traced.surfacePower.front().counts.incident()>0 &&
            traced.surfacePower.front().counts.incident()==std::uint64_t(flux->grid.hits()),"Flux hit count differs from incident interactions");
        // A repeated Run starts an independent stream, even if the user
        // leaves the initial seed unchanged. The 32-bit sequence wraps.
        const QSet<qulonglong> usedSeeds{config.masterSeed,config.masterSeed+1};
        const auto appendSeed=GuiTraceSeed::nextUnused(config.masterSeed,usedSeeds);
        require(appendSeed && *appendSeed==config.masterSeed+2,"Append must skip used seeds");
        const auto wrapped=GuiTraceSeed::nextUnused(4294967295ULL,QSet<qulonglong>{4294967295ULL,0ULL});
        require(wrapped && *wrapped==1,"Append seed must wrap without repeating a stream");
        auto nextFlux=std::make_shared<NativeFluxCapture>();
        nextFlux->id=flux->id; nextFlux->front=flux->front; nextFlux->path=flux->path; nextFlux->shape=flux->shape;
        require(nextFlux->grid.initialize(*node.shape,node.profile->getBox(),node.worldTransform,2,4,&error),qPrintable(error));
        auto nextConfig=config; nextConfig.rays=8000; nextConfig.masterSeed=*appendSeed;
        NativeScientificSession nextSession;
        require(nextSession.prepare(std::make_unique<ScientificDocument>(*initial.document),nextConfig,&error,CaptureFluxHit{nextFlux}),qPrintable(error));
        require(nextSession.start(&error) && nextSession.waitForFinished(&error),qPrintable(error));
        const auto& nextTrace=nextSession.result();
        require(nextFlux->error.isEmpty() && nextTrace.surfacePower.size()==1 &&
            nextTrace.surfacePower.front().counts.incident()==std::uint64_t(nextFlux->grid.hits()) &&
            nextTrace.inputPowerWatts()==traced.inputPowerWatts(),"Independent run tally or illumination mismatch");
        auto accumulated=flux->grid;
        require(accumulated.merge(nextFlux->grid,&error),qPrintable(error));
        require(accumulated.hits()==flux->grid.hits()+nextFlux->grid.hits(),"Independent run hits were not appended");
        const auto totalRays=traced.raysTraced+nextTrace.raysTraced;
        require(totalRays==20000,"Expected 20,000 cumulative primary rays");
        FluxGridComputationResult accumulatedGrid;
        const double cumulativePower=traced.inputPowerWatts()/double(totalRays);
        require(accumulated.finish(cumulativePower,&accumulatedGrid,&error),qPrintable(error));
        require(std::abs(accumulatedGrid.powerTotal-(flux->grid.hits()+nextFlux->grid.hits())*cumulativePower)<1e-9,
            "Independent run normalization must use total primary rays");
        // A combined run must normalize summed raw counts using the sum
        // of primary rays, instead of adding already normalized heatmaps.
        auto first=flux->grid;
        auto second=flux->grid;
        require(first.merge(second,&error),qPrintable(error));
        FluxGridComputationResult combined;
        require(first.finish(traced.powerPerRay/2.,&combined,&error),qPrintable(error));
        require(combined.binsPhotons.rows()==2 && combined.binsPhotons.cols()==4,
            "Cumulative grid dimensions changed");
        FluxGridComputation::Accumulator angular;
        SphereSurfaceGeometry sphere;
        const Box2D region({-.5,-.5},{.5,.5});
        require(angular.initialize(sphere,region,Transform::Identity,4,4,&error),qPrintable(error));
        require(angular.add(sphere.getPoint(.1,.2),&error),qPrintable(error));
        require(!angular.merge(second,&error),"Different geometries must not be merged");
        FluxGridComputationResult sphereGrid;
        require(angular.finish(2.,&sphereGrid,&error) && sphereGrid.gridArea>0. && sphereGrid.powerTotal==2.,
            "Angular grid failed to preserve incident power");
        FluxGridComputationResult grid;
        require(flux->grid.finish(traced.powerPerRay,&grid,&error),qPrintable(error));
        require(std::abs(grid.gridArea-8.)<1e-10 && std::abs(grid.powerTotal-traced.powerWatts(traced.surfacePower.front().counts).incident)<1e-9,
            "Flux area or incident power differs from authoritative trace");
        require(combined.binsFlux==grid.binsFlux && combined.powerTotal==grid.powerTotal,
            "Cumulative normalization changed flux for identical scaled counts");
        for (int k=0;k<grid.binsPhotons.data().size();++k)
            require(combined.binsPhotons.data()[k]==2*grid.binsPhotons.data()[k],"Cumulative counts were not added");
        double integral=0.;
        for (auto v:grid.binsFlux.data()) integral+=v;
        require(std::abs(integral-grid.powerTotal)<1e-9,"Flux integration differs from incident power");
        // Exercise the new native surface interpretation using finite, simple
        // geometry, without introducing any test-only runtime interface.
        require(edited->replaceComponent(shapePath,"shapeRT","ShapeFunctionZ { functionZ \"0\" dims 3 3 }",&error),qPrintable(error));
        const auto function=makeNativePresentation(*edited);
        const auto& fm=function.snapshot.scene.meshes().at(function.snapshot.scene.instances().front().mesh);
        require(fm.triangles.size()==24,"Function surface triangulation incorrect");
        require(edited->replaceComponent(shapePath,"shapeRT","ShapeMapN { dims 2 2 normals [ 0 0 1, 0 0 1, 0 0 1, 0 0 1 ] }",&error),qPrintable(error));
        require(makeNativePresentation(*edited).snapshot.authoredCount==1,"Normal map surface not published");
        std::cout<<"Native presentation and transactional edit passed.\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}

#include "NativePresentation.h"
#include "SceneSelection.h"
#include "FluxDialog.h"
#include "core/NativeScientificSession.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <QCoreApplication>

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
   sun SunKit { position SunPosition { azimuth 180 elevation 45 } }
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
        FluxGridComputationResult grid;
        require(flux->grid.finish(traced.powerPerRay,&grid,&error),qPrintable(error));
        require(std::abs(grid.gridArea-8.)<1e-10 && std::abs(grid.powerTotal-traced.powerWatts(traced.surfacePower.front().counts).incident)<1e-9,
            "Flux area or incident power differs from authoritative trace");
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

#include "NativePresentation.h"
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
        const auto next=makeNativePresentation(*edited);
        require(next.snapshot.scene.instances().front().transform.origin.x==8,"Edited pose not published");
        require(initial.snapshot.scene.instances().front().transform.origin.x==3 &&
            editor.project().bytes()==fixture,"Previous authored revision mutated");
        require(initial.snapshot.scene.meshes().front().triangles==next.snapshot.scene.meshes().front().triangles,
            "Placement changed presentation topology");
        require(!edited->setTransformField(path,"scale","0 1 1",&error),"Singular placement accepted");
        std::cout<<"Native presentation and transactional edit passed.\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}

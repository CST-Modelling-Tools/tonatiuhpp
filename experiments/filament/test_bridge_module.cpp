#include "../renderer/FilamentBridge.h"
#include <QCoreApplication>
#include <QLibrary>
#include <QDebug>
#include <cstring>
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    if (app.arguments().size()!=2) return 1;
    QLibrary library(app.arguments().at(1));
    if (!library.load()) { qCritical() << library.errorString(); return 2; }
    const auto entry=reinterpret_cast<TppFilamentBridgeEntryV5>(library.resolve("tpp_filament_bridge_v5"));
    if (!entry) return 3;
    const auto* api=entry();
    if (!api || api->version!=TPP_FILAMENT_BRIDGE_VERSION || api->struct_size!=sizeof(TppFilamentBridgeV5) ||
        !api->create || !api->destroy || !api->render || !api->select || !api->overlay || !api->style || !api->resolved_api || !api->replace_scene || !api->atmosphere) return 4;
    char error[128]{};
    // Exercise the real DLL at the ABI boundary without a display or GPU.
    if (api->create(nullptr,".","{}",2,TPP_API_AUTO,error,sizeof(error)) || !std::strlen(error)) return 5;
    if (api->render(nullptr,nullptr,1,1,error,sizeof(error))!=TPP_FRAME_ERROR || !std::strlen(error)) return 6;
    if (api->select(nullptr,nullptr,0,error,sizeof(error))!=0 || !std::strlen(error)) return 7;
    if (api->resolved_api(nullptr)!=TPP_API_AUTO) return 8;
    if (api->overlay(nullptr,nullptr,0,nullptr,0,0,error,sizeof(error))!=0 || !std::strlen(error)) return 9;
    if (api->style(nullptr,TPP_DRAW_MESH,0,error,sizeof(error))!=0 || !std::strlen(error)) return 10;
    if (api->replace_scene(nullptr,"{}",2,error,sizeof(error))!=TPP_REVISION_ERROR || !std::strlen(error)) return 11;
    if (api->atmosphere(nullptr,1,1,error,sizeof(error))!=0 || !std::strlen(error)) return 12;
    api->destroy(nullptr);
    qInfo() << "PASS: DLL export, ABI version, missing-session validation and exception containment";
    return 0;
}

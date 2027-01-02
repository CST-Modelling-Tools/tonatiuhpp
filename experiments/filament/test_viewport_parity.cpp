#include "../renderer/BridgeCamera.h"
#include "../renderer/embedded/Navigation.h"
#include "../renderer/ViewportPresentation.h"
#include "../renderer/GeographicDirections.h"
#include <iostream>
using namespace visualization;
using namespace embedded_filament;
void check(bool b,const char* why) { if (!b) throw std::runtime_error(why); }
bool near(Vec3 a,Vec3 b) { const auto d=a-b; return dot(d,d)<1e-10; }
int main() {
    try {
        // The compass follows world azimuth, not camera translation or plant scale.
        using namespace geography;
        check(near(horizonPoint(0,1,0),{0,1,0}) &&
              near(horizonPoint(90,1,0),{1,0,0}) &&
              near(horizonPoint(180,1,0),{0,-1,0}) &&
              near(horizonPoint(270,1,0),{-1,0,0}),"canonical geographic axes");
        check(label(0)=="N" && label(45)=="NE" && label(90)=="E" &&
              label(135)=="SE" && label(180)=="S" && label(225)=="SW" &&
              label(270)=="W" && label(315)=="NW" && label(355)=="355","geographic labels");
        check(tickHeight(0)>tickHeight(15) && tickHeight(15)>tickHeight(5) &&
              tickHeight(5)>tickHeight(1),"tick hierarchy");
        for (auto size:{Viewport{1103,750},Viewport{400,900}}) {
            for (double az:{0.,90.,180.,270.}) {
                CameraState c;
                c.eye={20,-50,20}; c.target=c.eye+horizonPoint(az,1,0);
                c.verticalFovDegrees=70;
                AngularView angular(c,size);
                check(near(*angular.project(horizonPoint(az,180,0)),{}),"heading centered");
                auto right=angular.project(horizonPoint(az+10,180,0));
                check(right && right->x>0,"azimuth increases toward right");
                check(!angular.project(horizonPoint(az+180,180,0)),"rear horizon clipped");
                auto lines=strokes(angular);
                auto vertices=triangles(lines,0);
                check(!vertices.empty() && vertices.size()%6==0 && vertices.size()<=32766,"bounded compass triangles");
                for (auto point:vertices)
                    check(std::isfinite(point.x) && std::isfinite(point.y) &&
                          std::abs(point.x)<=size.width/2.+25 && std::abs(point.y)<=size.height/2.+25,
                          "clipped finite compass geometry");
                auto translated=c; translated.eye=translated.eye+Vec3{1e5,2e5,3e5};
                translated.target=translated.target+Vec3{1e5,2e5,3e5};
                translated.projection=Projection::Orthographic;
                check(angular.same(AngularView(translated,size)),"angular sky invariant to position/projection");
                const auto p=backgroundPlane(c,size,angular);
                const auto depth=dot(p.center-c.eye,angular.forward);
                check(depth>c.nearPlane && depth<c.farPlane,"background lies inside clipping interval");
                check(std::abs(p.unitsPerPixel*size.height-2*depth*angular.tangent)<1e-8,"perspective background scale");
                const auto op=backgroundPlane(translated,size,AngularView(translated,size));
                check(std::abs(op.unitsPerPixel*size.height-translated.orthographicHeight)<1e-8,"orthographic background scale");
            }
        }
        // The inverse sky-ray mapping matches the projected horizon with
        // narrow lenses, downward pitch and roll, independent of plant projection.
        for (double fov:{10.,30.,70.}) {
            const Viewport size{1600,910};
            CameraState c;
            c.eye={500,600,700}; c.target=c.eye+Vec3{0,1,-0.05};
            c.up=normalized({0.18,0,1}); c.verticalFovDegrees=fov;
            const AngularView angular(c,size);
            const auto center=angular.project(horizonPoint(0,1,0));
            check(center.has_value(),"north in view");
            check(std::abs(angular.ray(center->x,center->y).z)<1e-12 &&
                  near(angular.ray(center->x,center->y),{0,1,0}),"shared displayed horizon");
            const auto lines=strokes(angular);
            bool cardinal=false,ring=false;
            for (const auto& line:lines) {
                if (line.width==1.4 && std::abs(angular.ray(line.a.x,line.a.y).z)<1e-10 &&
                    std::abs(angular.ray(line.b.x,line.b.y).z)<1e-10) ring=true;
                if (line.width==2.4 && near(line.a,*center)) {
                    const auto delta=line.b-line.a;
                    check(std::abs(std::sqrt(dot(delta,delta))-22)<1e-10,"constant cardinal tick height");
                    check(angular.ray(line.b.x,line.b.y).z>0,"tick extends skyward");
                    cardinal=true;
                }
            }
            check(cardinal && ring,"north cardinal tick and exact horizon emitted");
            c.projection=Projection::Orthographic; c.orthographicHeight=12345;
            const AngularView ortho(c,size);
            check(angular.same(ortho) && near(ortho.ray(center->x,center->y),{0,1,0}),"orthographic sky/horizon parity");
        }
        CameraState zenith; zenith.eye={0,0,0}; zenith.target={0,0,1}; zenith.up={0,1,0};
        check(strokes(AngularView(zenith,{1103,750})).empty(),"horizon hidden at zenith");
        check(drawModeFromBridge(TPP_DRAW_BOTH)==DrawMode::Both,"style ABI");
        bool rejected=false;
        try { drawModeFromBridge(999); } catch (const std::invalid_argument&) { rejected=true; }
        check(rejected,"invalid style rejected");
        const Mesh mesh{{{-2,-2,0},{2,-2,0},{2,2,0},{-2,2,0}},{0,1,2,0,2,3}};
        check(meshEdges(mesh)==std::vector<uint32_t>{0,1,0,2,0,3,1,2,2,3},"unique triangle edges");
        Bounds plane; plane.add({-2,-3,0}); plane.add({4,5,0});
        const Affine placement{{0,2,0},{-3,0,0},{0,0,1},{10,20,30}};
        const auto box=selectionBoxPose(plane,placement);
        check(near(box.origin,placement.point(plane.center())),"outline follows local bounds center");
        check(std::sqrt(dot(box.z,box.z))>0 && std::sqrt(dot(box.x,box.x))>6 &&
              std::sqrt(dot(box.y,box.y))>12,"outline padded beyond planar extent");
        std::set<std::pair<uint32_t,uint32_t>> boxEdges;
        for (std::size_t k=0;k<selectionEdges.size();k+=2) {
            const auto a=selectionEdges[k],b=selectionEdges[k+1];
            check(a<selectionCorners.size() && b<selectionCorners.size(),"outline index range");
            const auto delta=selectionCorners[a]-selectionCorners[b];
            check(dot(delta,delta)==4 && boxEdges.emplace(std::min(a,b),std::max(a,b)).second,
                  "outline edges unique and non-diagonal");
        }
        check(boxEdges.size()==12,"outline has twelve edges");
        SceneSnapshot scene({mesh},{{{1,1,1,1}}},{{0,0,0,{},true,true,true}});
        SnapshotView view(scene);
        const auto hit=view.hit({{0,0,10},{0,0,-1}});
        check(hit && hit->id==0 && hit->distance==10,"canonical hit depth");
        const SavedCamera original{{5,-25,25},0,-45,true,30,30};
        Bounds bounds; bounds.add({-100,-50,0}); bounds.add({100,50,20});
        for (auto size:{Viewport{1103,750},Viewport{650,1100}}) {
            for (bool perspective:{true,false}) {
                auto s=original; s.perspective=perspective;
                s=fitCamera(s,bounds,size);
                const auto c=s.camera(size,1,0.001,10000);
                const auto f=s.forward(),r=normalized(cross(f,s.up())),u=s.up();
                constexpr double rad=3.14159265358979323846/180;
                for (double x:{bounds.lo.x,bounds.hi.x})
                    for (double y:{bounds.lo.y,bounds.hi.y})
                        for (double z:{bounds.lo.z,bounds.hi.z}) {
                            const auto d=Vec3{x,y,z}-s.position;
                            const double depth=dot(d,f);
                            const double h=perspective ? depth*std::tan(c.verticalFovDegrees*rad/2) : c.orthographicHeight/2;
                            check(depth>0 && std::abs(dot(d,u))<=h &&
                                std::abs(dot(d,r))<=h*double(size.width)/size.height,"fit all bounds");
                        }
                const auto p=screenPlane(c,size);
                check(p.unitsPerPixel>0 && near(normalized(p.point(10,0)-p.center),r),"screen coordinate basis");
                const auto marker=axisMarker(p,{0,0,1},10,12,30);
                check(near(marker.origin,p.point(10,12)) && std::abs(dot(marker.x,p.forward))<1e-7,"axis plane");
                const auto anchor=navigationAnchor(view,c,size,size.width/2.,size.height/2.);
                check(anchor.has_value(),"navigation hit or horizon");
                auto z=zoomAt(s,*anchor,size,size.width/2.,size.height/2.,1);
                const auto ray=cameraPickRay(z.camera(size,1,0.001,10000),size,size.width/2.,size.height/2.);
                check(near(normalized(*anchor-ray.origin),ray.direction),"center zoom preserves anchor");
                auto pan=panAnchor(s,*anchor,size,size.width*0.6,size.height*0.4);
                const auto pRay=cameraPickRay(pan.camera(size,1,0.001,10000),size,size.width*0.6,size.height*0.4);
                check(near(normalized(*anchor-pRay.origin),pRay.direction),"pan preserves grabbed point");
                const auto glide=glideAnchor(s,*anchor,size,size.width*0.6,size.height*0.4);
                if (perspective) {
                    check(std::abs(glide.position.z-s.position.z)<1e-10,"glide preserves camera altitude");
                    const auto glideRay=cameraPickRay(glide.camera(size,1,0.001,10000),size,size.width*0.6,size.height*0.4);
                    check(near(normalized(*anchor-glideRay.origin),glideRay.direction),"glide preserves grabbed point");
                    const auto fixed=cameraPickRay(c,size,size.width*0.5,size.height*0.5).direction;
                    const auto aligned=alignRay(s,localRay(s,size,size.width*0.57,size.height*0.44),fixed);
                    check(aligned.has_value(),"anchored rotation solvable");
                    check(near(cameraPickRay(aligned->camera(size,1,0.001,10000),size,size.width*0.57,size.height*0.44).direction,fixed),"anchored rotation invariant");
                    // Point at a different depth than the center anchor.
                    const auto off=cameraPickRay(c,size,size.width*0.54,size.height*0.47);
                    const auto radius=std::sqrt(dot(s.position-*anchor,s.position-*anchor));
                    const auto point=off.origin+off.direction*(radius*0.85);
                    const auto orbit=orbitAnchor(s,*anchor,point,size,size.width*0.55,size.height*0.48);
                    check(orbit.has_value(),"anchored orbit solvable");
                    const auto after=cameraPickRay(orbit->camera(size,1,0.001,10000),size,size.width*0.55,size.height*0.48);
                    check(near(normalized(point-after.origin),after.direction),"anchored orbit preserves reference point");
                    check(std::abs(std::sqrt(dot(orbit->position-*anchor,orbit->position-*anchor))-radius)<1e-8,"orbit radius fixed");
                } else check(near(glide.position,pan.position),"orthographic glide uses plane pan");
            }
        }
        auto orient=orientCamera(original,180,90,Vec3{0,0,0});
        check(near(orient.forward(),{0,0,1}) && std::abs(orient.position.x)<1e-9 &&
            std::abs(orient.position.y)<1e-9,"anchored zenith");
        // Exercise the named direction actions from a camera above and
        // looking away from the plant, in both projection/aspect modes.
        for (auto size:{Viewport{1103,750},Viewport{650,1100}}) {
            for (bool perspective:{true,false}) {
                auto away=original; away.position={200,200,40}; away.perspective=perspective;
                away.azimuth=0; away.elevation=45;
                check(!boundsMayBeVisible(away,view.bounds(),size),"sky camera rejects whole plant");
                // All retains projection, and gets back above the plant
                // even after an intentional upward or horizontal direction.
                for (double el:{0.,45.,90.}) {
                    away.elevation=el;
                    const auto all=viewAllCamera(away,view.bounds(),size);
                    check(all.perspective==perspective && all.forward().z<0 &&
                          boundsMayBeVisible(all,view.bounds(),size),"All recovers from horizon or sky");
                }
                away.elevation=45;
                for (const auto& angles:std::array<std::array<double,2>,6>{{
                    {{90,0}},{{-90,0}},{{0,0}},{{180,0}},{{0,-90}},{{135,-45}}
                }}) {
                    const auto next=directionView(away,angles[0],angles[1],false,view,size);
                    check(next.perspective==perspective && next.azimuth==angles[0] &&
                          next.elevation==angles[1] && boundsMayBeVisible(next,view.bounds(),size),
                          "scene-facing direction recovers plant without changing requested angles");
                }
                const auto sky=directionView(away,180,90,false,view,size);
                check(near(sky.position,away.position) && near(sky.forward(),{0,0,1}),
                      "Zenith remains an intentional sky-facing view");
                const auto sun=directionView(away,135,45,false,view,size);
                check(near(sun.position,away.position) && sun.elevation==45,"Sun to remains sky-facing");
                const auto anchored=directionView(away,0,-45,true,view,size);
                check(near(normalized(view.center()-anchored.position),anchored.forward()) &&
                      boundsMayBeVisible(anchored,view.bounds(),size),"missing anchor frames layout");
                auto centered=fitCamera(original,view.bounds(),size);
                centered.perspective=perspective;
                centered=fitCamera(centered,view.bounds(),size);
                const auto same=directionView(centered,centered.azimuth,centered.elevation,false,view,size);
                check(near(same.position,centered.position),"already visible direction retains eye");
                const auto orbit=directionView(centered,45,-45,true,view,size);
                check(near(normalized(view.center()-orbit.position),orbit.forward()) &&
                      std::abs(anchorDepth(centered,view.center())-anchorDepth(orbit,view.center()))<1e-8,
                      "real center hit retains anchor and distance");
                const auto aim=aimCamera(centered,view.center(),view.bounds(),size);
                check(near(aim.position,centered.position) &&
                      near(aim.forward(),normalized(view.center()-centered.position)),
                      "selected view uses saved eye and target");
                const auto coincident=aimCamera(centered,centered.position,view.bounds(),size);
                check(boundsMayBeVisible(coincident,view.bounds(),size),"coincident selected target safely fits");
            }
        }
        SceneSnapshot empty({}, {}, {});
        SnapshotView blank(empty,0,&bounds);
        check(!blank.pick({{0,0,10},{0,0,-1}}) && near(blank.center(),bounds.center()),"empty editor bounds");
        std::cout << "PASS: viewport topology, camera framing, anchors, indicators and empty scene\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

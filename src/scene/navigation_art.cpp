#include "scene.hpp"
#include "draw_helpers.hpp"
#include "navigation_art.hpp"
#include "view_bounds.hpp"

namespace relay {

using namespace scene_detail;

namespace scene_detail {
gfx::TextureId guideInk(gfx::Renderer& renderer) {
    constexpr int tile=96,width=tile*2;
    std::array<unsigned char,width*tile*4> pixels{};
    constexpr V3 tail{.36f,0,-.27f},tip{0,0,.39f};
    const V3 shaft=tip-tail;
    for (int row=0;row<tile;++row) for (int column=0;column<width;++column) {
        const float x=std::abs((float(column%tile)+.5f)/tile-.5f);
        float ink;
        if (column<tile) {
            const V3 p{x*1.30f,0,((float(row)+.5f)/tile-.5f)*1.66f};
            const V3 delta=p-tail;
            const float d=rf::length(delta-shaft*rf::clamp(rf::dot(delta,shaft)/rf::dot(shaft,shaft)));
            ink=.82f*(1.f-smooth(.047f,.123f,d))+.18f*(1.f-smooth(.06f,.26f,d));
        } else {
            ink=.80f*(1.f-smooth(.041f,.27f,x))+.20f*(1.f-smooth(.11f,.49f,x));
        }
        const auto i=std::size_t(row*width+column)*4u;
        pixels[i]=pixels[i+1]=pixels[i+2]=255;
        pixels[i+3]=surfaceByte(ink);
    }
    return renderer.createTexture(width,tile,pixels);
}

gfx::MeshId guideMesh(gfx::Renderer& renderer,float range) {
    // Streaming meshes keep their initial culling extents when vertices move.
    constexpr V3 up{0,1,0};
    const float extent=range*.5f+4.f;
    const std::array bounds{gfx::Vertex{{-extent,-extent,-extent},up,{},0,0},
        gfx::Vertex{{extent,extent,-extent},up,{},0,0},gfx::Vertex{{extent,-extent,extent},up,{},0,0}};
    return renderer.createMesh(bounds);
}

gfx::TextureId racingLineInk(gfx::Renderer& renderer) {
    constexpr int width=48,rows=128;
    std::array<unsigned char,width*rows*4> pixels{};
    for (int row=0;row<rows;++row) {
        const auto hue=racingLineColor(float(row)/float(rows-1));
        for (int column=0;column<width;++column) {
            const float across=std::abs((float(column)+.5f)/float(width)-.5f);
            const float opacity=.79f*(1.f-smooth(.082f,.31f,across))+.21f*(1.f-smooth(.19f,.49f,across));
            const auto i=std::size_t(row*width+column)*4u;
            pixels[i]=surfaceByte(hue.r);
            pixels[i+1]=surfaceByte(hue.g);
            pixels[i+2]=surfaceByte(hue.b);
            pixels[i+3]=surfaceByte(opacity);
        }
    }
    return renderer.createTexture(width,rows,pixels,false);
}
}

void Scene::drawNavigation(const Navigation& navigation) {
    const float station=navigation.progress();
    if (drawnNavigation_!=&navigation || navigationRevision_!=navigation.revision() ||
        std::abs(navigationProgress_-station)>.45f) {
        drawnNavigation_=&navigation;
        navigationRevision_=navigation.revision();
        navigationProgress_=station;
        auto& mesh=navigationMeshData_;
        mesh.vertices.clear();
        const auto& city=cityLayout();
        const auto height=[&](V3 p) {
            if (const auto deck=city.highway().contact(p,.07f)) return deck->height;
            return city_?city_->pavingGrid.elevation(city,p):city.elevation(p.x,p.z);
        };
        const auto fade=[](float distance) {
            return smooth(-1.2f,4.f,distance)*(1.f-smooth(116.f,Navigation::projectionRange,distance));
        };
        const auto path=navigation.plannedPath();
        const auto stations=navigation.stations();
        const auto start=std::lower_bound(stations.begin(),stations.end(),station-1.2f);
        const auto first=start==stations.begin()?0u:std::size_t(start-stations.begin()-1);
        std::array<gfx::Vertex,2> previous{};
        for (std::size_t i=first;i<path.size();++i) {
            const float distance=stations[i]-station;
            const V3 direction=path[std::min(i+1,path.size()-1)]-path[i>0?i-1:i];
            const V3 right=rf::normalized(rf::cross(direction,{0,1,0}));
            const float opacity=.39f*fade(distance);
            const auto edge=[&](float side,float u) {
                auto p=path[i]+right*(.34f*side);
                p.y=height(p)+.061f;
                return gfx::Vertex{p,{0,1,0},{1,1,1,opacity},u,.5f};
            };
            const std::array edges{edge(-1.f,.504f),edge(1.f,.997f)};
            if (i>first) mesh.smoothQuad(previous[0],previous[1],edges[1],edges[0]);
            if (distance>=Navigation::projectionRange) break;
            previous=edges;
        }
        navigationArrowCount_=0;
        const auto marks=navigation.marks();
        const auto firstMark=std::lower_bound(marks.begin(),marks.end(),station-1.2f,
            [](const RouteMark& mark,float distance) { return mark.distance<distance; });
        for (auto it=firstMark;it!=marks.end() && it->distance<station+Navigation::projectionRange;++it) {
            const auto& mark=*it;
            ++navigationArrowCount_;
            const V3 right=rf::cross(mark.heading,{0,1,0});
            const auto at=[&](float u,float v) {
                auto p=mark.position+right*((u-.5f)*1.30f)+mark.heading*((v-.5f)*1.66f);
                p.y=height(p)+.078f;
                return gfx::Vertex{p,{0,1,0},{1,1,1,.91f*fade(mark.distance-station)},rf::mix(.003f,.497f,u),v};
            };
            mesh.smoothQuad(at(0,0),at(1,0),at(1,1),at(0,1));
        }
        if (!mesh.vertices.empty()) renderer_.updateMesh(navigationMesh_,mesh.vertices);
    }
    if (navigationMeshData_.vertices.empty()) return;
    gfx::Material ink{{.035f,.074f,.094f,1}};
    ink.albedoTexture=navigationInk_;
    ink.emissive={.25f,.80f,1.03f,1};
    ink.alphaMode=gfx::AlphaMode::Additive;
    ink.castShadow=ink.castLocalShadow=ink.receiveShadow=false;
    ink.temporalReactive=true;
    ink.indirectSpecular=0.f;
    submit(renderer_,navigationMesh_,ink,Mat4::identity(),29000001u,false);
}

void Scene::drawRoute(const Race& race,const gfx::Camera& camera) {
    const auto& player=race.racers.front();
    if (player.progress.done()) return;
    const auto& course=race.track;
    const auto accent=trackInfo(course.venue()).accent;
    const float next=course.gateDistance(player.progress.passed);
    const float width=course.gateHalfWidth(player.progress.passed);
    const auto gate=course.at(next);
    const float yaw=std::atan2(gate.tangent.x,gate.tangent.z);
    const ViewBounds view(camera,aspect_);
    gfx::Material marker{accent};
    marker.roughness=.39f;
    marker.castShadow=false;
    marker.emissive=colored(accent,1.04f);
    if (airportRace(course.venue())) {
        const auto start=course.at(0.f);
        if (rf::flatDistance(camera.position,start.position)<156.f &&
            view.sees(start.position,{38.f,1.f,38.f},160.f,3.f)) {
            gfx::Material paint{{.84f,.90f,.85f,1.f}};
            paint.roughness=.83f;
            paint.castShadow=paint.castLocalShadow=false;
            const auto bar=[&](float at,float offset,V3 size,uint64_t id) {
                const auto point=course.at(at);
                const auto position=course.lane(at,offset,airport::pavementLift+.034f);
                const float heading=std::atan2(point.tangent.x,point.tangent.z);
                submit(renderer_,markerMesh_,paint,objectBasis(position,heading)*rf::compose({}, {},size),id,false);
            };
            const float lineWidth=trackInfo(course.venue()).type==EventType::Drag?29.2f:13.6f;
            bar(.01f,0.f,{lineWidth,.016f,.27f},28899100u);
            for (std::size_t i=0;i<race.racers.size();++i) {
                const auto& entry=race.racers[i];
                const auto id=28899104u+uint64_t(i)*4u;
                bar(entry.gridStation-2.95f,entry.gridLane,{2.62f,.016f,.125f},id);
                for (const float side:{-1.f,1.f})
                    bar(entry.gridStation-1.20f,entry.gridLane+side*1.25f,
                        {.125f,.016f,3.54f},id+1u+unsigned(side>0.f));
            }
        }
    }
    if (rf::flatDistance(camera.position,gate.position)<187.f &&
        view.sees(gate.position+V3{0,2.f,0},{width+1.f,2.f,width+1.f},190.f,3.f)) {
        for (float side:{-1.f,1.f}) {
            const auto base=course.lane(next,(width-.24f)*side);
            const uint64_t id=10900u+unsigned(side>0.f)*5u;
            submit(renderer_,markerMesh_,marker,objectBasis(base+V3{0,1.03f,0},yaw)*
                rf::compose({}, {}, {.105f,2.06f,.105f}),id);
            for (int stripe=0;stripe<3;++stripe) {
                const auto chevron=base+V3{0,1.76f+.22f*float(stripe),0};
                submit(renderer_,markerMesh_,marker,objectBasis(chevron,yaw)*
                    rf::compose({}, {}, {.36f,.09f,.15f}),id+1+unsigned(stripe));
            }
        }
    }
    const auto& guide=race.racingLine();
    const float station=player.progress.projection.s;
    const float speed=rf::flatDistance({},player.vehicle.state.velocity);
    const float approachStress=racingLineStress(guide.at(station),speed);
    const float warningDistance=rf::clamp(speed*.94f,18.f,38.f);
    const float range=std::min(RacingLine::displayRange,
        course.length()*float(race.laps())-player.progress.distance);
    if (range<1.6f) return;
    auto& mesh=raceLineMeshData_;
    mesh.vertices.clear();
    const auto& layout=cityLayout();
    const auto ground=[&](V3 p,float raise) {
        if (course.motorway()) {
            const auto deck=layout.highway().contact(p+V3{0,.22f,0},.20f);
            if (deck && deck->section==*course.motorway()) p.y=deck->height;
        } else p.y=city_?city_->pavingGrid.elevation(layout,p):layout.elevation(p.x,p.z);
        p.y+=raise;
        return p;
    };
    const auto drawSamples=[&](float spacing,const auto& sample) {
        const int count=int(std::ceil(course.length()/spacing));
        const float step=course.length()/float(count);
        const int first=int(std::floor((station-1.2f)/step));
        const int last=int(std::ceil((station+range)/step));
        for (int i=first;i<=last;++i) {
            if (!course.closed() && (i<0 || i>count)) continue;
            const float at=float(course.closed()?(i%count+count)%count:i)*step;
            const float ahead=float(i)*step-station;
            const auto point=guide.at(at);
            const auto trackPoint=course.at(at);
            const V3 axis=course.closed()?guide.at(at+1.5f).position-guide.at(at-1.5f).position:trackPoint.tangent;
            const auto across=rf::normalized(rf::cross(axis,{0,1,0}));
            const float approach=approachStress*(1.f-smooth(warningDistance,warningDistance+22.f,ahead));
            const float stress=std::max(approach,racingLineStress(point,speed,ahead));
            const float opacity=smooth(-1.2f,4.f,ahead)*(1.f-smooth(range*.68f,range,ahead));
            const auto position=trackInfo(course.venue()).type==EventType::Drag?
                course.lane(at,player.gridLane):point.position;
            sample(position,across,rf::mix(.005f,.995f,stress),opacity,i==first || (!course.closed() && i==0));
        }
    };
    std::array<gfx::Vertex,2> previous{};
    drawSamples(2.35f,[&](V3 point,V3 across,float hue,float opacity,bool first) {
        const auto edge=[&](float side,float u) {
            return gfx::Vertex{ground(point+across*(.39f*side),.071f),{0,1,0},{1,1,1,.56f*opacity},u,hue};
        };
        const std::array edges{edge(-1.f,.012f),edge(1.f,.988f)};
        if (!first) mesh.smoothQuad(previous[0],previous[1],edges[1],edges[0]);
        previous=edges;
    });
    drawSamples(6.6f,[&](V3 point,V3 across,float hue,float opacity,bool) {
        if (opacity<=0.f) return;
        constexpr V3 up{0,1,0};
        const V3 forward=rf::cross(up,across);
        const V3 nose=point+forward*.62f;
        for (float side:{-1.f,1.f}) {
            const V3 tail=point-forward*.42f+across*(side*.44f);
            const V3 feather=rf::normalized(rf::cross(nose-tail,up))*.26f;
            const auto edge=[&](V3 p,float sign) {
                return gfx::Vertex{ground(p+feather*sign,.081f),up,{1,1,1,.97f*opacity},sign<0.f?.012f:.988f,hue};
            };
            mesh.smoothQuad(edge(tail,-1.f),edge(tail,1.f),edge(nose,1.f),edge(nose,-1.f));
        }
    });
    if (mesh.vertices.empty()) return;
    renderer_.updateMesh(raceLineMesh_,mesh.vertices);
    gfx::Material ink{{.33f,.33f,.33f,1.f}};
    ink.albedoTexture=raceLineInk_;
    ink.emissiveTexture=raceLineInk_;
    ink.emissive={1.07f,1.07f,1.07f,1};
    ink.alphaMode=gfx::AlphaMode::Blend;
    ink.castShadow=ink.castLocalShadow=ink.receiveShadow=false;
    ink.indirectSpecular=0.f;
    ink.temporalReactive=true;
    submit(renderer_,raceLineMesh_,ink,Mat4::identity(),10960u,false);
}

} // namespace relay

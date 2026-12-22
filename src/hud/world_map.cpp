#include "city/stadium.hpp"
#include "city/port.hpp"
#include "map_symbols.hpp"
#include "seed_times.hpp"
#include "world_map_projection.hpp"
#include "career_access.hpp"
#include "career_workshops.hpp"

#include <limits>
#include <numeric>
#include <sstream>
#include <iomanip>

namespace relay {

using namespace hud_detail;

MapChoice Interface::worldMap(const OpenWorld& world,V3 position,V3 heading,std::optional<Venue> activeRoute,
                              const Navigation* navigation,const UiInput& input,int& focus,MapView& view,
                              const WorldArt& art,unsigned carClass,const Career* career,
                              std::span<const airport::Aircraft> flights,double metroClock,const RaceRecords* records,DriverSkill mapSkill,
                              const DriveMap* driveMap) {
    header("GLASSPORT",driveMap?"Benchmark route":"City map");
    const unsigned driverLevel=career?career->level():careerMaximumLevel;
    constexpr Rect outline{MapView::left,MapView::top,MapView::width,MapView::height};
    for (const auto frame:{Rect{outline.x,outline.y,outline.w,MapView::frameHeight},Rect{834,124,398,522}}) {
        renderer_.roundedRect(frame.x-4.f,frame.y-4.f,frame.w+8.f,frame.h+8.f,16.f,{.16f,.54f,.81f,.095f});
        renderer_.roundedRect(frame.x,frame.y,frame.w,frame.h,13.f,{.20f,.43f,.59f,.71f});
        renderer_.roundedRect(frame.x+1.f,frame.y+1.f,frame.w-2.f,frame.h-2.f,12.f,{.032f,.057f,.087f,1});
    }
    for (int row=0;row<18;++row) {
        const float p=float(row)/17.f;
        constexpr float band=(outline.h-12.f)/18.f;
        renderer_.rect(outline.x+8.f,outline.y+9.f+float(row)*band,outline.w-16.f,band+.15f,
            {rf::mix(.062f,.044f,p),rf::mix(.099f,.074f,p),rf::mix(.103f,.085f,p),1});
    }

    const auto& city=cityLayout();
    const auto& bounds=city.bounds();
    const V3 middle=(bounds.lo+bounds.hi)*.5f;
    const V3 origin{outline.x+outline.w*.5f,0,outline.y+outline.h*.5f};
    const float fit=std::min((outline.w-86.f)/(bounds.hi.x-bounds.lo.x),
        (outline.h-42.f)/(bounds.hi.z-bounds.lo.z));
    if (!view.ready) {
        view.ready=true;
        view.center=middle;
    }
    constexpr float controlsX=764.f,controlsY=145.f,controlSize=31.f,controlGap=38.f;
    const auto control=[&](int index) {
        return pointsAt(input,controlsX,controlsY+float(index)*controlGap,controlSize,controlSize);
    };
    // District navigation lives in the empty margin at full extent. Keep
    // the same hit boxes for mouse selection and highlighting each row.
    constexpr auto districtOrder=[] {
        std::array<std::size_t,mapDistricts.size()> result{};
        std::iota(result.begin(),result.end(),0u);
        std::sort(result.begin(),result.end(),[](auto a,auto b){return mapDistricts[a].name<mapDistricts[b].name;});
        return result;
    }();
    constexpr float keyX=63.f,keyTop=219.f,keyWidth=139.f,keyStep=18.6f;
    static_assert(keyTop+keyStep*mapDistricts.size()<=MapView::top+MapView::height-12.f);
    const bool keyVisible=view.zoom<=MapView::minZoom;
    const bool overKey=keyVisible && pointsAt(input,keyX,keyTop-22.f,keyWidth,keyStep*mapDistricts.size()+22.f);
    std::optional<std::size_t> keyDistrict;
    if (overKey) for (std::size_t row=0;row<districtOrder.size();++row)
        if (pointsAt(input,keyX,keyTop+row*keyStep,keyWidth,keyStep)) keyDistrict=districtOrder[row];
    const bool overControls=control(0) || control(1) || control(2) || control(3) || overKey ||
        pointsAt(input,63.f,138.f,48.f,54.f);
    if (input.click && control(3)) {
        view.center=middle;
        view.zoom=MapView::minZoom;
    } else if (input.click && keyDistrict) {
        view.center=mapDistricts[*keyDistrict].position;
        view.zoom=4.f;
    } else if (input.centerMap || (input.click && control(2))) {
        view.center=position;
        view.zoom=std::max(view.zoom,3.2f);
    }
    const bool overMap=MapView::contains(input.x,input.y,12.f);
    const int zoom=input.mapZoom+(input.click && control(0)?1:input.click && control(1)?-1:0);
    WorldMapProjection project{origin,view.center,fit*view.zoom};
    if (zoom && (!input.zoomAtCursor || overMap)) {
        view.zoom=MapView::steppedZoom(view.zoom,zoom);
        if (view.zoom<MapView::minZoom+.0001f) view.zoom=MapView::minZoom;
        if (input.zoomAtCursor && !overControls) project.zoomAt(input.x,input.y,fit*view.zoom);
        else project.scale=fit*view.zoom;
    }
    const float scale=project.scale;
    project.drag(input.mapPanX,input.mapPanY);
    const auto limit=[](float value,float lo,float hi,float halfView) {
        if (2.f*halfView>=hi-lo) return (lo+hi)*.5f;
        return std::clamp(value,lo+halfView,hi-halfView);
    };
    project.center.x=limit(project.center.x,bounds.lo.x,bounds.hi.x,(outline.w*.5f-34.f)/scale);
    project.center.z=limit(project.center.z,bounds.lo.z,bounds.hi.z,(outline.h*.5f-34.f)/scale);
    const bool overview=view.zoom<=MapView::minZoom;
    if (overview) project.center=middle;
    view.center=project.center;
    // River reaches and approaches extend past the survey for driving. Keep
    // them inside the map sheet at city scale and inside the canvas on zoom.
    const auto nw=project(bounds.hi),se=project(bounds.lo);
    const std::array edges{std::max(outline.x+12.f,nw.x),std::min(outline.x+outline.w-12.f,se.x),
                           std::max(outline.y+12.f,nw.z),std::min(outline.y+outline.h-12.f,se.z)};
    const bool onCity=overMap && !overControls && input.x>=edges[0] && input.x<=edges[1] &&
        input.y>=edges[2] && input.y<=edges[3];
    const auto sample=onCity?project.locate(input.x,input.y):(overview?position:view.center);
    const auto focusDistrict=keyDistrict.value_or(districtAt(sample));
    const auto polygon=[&]<std::size_t N>(const std::array<V3,N>& corners,std::size_t count,Color color) {
        std::array<std::array<float,2>,N+4> points,scratch;
        for (std::size_t i=0;i<count;++i) {
            const V3 p=project(corners[i]);
            points[i]={p.x,p.z};
        }
        if (std::ranges::all_of(std::span(points).first(count),[&](const auto& p) {
            return p[0]>=edges[0] && p[0]<=edges[1] && p[1]>=edges[2] && p[1]<=edges[3];
        })) {
            renderer_.convexPolygon(std::span(points).first(count),color);
            return;
        }
        for (unsigned side=0;side<edges.size() && count;++side) {
            const unsigned axis=side/2u;
            const auto inside=[&](const auto& p) { return side%2u?p[axis]<=edges[side]:p[axis]>=edges[side]; };
            std::size_t next=0;
            for (std::size_t i=0,j=count-1;i<count;j=i++) {
                const auto a=points[j],b=points[i];
                const bool hit=inside(b);
                if (hit!=inside(a) && a[axis]!=edges[side] && b[axis]!=edges[side]) {
                    const float fraction=(edges[side]-a[axis])/(b[axis]-a[axis]);
                    scratch[next++]={rf::mix(a[0],b[0],fraction),rf::mix(a[1],b[1],fraction)};
                }
                if (hit) scratch[next++]=b;
            }
            std::copy_n(scratch.begin(),next,points.begin());
            count=next;
        }
        renderer_.convexPolygon(std::span(points).first(count),color);
    };
    const auto fill=[&](const std::array<V3,4>& quad,Color color) { polygon(quad,quad.size(),color); };
    const auto line=[&](V3 p,V3 q,Color color,float width) {
        p=project(p);
        q=project(q);
        const auto direction=q-p;
        float first=0.f,last=1.f;
        const auto clip=[&](float origin,float delta,float min,float max) {
            if (std::abs(delta)<.0001f) return origin>=min && origin<=max;
            const float a=(min-origin)/delta,b=(max-origin)/delta;
            first=std::max(first,std::min(a,b));
            last=std::min(last,std::max(a,b));
            return first<last;
        };
        const float inset=width*.5f;
        if (!clip(p.x,direction.x,edges[0]+inset,edges[1]-inset) ||
            !clip(p.z,direction.z,edges[2]+inset,edges[3]-inset)) return;
        const V3 a=p+direction*first,b=p+direction*last;
        renderer_.line(a.x,a.z,b.x,b.z,color,width);
    };
    const auto fillRegion=[&](std::span<const V3> points,Color color) {
        if (points.size()<3) return;
        const auto [top,bottom]=std::minmax_element(points.begin(),points.end(),[](V3 a,V3 b){return a.z<b.z;});
        std::vector<float> hits;
        hits.reserve(points.size());
        const float last=std::min(bottom->z,outline.y+outline.h-13.f);
        for (float y=std::max(top->z+.55f,outline.y+12.f);y<last;y+=1.f) {
            hits.clear();
            for (std::size_t i=0,j=points.size()-1;i<points.size();j=i++) {
                const auto a=points[j],b=points[i];
                if ((a.z>y)!=(b.z>y)) hits.push_back(rf::mix(a.x,b.x,(y-a.z)/(b.z-a.z)));
            }
            std::ranges::sort(hits);
            for (std::size_t i=1;i<hits.size();i+=2) {
                const float begin=std::max(hits[i-1],outline.x+12.f);
                const float end=std::min(hits[i],outline.x+outline.w-12.f);
                if (begin<end) renderer_.rect(begin,y,end-begin,1.0f,color);
            }
        }
    };
    const auto& beltway=city.highway().sections().front().stations;
    std::vector<V3> boundary;
    const std::size_t stride=scale<.18f?9u:4u;
    boundary.reserve(beltway.size()/stride+2);
    for (std::size_t i=0;i+1<beltway.size();i+=stride) boundary.push_back(project(beltway[i].center));
    fillRegion(boundary,metropolitanMapColor);
    // Place transparent district colours below water, parks, buildings and roads.
    const float opacity=rf::mix(.165f,.092f,rf::clamp((view.zoom-1.f)/3.f));
    const bool highlight=overview && (keyDistrict || onCity);
    for (const auto& strip:districtStrips()) {
        if (!strip.intersects(view.center,outline.w*.5f/scale,outline.h*.5f/scale)) continue;
        const bool selected=highlight && strip.district==focusDistrict;
        fill(strip.points,mapDistricts[strip.district].tint(opacity+(selected?.115f:0.f)));
    }
    // A shared edge is drawn once, beneath the road casing. Never stroke the fill partitions.
    for (const auto& border:districtBorders()) {
        const bool selected=highlight && (border.left==focusDistrict || border.right==focusDistrict);
        line(border.a,border.b,selected?mapDistricts[focusDistrict].tint(.88f):Color{.75f,.85f,.95f,.23f},
             selected?1.6f:.84f);
    }
    // Shared survey coordinates keep the oval and car parks aligned with
    // the entrances as the map is rotated or zoomed.
    if (stadium::nearby(view.center,std::max(outline.w,outline.h)*.5f/scale)) {
        for (auto pad:stadium::lots)
            fill({V3{pad.x0,0,pad.z0},V3{pad.x1,0,pad.z0},V3{pad.x1,0,pad.z1},V3{pad.x0,0,pad.z1}},
                 {.21f,.31f,.37f,.94f});
        for (auto road:stadium::drives)
            fill({V3{road.x0,0,road.z0},V3{road.x1,0,road.z0},V3{road.x1,0,road.z1},V3{road.x0,0,road.z1}},
                 {.44f,.56f,.61f,.96f});
        const auto bowl=[&](float x,float z,Color color) {
            boundary.clear();
            for (unsigned i=0;i<48;++i) {
                const float t=6.2831853f*float(i)/48.f;
                boundary.push_back(project(stadium::origin+V3{x*std::cos(t),0,z*std::sin(t)}));
            }
            fillRegion(boundary,color);
        };
        bowl(stadium::roofX,stadium::roofZ,{.36f,.81f,.82f,.91f});
        bowl(76.f,60.f,{.06f,.20f,.24f,1});
        const auto c=stadium::origin;
        fill({c+V3{-53,0,-34},c+V3{53,0,-34},c+V3{53,0,34},c+V3{-53,0,34}},{.21f,.54f,.39f,1});
        if (scale>.24f) line(c+V3{0,0,-34},c+V3{0,0,34},{.68f,.95f,.89f,1},1.f);
    }
    constexpr auto& airfield=airport::worldOutline;
    boundary.clear();
    for (const auto point:airfield) boundary.push_back(project(point));
    fillRegion(boundary,{.13f,.23f,.25f,.43f});
    for (unsigned i=0;i<airfield.size();++i)
        line(airfield[i],airfield[(i+1u)%airfield.size()],{.39f,.64f,.69f,.67f},1.f);
    for (const auto& runway:airport::runways) {
        fill(airport::worldCorners(runway.pavement),{.59f,.69f,.70f,.9f});
        const float z=runway.pavement.center().z;
        line(airport::toWorld({runway.pavement.west,0,z}),airport::toWorld({runway.pavement.east,0,z}),
            {.68f,.78f,.80f,.76f},1.7f);
    }
    for (const auto& way:airport::taxiways) fill(airport::worldCorners(way),{.35f,.48f,.48f,.88f});
    for (const auto& apron:airport::aprons) fill(airport::worldCorners(apron),{.25f,.39f,.42f,.90f});
    for (const auto& building:{airport::terminalA,airport::terminalB,airport::cargoHall})
        fill(airport::worldCorners(building),{.43f,.65f,.71f,.96f});
    for (const auto& garage:airport::garages) fill(airport::worldCorners(garage.building),{.43f,.65f,.71f,.96f});

    float previousBank=port::coast[0].top;
    for (const auto& r:port::coast) {
        const V3 north{r.top,0,r.north},south{r.bottom,0,r.south};
        fill({north,south,V3{port::westLimit,0,r.south},V3{port::westLimit,0,r.north}},mapWater);
        if (previousBank!=r.top) line({previousBank,0,r.north},north,mapShore,1.1f);
        line(north,south,mapShore,1.1f);
        previousBank=r.bottom;
    }
    const auto& river=city.river();
    for (std::size_t i=1;i<river.size();++i) {
        fill({city.riverBank(i-1,-1.f),city.riverBank(i,-1.f),city.riverBank(i,1.f),city.riverBank(i-1,1.f)},mapWater);
    }
    for (std::size_t i=1;i<river.size();++i) for (float side:{-1.f,1.f})
        line(city.riverBank(i-1,side),city.riverBank(i,side),mapShore,1.07f);
    std::vector<V3> bank;
    for (const auto p:city.lake()) bank.push_back(project(p));
    fillRegion(bank,mapWater);
    const auto& lake=city.lake();
    for (std::size_t i=0,j=lake.size()-1;i<lake.size();j=i++) line(lake[j],lake[i],mapShore,1.2f);
    for (const auto& park:art.mapRecreation) {
        const auto screen=project(park.center);
        const auto radius=(park.halfWidth+park.halfDepth)*scale;
        if (radius<.65f || !MapView::contains(screen.x,screen.z,-radius)) continue;
        const V3 across=park.right*park.halfWidth,along=park.front*park.halfDepth;
        fill({park.center-across-along,park.center+across-along,
              park.center+across+along,park.center-across+along},mapPark);
    }
    if (view.zoom>2.35f) {
        const float fade=rf::clamp((view.zoom-2.35f)/1.5f);
        for (const auto& building:art.mapBuildings) {
            const Color footprint=building.landmark?Color{.29f,.26f,.17f,.81f*fade}:Color{.116f,.157f,.17f,.84f*fade};
            const Color rim=building.landmark?Color{.57f,.51f,.30f,.88f*fade}:Color{.204f,.27f,.30f,.85f*fade};
            const auto drawWing=[&](V3 p,float w,float d) {
                const auto screen=project(p);
                if (!MapView::contains(screen.x,screen.z,-(w+d)*scale)) return;
                const V3 x=building.right*w,z=building.front*d;
                const std::array corners{p-x-z,p-x+z,p+x+z,p+x-z};
                fill(corners,footprint);
                for (unsigned i=0;i<corners.size();++i) line(corners[i],corners[(i+1)%corners.size()],rim,.76f);
            };
            if (building.rearWing) {
                const auto& wing=*building.rearWing;
                drawWing(wing.center,wing.halfWidth,wing.halfDepth);
            }
            drawWing(building.center,building.halfWidth,building.halfDepth);
        }
    }
    const bool streetDetail=view.zoom>2.35f;
    const auto streetVisible=[&](const CityStreet& street) {
        const auto a=project(street.start),b=project(street.at(street.length));
        const float margin=14.f+scale*(street.halfWidth+street.sidewalk+
            std::abs(street.bow)+3.2f*std::abs(street.meander)+2.f*street.circleRadius);
        return std::min(a.x,b.x)<outline.x+outline.w+margin && std::max(a.x,b.x)>outline.x-margin &&
            std::min(a.z,b.z)<outline.y+outline.h+margin && std::max(a.z,b.z)>outline.y-margin;
    };
    const auto ribbon=[&](const CityStreet& street,float halfWidth,Color color) {
        streetRibbon(street,halfWidth,scale,color,fill);
        for (float at:{0.f,street.length}) {
            const auto p=project(street.at(at));
            if (MapView::contains(p.x,p.z,13.f+halfWidth*scale))
                roadJoin(renderer_,p,halfWidth*scale,color);
            else mapCircle(street.at(at),halfWidth,scale,color,fill);
        }
    };
    constexpr std::array streetOrder{StreetKind::Orchard,StreetKind::Local,StreetKind::Avenue,StreetKind::Bridge,StreetKind::Drag};
    if (streetDetail) {
        for (const auto kind:streetOrder) for (const auto& street:city.streets()) {
            if (street.kind!=kind || !streetVisible(street) || street.access!=CityStreet::AirportAccess::Public) continue;
            ribbon(street,street.halfWidth+street.sidewalk,mapFootway);
        }
    }
    if (!streetDetail) for (const auto& street:city.streets()) {
        if ((street.kind!=StreetKind::Avenue && street.kind!=StreetKind::Bridge) ||
            !streetVisible(street) || motorwayLink(street) || street.access!=CityStreet::AirportAccess::Public) continue;
        streetRibbon(street,(streetWeight(street,scale)+1.35f)*.5f/scale,scale,
                     {.021f,.036f,.049f,.90f},fill);
    }
    std::vector<const CityStreet*> motorwayLinks;
    for (const auto kind:streetOrder) {
        for (const auto& street:city.streets()) {
            if (street.kind!=kind || !streetVisible(street)) continue;
            if (street.access!=CityStreet::AirportAccess::Public) {
                if (streetDetail) ribbon(street,street.halfWidth,{.24f,.30f,.32f,.58f});
                continue;
            }
            if (motorwayLink(street)) {
                motorwayLinks.push_back(&street);
                continue;
            }
            if (streetDetail) {
                ribbon(street,street.halfWidth,mapRoad(street.kind));
                continue;
            }
            // The overview uses a minimum screen width, but the join stays
            // on the same centreline as the detailed map while zooming.
            ribbon(street,streetWeight(street,scale)*.5f/scale,streetColor(kind));
        }
    }
    if (streetDetail) for (const auto& [hub,radius]:city.roundabouts())
        mapCircle(hub,radius,scale,{.20f,.43f,.28f,1},fill);
    if (streetDetail) for (const auto& street:city.streets()) {
        const unsigned lanes=street.lanesPerDirection();
        if (lanes<2 || motorwayLink(street) || !streetVisible(street)) continue;
        const float first=city.junctions()[street.junctions[0]].radius+5.f;
        const float last=street.length-city.junctions()[street.junctions[1]].radius-5.f;
        if (first>=last) continue;
        traceStreet(street,first,last,[&](float a,float b) { line(street.at(a),street.at(b),{.70f,.60f,.35f,.81f},.98f); });
        for (float d=first;d<last;d+=9.5f) for (unsigned i=1;i<lanes;++i) {
            const float gap=float(i)*street.laneWidth(),tail=std::min(d+3.6f,last);
            line(street.at(d,gap),street.at(tail,gap),{.63f,.72f,.74f,.72f},.76f);
            line(street.at(d,-gap),street.at(tail,-gap),{.63f,.72f,.74f,.72f},.76f);
        }
    }
    const V3 halfView{outline.w*.5f/scale,0.f,outline.h*.5f/scale};
    traceHighways(city.highway(),scale,view.center-halfView,view.center+halfView,motorwayLinks,fill);
    traceMotorPark(scale,view.center-halfView,view.center+halfView,fill);
    const auto& rail=city.railway();
    const auto& metroLine=rail.mapLine();
    for (std::size_t i=1;i<metroLine.size();++i)
        line(metroLine[i-1u],metroLine[i],railMapColor,view.zoom>2.f?1.64f:1.16f);
    if (driveMap) {
        const auto& route=*driveMap;
        const Color ink{.018f,.045f,.059f,1},track{.83f,.999f,.24f,1},night{.37f,.87f,1.f,1};
        const auto distance=[](float metres) {
            std::ostringstream s;
            s.imbue(std::locale::classic());
            s<<std::fixed<<std::setprecision(2)<<metres*.001f<<" km";
            return s.str();
        };
        // Use the same projection as the interactive map.
        // Overdraw both ends of each short segment to avoid visible joins.
        renderer_.rect(outline.x+8.f,outline.y+8.f,outline.w-16.f,outline.h-8.f,{.006f,.019f,.035f,.25f});
        std::vector<V3> path;
        for (const auto p:route.line) {
            const auto v=project(p);
            if (path.empty() || rf::flatDistance(v,path.back())>.85f) path.push_back(v);
        }
        const auto centre=project(route.stops[2].position);
        const auto split=std::size_t(std::ranges::min_element(path,{},[&](V3 p) {
            return rf::flatDistance(p,centre);
        })-path.begin());
        // Route legs use the same street in opposite directions downtown.
        // On this stretch preserve the inbound casing around the return line.
        const auto shared=[&](std::size_t i) {
            if (i<=split || i>split+180u) return false;
            const auto first=path.begin()+std::ptrdiff_t(split>180u?split-180u:0u);
            return std::any_of(first,path.begin()+std::ptrdiff_t(split),
                [&](V3 p){return rf::flatDistance(p,path[i])<3.6f;});
        };
        for (float w:{8.f,4.5f}) for (std::size_t i=1;i<path.size();++i) {
            const auto d=rf::normalized(path[i]-path[i-1])*(w*.18f);
            renderer_.line(path[i-1].x-d.x,path[i-1].z-d.z,path[i].x+d.x,path[i].z+d.z,
                           w>5.f?ink:i>split?night:track,w<5.f && shared(i)?2.0f:w);
        }
        float advance=0.f;
        std::vector<V3> arrows;
        for (std::size_t i=4;i+4<path.size();++i) {
            advance+=rf::flatDistance(path[i-1],path[i]);
            if (advance<68.f || shared(i)) continue;
            const auto v=path[i];
            if (std::ranges::any_of(route.stops,[&](const auto& stop){return rf::flatDistance(project(stop.position),v)<20.f;}))
                continue;
            if (std::ranges::any_of(arrows,[&](V3 p){return rf::flatDistance(v,p)<30.f;})) continue;
            const auto d=rf::normalized(path[i+4]-path[i-4]);
            if (rf::dot(path[i+4]-v,v-path[i-4])<12.f) continue;
            for (float w:{5.8f,2.4f}) for (float side:{-1.f,1.f}) {
                const auto back=v-d*3.f+V3{-d.z,0,d.x}*(3.7f*side),tip=v+d*1.65f;
                renderer_.line(back.x,back.z,tip.x,tip.z,w>3.f?ink:i>split?night:track,w);
            }
            arrows.push_back(v);
            advance=0.f;
        }
        const auto badge=[&](float x,float y,unsigned i) {
            const auto digit=std::to_string(i+1u);
            const auto tint=i<3u?track:night;
            renderer_.roundedRect(x-13,y-13,26,26,13,ink);
            renderer_.roundedRect(x-11,y-11,22,22,11,tint);
            label(digit,x-.5f*measure(digit,14,Display),y-9.f,14,ink,Display);
        };
        for (unsigned i=0;i<route.stops.size();++i) {
            const auto p=project(route.stops[i].position);
            if (i!=2) {
                const bool west=p.x<origin.x;
                const Color key=i<3u?track:night;
                const std::array names{"SOUTHHAVEN","GLASSPORT SIGN","","M40 STADIUM","AIRPORT"};
                const float end=west?199.f:666.f;
                const float textX=west?end-measure(names[i],12,Mono):end;
                renderer_.line(end,p.z,p.x,p.z,{key.r,key.g,key.b,.55f},1.f);
                renderer_.rect(end-2,p.z-2,4,4,key);
                mono(names[i],textX,p.z-21.f,12,white);
            }
            badge(p.x,p.z,i);
        }
        // North arrow and metric reference share the map's unscaled margin.
        mono("N",92,160,14,white);
        renderer_.line(88,200,96,182,white,2.6f);
        renderer_.line(96,182,104,200,white,2.6f);
        renderer_.line(96,183,96,209,white,1.3f);
        const float barEnd=75.f+1000.f*scale;
        renderer_.line(75,617,barEnd,617,white,1.5f);
        for (float x:{75.f,barEnd}) renderer_.line(x,612,x,622,white,1.5f);
        mono("1 km",barEnd+12,609,13,white);
        renderer_.line(206,617,234,617,track,4.f);
        mono("To centre",245,609,13,white);
        renderer_.line(355,617,383,617,night,4.f);
        mono("To airport",394,609,13,white);
        renderer_.line(512,617,540,617,motorwayMapColor,3.f);
        mono("Motorway",551,609,13,white);
        renderer_.line(661,617,695,617,railMapColor,1.5f);
        mono("Rail",707,609,13,white);
        mono("HEAVY RAIN   /   WET ROAD",858,149,14,night);
        label(distance(route.stops.back().metres),856,176,35,white,Display);
        right("16:00 - 22:00",1206,190,16,white,Mono);
        renderer_.rect(858,235,348,1,rule);
        mono("ROUTE",857,249,12,muted);
        right("GAME TIME",1206,249,12,muted,Mono);
        renderer_.line(872,311,872,583,{.23f,.38f,.46f,1.f},2.1f);
        for (unsigned i=0;i<route.stops.size();++i) {
            const auto& stop=route.stops[i];
            const float y=310.f+float(i)*68.f;
            badge(872,y,i);
            label(stop.name,900,y-22,18,white,Display);
            mono(distance(stop.metres),900,y+3,13,muted);
            right(std::to_string(int(std::lround(stop.hour)))+":00",1206,y-11,16,i<3?track:night,Mono);
        }
        return {};
    }
    const auto& places=world.waypoints();
    const auto target=navigation?navigation->target():std::optional<Waypoint>{};
    const auto waypointVisible=[&](const Waypoint& place) {
        return (activeRoute && place.event==activeRoute) || mapWaypointVisible(place,carClass,driverLevel);
    };
    const Waypoint* mapTarget=target && waypointVisible(*target)?&*target:nullptr;
    const auto selectedPlace=[&](const Waypoint& place) { return mapTarget && samePlace(place,*mapTarget); };
    constexpr float listX=847.f,listY=244.f,listWidth=372.f,rowStep=32.f,rowHeight=30.f;

    const int count=static_cast<int>(places.size());
    const auto safehouse=std::ranges::find_if(places,[](const Waypoint& place) {
        return place.facility==Facility::Safehouse;
    });
    auto filtersChanged=false;
    const auto setFilter=[&](unsigned& value,unsigned next) {
        if (next==value) return;
        value=next;
        filtersChanged=true;
    };
    const auto cycle=[](unsigned first,int delta,unsigned count) {
        return unsigned((int(first)+delta+int(count))%int(count));
    };
    if (input.tab) setFilter(view.category,cycle(view.category,input.tab,MapView::categoryCount));
    if (input.adjust) setFilter(view.area,cycle(view.area,input.adjust,MapView::areaCount));
    const auto filterButton=[&](float x,float y,float width,std::string_view text,Color tint,bool selected) {
        const bool over=pointsAt(input,x,y,width,23.f);
        renderer_.roundedRect(x,y,width,23.f,5.f,
            over?Color{.115f,.192f,.236f,1}:selected?Color{.095f,.156f,.196f,1}:Color{.036f,.065f,.092f,1});
        if (selected) renderer_.rect(x+7.f,y+21.f,width-14.f,1.3f,tint);
        label(text,x+(width-measure(text,11.f,Regular))*.5f,y+4.4f,11.f,selected?tint:muted);
        return input.click && over;
    };
    constexpr std::array categories{"All","Races","Services","Landmarks"};
    constexpr std::array categoryColors{Color{.87f,.95f,1.f,1},eventMapColor,serviceMapColor,landmarkMapColor};
    constexpr std::array areas{"All areas","City","Outskirts"};
    const auto categoryX=[&](unsigned index) { return listX+94.f*float(index); };
    const auto areaX=[&](unsigned index) { return listX+76.f*float(index); };
    if (input.click) {
        for (unsigned i=0;i<categories.size();++i)
            if (pointsAt(input,categoryX(i),164.f,90.f,23.f)) setFilter(view.category,i);
        for (unsigned i=0;i<areas.size();++i)
            if (pointsAt(input,areaX(i),194.f,72.f,23.f)) setFilter(view.area,i);
    }
    for (unsigned i=0;i<categories.size();++i)
        filterButton(categoryX(i),164.f,90.f,categories[i],categoryColors[i],view.category==i);
    for (unsigned i=0;i<areas.size();++i)
        filterButton(areaX(i),194.f,72.f,areas[i],{.78f,.91f,.99f,1},view.area==i);
    const bool goHome=navigation && safehouse!=places.end() &&
        filterButton(1119.f,194.f,100.f,"Safehouse",serviceMapColor,selectedPlace(*safehouse));
    if (filtersChanged) view.listOffset=0;

    if (!view.distanceOrigin || rf::distance(*view.distanceOrigin,position)>.25f || view.distances.size()!=places.size()) {
        view.distanceOrigin=position;
        view.distances=routeDistances(city,position,places);
    }
    const auto listed=[&](int index) {
        const auto& place=places[index];
        if (!waypointVisible(place)) return false;
        const unsigned category=place.event?1u:place.destination?3u:2u;
        if (view.category && view.category!=category) return false;
        if (!view.area) return true;
        const bool downtown=city.insideBeltway(place.position);
        return view.area==1u?downtown:!downtown;
    };
    std::vector<int> placeIndices;
    placeIndices.reserve(places.size());
    for (int i=0;i<count;++i) if (listed(i)) placeIndices.push_back(i);
    std::ranges::sort(placeIndices,[&](int a,int b) {
        if (view.distances[a]!=view.distances[b]) return view.distances[a]<view.distances[b];
        return a<b;
    });
    const int rows=static_cast<int>(placeIndices.size());
    // Keep list hit targets stable as the pointer moves between events.
    const bool raceSpace=view.category<=1u || (mapTarget && mapTarget->event) || activeRoute;
    const int visible=raceSpace?6:8;
    const float counterY=listY+visible*rowStep+6.f;
    const int maxOffset=std::max(0,rows-visible);
    view.listOffset=std::clamp(view.listOffset,0,maxOffset);
    const auto current=std::ranges::find(placeIndices,focus);
    int focusedRow=current==placeIndices.end()?view.listOffset:static_cast<int>(current-placeIndices.begin());
    const bool scrolling=rows>0 && input.zoomAtCursor && input.mapZoom && pointsAt(input,listX,listY,listWidth,rowStep*visible);
    if (scrolling) {
        view.listOffset=std::clamp(view.listOffset-input.mapZoom,0,maxOffset);
        focusedRow=std::clamp(focusedRow,view.listOffset,std::min(rows-1,view.listOffset+visible-1));
    } else if (rows>0) {
        if (input.navigate) focusedRow=(focusedRow+input.navigate+rows)%rows;
        if (focusedRow<view.listOffset || focusedRow>=view.listOffset+visible)
            view.listOffset=std::clamp(focusedRow-visible/2,0,maxOffset);
    }
    const int shown=std::min(rows-view.listOffset,visible);
    const auto rowAt=[&](int slot) { return slot+view.listOffset; };
    if (input.moved || input.click) for (int slot=0;slot<shown;++slot) {
        if (pointsAt(input,listX,listY+rowStep*slot,listWidth,rowHeight)) focusedRow=rowAt(slot);
    }
    focus=rows>0?placeIndices[focusedRow]:-1;
    const auto styleColor=[](Color color,float opacity) {
        color.a=opacity;
        return color;
    };
    const auto trace=[&](const Track& course,Color color,float weight) {
        const float spacing=view.zoom>2.35f?8.5f:15.f;
        V3 previous=course.at(0.f).position;
        for (float station=spacing;station<course.length();station+=spacing) {
            const auto current=course.at(station).position;
            line(previous,current,color,weight);
            previous=current;
        }
        line(previous,course.at(course.length()).position,color,weight);
    };
    const auto inspectedEvent=focus>=0 && focus<count?places[focus].event:std::optional<Venue>{};
    const auto raceRoute=[&](Venue venue,bool active) {
        const auto& course=world.track(venue);
        const auto color=trackInfo(venue).accent;
        trace(course,styleColor(color,active?.12f:.08f),7.6f);
        trace(course,styleColor(color,active?.83f:.53f),active?2.15f:1.7f);
    };
    if (inspectedEvent && inspectedEvent!=activeRoute) raceRoute(*inspectedEvent,false);
    if (activeRoute) raceRoute(*activeRoute,true);
    if (navigation && target && (target->ramp || waypointVisible(*target))) {
        const auto path=navigation->path();
        constexpr std::pair<float,float> routeStrokes[]={{11.f,.16f},{7.1f,.32f},{3.f,.99f}};
        for (const auto& [width,opacity]:routeStrokes) {
            for (std::size_t i=1;i<path.size();++i) line(path[i-1],path[i],styleColor(routeColor,opacity),width);
        }
    }

    std::array<Rect,mapDistricts.size()+16u> labelBounds{};
    std::size_t labelsDrawn=0;
    const auto districtLabel=[&](std::string_view name,V3 anchor,Color ink) {
        const auto at=project(anchor);
        const float size=view.zoom>2.35f?11.f:9.5f;
        const float width=measure(name,size,Mono);
        constexpr std::array shifts{0.f,-21.f,21.f};
        for (float dy:shifts) {
            const Rect badge{at.x-width*.5f-5.f,at.z+dy-3.f,width+10.f,size+5.f};
            if (!MapView::contains(badge.x,badge.y,24.f) ||
                !MapView::contains(badge.x+badge.w,badge.y+badge.h,24.f)) continue;
            if ((badge.x+badge.w>751.f && badge.y<311.f) ||
                (badge.x<121.f && badge.y<199.f)) continue;
            if (std::ranges::any_of(std::span(labelBounds).first(labelsDrawn),[&](Rect other) {
                return badge.x<other.x+other.w+4.f && badge.x+badge.w+4.f>other.x &&
                    badge.y<other.y+other.h+3.f && badge.y+badge.h+3.f>other.y;
            })) continue;
            labelBounds[labelsDrawn++]=badge;
            renderer_.roundedRect(badge.x,badge.y,badge.w,badge.h,4.f,{.036f,.074f,.116f,.94f});
            label(name,badge.x+5.f,badge.y+2.f,size,ink,Mono);
            return;
        }
    };
    // At overview the track is smaller than the text. Leave its gate marker
    // visible and fit the name between the back straight and the infield on zoom.
    if (scale>=.085f) {
        districtLabel("M6 PORTWAY",{3170.f,0,-2470.f},motorwayMapColor);
        districtLabel("M3 AIRPORT EXPRESS",{2655.f,0,1680.f},motorwayMapColor);
        districtLabel("M4 HIGHLAND PASS",{-2050.f,0,-4075.f},motorwayMapColor);
        districtLabel("M5 NORTHSTAR",{-2020.f,0,2995.f},motorwayMapColor);
    } else {
        districtLabel("M6 PORT",{2430.f,0,-2650.f},motorwayMapColor);
        districtLabel("M3 AIRPORT",{2655.f,0,1570.f},motorwayMapColor);
        districtLabel("M4 HIGHLAND",{-2670.f,0,-3350.f},motorwayMapColor);
        districtLabel("M5 NORTHSTAR",{-2275.f,0,2800.f},motorwayMapColor);
    }
    districtLabel(scale>=.085f?"M4 / M5 EAST HEIGHTS":"M4 / M5",{-4120,0,90},motorwayMapColor);
    districtLabel(scale>=.085f?"M4 / M6 SOUTH COAST":"M4 / M6",{1010,0,-3200},motorwayMapColor);
    districtLabel("M40",{1740,0,-1130},motorwayMapColor);
    districtLabel("M1",{-220,0,-1470},motorwayMapColor);
    if (view.zoom>1.1f && art.industrialDistrict) districtLabel("FOUNDRY WORKS",*art.industrialDistrict,{.92f,.72f,.45f,1});
    if (view.zoom>1.1f && art.palisadeCenter) districtLabel("PALISADE ROW",*art.palisadeCenter,{.80f,.83f,.69f,1});
    // Give the motorway geometry and the selected destination room at
    // city scale. Local neighbourhood names return on the first zoom.
    if (view.zoom>1.1f) {
        for (const auto& feature:mapDistricts) districtLabel(feature.name,feature.position,feature.ink);
    }
    const auto routeNames=std::span(labelBounds).first(labelsDrawn);

    struct Pin { int index; V3 point, badge; };
    std::vector<Pin> pins;
    pins.reserve(placeIndices.size());
    // Give the district colours and central street grid room at full extent,
    // even with all destination categories active. Preserve a generous hit area.
    const float density=rf::clamp((float(rows)-40.f)/50.f)*rf::clamp((2.35f-view.zoom)/1.35f);
    const float badgeScale=1.f-.26f*density;
    const float spacing=27.f*badgeScale,margin=14.f*badgeScale;
    constexpr std::array offsets{V3{},V3{0,0,-26},V3{24,0,10},V3{-24,0,10},V3{0,0,28},
        V3{27,0,-18},V3{-27,0,-18},V3{30,0,30},V3{-30,0,30},V3{0,0,-51},V3{53,0,0},V3{-53,0,0},
        V3{0,0,56},V3{48,0,-35},V3{-48,0,-35},V3{46,0,44},V3{-46,0,44}};
    for (int i=0;i<count;++i) {
        if (!listed(i)) continue;
        const auto point=project(places[i].position);
        if (!MapView::contains(point.x,point.z,12.f)) continue;
        auto best=V3{std::clamp(point.x,outline.x+21.f,outline.x+outline.w-21.f),0,
            std::clamp(point.z,outline.y+21.f,outline.y+outline.h-21.f)};
        const auto room=[&](V3 p) {
            if (!MapView::contains(p.x,p.z,21.f) || (p.x>741.f && p.z<322.f) ||
                (p.x<125.f && p.z<206.f) || (overview && p.x<keyX+keyWidth+margin)) return false;
            if (std::ranges::any_of(routeNames,[&](Rect name) {
                return p.x>name.x-margin && p.x<name.x+name.w+margin &&
                    p.z>name.y-margin && p.z<name.y+name.h+margin;
            })) return false;
            return std::ranges::none_of(pins,[&](const Pin& pin) {
                const auto d=p-pin.badge;
                return d.x*d.x+d.z*d.z<spacing*spacing;
            });
        };
        bool placed=false;
        for (const auto offset:offsets) {
            const auto p=point+offset*badgeScale;
            if (room(p)) { best=p; placed=true; break; }
        }
        // In the centre several services can occupy the same block. Search
        // outwards only for the remaining pins, keeping their real anchors.
        if (!placed) {
            static const auto directions=[] {
                std::array<V3,20> result{};
                for (std::size_t k=0;k<result.size();++k) {
                    const float a=2.f*rf::pi*float(k)/float(result.size());
                    result[k]={std::cos(a),0,std::sin(a)};
                }
                return result;
            }();
            for (float r=spacing;!placed && r<=5.f*spacing;r+=.5f*spacing)
                for (const auto dir:directions) {
                    const auto p=point+dir*r;
                    if (room(p)) { best=p; placed=true; break; }
                }
        }
        pins.push_back({i,point,best});
    }
    MapChoice action;
    if (target) action.clear=input.clearWaypoint;
    auto nearest=pins.end();
    if (overMap && !overControls) {
        float closest=std::max(12.f,15.f*badgeScale);
        for (auto it=pins.begin();it!=pins.end();++it) {
            const float d=rf::flatDistance({input.x,0,input.y},it->badge);
            if (d>=closest) continue;
            closest=d;
            nearest=it;
        }
        if (nearest!=pins.end() && (input.moved || input.click)) focus=nearest->index;
        if (navigation && input.click && (nearest!=pins.end() || onCity))
            action.waypoint=nearest!=pins.end()?places[nearest->index]:world.mapWaypoint(project.locate(input.x,input.y),std::clamp(4.f/scale,1.f,30.f));
    }
    for (const auto& pin:pins) {
        const auto& place=places[pin.index];
        const auto sign=placeSign(place);
        if (rf::flatDistance(pin.point,pin.badge)>2.f) {
            renderer_.line(pin.point.x,pin.point.z,pin.badge.x,pin.badge.z,styleColor(sign.color,.49f),1.05f);
            disk(renderer_,pin.point.x,pin.point.z,2.6f,sign.color);
        }
    }
    for (const auto& pin:pins) {
        const auto& place=places[pin.index];
        placeBadge(renderer_,pin.badge,placeSign(place),badgeScale,focus==pin.index,
            selectedPlace(place) || (activeRoute && place.event==activeRoute));
    }
    if (mapTarget && std::none_of(places.begin(),places.end(),selectedPlace)) {
        const auto marker=project(mapTarget->position);
        if (MapView::contains(marker.x,marker.z,22.f)) placeBadge(renderer_,marker,placeSign(*mapTarget),1.f,false,true);
    }
    constexpr Color airContact{.56f,.92f,.97f,.96f};
    std::array<V3,12> airLabels{};
    unsigned contacts=0;
    for (const auto& flight:flights) {
        if (!flight.airborne()) continue;
        const auto screen=project(flight.position);
        if (!MapView::contains(screen.x,screen.z,19.f)) continue;
        const auto direction=WorldMapProjection::direction(flight.heading)*scale;
        airRadarIcon(renderer_,screen,direction,7.3f,airContact);
        const float width=measure(flight.callsign(),10.f,Mono)+7.f;
        V3 tag{screen.x-width*.5f,0,screen.z+9.5f};
        if (!MapView::contains(tag.x,tag.z,13.f) || !MapView::contains(tag.x+width,tag.z+13.f,13.f)) continue;
        if (std::ranges::any_of(std::span(airLabels).first(contacts),[&](V3 used) {
                return std::abs(used.x-tag.x)<width && std::abs(used.z-tag.z)<13.f;
            })) continue;
        if (contacts>=airLabels.size()) break;
        airLabels[contacts++]=tag;
        renderer_.roundedRect(tag.x,tag.z,width,13.f,2.7f,{.025f,.055f,.077f,.87f});
        label(flight.callsign(),tag.x+3.5f,tag.z+.15f,10.f,airContact,Mono);
    }
    const V3 car=project(position);

    const float x=rf::clamp(car.x,outline.x+22.f,outline.x+outline.w-22.f);
    const float y=rf::clamp(car.z,outline.y+22.f,outline.y+outline.h-22.f);
    const auto dir=rf::normalized(WorldMapProjection::direction(heading));
    disk(renderer_,x,y,14.f,{.30f,.78f,1.f,.27f});
    disk(renderer_,x,y,10.5f,{.09f,.26f,.38f,1});
    const std::array<std::array<float,2>,3> arrow{{{x+7.f*dir.x,y+7.f*dir.z},
        {x-4.f*dir.x-4.8f*dir.z,y-4.f*dir.z+4.8f*dir.x},{x-4.f*dir.x+4.8f*dir.z,y-4.f*dir.z-4.8f*dir.x}}};
    renderer_.convexPolygon(arrow,white);

    renderer_.roundedRect(63,138,48,54,9,{.027f,.06f,.109f,.95f});
    label("N",83,142,11,routeColor,Mono);
    label("W",69,161,10,muted,Mono);
    label("E",98,161,10,muted,Mono);
    const std::array<std::array<float,2>,3> north{{{87.f,158.f},{81.7f,176.5f},{92.3f,176.5f}}};
    renderer_.convexPolygon(north,routeColor);
    const auto& district=mapDistricts[focusDistrict];
    const auto zoneTitle=overview?(keyDistrict || onCity?"DISTRICT":"DRIVING IN"):"DISTRICT";
    right(zoneTitle,1114,22,10.5f,muted,Mono);
    right(district.name,1114,40,16,district.ink,Display);
    renderer_.rect(1135,24,1,39,rule);
    right("ZOOM",1230,22,10.5f,muted,Mono);
    right(decimal(view.zoom,1)+"x",1230,39,17,white,Mono);
    if (overview) {
        label("DISTRICTS",keyX+8.f,keyTop-20.f,10.5f,white,Mono);
        right(std::to_string(districtOrder.size()),keyX+keyWidth-8.f,keyTop-20.f,10.5f,muted,Mono);
        renderer_.rect(keyX+8.f,keyTop-4.f,keyWidth-16.f,1.f,rule);
        for (std::size_t row=0;row<districtOrder.size();++row) {
            const auto id=districtOrder[row];
            const auto& feature=mapDistricts[id];
            const auto y=keyTop+float(row)*keyStep;
            const bool hot=id==focusDistrict;
            if (hot) {
                renderer_.roundedRect(keyX,y,keyWidth,keyStep-1.f,4.f,feature.tint(.16f));
                renderer_.line(keyX+keyWidth-12.f,y+6.f,keyX+keyWidth-9.f,y+9.f,feature.ink,1.15f);
                renderer_.line(keyX+keyWidth-9.f,y+9.f,keyX+keyWidth-12.f,y+12.f,feature.ink,1.15f);
            }
            renderer_.roundedRect(keyX+8.f,y+5.5f,7.f,7.f,2.f,feature.ink);
            label(feature.name,keyX+23.f,y+2.2f,10.6f,hot?white:Color{.73f,.80f,.84f,1},Mono);
        }
    }
    for (int i=0;i<4;++i) {
        const float middle=controlsY+float(i)*controlGap+controlSize*.5f;
        renderer_.roundedRect(controlsX,middle-controlSize*.5f,controlSize,controlSize,7.f,
            control(i)?Color{.13f,.35f,.47f,1}:Color{.028f,.067f,.115f,1});
        const float center=controlsX+controlSize*.5f;
        if (i<2) {
            const auto tint=(i==0?view.zoom>=MapView::maxZoom:overview)?faint:white;
            renderer_.line(center-5.4f,middle,center+5.4f,middle,tint,1.6f);
            if (i==0) renderer_.line(center,middle-5.4f,center,middle+5.4f,tint,1.6f);
        } else if (i==2) {
            renderer_.arc(center,middle,6.f,0,2.f*rf::pi,1.4f,routeColor,routeColor);
            disk(renderer_,center,middle,2.5f,white);
        } else {
            for (float dx:{-1.f,1.f}) for (float dy:{-1.f,1.f}) {
                const float a=center+dx*6.5f,b=middle+dy*6.5f;
                renderer_.line(a,b,a-dx*5.f,b,overview?faint:routeColor,1.6f);
                renderer_.line(a,b,a,b-dy*5.f,overview?faint:routeColor,1.6f);
            }
        }
    }

    // Render a separate rail. No pan, zoom, pin or route can draw into it.
    constexpr float railY=MapView::top+MapView::height;
    static_assert(railY+39.f<MapView::top+MapView::frameHeight);
    renderer_.rect(outline.x+10.f,railY,outline.w-20.f,1.f,rule);
    const bool imperial=units::imperial(units_);
    const int rulerLength=MapView::scaleBar(scale,imperial);
    const float ruler=75.f+float(rulerLength)*(imperial?.3048f:1.f)*scale;
    renderer_.rect(145,605,1,28,rule);
    renderer_.line(75,608,ruler,608,routeColor,1.45f);
    renderer_.line(75,604,75,611,routeColor,1.1f);
    renderer_.line(ruler,604,ruler,611,routeColor,1.1f);
    label(std::to_string(rulerLength)+(imperial?" FT":" M"),75,615,9,muted,Mono);
    if (onCity && view.zoom>=2.35f) {
        const auto hover=world.mapWaypoint(project.locate(input.x,input.y),std::clamp(4.f/scale,1.f,30.f));
        const auto& street=city.streets()[hover.road.street];
        if (hover.motorway || !street.rampDirection) {
            const auto name=upper(hover.motorway?hover.name:street.name);
            const float w=measure(name,11,Mono)+21.f;
            const float y=railY-45.f;
            renderer_.roundedRect(790.f-w,y,w,27.f,6.f,{.026f,.063f,.114f,.94f});
            right(name,780,y+7.f,11,muted,Mono);
        }
    }

    label("Destinations",850,135,21,white,Display);
    const auto eligibility="CAR CLASS "+std::to_string(carClass)+(career?"  /  DRIVER LEVEL "+std::to_string(driverLevel):"");
    right(eligibility,1219,142,10.5f,routeColor,Mono);
    label("DESTINATION",855.f,225.f,10.5f,muted,Mono);
    right("ROAD DISTANCE",1210.f,225.f,10.5f,muted,Mono);

    const auto legend=[&](float x,std::string_view text,Color color,bool line) {
        if (line) renderer_.line(x,617.f,x+17.f,617.f,color,2.4f);
        else renderer_.rect(x,613.f,15.f,8.f,color);
        label(text,x+22.f,610.f,10.2f,muted,Mono);
    };
    legend(168.f,"CIRCUIT",circuitMapColor,true);
    legend(257.f,"MOTORWAY",motorwayMapColor,true);
    legend(364.f,"STREET",streetColor(StreetKind::Avenue),true);
    legend(449.f,"METRO",railMapColor,true);
    legend(533.f,"WATER",mapWater,false);
    legend(617.f,"PARK",mapPark,false);
    legend(708.f,"ROUTE",routeColor,true);

    if (target) {
        const bool clearHit=pointsAt(input,847.f,counterY-3.f,95.f,19.f);
        label("Clear route",854.f,counterY,11.f,clearHit?white:routeColor,Regular);
        action.clear|=input.click && clearHit;
    }
    if (activeRoute) right("RACE IN PROGRESS",1217.f,counterY,10.5f,trackInfo(*activeRoute).accent,Mono);
    else if (rows>visible) right(std::to_string(view.listOffset+1)+"-"+std::to_string(view.listOffset+shown)+" / "+
        std::to_string(rows),1217.f,counterY,10.5f,muted,Mono);
    if (rows==0) label("No destinations match these filters",857.f,259.f,13.f,muted);
    for (int slot=0;slot<shown;++slot) {
        const int index=placeIndices[rowAt(slot)];
        const bool focused=index==focus;
        const float top=listY+slot*rowStep;
        renderer_.roundedRect(listX,top,listWidth,rowHeight,5.f,
            focused?Color{.084f,.150f,.190f,1}:Color{.027f,.049f,.073f,1});
        const bool pressed=(input.accept && focused) || (input.click && pointsAt(input,listX,top,listWidth,rowHeight));
        const auto& place=places[index];
        const auto sign=placeSign(place);
        const bool active=selectedPlace(place) || (activeRoute && place.event==activeRoute);
        if (focused || active) renderer_.rect(listX+1.f,top+4.f,2.3f,rowHeight-8.f,sign.color);
        placeIcon(renderer_,sign.icon,listX+18.f,top+14.5f,.79f,sign.color);
        const float size=std::min(13.7f,13.7f*236.f/std::max(1.f,measure(place.name,13.7f,Regular)));
        label(place.name,listX+36.f,top+2.f,size,focused || active?white:muted);
        label(upper(sign.type),listX+36.f,top+16.5f,9.3f,sign.color,Mono);
        const float distance=view.distances[index];
        const auto distanceLabel=std::isfinite(distance)?routeDistance(distance,units_):"NO ROUTE";
        right(distanceLabel,1210.f,top+9.f,11.5f,focused || active?white:muted,Mono);
        if (navigation && pressed) action.waypoint=place;
    }
    if (goHome) {
        action.waypoint=*safehouse;
        focus=static_cast<int>(safehouse-places.begin());
    }
    constexpr Rect travel{858.f,607.f,350.f,28.f};
    const Waypoint* confirmed=action.waypoint?&*action.waypoint:mapTarget;
    const bool overTravel=navigation && confirmed && pointsAt(input,travel.x,travel.y,travel.w,travel.h);
    // Only preview another destination while explicitly browsing. Crossing
    // other pins en route to the button must not replace the selected trip.
    if (input.navigate || scrolling || filtersChanged) view.previewDestination=true;
    if (input.moved)
        view.previewDestination=nearest!=pins.end() ||
            pointsAt(input,listX,listY,listWidth,rowStep*shown);
    if (action.waypoint || overTravel) view.previewDestination=false;
    const Waypoint* detail=confirmed;
    if ((!confirmed || view.previewDestination) && focus>=0 && focus<count) detail=&places[focus];
    if (!detail && !placeIndices.empty() && placeIndices.front()<count) detail=&places[placeIndices.front()];
    if (detail && detail->event) {
        const auto event=*detail->event;
        const auto& course=world.track(event);
        const auto& info=trackInfo(event);
        const auto& board=referenceBoards.at(unsigned(mapSkill)*venueCount+unsigned(event));
        const auto accent=info.accent;
        const bool canTravel=navigation && !action.clear && confirmed && samePlace(*detail,*confirmed) && waypointVisible(*detail);
        renderer_.roundedRect(847,462,372,canTravel?175.f:139.f,9,{.038f,.079f,.111f,1});
        const float size=std::min(17.f,17.f*234.f/std::max(1.f,measure(info.name,17.f,Display)));
        label(info.name,859,469,size,white,Display);
        right(trackDistance(course.length(),units_),1206,471,12,accent,Mono);
        const auto type=course.closed()?std::to_string(board.laps)+(board.laps==1?" LAP":" LAPS"):upper(info.kind);
        label(type,859,490,10,accent,Mono);
        right(selectedPlace(*detail) && navigation->unavailable()?"NO ROAD ROUTE":eventEntryLabel(event,career!=nullptr),
              1206,490,10,raceUnlocked(event,carClass,driverLevel)?muted:warning,Mono);
        renderer_.roundedRect(858,506,135,86,6,{.013f,.034f,.049f,1});
        // Scale the actual ordered course independently of main map pan and
        // zoom. The sprint finish remains distinct from its starting point.
        std::array<V3,257> path;
        V3 lo=course.at(0).position,hi=lo;
        for (unsigned i=0;i<path.size();++i) {
            const auto p=course.at(course.length()*(float(i)/256.f)).position;
            path[i]=p;
            lo.x=std::min(lo.x,p.x); lo.z=std::min(lo.z,p.z);
            hi.x=std::max(hi.x,p.x); hi.z=std::max(hi.z,p.z);
        }
        const WorldMapProjection mini{{925.5f,0,549.f},(lo+hi)*.5f,
            std::min(116.f/std::max(1.f,hi.x-lo.x),66.f/std::max(1.f,hi.z-lo.z))};
        for (auto& p:path) p=mini(p);
        for (unsigned i=1;i<path.size();++i) {
            const auto a=path[i-1],b=path[i];
            if (rf::flatDistance(a,b)>.001f) renderer_.line(a.x,a.z,b.x,b.z,accent,2.1f);
        }
        disk(renderer_,path.front().x,path.front().z,4.f,ink);
        disk(renderer_,path.front().x,path.front().z,2.9f,lime);
        if (!course.closed()) renderer_.rect(path.back().x-3,path.back().z-3,6,6,white);
        label("SIMULATED TOP 3",1006,505,10,muted,Mono);
        right(upper(skillNames.at(unsigned(mapSkill))),1206,505,10,accent,Mono);
        for (unsigned i=0;i<board.top.size();++i) {
            const auto& run=board.top[i];
            const float top=520.f+float(i)*16.f;
            label(std::to_string(i+1),1006,top,11,accent,Mono);
            label(driver(run.driver).name,1023,top,11,white,Mono);
            right(recordTime(run.time),1206,top,11.5f,white,Mono);
        }
        renderer_.rect(1006,570,200,1,rule);
        const auto pb=records?records->courseBest(event,board.laps):0u;
        label("YOUR BEST",1006,575,11,muted,Mono);
        right(pb?recordTime(pb):"--:--.---",1206,575,12,pb?lime:muted,Mono);
    } else if (detail) {
        const auto sign=placeSign(*detail);
        const auto* shop=career?waypointWorkshop(*detail):nullptr;
        const auto access=workshopAccess(shop,career!=nullptr);
        const bool canTravel=navigation && !action.clear && confirmed && samePlace(*detail,*confirmed) && waypointVisible(*detail);
        renderer_.roundedRect(847,525,372,canTravel?112.f:86.f,8,{.041f,.083f,.124f,1});
        renderer_.rect(848,538,2.4f,43.f,sign.color);
        placeIcon(renderer_,sign.icon,868.f,547.f,1.02f,sign.color);
        const auto name=mapWaypointName(*detail);
        const float nameSize=std::min(17.5f,17.5f*249.f/std::max(1.f,measure(name,17.5f,Display)));
        label(name,885,535,nameSize,white,Display);
        label(upper(sign.type),885,554,9.2f,sign.color,Mono);
        if (selectedPlace(*detail)) {
            const auto status=navigation->arrived()?"ARRIVED":navigation->unavailable()?"NO ROAD ROUTE":
                routeDistance(navigation->remaining(),units_);
            right(status,1206,544,11,routeColor,Mono);
        }
        std::string shopDescription;
        if (shop) {
            right("DRIVER LEVEL "+std::to_string(access.enterLevel)+"+",1207,554,9.2f,sign.color,Mono);
            shopDescription=std::string(access.grade)+" workshop. Kits through "+
                std::string(upgradeTiers[unsigned(access.highest)])+". Each kit has its own driver level and price.";
        }
        std::string departure;
        if (detail->destination==DestinationKind::RailStation) {
            if (const auto* station=rail.findStation(detail->name)) {
                const auto stop=static_cast<RailStop>(station-rail.stations().data());
                const auto wait=[&](bool reverse) {
                    const int seconds=int(std::ceil(rail.untilDeparture(stop,reverse,metroClock)));
                    return std::to_string(seconds/60)+":"+(seconds%60<10?"0":"")+std::to_string(seconds%60);
                };
                departure="G1  /  Clockwise "+wait(false)+"  /  Counterclockwise "+wait(true);
            }
        }
        const float descriptionSize=canTravel?11.8f:13.f;
        float lineY=569.f;
        auto rest=!departure.empty()?std::string_view(departure):shop?std::string_view(shopDescription):sign.description;
        while (!rest.empty()) {
            auto stop=rest.size();
            while (stop>0 && measure(rest.substr(0,stop),descriptionSize,Regular)>345.f) {
                const auto previous=rest.rfind(' ',stop-1);
                if (previous==rest.npos) break;
                stop=previous;
            }
            label(rest.substr(0,stop),858,lineY,descriptionSize,muted);
            if (stop==rest.size()) break;
            rest.remove_prefix(stop+1);
            lineY+=canTravel?12.4f:15.f;
        }
    }
    if (detail && navigation && !action.clear && confirmed && samePlace(*detail,*confirmed) && waypointVisible(*detail)) {
        renderer_.roundedRect(travel.x,travel.y,travel.w,travel.h,6.f,
            overTravel?Color{.115f,.37f,.50f,1}:Color{.079f,.208f,.304f,1});
        label("Fast Travel",travel.x+11.f,travel.y+5.f,15.f,white,Display);
        right("F / X",travel.x+travel.w-10.f,travel.y+7.f,10.5f,routeColor,Mono);
        if (input.fastTravel || (input.click && overTravel)) action.fastTravel=*detail;
    }
    footer(navigation?"ENTER / A  ROUTE    F / X  FAST TRAVEL    TAB  TYPE    LEFT / RIGHT  AREA    WHEEL  ZOOM    MIDDLE DRAG  PAN    ESC / B  CLOSE":
        "TAB  TYPE    LEFT / RIGHT  AREA    WHEEL  ZOOM / SCROLL    MIDDLE DRAG  PAN    ESC / B  CLOSE");
    return action;
}

} // namespace relay

#include "map_symbols.hpp"
#include "world_map_projection.hpp"
#include "city/southern_ridge.hpp"
#include "career_access.hpp"
#include "career_workshops.hpp"

#include <limits>
#include <numeric>

namespace relay {

using namespace hud_detail;

MapChoice Interface::worldMap(const OpenWorld& world,V3 position,V3 heading,std::optional<Venue> activeRoute,
                              const Navigation* navigation,const UiInput& input,int& focus,MapView& view,
                              const WorldArt& art,unsigned carClass,const Career* career,
                              std::span<const airport::Aircraft> flights,double metroClock) {
    header("GLASSPORT","City map");
    const unsigned driverLevel=career?career->level():careerMaximumLevel;
    constexpr Rect outline{MapView::left,MapView::top,MapView::width,MapView::height};
    for (const auto frame:{outline,Rect{834,124,398,522}}) {
        renderer_.roundedRect(frame.x-4.f,frame.y-4.f,frame.w+8.f,frame.h+8.f,16.f,{.16f,.54f,.81f,.095f});
        renderer_.roundedRect(frame.x,frame.y,frame.w,frame.h,13.f,{.20f,.43f,.59f,.71f});
        renderer_.roundedRect(frame.x+1.f,frame.y+1.f,frame.w-2.f,frame.h-2.f,12.f,{.032f,.057f,.087f,1});
    }
    for (int row=0;row<18;++row) {
        const float p=float(row)/17.f;
        renderer_.rect(outline.x+8.f,outline.y+9.f+float(row)*28.f,outline.w-16.f,28.2f,
            {rf::mix(.062f,.044f,p),rf::mix(.099f,.074f,p),rf::mix(.103f,.085f,p),1});
    }

    const auto& city=cityLayout();
    const auto& bounds=city.bounds();
    const V3 middle=(bounds.lo+bounds.hi)*.5f;
    const V3 origin{outline.x+outline.w*.5f,0,outline.y+outline.h*.5f};
    const float fit=std::min((outline.w-86.f)/(bounds.hi.x-bounds.lo.x),
        (outline.h-60.f)/(bounds.hi.z-bounds.lo.z));
    if (!view.ready) {
        view.ready=true;
        view.center=middle;
    }
    constexpr float controlsX=764.f,controlsY=145.f,controlSize=31.f,controlGap=38.f;
    const auto control=[&](int index) {
        return pointsAt(input,controlsX,controlsY+float(index)*controlGap,controlSize,controlSize);
    };
    const bool overControls=control(0) || control(1) || control(2);
    if (input.centerMap || (input.click && control(2))) {
        view.center=position;
        view.zoom=std::max(view.zoom,3.2f);
    }
    const bool overMap=MapView::contains(input.x,input.y,12.f);
    const int zoom=input.mapZoom+(input.click && control(0)?1:input.click && control(1)?-1:0);
    WorldMapProjection project{origin,view.center,fit*view.zoom};
    if (zoom && (!input.zoomAtCursor || overMap)) {
        view.zoom=std::clamp(view.zoom*std::pow(1.27f,float(std::clamp(zoom,-8,8))),1.f,6.8f);
        if (input.zoomAtCursor && !overControls) project.zoomAt(input.x,input.y,fit*view.zoom);
        else project.scale=fit*view.zoom;
    }
    const float scale=project.scale;
    project.drag(input.mapPanX,input.mapPanY);
    const auto limit=[](float value,float lo,float hi,float halfView) {
        if (2.f*halfView>=hi-lo) return (lo+hi)*.5f;
        return std::clamp(value,lo+halfView,hi-halfView);
    };
    project.center.x=limit(project.center.x,bounds.lo.x,bounds.hi.x,outline.w*.47f/scale);
    project.center.z=limit(project.center.z,bounds.lo.z,bounds.hi.z,outline.h*.45f/scale);
    view.center=project.center;
    const auto fill=[&](std::array<V3,4> quad,Color color) {
        std::array<std::array<float,2>,8> points{},scratch{};
        for (unsigned i=0;i<quad.size();++i) {
            const V3 p=project(quad[i]);
            points[i]={p.x,p.z};
        }
        unsigned count=4;
        constexpr std::array edges{outline.x+12.f,outline.x+outline.w-12.f,outline.y+12.f,outline.y+outline.h-12.f};
        if (std::ranges::all_of(std::span(points).first(count),[&](const auto& p) {
            return p[0]>=edges[0] && p[0]<=edges[1] && p[1]>=edges[2] && p[1]<=edges[3];
        })) {
            renderer_.convexPolygon(std::span(points).first(count),color);
            return;
        }
        for (unsigned side=0;side<edges.size() && count;++side) {
            const unsigned axis=side/2u;
            const auto inside=[&](const auto& p) { return side%2u?p[axis]<=edges[side]:p[axis]>=edges[side]; };
            unsigned next=0;
            for (unsigned i=0,j=count-1;i<count;j=i++) {
                const auto a=points[j],b=points[i];
                const bool hit=inside(b);
                if (hit!=inside(a)) {
                    const float fraction=(edges[side]-a[axis])/(b[axis]-a[axis]);
                    scratch[next++]={rf::mix(a[0],b[0],fraction),rf::mix(a[1],b[1],fraction)};
                }
                if (hit) scratch[next++]=b;
            }
            points=scratch;
            count=next;
        }
        renderer_.convexPolygon(std::span(points).first(count),color);
    };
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
        const float inset=11.f+width*.5f;
        if (!clip(p.x,direction.x,outline.x+inset,outline.x+outline.w-inset) ||
            !clip(p.z,direction.z,outline.y+inset,outline.y+outline.h-inset)) return;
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
            std::abs(street.bow)+3.2f*std::abs(street.meander));
        return std::min(a.x,b.x)<outline.x+outline.w+margin && std::max(a.x,b.x)>outline.x-margin &&
            std::min(a.z,b.z)<outline.y+outline.h+margin && std::max(a.z,b.z)>outline.y-margin;
    };
    const auto ribbon=[&](const CityStreet& street,float halfWidth,Color color) {
        traceStreet(street,0.f,street.length,[&](float a,float b) {
            fill({street.at(a,-halfWidth),street.at(b,-halfWidth),street.at(b,halfWidth),street.at(a,halfWidth)},color);
        });
    };
    constexpr std::array streetOrder{StreetKind::Orchard,StreetKind::Local,StreetKind::Avenue,StreetKind::Bridge,StreetKind::Drag};
    if (streetDetail) {
        for (const auto kind:streetOrder) for (const auto& street:city.streets()) {
            if (street.kind!=kind || !streetVisible(street) || street.access!=CityStreet::AirportAccess::Public) continue;
            ribbon(street,street.halfWidth+street.sidewalk,mapFootway);
        }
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
            const float width=streetWeight(street,scale);
            const auto trace=[&](Color color,float thickness) {
                traceStreet(street,0.f,street.length,[&](float a,float b) { line(street.at(a),street.at(b),color,thickness); });
            };
            if (kind==StreetKind::Avenue || kind==StreetKind::Bridge) trace({.021f,.036f,.049f,.90f},width+1.35f);
            trace(streetColor(kind),width);
        }
    }
    if (streetDetail) for (const auto& [hub,radius]:city.roundabouts()) {
        for (unsigned i=0;i<12u;++i) {
            const auto edge=[&](unsigned j) {
                const float a=rf::pi*float(j)/12.f;
                return hub+V3{radius*std::cos(a),0,radius*std::sin(a)};
            };
            fill({edge(i),edge(i+1u),edge(23u-i),edge(24u-i)},{.20f,.43f,.28f,1});
        }
    }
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
    const auto& places=world.waypoints();
    const auto target=navigation?navigation->target():std::optional<Waypoint>{};
    const auto waypointVisible=[&](const Waypoint& place) {
        return (activeRoute && place.event==activeRoute) || mapWaypointVisible(place,carClass,driverLevel);
    };
    const Waypoint* mapTarget=target && waypointVisible(*target)?&*target:nullptr;
    const auto selectedPlace=[&](const Waypoint& place) { return mapTarget && samePlace(place,*mapTarget); };
    constexpr float listX=847.f,listY=244.f,listWidth=372.f,rowStep=32.f,rowHeight=30.f;
    constexpr int visible=8;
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

    std::array<Rect,mapDistricts.size()+5u> labelBounds{};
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
    if (scale>=.16f) districtLabel("NORTHSTAR",northstar::origin+V3{0,0,169},circuitMapColor);
    if (scale>=.10f) districtLabel("GLASSPORT RIDGE",{southern::summitX,0,southern::summitZ},landmarkMapColor);
    if (art.industrialDistrict) districtLabel("FOUNDRY WORKS",*art.industrialDistrict,{.92f,.72f,.45f,1});
    if (art.palisadeCenter) districtLabel("PALISADE ROW",*art.palisadeCenter,{.80f,.83f,.69f,1});
    for (const auto& feature:mapDistricts) districtLabel(feature.name,feature.position,{.58f,.76f,.87f,1});
    districtLabel("THE GLASS",{-242.f,0.f,936.f},{.58f,.76f,.87f,1});

    struct Pin { int index; V3 point, badge; };
    std::vector<Pin> pins;
    pins.reserve(placeIndices.size());
    constexpr std::array offsets{V3{},V3{0,0,-26},V3{24,0,10},V3{-24,0,10},V3{0,0,28},
        V3{27,0,-18},V3{-27,0,-18},V3{30,0,30},V3{-30,0,30},V3{0,0,-51},V3{53,0,0},V3{-53,0,0},
        V3{0,0,56},V3{48,0,-35},V3{-48,0,-35},V3{46,0,44},V3{-46,0,44}};
    for (int i=0;i<count;++i) {
        if (!listed(i)) continue;
        const auto point=project(places[i].position);
        if (!MapView::contains(point.x,point.z,12.f)) continue;
        auto best=V3{std::clamp(point.x,outline.x+21.f,outline.x+outline.w-21.f),0,
            std::clamp(point.z,outline.y+21.f,outline.y+outline.h-21.f)};
        for (const auto offset:offsets) {
            const auto p=point+offset;
            if (!MapView::contains(p.x,p.z,21.f) || (p.x>741.f && p.z<269.f) ||
                (p.x<113.f && p.z<200.f) || (p.x<201.f && p.z>597.f)) continue;
            if (std::any_of(pins.begin(),pins.end(),[&](const Pin& pin){return rf::flatDistance(p,pin.badge)<27.f;})) continue;
            best=p;
            break;
        }
        pins.push_back({i,point,best});
    }
    MapChoice action;
    if (target) action.clear=input.clearWaypoint;
    auto nearest=pins.end();
    if (overMap && !overControls) {
        float closest=15.f;
        for (auto it=pins.begin();it!=pins.end();++it) {
            const float d=rf::flatDistance({input.x,0,input.y},it->badge);
            if (d>=closest) continue;
            closest=d;
            nearest=it;
        }
        if (nearest!=pins.end() && (input.moved || input.click)) focus=nearest->index;
        if (navigation && input.click)
            action.waypoint=nearest!=pins.end()?places[nearest->index]:world.roadWaypoint(project.locate(input.x,input.y));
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
        placeBadge(renderer_,pin.badge,placeSign(place),1.f,focus==pin.index,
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
        if (!MapView::contains(tag.x,tag.z,13.f) || !MapView::contains(tag.x+width,tag.z,13.f)) continue;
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
    for (int i=0;i<3;++i) {
        const float middle=controlsY+float(i)*controlGap+controlSize*.5f;
        renderer_.roundedRect(controlsX,middle-controlSize*.5f,controlSize,controlSize,7.f,
            control(i)?Color{.13f,.35f,.47f,1}:Color{.028f,.067f,.115f,1});
        const float center=controlsX+controlSize*.5f;
        if (i<2) {
            renderer_.line(center-5.4f,middle,center+5.4f,middle,white,1.6f);
            if (i==0) renderer_.line(center,middle-5.4f,center,middle+5.4f,white,1.6f);
        } else {
            renderer_.arc(center,middle,6.f,0,2.f*rf::pi,1.4f,routeColor,routeColor);
            disk(renderer_,center,middle,2.5f,white);
        }
    }
    const unsigned rulerTier=view.zoom<1.55f?0u:view.zoom<3.7f?1u:2u;
    constexpr std::array metricScale{500,200,100}, imperialScale{1500,750,300};
    const bool imperial=units::imperial(units_);
    const int rulerLength=(imperial?imperialScale:metricScale)[rulerTier];
    const float ruler=75.f+float(rulerLength)*(imperial?.3048f:1.f)*scale;
    renderer_.roundedRect(63,598,ruler-50.f,34.f,6.f,{.026f,.063f,.114f,.96f});
    renderer_.line(75,608,ruler,608,routeColor,1.45f);
    renderer_.line(75,604,75,611,routeColor,1.1f);
    renderer_.line(ruler,604,ruler,611,routeColor,1.1f);
    label(std::to_string(rulerLength)+(imperial?" FT":" M"),75,615,9,muted,Mono);
    if (overMap && !overControls && view.zoom>=2.35f) {
        const auto road=city.nearestRoad(project.locate(input.x,input.y));
        const auto& street=city.streets()[road.street];
        if (!street.rampDirection) {
            const auto name=upper(street.name);
            const float w=measure(name,11,Mono)+21.f;
            renderer_.roundedRect(790.f-w,570.f,w,27.f,6.f,{.026f,.063f,.114f,.94f});
            right(name,780,577,11,muted,Mono);
        }
    }

    label("Destinations",850,135,21,white,Display);
    const auto eligibility="CAR CLASS "+std::to_string(carClass)+(career?"  /  DRIVER LEVEL "+std::to_string(driverLevel):"");
    right(eligibility,1219,142,10.5f,routeColor,Mono);
    label("DESTINATION",855.f,225.f,10.5f,muted,Mono);
    right("ROAD DISTANCE",1210.f,225.f,10.5f,muted,Mono);

    renderer_.roundedRect(155.f,604.f,630.f,26.f,5.f,{.026f,.049f,.077f,.98f});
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
    legend(695.f,"ROUTE",routeColor,true);

    if (target) {
        const bool clearHit=pointsAt(input,847.f,503.f,95.f,19.f);
        label("Clear route",854.f,506.f,11.f,clearHit?white:routeColor,Regular);
        action.clear|=input.click && clearHit;
    }
    if (activeRoute) right("RACE IN PROGRESS",1217.f,506.f,10.5f,trackInfo(*activeRoute).accent,Mono);
    else if (rows>visible) right(std::to_string(view.listOffset+1)+"-"+std::to_string(view.listOffset+shown)+" / "+
        std::to_string(rows),1217.f,506.f,10.5f,muted,Mono);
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
    constexpr Rect travel{858.f,602.f,350.f,28.f};
    const Waypoint* confirmed=action.waypoint?&*action.waypoint:mapTarget;
    const bool overTravel=navigation && confirmed && confirmed->event && pointsAt(input,travel.x,travel.y,travel.w,travel.h);
    const bool streetInspect=mapTarget && !mapTarget->event && !mapTarget->garage && !mapTarget->fuel &&
        !mapTarget->destination && overMap && nearest==pins.end();
    const Waypoint* detail=overTravel || goHome?confirmed:mapTarget;
    if (!overTravel && !goHome && !streetInspect && focus>=0 && focus<count) detail=&places[focus];
    if (!detail && !placeIndices.empty() && placeIndices.front()<count) detail=&places[placeIndices.front()];
    if (detail) {
        const auto sign=placeSign(*detail);
        const auto* shop=career?waypointWorkshop(*detail):nullptr;
        const auto access=workshopAccess(shop,career!=nullptr);
        const bool canTravel=navigation && !action.clear && detail->event && confirmed && samePlace(*detail,*confirmed);
        renderer_.roundedRect(847,525,372,canTravel?112.f:86.f,8,{.041f,.083f,.124f,1});
        renderer_.rect(848,538,2.4f,43.f,sign.color);
        placeIcon(renderer_,sign.icon,868.f,547.f,1.02f,sign.color);
        const auto name=mapWaypointName(*detail);
        const float nameSize=std::min(17.5f,17.5f*249.f/std::max(1.f,measure(name,17.5f,Display)));
        label(name,885,535,nameSize,white,Display);
        label(upper(sign.type),885,554,9.2f,sign.color,Mono);
        if (detail->event) {
            if (selectedPlace(*detail) && navigation->unavailable())
                right("NO ROAD ROUTE",1206,544,11,routeColor,Mono);
            else right("COURSE "+trackDistance(world.track(*detail->event).length(),units_),1206,544,10.3f,sign.color,Mono);
            right(eventEntryLabel(*detail->event,career!=nullptr),1207,554,9.2f,
                raceUnlocked(*detail->event,carClass,driverLevel)?sign.color:warning,Mono);
        } else if (selectedPlace(*detail)) {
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
        float lineY=571.f;
        auto rest=!departure.empty()?std::string_view(departure):shop?std::string_view(shopDescription):sign.description;
        while (!rest.empty()) {
            auto stop=rest.size();
            while (stop>0 && measure(rest.substr(0,stop),13.f,Regular)>345.f) {
                const auto previous=rest.rfind(' ',stop-1);
                if (previous==rest.npos) break;
                stop=previous;
            }
            label(rest.substr(0,stop),858,lineY,13.f,muted);
            if (stop==rest.size()) break;
            rest.remove_prefix(stop+1);
            lineY+=15.f;
        }
        if (canTravel) {
            renderer_.roundedRect(travel.x,travel.y,travel.w,travel.h,6.f,
                overTravel?Color{.115f,.37f,.50f,1}:Color{.079f,.208f,.304f,1});
            label("Fast Travel",travel.x+11.f,travel.y+5.f,15.f,white,Display);
            right("F / X",travel.x+travel.w-10.f,travel.y+7.f,10.5f,routeColor,Mono);
            if (input.fastTravel || (input.click && overTravel)) action.fastTravel=detail->event;
        }
    }
    footer(navigation?"ENTER / A  ROUTE    TAB  TYPE    LEFT / RIGHT  AREA    WHEEL  ZOOM / SCROLL    MIDDLE DRAG  PAN    ESC / B  CLOSE":
        "TAB  TYPE    LEFT / RIGHT  AREA    WHEEL  ZOOM / SCROLL    MIDDLE DRAG  PAN    ESC / B  CLOSE");
    return action;
}

} // namespace relay

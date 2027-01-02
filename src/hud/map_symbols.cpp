#include "map_symbols.hpp"
#include "career_access.hpp"

namespace relay::hud_detail {

void disk(gfx::Renderer& renderer,float x,float y,float radius,Color col) {
    renderer.roundedRect(x-radius,y-radius,2.f*radius,2.f*radius,radius,col);
}
void arc(gfx::Renderer& renderer,float x,float y,float radius,float from,float to,float thickness,Color col) {
    if (to-from<.0001f) return;
    const int steps=std::max(1,int(std::ceil((to-from)*radius/7.f)));
    for (int i=0;i<steps;++i) {
        const float a=rf::mix(from,to,float(i)/float(steps)),b=rf::mix(from,to,float(i+1)/float(steps));
        renderer.line(x+radius*std::cos(a),y+radius*std::sin(a),x+radius*std::cos(b),y+radius*std::sin(b),col,thickness);
    }
}
void clippedLine(gfx::Renderer& renderer,V3 start,V3 end,float x,float y,float radius,Color col,float thickness) {
    const V3 local=start-V3{x,0,y},delta=end-start;
    const float a=rf::dot(delta,delta),b=rf::dot(local,delta),c=rf::dot(local,local)-radius*radius;
    const float d=b*b-a*c;
    if (a<.00001f || d<=0.f) return;
    const float root=std::sqrt(d);
    const float t0=std::max(0.f,(-b-root)/a),t1=std::min(1.f,(-b+root)/a);
    if (t0>=t1) return;
    const V3 p=start+delta*t0,q=start+delta*t1;
    renderer.line(p.x,p.z,q.x,q.z,col,thickness);
}
void minimapDeck(gfx::Renderer& renderer,std::span<const V3> corners,float x,float y,float radius,Color color) {
    if (corners.size()<3 || corners.size()>4) return;
    const float radiusSquared=radius*radius;
    std::array<std::array<float,2>,4> coordinates;
    bool inside=true;
    float left=corners.front().x,right=left,top=corners.front().z,bottom=top;
    for (std::size_t i=0;i<corners.size();++i) {
        const auto p=corners[i];
        coordinates[i]={p.x,p.z};
        left=std::min(left,p.x); right=std::max(right,p.x);
        top=std::min(top,p.z); bottom=std::max(bottom,p.z);
        const float dx=p.x-x,dy=p.z-y;
        inside&=dx*dx+dy*dy<=radiusSquared;
    }
    if (inside) {
        renderer.convexPolygon(std::span(coordinates).first(corners.size()),color);
        return;
    }
    const float dx=std::clamp(x,left,right)-x,dy=std::clamp(y,top,bottom)-y;
    if (dx*dx+dy*dy>=radiusSquared) return;

    // Clip the whole deck polygon, including spans whose endpoints are outside.
    // The inscribed 64-sided mask lies less than a tenth of a HUD pixel inside the circle.
    constexpr std::size_t edges=64;
    static const auto normals=[] {
        std::array<V3,edges> result;
        for (std::size_t i=0;i<result.size();++i) {
            const float angle=(float(i)+.5f)*2.f*rf::pi/float(edges);
            result[i]={std::cos(angle),0,std::sin(angle)};
        }
        return result;
    }();
    static const float insideRadius=std::cos(rf::pi/float(edges));
    const float edge=radius*insideRadius;
    using Polygon=std::array<std::array<float,2>,edges+4>;
    Polygon polygon,scratch;
    auto* input=&polygon;
    auto* output=&scratch;
    std::copy_n(coordinates.begin(),corners.size(),input->begin());
    std::size_t count=corners.size();
    for (const auto normal:normals) {
        const auto distance=[&](const auto& p) { return (p[0]-x)*normal.x+(p[1]-y)*normal.z-edge; };
        std::size_t next=0;
        auto from=(*input)[count-1u];
        float prior=distance(from);
        for (std::size_t i=0;i<count;++i) {
            const auto to=(*input)[i];
            const float current=distance(to);
            if ((current<0.f && prior>0.f) || (current>0.f && prior<0.f)) {
                const float t=prior/(prior-current);
                (*output)[next++]={rf::mix(from[0],to[0],t),rf::mix(from[1],to[1],t)};
            }
            if (current<=0.f) (*output)[next++]=to;
            from=to;
            prior=current;
        }
        if (next<3u) return;
        count=next;
        std::swap(input,output);
    }
    renderer.convexPolygon(std::span(*input).first(count),color);
}
void minimapFill(gfx::Renderer& renderer,std::span<const V3> outline,float x,float y,float radius,Color color) {
    if (outline.empty()) return;
    const auto [top,bottom]=std::minmax_element(outline.begin(),outline.end(),[](V3 a,V3 b){return a.z<b.z;});
    std::vector<float> intersections;
    intersections.reserve(outline.size());
    constexpr float step=1.5f;
    for (float row=std::max(top->z+step*.5f,y-radius);row<std::min(bottom->z,y+radius);row+=step) {
        intersections.clear();
        for (std::size_t i=0,j=outline.size()-1;i<outline.size();j=i++) {
            const auto a=outline[j],b=outline[i];
            if ((a.z>row)==(b.z>row)) continue;
            intersections.push_back(rf::mix(a.x,b.x,(row-a.z)/(b.z-a.z)));
        }
        std::sort(intersections.begin(),intersections.end());
        for (std::size_t i=1;i<intersections.size();i+=2)
            clippedLine(renderer,{intersections[i-1],0,row},{intersections[i],0,row},x,y,radius,color,step+.08f);
    }
}

Color mapRoad(StreetKind kind) {
    return kind==StreetKind::Bridge?Color{.289f,.35f,.365f,1.f}:Color{.096f,.163f,.196f,1.f};
}
Color streetColor(StreetKind kind) {
    switch (kind) {
    case StreetKind::Local: return {.306f,.395f,.452f,1.f};
    case StreetKind::Avenue: return {.72f,.79f,.85f,.95f};
    case StreetKind::Orchard: return {.327f,.386f,.327f,1.f};
    case StreetKind::Bridge: return {.85f,.80f,.66f,.98f};
    case StreetKind::Drag: return {.82f,.62f,.42f,.96f};
    }
    return {};
}
float streetWeight(const CityStreet& street,float scale) {
    const bool local=street.kind==StreetKind::Local || street.kind==StreetKind::Orchard;
    return std::max(local?1.06f:1.38f,2.f*street.halfWidth*scale);
}

bool mapWaypointVisible(const Waypoint& place,unsigned carClass,unsigned driverLevel) {
    return !place.ramp && waypointUnlocked(place,carClass,driverLevel);
}
std::string eventEntryLabel(Venue venue,bool careerMode) {
    return careerMode?"DRIVER "+upper(raceEntryRequirement(venue)):
        "ANY DRIVER LEVEL  /  "+upper(raceClasses(venue));
}
std::string_view mapWaypointName(const Waypoint& place) {
    if (place.motorway) return place.name;
    if (place.ramp) return "Saved waypoint";
    if (!place.event && !place.garage && !place.fuel && !place.destination &&
        cityLayout().streets()[place.road.street].rampDirection)
        return "Map waypoint";
    return place.name;
}
PlaceSign placeSign(const Waypoint& place) {
    if (place.event) {
        constexpr std::array icons{PlaceIcon::Flag,PlaceIcon::Bend,PlaceIcon::Chicane,PlaceIcon::Bridge,PlaceIcon::Flag};
        const auto& info=trackInfo(*place.event);
        return {icons[unsigned(info.type)],info.accent,info.kind,info.description};
    }
    if (place.fuel) return {PlaceIcon::Fuel,{.29f,1.f,.70f,1},"Fuel station","Stop beside a pump to buy fuel."};
    if (place.facility) switch (*place.facility) {
    case Facility::Tuning: return {PlaceIcon::Tuning,{1.f,.74f,.43f,1},"Performance upgrades",
        "Shop for engine, drivetrain, brakes, tires, suspension and aero upgrades."};
    case Facility::BodyWorks: return {PlaceIcon::Body,{.77f,.63f,1.f,1},"Body upgrades",
        "Paint, wheel finishes, window tint, hoods and bumper treatments."};
    case Facility::Repair: return {PlaceIcon::Wrench,{1.f,.51f,.53f,1},"Repair shop",
        "Restore bodywork and mechanical condition. Accepts towed cars."};
    case Facility::MotorExchange: return {PlaceIcon::Key,{.55f,.80f,.85f,1},"Used cars",
        "Compact and affordable used cars under $25,000."};
    case Facility::SelectMotors: return {PlaceIcon::Key,{.48f,.78f,1.f,1},"Mid-priced cars",
        "Road cars between $25,000 and $74,999."};
    case Facility::GrandTouring: return {PlaceIcon::Key,{.79f,.70f,.53f,1},"Premium cars",
        "High-performance cars between $75,000 and $159,999."};
    case Facility::Signature: return {PlaceIcon::Key,{1.f,.72f,.41f,1},"Exotic cars",
        "Limited-production and flagship cars from $160,000."};
    case Facility::Safehouse: return {PlaceIcon::Key,{.55f,.94f,.84f,1},"Private garage",
        "Drive into the marked bay to browse or switch your stored cars."};
    case Facility::Count: break;
    }
    if (place.destination) switch (*place.destination) {
    case DestinationKind::Hotel:
        return {PlaceIcon::Hotel,{.91f,.65f,.91f,1},"Hotel","Drive into the private drop-off loop beside the hotel."};
    case DestinationKind::Airport:
        return {PlaceIcon::Airport,{.70f,.89f,1.f,1},"International airport",
            "Follow Terminal Drive to the arrivals entrance and six-level parking garage."};
    case DestinationKind::RailStation:
        return {PlaceIcon::Metro,railMapColor,"Metro station","G1  /  Trains depart every five minutes in both directions."};
    case DestinationKind::MotorPark:
        return {PlaceIcon::Flag,circuitMapColor,"Motor racing circuit",
            "Turn right for P1 visitor parking. The gates lift on approach to the track."};
    case DestinationKind::Salvage:
        return {PlaceIcon::Salvage,{1.f,.62f,.24f,1},"Junkyard",
            "Visitor parking is outside the gate. Follow the center aisle to the wrecks."};
    case DestinationKind::Stadium:
        return {PlaceIcon::Stadium,{.24f,.94f,.87f,1},"Glassport Stadium",
            "Follow M40 or M45 to the signed stadium lots. P1 is on Stadium Way near M40 exit 68."};
    case DestinationKind::Port:
        return {PlaceIcon::Port,{.38f,.84f,.93f,1},"Container port",
            "Take M6 exit 55 for the quay and the North and South Cargo Piers."};
    case DestinationKind::RidgeSign:
        return {PlaceIcon::Ridge,landmarkMapColor,"Scenic overlook",
            "Visit the viewing terrace on Clover Close for a close view of the floodlit Glassport sign."};
    case DestinationKind::Store:
        return {PlaceIcon::Parking,{.57f,.86f,.77f,1},"Store","Follow the driveway to the storefront parking bays."};
    case DestinationKind::Supermarket:
        return {PlaceIcon::Parking,{.82f,.91f,.52f,1},"Supermarket","Use the signed customer parking entrance."};
    case DestinationKind::Mall:
        return {PlaceIcon::Parking,{.55f,.81f,1.f,1},"Shopping mall","Drive inside the parking garage and use the ramps between decks."};
    case DestinationKind::Observatory: case DestinationKind::Windmill:
    case DestinationKind::RailViaduct: case DestinationKind::WaterTower:
        return {PlaceIcon::Monument,landmarkMapColor,"Outskirts landmark","The route ends beside the landmark entrance."};
    case DestinationKind::MemorialArch: case DestinationKind::FoundersColumn:
    case DestinationKind::BeaconTower: case DestinationKind::TreatyPavilion:
        return {PlaceIcon::Monument,{1.f,.80f,.48f,1},"Historic landmark","The route ends beside the monument plaza."};
    }
    return {PlaceIcon::Pin,routeColor,"Street waypoint","Follow the marked lane to this point on the street."};
}

void placeIcon(gfx::Renderer& renderer,PlaceIcon icon,float x,float y,float size,Color color) {
    const auto stroke=[&](std::initializer_list<std::array<float,2>> points,float width=1.65f) {
        for (auto from=points.begin(),to=from+1;to!=points.end();++from,++to)
            renderer.line(x+(*from)[0]*size,y+(*from)[1]*size,x+(*to)[0]*size,y+(*to)[1]*size,color,width*size);
    };
    const auto tile=[&](float px,float py,float w,float h) {
        renderer.rect(x+px*size,y+py*size,w*size,h*size,color);
    };
    switch (icon) {
    case PlaceIcon::Salvage:
        // A suspended car under a two-arm salvage hoist.
        stroke({{0,-7},{0,-4},{-5,0}},1.4f);
        stroke({{0,-4},{5,0}},1.4f);
        stroke({{-6,4},{-6,1},{-3,0},{-2,-1},{2,-1},{3,0},{6,1},{6,4},{-6,4}},1.5f);
        tile(-5,4,2.7f,2.4f); tile(2.3f,4,2.7f,2.4f);
        break;
    case PlaceIcon::Stadium:
        stroke({{-7,-2},{-4,-4},{4,-4},{7,-2},{4,0},{-4,0},{-7,-2}},1.4f);
        stroke({{-7,-2},{-5.3f,4.2f},{0,5.6f},{5.3f,4.2f},{7,-2}},1.5f);
        tile(-6.7f,-7,3.8f,1.7f); tile(2.9f,-7,3.8f,1.7f);
        break;
    case PlaceIcon::Port:
        stroke({{-6.8f,-.5f},{0,-2.5f},{6.8f,-.5f},{4.2f,4.f},{-4.2f,4.f},{-6.8f,-.5f}});
        stroke({{-4.f,-1.5f},{-4.f,-5.f},{4.f,-5.f},{4.f,-1.5f}});
        tile(-1,-7,2,2);
        stroke({{-7,6},{-4,5.5f},{0,6.6f},{4,5.5f},{7,6}},1.3f);
        break;
    case PlaceIcon::Ridge:
        stroke({{-7.f,5.f},{-1.f,-6.2f},{2.f,-.6f},{4.1f,-3.3f},{7.f,5.f},{-7.f,5.f}},1.4f);
        stroke({{-3.8f,-.7f},{-1.6f,.2f},{.4f,-1.7f}},1.1f);
        break;
    case PlaceIcon::Flag:
        stroke({{-5.4f,7.f},{-5.4f,-6.8f},{6.f,-6.8f},{6.f,1.8f},{-5.4f,1.8f}},1.3f);
        tile(-5.3f,-6.5f,3.8f,4.2f); tile(2.4f,-6.5f,3.4f,4.2f); tile(-1.5f,-2.5f,3.9f,4.f);
        break;
    case PlaceIcon::Bridge:
        stroke({{-7.4f,3.f},{7.4f,3.f}});
        stroke({{-5.2f,6.f},{-5.2f,-4.9f}}); stroke({{5.2f,6.f},{5.2f,-4.9f}});
        stroke({{-7.9f,-2.2f},{-5.2f,-4.2f},{-2.1f,-.4f},{0,1.f},{2.1f,-.4f},{5.2f,-4.2f},{7.9f,-2.2f}},1.15f);
        break;
    case PlaceIcon::Bend:
        stroke({{-6.3f,6.2f},{-1.3f,6.2f},{1.9f,3.8f},{1.9f,.2f},{-.9f,-3.f},{-.9f,-5.9f},{1.8f,-7.f},{6.f,-7.f}},1.8f);
        stroke({{3.4f,-9.f},{6.f,-7.f},{3.4f,-4.8f}},1.35f);
        break;
    case PlaceIcon::Chicane:
        stroke({{-6.5f,6.f},{.1f,6.f},{4.9f,2.2f},{4.9f,-.5f},{-4.7f,-.5f},{-4.7f,-4.3f},{-1.8f,-6.9f},{4.2f,-6.9f}});
        stroke({{1.9f,-8.9f},{4.4f,-6.9f},{1.9f,-4.7f}},1.35f);
        break;
    case PlaceIcon::Tuning:
        stroke({{-.2f,-6.2f},{-4.8f,-4.5f},{-5.8f,.3f},{-3.7f,4.8f},{1.f,5.8f},{5.4f,2.7f},{5.4f,-2.9f},{-.2f,-6.2f}});
        for (unsigned i=0;i<6;++i) {
            const float a=float(i)*rf::pi/3.f;
            const float dx=std::cos(a),dy=std::sin(a);
            stroke({{dx*4.9f,dy*4.9f},{dx*8.f,dy*8.f}},2.4f);
        }
        disk(renderer,x,y,2.2f*size,color);
        break;
    case PlaceIcon::Body:
        stroke({{-7.7f,1.4f},{-5.2f,.3f},{-3.8f,-4.3f},{3.1f,-4.3f},{5.2f,.3f},{7.7f,1.4f},
                {7.7f,5.6f},{-7.7f,5.6f},{-7.7f,1.4f}});
        stroke({{-5.1f,.1f},{5.1f,.1f}});
        stroke({{-5.4f,2.9f},{-3.2f,2.9f}}); stroke({{3.2f,2.9f},{5.4f,2.9f}});
        break;
    case PlaceIcon::Wrench:
        stroke({{-6.6f,6.1f},{-.4f,-.1f},{-1.1f,-4.1f},{1.8f,-7.2f},{1.9f,-3.6f},{4.2f,-2.1f},{7.0f,-4.1f},
                {5.9f,-.2f},{2.4f,1.5f},{-4.4f,8.f},{-6.6f,6.1f}},1.25f);
        break;
    case PlaceIcon::Key:
        renderer.arc(x-3.f*size,y-3.f*size,3.8f*size,0,2.f*rf::pi,1.55f*size,color,color);
        stroke({{-.65f,-.65f},{6.8f,6.8f}});
        stroke({{3.f,3.f},{5.6f,.4f}}); stroke({{5.1f,5.1f},{7.4f,2.8f}});
        break;
    case PlaceIcon::Fuel:
        stroke({{-6.8f,6.5f},{2.f,6.5f},{2.f,-7.f},{-6.1f,-7.f},{-6.1f,6.5f},{-7.8f,6.5f}},1.4f);
        tile(-4.7f,-5.2f,5.2f,3.4f);
        stroke({{2.f,.3f},{4.f,.3f},{4.f,5.3f},{6.8f,5.3f},{6.8f,-2.7f},{4.4f,-5.7f}},1.25f);
        break;
    case PlaceIcon::Pin:
        stroke({{0,7.9f},{-5.8f,1.1f},{-5.5f,-3.2f},{-2.6f,-6.1f},{2.6f,-6.1f},{5.5f,-3.2f},{5.8f,1.1f},{0,7.9f}});
        disk(renderer,x,y-1.5f*size,1.7f*size,color);
        break;
    case PlaceIcon::Monument:
        stroke({{-7.f,-1.7f},{0.f,-6.8f},{7.f,-1.7f},{-7.f,-1.7f}});
        stroke({{-7.f,6.1f},{7.f,6.1f}});
        for (const float x:{-4.9f,0.f,4.9f})
            stroke({{x,-1.1f},{x,5.6f}});
        break;
    case PlaceIcon::Hotel:
        stroke({{-7.f,5.7f},{-7.f,-3.3f}});
        stroke({{-7.f,3.8f},{6.8f,3.8f},{6.8f,5.7f}});
        stroke({{-6.2f,.8f},{5.f,.8f},{6.8f,2.1f},{6.8f,3.3f}});
        tile(-5.4f,-2.f,3.6f,2.4f);
        break;
    case PlaceIcon::Airport:
        stroke({{0,6.1f},{0,-6.8f}},1.8f);
        stroke({{-6.6f,1.5f},{0,-2.0f},{6.6f,1.5f}},1.6f);
        stroke({{-2.9f,6.1f},{0,4.0f},{2.9f,6.1f}},1.3f);
        break;
    case PlaceIcon::Parking:
        stroke({{-3.8f,6.2f},{-3.8f,-6.2f},{1.6f,-6.2f},{4.2f,-4.4f},{4.2f,-.8f},{1.6f,1.f},{-3.8f,1.f}},2.f);
        break;
    case PlaceIcon::Metro:
        stroke({{-5.8f,3.8f},{-5.8f,-5.f},{-3.5f,-7.f},{3.5f,-7.f},{5.8f,-5.f},
            {5.8f,3.8f},{3.9f,5.1f},{-3.9f,5.1f},{-5.8f,3.8f}},1.1f);
        stroke({{-5.3f,-1.7f},{5.3f,-1.7f}},1.0f);
        stroke({{-3.8f,5.0f},{-5.7f,7.0f}}); stroke({{3.8f,5.0f},{5.7f,7.0f}});
        tile(-3.9f,1.15f,1.7f,1.6f); tile(2.2f,1.15f,1.7f,1.6f);
        break;
    }
}

void placeBadge(gfx::Renderer& renderer,V3 point,const PlaceSign& sign,float scale,bool hot,bool active) {
    const auto opacity=[&](float alpha) { return Color{sign.color.r,sign.color.g,sign.color.b,alpha}; };
    const float radius=(hot || active?12.5f:10.9f)*scale;
    disk(renderer,point.x,point.z,radius+6.f*scale,opacity(active?.26f:hot?.17f:.075f));
    disk(renderer,point.x,point.z,radius+2.9f*scale,opacity(active?.39f:.18f));
    disk(renderer,point.x,point.z,radius,opacity(hot || active?.96f:.61f));
    disk(renderer,point.x,point.z,radius-1.2f*scale,{.046f,.09f,.139f,1});
    placeIcon(renderer,sign.icon,point.x,point.z,(hot || active?.94f:.84f)*scale,sign.color);
}
void airRadarIcon(gfx::Renderer& renderer,V3 screen,V3 heading,float size,Color color) {
    const auto along=rf::normalized(heading)*size;
    const V3 across{-along.z,0,along.x};
    const auto stroke=[&](V3 p,V3 q) {
        renderer.line(p.x,p.z,q.x,q.z,{.019f,.04f,.05f,.81f},2.9f);
        renderer.line(p.x,p.z,q.x,q.z,color,1.30f);
    };
    stroke(screen-along*.70f,screen+along);
    stroke(screen-across*.83f-along*.18f,screen+along*.32f);
    stroke(screen+across*.83f-along*.18f,screen+along*.32f);
    stroke(screen-across*.37f-along*.80f,screen-along*.56f);
    stroke(screen+across*.37f-along*.80f,screen-along*.56f);
}

bool samePlace(const Waypoint& a,const Waypoint& b) {
    return a.facility==b.facility && a.fuel==b.fuel && a.event==b.event && a.ramp==b.ramp &&
        a.destination==b.destination &&
        rf::flatDistance(a.position,b.position)<.5f;
}

} // namespace relay::hud_detail

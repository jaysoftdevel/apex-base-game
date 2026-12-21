#pragma once

#include "hud_detail.hpp"
#include "northstar.hpp"

namespace relay::hud_detail {

void traceStreet(const CityStreet& street,float first,float last,const auto& segment) {
    const int count=street.curved()?std::max(1,int(std::ceil((last-first)/8.f))):1;
    for (int i=0;i<count;++i)
        segment(rf::mix(first,last,float(i)/count),rf::mix(first,last,float(i+1)/count));
}

inline constexpr Color mapWater{.12f,.29f,.48f,1}, mapShore{.36f,.61f,.84f,.57f};
inline constexpr Color mapFootway{.29f,.36f,.41f,1}, mapPark{.17f,.37f,.29f,1};
inline constexpr Color circuitMapColor{.99f,.72f,.35f,1}, motorwayMapColor{.52f,.67f,.94f,1},
    metropolitanMapColor{.10f,.16f,.21f,.95f};
inline constexpr Color eventMapColor{.79f,.69f,1.f,1}, serviceMapColor{.50f,.90f,.83f,1}, landmarkMapColor{1.f,.82f,.48f,1};

inline bool motorwayLink(const CityStreet& street) {
    return street.access==CityStreet::AirportAccess::Public &&
        (street.airportExpress || street.rampDirection || street.northstarDirection!=0);
}

template<class Draw>
void mapRibbon(const std::array<V3,4>& corners,Color color,Draw& draw) {
    const auto turn=[&](unsigned i) {
        return rf::cross(corners[i]-corners[(i+3u)%4u],corners[(i+1u)%4u]-corners[i]).y;
    };
    const std::array turns{turn(0),turn(1),turn(2),turn(3)};
    const auto [low,high]=std::ranges::minmax(turns);
    if (low>=0.f || high<=0.f) {
        draw(corners,color);
        return;
    }
    // Screen-space minimum widths can fold the inside edge of a tight
    // turn at the farthest zoom. Clip its component triangles instead.
    const unsigned start=(turns[1]<0.f)==(turns[3]<0.f)?0u:1u;
    const auto p=corners[start],q=corners[(start+1u)%4u];
    const auto r=corners[(start+2u)%4u],s=corners[(start+3u)%4u];
    draw(std::array{p,q,r,r},color);
    draw(std::array{p,r,s,s},color);
}

template<class Draw>
void traceHighways(const Highway& highway,float scale,V3 lo,V3 hi,
                   std::span<const CityStreet* const> visible,Draw draw) {
    const V3 padding{3.f/scale,0.f,3.f/scale};
    const auto spans=highway.nearby(lo-padding,hi+padding);
    const auto& sections=highway.sections();
    // A continuous ribbon shares its end vertices with the next span. Draw all
    // outlines first so a ramp's casing never cuts a dark gap into its trunk.
    const auto drawSpans=[&](bool outline) {
        const auto color=outline?Color{.028f,.073f,.124f,.96f}:motorwayMapColor;
        // The parkway, loops and ramp feet live in the surface road graph.
        // Join them to the raised decks in the same two passes at every zoom.
        for (const auto* street:visible) if (motorwayLink(*street)) {
            const float minimum=street->rampDirection?.675f:1.45f;
            const float w=std::max(street->halfWidth,minimum/scale)+(outline?.8f/scale:0.f);
            traceStreet(*street,0.f,street->length,[&](float a,float b) {
                mapRibbon({street->at(a,-w),street->at(b,-w),street->at(b,w),street->at(a,w)},color,draw);
            });
        }
        for (const auto [section,from]:spans) {
            const auto& road=sections[section];
            const auto& a=road.stations[from];
            const auto& b=road.stations[from+1u];
            const float minimumWidth=(road.mainline()?2.9f:1.35f)/scale;
            const auto crossSection=[&](const HighwayStation& station) {
                const float left=road.edge(station,-1.f),right=road.edge(station,1.f);
                const float widen=.5f*std::max(0.f,minimumWidth-(right-left))+(outline?.8f/scale:0.f);
                return std::array{station.at(left-widen),station.at(right+widen)};
            };
            const auto first=crossSection(a),last=crossSection(b);
            mapRibbon({first[0],last[0],last[1],first[1]},color,draw);
        }
    };
    // All decks now share one opaque fill, so height sorting is unnecessary.
    drawSpans(true);
    drawSpans(false);
}

// Both maps follow the driving splines. At overview zoom, skip intermediate
// samples but retain all four routes, their exact endpoints and shared seams.
template<class Draw>
void traceMotorPark(float scale,V3 lo,V3 hi,Draw draw) {
    const auto c=northstar::origin;
    if (lo.x>c.x+420.f || hi.x<c.x-420.f || lo.z>c.z+360.f || hi.z<c.z-360.f) return;
    using northstar::Route;
    const unsigned step=scale<.13f?5u:scale<.35f?3u:2u;
    for (bool outline:{true,false}) for (const auto route:northstar::routes) {
        const auto& points=northstar::path(route);
        const auto end=unsigned(points.size()-1);
        const float minimum=route==Route::Oval?.88f:route==Route::Pit?.42f:.58f;
        const float w=std::max(northstar::halfWidth(route),minimum/scale)+(outline?.55f/scale:0.f);
        const auto color=outline?Color{.045f,.061f,.09f,1}:circuitMapColor;
        const auto crossSection=[&](unsigned i) {
            const auto before=i?i-1:route==Route::Oval?end-1:0u;
            const auto after=i<end?i+1:route==Route::Oval?1u:end;
            const auto across=rf::normalized(rf::cross(points[after]-points[before],{0,1,0}))*w;
            return std::array{points[i]-across,points[i]+across};
        };
        for (unsigned i=0;i<end;i+=step) {
            const auto j=std::min(i+step,end);
            const auto a=points[i],b=points[j];
            if (std::min(a.x,b.x)>hi.x+w || std::max(a.x,b.x)<lo.x-w ||
                std::min(a.z,b.z)>hi.z+w || std::max(a.z,b.z)<lo.z-w) continue;
            const auto u=crossSection(i),v=crossSection(j);
            mapRibbon({u[0],v[0],v[1],u[1]},color,draw);
        }
    }
}

void airRadarIcon(gfx::Renderer&,V3 screen,V3 heading,float size,Color color);

inline constexpr Color railMapColor{.34f,.86f,.77f,1.f};
enum class PlaceIcon { Flag, Bridge, Bend, Chicane, Tuning, Body, Wrench, Key, Fuel, Pin, Monument, Hotel, Parking, Airport, Metro, Ridge };
struct PlaceSign { PlaceIcon icon; Color color; std::string_view type, description; };

void disk(gfx::Renderer&,float x,float y,float radius,Color);
void arc(gfx::Renderer&,float x,float y,float radius,float from,float to,float thickness,Color);
void clippedLine(gfx::Renderer&,V3 start,V3 end,float x,float y,float radius,Color,float thickness);
void minimapDeck(gfx::Renderer&,const std::array<V3,4>& corners,float x,float y,float radius,Color);
void minimapFill(gfx::Renderer&,std::span<const V3> outline,float x,float y,float radius,Color);
Color mapRoad(StreetKind kind);
Color streetColor(StreetKind kind);
float streetWeight(const CityStreet& street,float scale);
bool mapWaypointVisible(const Waypoint&,unsigned carClass,unsigned driverLevel);
std::string eventEntryLabel(Venue,bool careerMode);
std::string_view mapWaypointName(const Waypoint& place);
PlaceSign placeSign(const Waypoint& place);
void placeIcon(gfx::Renderer&,PlaceIcon icon,float x,float y,float size,Color);
void placeBadge(gfx::Renderer&,V3 point,const PlaceSign&,float scale,bool hot,bool active);
bool samePlace(const Waypoint&,const Waypoint&);

} // namespace relay::hud_detail

#pragma once

#include "hud_detail.hpp"

namespace relay::hud_detail {

void traceStreet(const CityStreet& street,float first,float last,const auto& segment) {
    const int count=street.curved()?std::max(1,int(std::ceil((last-first)/8.f))):1;
    for (int i=0;i<count;++i)
        segment(rf::mix(first,last,float(i)/count),rf::mix(first,last,float(i+1)/count));
}

inline constexpr Color mapWater{.12f,.29f,.48f,1}, mapShore{.36f,.61f,.84f,.57f};
inline constexpr Color mapFootway{.29f,.36f,.41f,1}, mapPark{.17f,.37f,.29f,1};
inline constexpr Color beltwayMapColor{.99f,.72f,.35f,1}, crossTownMapColor{.52f,.67f,.94f,1},
    rampMapColor{.69f,.70f,.77f,.93f}, metropolitanMapColor{.10f,.16f,.21f,.95f};
inline constexpr Color eventMapColor{.79f,.69f,1.f,1}, serviceMapColor{.50f,.90f,.83f,1}, landmarkMapColor{1.f,.82f,.48f,1};

template<class Draw>
void traceHighways(const Highway& highway,float scale,V3 lo,V3 hi,Draw draw) {
    const V3 padding{3.f/scale,0.f,3.f/scale};
    auto spans=highway.nearby(lo-padding,hi+padding);
    const auto& sections=highway.sections();
    // A continuous ribbon shares its end vertices with the next span. Draw all
    // outlines first so a ramp's casing never cuts a dark gap into its trunk.
    const auto drawSpans=[&](bool outline) {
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
            const auto color=outline?Color{.028f,.073f,.124f,.96f}:
                road.ring()?beltwayMapColor:road.mainline()?crossTownMapColor:rampMapColor;
            const std::array corners{first[0],last[0],last[1],first[1]};
            const auto turn=[&](unsigned i) {
                return rf::cross(corners[i]-corners[(i+3u)%4u],corners[(i+1u)%4u]-corners[i]).y;
            };
            const std::array turns{turn(0),turn(1),turn(2),turn(3)};
            const auto [low,high]=std::ranges::minmax(turns);
            if (low>=0.f || high<=0.f) {
                draw(corners,color);
                continue;
            }
            // Screen-space minimum widths can fold the inside edge of a tight
            // turn at the farthest zoom. Clip its component triangles instead.
            const unsigned start=(turns[1]<0.f)==(turns[3]<0.f)?0u:1u;
            const auto p=corners[start],q=corners[(start+1u)%4u];
            const auto r=corners[(start+2u)%4u],s=corners[(start+3u)%4u];
            draw(std::array{p,q,r,r},color);
            draw(std::array{p,r,s,s},color);
        }
    };
    drawSpans(true);
    std::stable_sort(spans.begin(),spans.end(),[&](Highway::Segment a,Highway::Segment b) {
        const auto height=[&](Highway::Segment p) {
            const auto& stations=sections[p.road].stations;
            return stations[p.from].center.y+stations[p.from+1u].center.y;
        };
        return height(a)<height(b);
    });
    drawSpans(false);
}

void airRadarIcon(gfx::Renderer&,V3 screen,V3 heading,float size,Color color);

inline constexpr Color railMapColor{.34f,.86f,.77f,1.f};
enum class PlaceIcon { Flag, Bridge, Bend, Chicane, Tuning, Body, Wrench, Key, Fuel, Pin, Monument, Hotel, Parking, Airport, Metro };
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

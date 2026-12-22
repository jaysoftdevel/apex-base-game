#include "vehicle/service_brakes.hpp"
#include "racing_line.hpp"

#include <algorithm>
#include <cmath>

namespace relay {
namespace {
constexpr float gravity=9.80665f;
float smooth(float value) {
    const float t=rf::clamp(value);
    return t*t*(3.f-2.f*t);
}
float curvatureSquared(V3 a,V3 b,V3 c) {
    const V3 ab=b-a,bc=c-b,ac=c-a;
    const float cross=ab.x*bc.z-ab.z*bc.x;
    return 4.f*cross*cross/std::max(.01f,rf::dot(ab,ab)*rf::dot(bc,bc)*rf::dot(ac,ac));
}
V3 horizontal(V3 p) { return {p.x,0.f,p.z}; }
unsigned bin(float amount,unsigned resolution) {
    return unsigned(std::lround(rf::clamp(amount)*float(resolution)));
}
}

float racingLineStress(const RacingLinePoint& point,float speed,float distanceAhead) {
    // Allow for the distance needed to react before the first braking input.
    const float distance=std::max(0.f,distanceAhead-std::max(0.f,speed)*.28f);
    const float target=std::sqrt(point.targetSpeed*point.targetSpeed+2.f*point.braking*distance*.81f);
    const float limit=std::sqrt(point.criticalSpeed*point.criticalSpeed+2.f*point.braking*distance);
    return smooth((speed-target)/std::max(1.2f,limit-target));
}

Color racingLineColor(float stress) {
    constexpr Color green{.12f,.92f,.28f,1},amber{.98f,.65f,.08f,1},red{.98f,.105f,.12f,1};
    const bool critical=stress>.60f;
    const auto a=critical?amber:green,b=critical?red:amber;
    const float t=critical?(stress-.60f)/.40f:stress/.60f;
    return {rf::mix(a.r,b.r,t),rf::mix(a.g,b.g,t),rf::mix(a.b,b.b,t),1};
}

RacingLine::RacingLine(const Track& track,const CarSpec& car):length_(track.length()),closed_(track.closed()) {
    constexpr unsigned coarseStride=3;
    const auto count=std::size_t(std::ceil(length_/(2.85f*coarseStride)))*coarseStride;
    spacing_=length_/float(count);
    points_.resize(count);
    struct Section { V3 center, side; float left, right; };
    std::vector<Section> sections;
    sections.reserve(count);
    const auto& city=cityLayout();
    const float margin=car.width*.5f+.42f;
    const float width=std::max(0.f,track.halfWidth()-margin);
    for (std::size_t i=0;i<count;++i) {
        const auto sample=track.at(float(i)*spacing_);
        const V3 center=horizontal(sample.position);
        const auto usable=[&](float direction) {
            // The motor park has independent circuit paving, with no public
            // street islands. Its width already excludes kerbs and pit entries.
            if (northstarRace(track.venue())) return width;
            float reach=0.f;
            for (float offset=.50f;offset<width+.50f;offset+=.50f) {
                const float next=std::min(offset,width);
                const auto candidate=center+sample.side*(direction*next);
                if (city.roadClearance(candidate)>-margin || city.islandClearance(candidate)<margin+.30f) break;
                reach=next;
            }
            return reach;
        };
        sections.push_back({center,sample.side,-usable(-1.f),usable(1.f)});
        points_[i].position=center;
    }
    // Solve on wider intervals first to set up the entry and exit of each corner.
    // The finer pass smooths the line between those points and respects the paved width.
    const auto adjacent=[&](std::ptrdiff_t i) {
        const auto size=std::ptrdiff_t(count);
        return std::size_t(closed_?(i+size)%size:std::clamp(i,std::ptrdiff_t(0),size-1));
    };
    const auto relax=[&](std::size_t stride,unsigned sweeps) {
        for (unsigned sweep=0;sweep<sweeps;++sweep) {
            for (std::size_t step=0;step<count;step+=stride) {
                const std::size_t i=sweep%2==0?step:count-stride-step;
                const auto& section=sections[i];
                auto& point=points_[i];
                if (!closed_ && (i<2*stride || i+2*stride>=count)) continue;
                const auto n=std::ptrdiff_t(i),spacing=std::ptrdiff_t(stride);
                const V3 a=points_[adjacent(n-2*spacing)].position,b=points_[adjacent(n-spacing)].position;
                const V3 d=points_[adjacent(n+spacing)].position,e=points_[adjacent(n+2*spacing)].position;
                const auto cost=[&](float lateral) {
                    const V3 c=section.center+section.side*lateral;
                    return curvatureSquared(a,b,c)+curvatureSquared(b,c,d)+curvatureSquared(c,d,e)+.0000035f*lateral*lateral;
                };
                constexpr float delta=.34f;
                const float middle=cost(point.offset),left=cost(point.offset-delta),right=cost(point.offset+delta);
                const float curve=left+right-2.f*middle;
                const float adjustment=curve>1.e-9f?rf::clamp(.66f*delta*(left-right)/curve,-.90f,.90f):
                    (right<left?delta:-delta);
                const float candidate=rf::clamp(point.offset+adjustment,section.left,section.right);
                if (cost(candidate)<=middle) {
                    point.offset=candidate;
                    point.position=section.center+section.side*candidate;
                }
            }
        }
    };
    relax(coarseStride,58);
    for (std::size_t i=0;i<count;i+=coarseStride) {
        const float start=points_[i].offset,end=points_[adjacent(std::ptrdiff_t(i+coarseStride))].offset;
        for (unsigned offset=1;offset<coarseStride;++offset) {
            auto& point=points_[i+offset];
            const auto& section=sections[i+offset];
            point.offset=rf::clamp(rf::mix(start,end,float(offset)/float(coarseStride)),section.left,section.right);
            point.position=section.center+section.side*point.offset;
        }
    }
    relax(1,86);

    std::vector<V3> normals;
    normals.reserve(count);
    for (auto& point:points_) {
        const auto ground=track.ground(point.position.x,point.position.z,true);
        point.position.y=ground.height;
        point.surface=ground.material;
        normals.push_back(ground.normal);
    }
    for (std::size_t i=0;i<count;++i) {
        auto& point=points_[i];
        const auto& next=points_[adjacent(std::ptrdiff_t(i+1))];
        const V3 before=horizontal(points_[adjacent(std::ptrdiff_t(i)-2)].position);
        const V3 center=horizontal(point.position),after=horizontal(points_[adjacent(std::ptrdiff_t(i+2))].position);
        const V3 a=center-before,b=after-center;
        const float turn=a.z*b.x-a.x*b.z;
        point.curvature=std::sqrt(curvatureSquared(before,center,after));
        point.distance=std::max(.35f,rf::flatDistance(point.position,next.position));
        point.grade=rf::clamp((next.position.y-point.position.y)/point.distance,-.35f,.35f);
        point.bank=rf::clamp(rf::dot(normals[i],sections[i].side)*(turn>=0.f?1.f:-1.f),-.16f,.16f);
    }
}

void RacingLine::update(const Vehicle& car,const WeatherSurface& terrain) {
    float hot=0.f;
    for (const auto& tire:car.wheels) hot=std::max(hot,tire.brakeHeat);
    const auto& weather=terrain.weather();
    const auto& setup=car.setup;
    const Conditions current{bin(weather.wetness,32),bin(weather.rain,16),
        bin(*std::max_element(car.damage.tires.begin(),car.damage.tires.end()),24),
        bin(hot/setup.brakeHeatCapacity,16),bin(1.f-car.healthPower(),24),bin(car.damage.aero,16),
        setup.grip,setup.rainGrip,setup.brakeTorque,setup.dragArea,setup.finalDrive,car.damage.wingLost};
    if (conditions_==current) return;
    conditions_=current;

    const auto& spec=car.spec();
    const float mass=spec.mass+car.fuel*.745f, power=tunedPowerKw(spec,setup)*1000.f*car.healthPower();
    const float wheelRadius=rf::mix(spec.radius(false),spec.radius(true),spec.frontDrive);
    const float geared=spec.redline*(2.f*rf::pi/60.f)*wheelRadius/(spec.gears[spec.gearCount-1]*setup.finalDrive);
    const float powerLimited=std::cbrt(.84f*power/std::max(.16f,.61f*setup.dragArea));
    const float topSpeed=rf::clamp(std::min(geared,powerLimited),14.f,130.f);
    const float brakeForce=service_brakes::torqueGain*2.f*setup.brakeTorque/wheelRadius;
    const float brakeFade=1.f-.30f*smooth((float(current.heat)/16.f-.51f)/.49f);
    const float tireHealth=1.f-.44f*float(current.wear)/24.f;

    constexpr float aeroSpacing=16.f;
    std::array<float,10> aeroLoad{};
    for (unsigned i=0;i<aeroLoad.size();++i) {
        const float speed=float(i)*aeroSpacing;
        const auto aero=aerodynamicLoads(spec,setup,car.damage,{.speed=speed,.frontRideDelta=setup.rideOffset,
            .rearRideDelta=setup.rideOffset,.spoilerDeployment=rf::clamp((speed-24.f)/15.f)});
        aeroLoad[i]=rf::clamp(1.f+aero.downforce()/(mass*gravity),.82f,1.45f);
    }
    // Per-sample speeds are squared so braking and acceleration passes only need multiply-adds.
    for (auto& point:points_) {
        const auto surface=terrain.outdoorContact(point.surface);
        const float damp=rf::clamp(weather.wetness);
        const float rainGrip=rf::mix(1.f,setup.rainGrip,damp);
        const float drainage=1.f-.27f*rf::clamp(surface.waterDepth*245.f);
        const float grip=surface.grip*setup.grip*rainGrip*drainage*tireHealth;
        const float k=std::max(.0006f,point.curvature);
        const float cornerSpeed=std::min(topSpeed,std::sqrt(gravity*std::max(.22f,grip+point.bank)/k));
        const float aeroIndex=cornerSpeed/aeroSpacing;
        const auto lower=std::size_t(aeroIndex);
        const float load=rf::mix(aeroLoad[lower],aeroLoad[lower+1],aeroIndex-float(lower));
        const float lateral=gravity*std::max(.2f,grip*load+point.bank);
        point.limit=std::min(topSpeed*topSpeed,.97f*lateral/k);
        point.target=std::min(topSpeed*topSpeed*.982f,.80f*lateral/k);
        point.braking=std::max(2.1f,std::min(gravity*grip*.91f*service_brakes::peakBite,brakeForce/mass*brakeFade)+gravity*point.grade);
    }
    for (unsigned sweep=0;sweep<2;++sweep) {
        for (std::size_t i=points_.size();i>0;--i) {
            auto& point=points_[i-1];
            const auto& next=points_[closed_?i%points_.size():std::min(i,points_.size()-1)];
            point.limit=std::min(point.limit,next.limit+2.f*point.braking*point.distance);
            point.target=std::min(point.target,next.target+2.f*point.braking*point.distance*.81f);
        }
    }
    for (unsigned sweep=0;sweep<2;++sweep) {
        for (std::size_t i=0;i<points_.size();++i) {
            const auto& point=points_[i];
            auto& next=points_[closed_?(i+1)%points_.size():std::min(i+1,points_.size()-1)];
            const float speed=std::sqrt(point.target);
            const float traction=point.braking*.76f;
            const float drive=.83f*power/(mass*std::max(7.f,speed));
            const float resistance=(.61f*setup.dragArea*point.target)/mass+gravity*(.014f+point.grade);
            const float acceleration=std::max(.15f,std::min(traction,drive)-resistance);
            next.target=std::min(next.target,point.target+2.f*acceleration*point.distance);
        }
    }
}

RacingLinePoint RacingLine::at(float station) const {
    float wrapped=closed_?std::fmod(station,length_):std::clamp(station,0.f,length_);
    if (wrapped<0.f) wrapped+=length_;
    const float index=wrapped/spacing_;
    const auto i=std::min(std::size_t(index),points_.size()-1);
    const auto& a=points_[i];
    const auto& b=points_[closed_?(i+1)%points_.size():std::min(i+1,points_.size()-1)];
    const float blend=rf::clamp(index-float(i));
    return {rf::mix(a.position,b.position,blend),rf::mix(a.offset,b.offset,blend),
        std::sqrt(rf::mix(a.target,b.target,blend)),std::sqrt(rf::mix(a.limit,b.limit,blend)),
        rf::mix(a.braking,b.braking,blend)};
}
}

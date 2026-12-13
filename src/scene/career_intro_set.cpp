#include "career_intro_detail.hpp"

#include <frontier/platform.hpp>
#include <jsd/asset_package.hpp>
#include <jsd/assets.hpp>
#include <jsd/compiled_texture.hpp>
#include <stdexcept>

namespace relay::career_intro {
namespace {

using scene_detail::blend;
using scene_detail::smooth;

enum class Finish : unsigned {
    Matte, Plaster, Timber, TimberFloor, Tile, Porcelain, Chrome, Cloth, Bedding, Glass, Lamp, Road, Concrete, Grass,
    Siding, Roof, Bark, Leaf, Count
};
constexpr Color ivory{.78f,.73f,.62f,1}, trim{.87f,.88f,.81f,1}, oak{.48f,.29f,.16f,1};
constexpr Color cedar{.30f,.19f,.11f,1}, clay{.51f,.28f,.21f,1}, sage{.25f,.40f,.35f,1};
constexpr Color linen{.74f,.72f,.60f,1}, blue{.27f,.39f,.48f,1}, steel{.31f,.35f,.38f,1};
constexpr Color stone{.57f,.55f,.49f,1}, soil{.20f,.22f,.13f,1};

class Builder {
public:
    std::array<MeshBuilder,unsigned(Finish::Count)> batches;
    const Mesh block=gfx::makeBeveledBox(.065f,1), straight=gfx::makeBox(),
        sphere=gfx::makeSphere(10,6), cylinder=gfx::makeCylinder(16);

    MeshBuilder& at(Finish finish) { return batches[unsigned(finish)]; }
    void box(Finish f,V3 center,V3 size,Color color,float yaw=0.f,bool bevel=true) {
        at(f).box(bevel?block:straight,center,size,color,yaw);
    }
    void vane(Finish f,V3 a,V3 b,float width,float depth,Color color) { at(f).beam(block,a,b,width,depth,color); }
    void ball(Finish f,V3 center,V3 size,Color color) { at(f).box(sphere,center,size,color); }
    void round(Finish f,V3 center,V3 size,Color color) { at(f).box(cylinder,center,size,color); }

    void vessel(Finish finish,V3 center,float aspect,Color color,std::span<const UV> profile) {
        constexpr unsigned sides=56;
        const auto vertex=[&](unsigned i,unsigned j) {
            const auto prior=profile[i?i-1u:i];
            const auto next=profile[std::min<std::size_t>(i+1u,profile.size()-1u)];
            const float theta=2.f*rf::pi*float(j)/float(sides);
            const float x=std::cos(theta),z=std::sin(theta),dr=next.u-prior.u,dy=next.v-prior.v;
            const auto normal=rf::normalized(V3{x*dy,-dr,z*dy/aspect});
            return gfx::Vertex{center+V3{x*profile[i].u,profile[i].v,z*profile[i].u*aspect},normal,color,
                float(j)/float(sides),float(i)/float(profile.size()-1u)};
        };
        for (unsigned i=0;i+1u<profile.size();++i) for (unsigned j=0;j<sides;++j)
            at(finish).smoothQuad(vertex(i,j),vertex(i,j+1u),vertex(i+1u,j+1u),vertex(i+1u,j));
    }

    void tube(Finish finish,float radius,Color color,std::span<const V3> points) {
        constexpr unsigned sides=14;
        const auto direction=rf::normalized(points[1]-points[0]);
        auto plane=rf::cross(direction,points.back()-points.front());
        if (rf::length(plane)<.01f)
            plane=rf::cross(direction,std::abs(direction.y)>.9f?V3{0,0,1}:V3{0,1,0});
        plane=rf::normalized(plane);
        const auto vertex=[&](unsigned i,unsigned j) {
            const auto next=std::min<std::size_t>(i+1u,points.size()-1u);
            const auto axis=rf::normalized(points[next]-points[i?i-1u:i]);
            const auto right=rf::normalized(rf::cross(axis,plane));
            const auto up=rf::cross(right,axis);
            const float angle=2.f*rf::pi*float(j)/float(sides);
            const auto normal=right*std::cos(angle)+up*std::sin(angle);
            return gfx::Vertex{points[i]+normal*radius,normal,color,float(j)/float(sides),float(i)*.08f};
        };
        for (unsigned i=0;i+1u<points.size();++i) for (unsigned j=0;j<sides;++j)
            at(finish).smoothQuad(vertex(i,j),vertex(i+1u,j),vertex(i+1u,j+1u),vertex(i,j+1u));
    }

    void window(float x,float y,float z,float w,float h,bool curtains=false,float face=1.f) {
        const Color daylight{.58f,.72f,.80f,.17f};
        box(Finish::Glass,{x,y,z},{w,h,.006f},daylight,0,false);
        for (const float side:{-1.f,1.f}) {
            box(Finish::Timber,{x+side*w*.5f,y,z+face*.050f},{.089f,h+.16f,.12f},trim);
            box(Finish::Timber,{x,y+side*h*.5f,z+face*.050f},{w+.18f,.087f,.12f},trim);
        }
        box(Finish::Timber,{x,y,z+face*.09f},{.058f,h,.072f},trim);
        box(Finish::Timber,{x,y,z+face*.09f},{w,.056f,.073f},trim);
        box(Finish::Timber,{x,y-h*.5f-.048f,z+face*.14f},{w+.29f,.048f,.31f},trim);
        if (!curtains) return;
        vane(Finish::Chrome,{x-w*.72f,y+h*.54f,z+face*.17f},{x+w*.72f,y+h*.54f,z+face*.17f},.036f,.036f,steel);
        for (float side:{-1.f,1.f}) {
            const auto corner=[&](unsigned row,unsigned col) {
                const float v=float(row)/16.f,u=float(col)/42.f;
                const float pleat=std::sin(u*8.f*rf::pi);
                return gfx::Vertex{{x+side*(w*(.44f+.25f*u)+.014f*v*v*pleat),
                    y+(h+.31f)*(.49f-v)-.014f*v*std::cos(u*5.f*rf::pi),z+face*(.173f+.047f*pleat+.038f*v*v)},
                    rf::normalized(V3{-.67f*side*std::cos(u*8.f*rf::pi),0,face}),linen,u,v};
            };
            for (unsigned r=0;r<16u;++r) for (unsigned c=0;c<42u;++c) {
                auto a=corner(r,c),b=corner(r,c+1u),d=corner(r+1u,c),e=corner(r+1u,c+1u);
                if (face*side<0.f) at(Finish::Cloth).smoothQuad(a,b,e,d);
                else at(Finish::Cloth).smoothQuad(b,a,d,e);
            }
        }
    }

    template<std::size_t count>
    void windowWall(float left,float right,float wallHeight,float z,float y,float w,float h,
                    const std::array<float,count>& centers,Color paint) {
        const auto band=[&](float start,float end,float lower,float upper) {
            box(Finish::Plaster,{.5f*(start+end),.5f*(lower+upper),z},{end-start,upper-lower,.17f},paint,0.f,false);
        };
        band(left,right,0.f,y-h*.5f);
        band(left,right,y+h*.5f,wallHeight);
        for (const float x:centers) {
            band(left,x-w*.5f,y-h*.5f,y+h*.5f);
            left=x+w*.5f;
        }
        band(left,right,y-h*.5f,y+h*.5f);
    }

    void photo(V3 center,V3 size,Color background,Color foreground) {
        box(Finish::Timber,center,size,cedar);
        box(Finish::Matte,center+V3{0,0,size.z*.5f+.005f},{size.x*.87f,size.y*.86f,.012f},ivory);
        const auto p=center+V3{0,0,size.z*.5f+.014f};
        box(Finish::Matte,p+V3{0,.008f,0},{size.x*.74f,size.y*.73f,.009f},background);
        box(Finish::Matte,p+V3{0,-size.y*.12f,.006f},{size.x*.72f,size.y*.23f,.008f},foreground);
        vane(Finish::Matte,p+V3{-size.x*.15f,-size.y*.24f,.014f},p+V3{size.x*.18f,size.y*.08f,.014f},.011f,.010f,linen);
        box(Finish::Matte,p+V3{-size.x*.046f,.008f,.016f},{size.x*.19f,size.y*.076f,.012f},colored(blue,.55f));
    }
};

gfx::Material material(Finish finish) {
    gfx::Material m;
    m.roughness=.81f;
    switch(finish) {
    case Finish::Timber:
    case Finish::TimberFloor:
        m.surface=gfx::SurfaceKind::InteriorPanels;
        m.detail={26.f,.042f,.047f,.18f};
        m.roughness=.66f;
        break;
    case Finish::Tile:
        m.roughness=.55f;
        m.clearcoat=.16f;
        break;
    case Finish::Porcelain:
        m.roughness=.25f;
        m.clearcoat=.57f;
        m.clearcoatRoughness=.19f;
        break;
    case Finish::Chrome:
        m.roughness=.26f;
        m.metallic=.82f;
        break;
    case Finish::Cloth:
    case Finish::Bedding:
        m.surface=gfx::SurfaceKind::FabricWeave;
        m.sheen=.11f;
        m.detail={112.f,.044f,.031f,.21f};
        m.doubleSided=true;
        break;
    case Finish::Glass:
        m.roughness=.12f;
        m.alphaMode=gfx::AlphaMode::Blend;
        m.castShadow=m.castLocalShadow=false;
        m.clearcoat=.50f;
        m.glassIOR=1.48f;
        m.glassThickness=.004f;
        m.grazingOpacity=.19f;
        break;
    case Finish::Lamp:
        m.emissive={1.6f,1.18f,.80f,1};
        m.castShadow=m.castLocalShadow=false;
        break;
    case Finish::Road:
        m.wetness=.13f;
        m.clearcoat=.11f;
        [[fallthrough]];
    case Finish::Concrete:
        m.surface=gfx::SurfaceKind::Concrete;
        m.detail={49.f,.10f,.081f,.25f};
        m.roughness=.95f;
        break;
    case Finish::Leaf:
        m.alphaMode=gfx::AlphaMode::Mask;
        m.alphaCutoff=.48f;
        m.doubleSided=true;
        m.windStrength=.019f;
        m.diffuseWrap=.44f;
        m.subsurface=.33f;
        m.roughness=.94f;
        break;
    default:
        break;
    }
    return m;
}

std::array<gfx::Material,unsigned(Finish::Count)> materials(Assets& assets) {
    std::array<gfx::Material,unsigned(Finish::Count)> result;
    for (unsigned i=0;i<result.size();++i) result[i]=material(Finish(i));
    const auto root=rf::executableDirectory()/"assets"/"glassport"/"materials";
    const auto bind=[&](Finish finish,const char* file,float tile,float normal) {
        const auto chain=jsd::loadMaterialMipmaps(root/file,3u,256);
        auto& m=result[unsigned(finish)];
        m.albedoTexture=assets.texture(chain.edge,chain.edge,chain.maps[0].front());
        m.normalTexture=assets.texture(chain.edge,chain.edge,chain.maps[1].front(),false);
        m.ormTexture=assets.texture(chain.edge,chain.edge,chain.maps[2].front(),false);
        m.projection=gfx::TextureProjection::Triplanar;
        m.surface=gfx::SurfaceKind::Textured;
        m.textureScale=1.f/tile;
        m.normalScale=normal;
    };
    bind(Finish::Plaster,"painted-room.png",.97f,.38f);
    bind(Finish::Timber,"weathered-timber.png",.61f,.48f);
    bind(Finish::TimberFloor,"parquet.png",.87f,.49f);
    bind(Finish::Cloth,"curtain-linen.png",.42f,.51f);
    bind(Finish::Road,"rolled-asphalt.png",2.45f,.46f);
    bind(Finish::Concrete,"board-concrete.png",1.74f,.60f);
    bind(Finish::Grass,"cut-lawn.png",1.12f,.61f);
    bind(Finish::Siding,"painted-clapboard.png",1.34f,.49f);
    bind(Finish::Roof,"slate-roof.png",1.45f,.62f);
    bind(Finish::Bark,"oak-bark.png",.90f,.61f);
    const auto leaf=jsd::loadImage(root/"tree-sprays.png");
    result[unsigned(Finish::Leaf)].albedoTexture=assets.texture(leaf.width,leaf.height,leaf.rgba);
    return result;
}

void planks(Builder& b,float minX,float maxX,float minZ,float maxZ) {
    b.box(Finish::Timber,{.5f*(minX+maxX),-.072f,.5f*(minZ+maxZ)},
        {maxX-minX,.12f,maxZ-minZ},cedar,0.f,false);
    for (unsigned row=0;minX+float(row)*.155f<maxX;++row) {
        const float left=minX+float(row)*.155f,right=std::min(maxX,left+.152f);
        float start=minZ;
        for (unsigned board=0;start<maxZ;) {
            const unsigned seed=row*79u+board*113u;
            const float end=std::min(maxZ,start+.58f+.62f*random01(seed+491u));
            b.box(Finish::TimberFloor,{.5f*(left+right),-.023f,.5f*(start+end)},
                {right-left,.048f,end-start},colored(oak,.79f+.37f*random01(seed)),0.f,false);
            start=end+.003f;
            ++board;
        }
    }
}

void leafCard(Builder& b,V3 center,V3 sideways,V3 up,unsigned sprite,Color color) {
    constexpr float border=.007f;
    const float u=float(sprite%2u)*.5f,v=float(sprite/2u)*.5f;
    const auto normal=rf::normalized(rf::cross(sideways,up));
    const auto vertex=[&](float x,float y) {
        return gfx::Vertex{center+sideways*x+up*y,normal,color,u+.25f+x*(.5f-2.f*border),v+.25f-y*(.5f-2.f*border)};
    };
    b.at(Finish::Leaf).smoothQuad(vertex(-.5f,-.5f),vertex(.5f,-.5f),vertex(.5f,.5f),vertex(-.5f,.5f));
}

void oakTree(Builder& b,V3 base,float height,unsigned seed) {
    constexpr Color bark{.57f,.43f,.33f,1}, leaves{.76f,.89f,.63f,1};
    const float lean=(random01(seed)-.5f)*height*.27f;
    const V3 crown=base+V3{lean,height*.74f,-lean*.27f};
    const float girth=height*.049f;
    b.at(Finish::Bark).beam(b.cylinder,base,crown,girth,girth,bark);
    for (unsigned fork=0;fork<9u;++fork) {
        const float angle=float(fork)*2.399963f+random01(seed+fork)*.80f;
        const float width=height*(.18f+.13f*random01(seed+39u*fork));
        const V3 radial{std::cos(angle),0,std::sin(angle)};
        const auto start=rf::mix(base,crown,.62f+.31f*random01(seed+fork*811u));
        const auto tip=start+radial*width+V3{0,height*(.18f+.16f*random01(seed+fork*121u)),0};
        b.at(Finish::Bark).beam(b.cylinder,start,tip,girth*.38f,girth*.38f,bark);
        for (unsigned spray=0;spray<6u;++spray) {
            const float twist=angle+1.73f*float(spray);
            const float scale=height*(.21f+.16f*random01(seed+fork*21u+spray));
            const auto leafCenter=tip+V3{std::sin(twist)*.37f*scale,(.12f+.17f*std::cos(twist))*scale,
                std::cos(twist)*.36f*scale};
            leafCard(b,leafCenter,{scale*std::cos(twist),.11f*scale,scale*std::sin(twist)},
                {.26f*scale*std::sin(twist),scale,.20f*scale*std::cos(twist)},(fork+spray+seed)%4u,
                colored(leaves,.80f+.21f*random01(seed+fork*15u+spray)));
        }
    }
}

float grade(float x,float z) {
    const float rural=smooth(13.f,30.f,std::max(std::abs(x),std::abs(z)));
    const float swale=.87f*std::sin(.095f*x+.31f)+.57f*std::sin(.113f*z);
    const float ridge=5.2f*smooth(22.f,75.f,std::abs(z))*(.49f+.32f*std::sin(.041f*x));
    return -.027f+rural*(swale+ridge);
}

void pasture(Builder& b,float x0,float x1,float z0,float z1) {
    constexpr float step=2.25f;
    const auto vertex=[](float x,float z) {
        const float dx=grade(x+.20f,z)-grade(x-.20f,z),dz=grade(x,z+.20f)-grade(x,z-.20f);
        const float mottling=.87f+.09f*std::sin(.64f*x+.26f*z)+.045f*std::sin(1.7f*x-.72f*z);
        const Color color=colored({.68f,.75f,.49f,1},mottling);
        return gfx::Vertex{{x,grade(x,z),z},rf::normalized(V3{-dx,.4f,-dz}),color,x,z};
    };
    for (float x=x0;x<x1;x+=step) for (float z=z0;z<z1;z+=step)
        b.at(Finish::Grass).smoothQuad(vertex(x,z),vertex(x,z+step),vertex(x+step,z+step),vertex(x+step,z));
}

void windowLandscape(Builder& b,float side) {
    const float lo=side>0.f?4.95f:-35.f,hi=side>0.f?35.f:-4.90f;
    pasture(b,-28.f,28.f,lo,hi);
    for (unsigned i=0;i<13u;++i) {
        const float x=-22.f+3.9f*float(i),z=side*(11.f+10.f*random01(i*355u+12u));
        oakTree(b,{x,grade(x,z),z},3.9f+3.7f*random01(i*713u+143u),6719u+i*11u);
    }
}

Mesh blanketMesh() {
    MeshBuilder cloth;
    const auto point=[](float u,float v) {
        const float drape=smooth(.27f,.52f,std::abs(u));
        const float edge=smooth(.31f,.52f,std::abs(v));
        const float rib=std::sin(21.f*u+3.9f*v+1.4f*std::sin(v*5.2f));
        const float ripple=.054f*std::cos(15.f*v-9.f*u)*std::sin(6.f*u+3.6f*v);
        const float tuck=.034f*std::cos(47.f*u+33.f*v)*std::cos(40.f*v-16.f*u);
        const float loft=.17f*std::exp(-12.f*u*u-7.f*(v+.13f)*(v+.13f));
        return V3{u*(1.f-.048f*edge),.065f*rib+ripple+tuck+loft-.27f*drape-.14f*edge,
            v*(1.f-.036f*drape)+.019f*drape*rib};
    };
    const auto vertex=[&](unsigned row,unsigned column) {
        const float u=float(column)/43.f-.5f,v=float(row)/38.f-.5f;
        const auto normal=rf::normalized(rf::cross(point(u,v+.003f)-point(u,v-.003f),
            point(u+.003f,v)-point(u-.003f,v)));
        const float quilt=.92f+.08f*std::clamp(std::abs(std::sin(27.f*u-4.f*v)*std::sin(23.f*v+4.f*u))*3.f,0.f,1.f);
        return gfx::Vertex{point(u,v),normal,colored({.87f,.95f,.97f,1},quilt),u+.5f,v+.5f};
    };
    for (unsigned r=0;r<38u;++r) for (unsigned c=0;c<43u;++c)
        cloth.smoothQuad(vertex(r,c),vertex(r+1u,c),vertex(r+1u,c+1u),vertex(r,c+1u));
    return std::move(cloth.vertices);
}

Mesh pillowMesh() {
    MeshBuilder pillow;
    constexpr unsigned bands=21,segments=56;
    const auto point=[](float polar,float azimuth) {
        const float radius=std::sin(polar),cx=std::cos(azimuth),sz=std::sin(azimuth);
        const float side=std::cos(polar);
        const float ripples=.019f*radius*radius*std::sin(7.f*azimuth+.5f*polar)+.016f*std::sin(13.f*azimuth+2.f*polar);
        const float seam=.033f*std::exp(-55.f*side*side);
        const float x=std::copysign(std::pow(std::abs(cx),.62f),cx);
        const float z=std::copysign(std::pow(std::abs(sz),.61f),sz);
        const float headIndent=.075f*std::exp(-10.f*(x*radius+.21f)*(x*radius+.21f)-9.f*z*z*radius*radius);
        return V3{radius*x*(.48f+seam),side*(.43f-headIndent)+ripples*radius,radius*z*(.48f+seam)};
    };
    const auto vertex=[&](unsigned row,unsigned column) {
        const float u=float(column)/float(segments),v=float(row)/float(bands);
        const float a=2.f*rf::pi*u,t=rf::pi*v;
        auto normal=rf::cross(point(t+.004f,a)-point(t-.004f,a),point(t,a+.004f)-point(t,a-.004f));
        const auto p=point(t,a);
        if (rf::dot(normal,p)<0.f) normal=normal*-1.f;
        if (rf::length(normal)<=1e-7f) normal={0,row? -1.f:1.f,0};
        const float seam=.05f*std::exp(-480.f*(v-.5f)*(v-.5f));
        return gfx::Vertex{p,rf::normalized(normal),colored({.96f,.95f,.88f,1},1.f-seam),u,v};
    };
    for (unsigned i=0;i<bands;++i) for (unsigned j=0;j<segments;++j)
        pillow.smoothQuad(vertex(i,j),vertex(i+1u,j),vertex(i+1u,j+1u),vertex(i,j+1u));
    return std::move(pillow.vertices);
}

void hall(Builder& b) {
    constexpr Color paint{.58f,.60f,.53f,1};
    b.box(Finish::Plaster,{.82f,1.34f,.78f},{5.52f,2.70f,.12f},paint,0.f,false);
    b.box(Finish::Plaster,{-1.96f,1.34f,.28f},{.12f,2.70f,1.04f},paint,0.f,false);
    b.box(Finish::Timber,{.82f,.101f,.675f},{5.52f,.20f,.062f},trim);
    b.box(Finish::Timber,{.82f,2.582f,.703f},{5.52f,.093f,.055f},trim);
    b.box(Finish::Plaster,{.82f,2.743f,-.30f},{5.52f,.12f,2.33f},linen,0.f,false);
    b.box(Finish::Cloth,{.38f,.016f,-.40f},{3.26f,.029f,.69f},colored(sage,.70f));
    b.box(Finish::Cloth,{.38f,.033f,-.40f},{3.17f,.005f,.598f},colored(clay,.81f));
    for (float end:{-1.f,1.f}) for (unsigned thread=0;thread<27u;++thread) {
        const float z=-.716f+float(thread)*.024f;
        b.vane(Finish::Bedding,{.38f+end*1.62f,.032f,z},{.38f+end*(1.664f+.021f*random01(thread*263u)),.023f,z},
            .004f,.003f,linen);
    }
    for (float x:{-.42f,2.42f}) {
        b.box(Finish::Timber,{x,1.13f,.682f},{.88f,2.30f,.114f},trim);
        b.box(Finish::Timber,{x,1.072f,.608f},{.739f,2.126f,.064f},cedar);
        for (float y:{.68f,1.63f})
            b.box(Finish::Matte,{x,y,.568f},{.56f,.76f,.032f},colored(oak,.83f));
        b.round(Finish::Chrome,{x+.263f,1.04f,.556f},{.062f,.061f,.081f},steel);
    }
    b.photo({.98f,1.65f,.651f},{.63f,.41f,.045f},sage,soil);
    b.photo({1.53f,1.50f,.651f},{.32f,.33f,.045f},blue,sage);
    b.box(Finish::Timber,{1.14f,.846f,.678f},{1.26f,.053f,.056f},colored(cedar,1.04f));
    b.box(Finish::Lamp,{.95f,2.638f,-.02f},{.213f,.130f,.213f},linen);
}

void bedroom(Builder& b) {
    planks(b,-4.58f,3.55f,-4.6f,.87f);
    b.box(Finish::Plaster,{-4.37f,1.36f,-1.98f},{.17f,2.73f,5.45f},ivory);
    b.windowWall(-4.37f,3.655f,2.73f,-4.46f,1.66f,1.58f,1.15f,std::array{-2.78f},ivory);
    windowLandscape(b,-1.f);
    b.box(Finish::Plaster,{3.50f,1.35f,-1.92f},{.14f,2.71f,5.38f},ivory,0.f,false);
    b.box(Finish::Plaster,{-3.17f,1.35f,.78f},{2.43f,2.71f,.12f},ivory,0.f,false);
    b.box(Finish::Plaster,{-.38f,2.77f,-1.88f},{7.90f,.13f,5.44f},trim,0.f,false);
    b.box(Finish::Timber,{3.393f,.10f,-1.92f},{.07f,.20f,5.38f},trim);
    b.box(Finish::Timber,{-3.17f,.101f,.675f},{2.43f,.20f,.062f},trim);
    hall(b);
    b.box(Finish::Timber,{-2.1f,.112f,-4.32f},{4.35f,.21f,.057f},trim);
    b.box(Finish::Timber,{-4.27f,.112f,-2.19f},{.057f,.21f,4.35f},trim);
    b.window(-2.78f,1.66f,-4.34f,1.58f,1.15f,true);
    b.photo({-1.10f,1.85f,-4.33f},{.51f,.37f,.032f},blue,sage);
    b.photo({-.62f,1.53f,-4.33f},{.29f,.36f,.032f},sage,stone);
    b.box(Finish::Timber,{-3.03f,.26f,-2.68f},{1.37f,.26f,2.14f},cedar);
    for (float x:{-3.63f,-2.43f}) for (float z:{-3.68f,-1.69f})
        b.box(Finish::Timber,{x,.141f,z},{.13f,.280f,.13f},cedar);
    b.box(Finish::Timber,{-3.03f,.579f,-3.78f},{1.47f,.99f,.09f},cedar);
    for (float x=-3.70f;x<=-2.37f;x+=.108f)
        b.box(Finish::Timber,{x,.76f,-3.719f},{.080f,.57f,.045f},oak);
    b.box(Finish::Bedding,{-3.03f,.466f,-2.69f},{1.36f,.235f,2.09f},linen);
    const auto pillow=pillowMesh();
    for (float x:{-3.37f,-2.72f}) {
        b.at(Finish::Bedding).box(pillow,{x,.625f,-3.38f},{.615f,.178f,.565f},trim,x>-3.f?.055f:-.04f);
    }
    b.box(Finish::Cloth,{-2.38f,.017f,-1.99f},{1.73f,.033f,.96f},sage);
    for (float x=-3.17f;x<-1.60f;x+=.055f)
        b.box(Finish::Cloth,{x,.034f,-1.99f},{.014f,.004f,.91f},colored(sage,1.08f));
    b.box(Finish::Timber,{-1.97f,.31f,-3.50f},{.57f,.62f,.49f},oak);
    b.box(Finish::Timber,{-1.97f,.635f,-3.50f},{.63f,.055f,.53f},cedar);
    for (float y:{.20f,.416f}) {
        b.box(Finish::Timber,{-1.97f,y,-3.247f},{.50f,.19f,.033f},oak);
        b.box(Finish::Chrome,{-1.97f,y,-3.218f},{.13f,.021f,.037f},steel);
    }
    b.round(Finish::Chrome,{-2.11f,.690f,-3.53f},{.197f,.060f,.197f},steel);
    b.round(Finish::Chrome,{-2.11f,.844f,-3.53f},{.025f,.30f,.025f},steel);
    b.round(Finish::Lamp,{-2.11f,1.00f,-3.53f},{.244f,.243f,.244f},linen);
    b.box(Finish::Matte,{-1.82f,.690f,-3.46f},{.19f,.085f,.088f},colored(blue,.38f));
    b.box(Finish::Matte,{-1.82f,.695f,-3.411f},{.15f,.037f,.004f},sage);
    b.box(Finish::Matte,{-1.83f,.674f,-3.61f},{.16f,.021f,.19f},clay,.16f);
    b.box(Finish::Matte,{-1.86f,.689f,-3.67f},{.12f,.004f,.156f},{.80f,.76f,.64f,1},.14f);
    constexpr std::array tumbler{UV{.002f,0},UV{.039f,0},UV{.044f,.006f},UV{.048f,.025f},UV{.050f,.102f},
        UV{.048f,.107f},UV{.045f,.105f},UV{.044f,.026f},UV{.036f,.012f},UV{.001f,.012f}};
    b.vessel(Finish::Glass,{-1.76f,.664f,-3.27f},1.f,{.79f,.89f,.92f,.23f},tumbler);
    b.box(Finish::Timber,{-.62f,1.04f,-4.01f},{.89f,2.08f,.66f},oak);
    for (float x:{-.84f,-.41f}) {
        b.box(Finish::Timber,{x,1.09f,-3.669f},{.40f,1.89f,.051f},colored(cedar,1.12f));
        b.box(Finish::Chrome,{x+.08f,1.10f,-3.627f},{.034f,.19f,.036f},steel);
    }
}

void bathroom(Builder& b) {
    planks(b,-1.96f,4.47f,-1.08f,.84f);
    hall(b);
    b.box(Finish::Plaster,{-1.96f,1.34f,-2.87f},{.12f,2.70f,3.85f},ivory,0.f,false);
    b.box(Finish::Plaster,{4.38f,1.34f,-.19f},{.13f,2.70f,1.57f},ivory,0.f,false);
    b.box(Finish::Plaster,{3.98f,1.34f,.78f},{.81f,2.70f,.12f},ivory,0.f,false);
    b.box(Finish::Matte,{2.22f,-.032f,-2.74f},{4.40f,.11f,3.54f},stone);
    for (unsigned row=0;row<12u;++row) for (unsigned col=0;col<14u;++col) {
        const auto shade=colored(Color{.60f,.65f,.64f,1},.87f+.22f*random01(row*91u+col));
        b.box(Finish::Tile,{.14f+.323f*float(col),.006f,-4.48f+.290f*float(row)},
            {.316f,.031f,.286f},shade,0.f,false);
    }
    b.windowWall(-.05f,4.41f,2.67f,-4.61f,1.97f,.97f,.57f,std::array{3.43f},ivory);
    windowLandscape(b,-1.f);
    b.box(Finish::Plaster,{4.38f,1.34f,-2.74f},{.13f,2.67f,3.54f},ivory);
    b.box(Finish::Plaster,{.02f,1.34f,-2.73f},{.13f,2.67f,3.53f},ivory);
    b.box(Finish::Plaster,{2.19f,2.74f,-2.71f},{4.42f,.13f,3.83f},trim,0.f,false);
    for (unsigned row=0;row<8u;++row) for (unsigned col=0;col<15u;++col) {
        const float x=.14f+.300f*float(col)-.14f*float(row%2u);
        if (x>.06f && x<4.30f) b.box(Finish::Tile,{x,.14f+.145f*float(row),-4.522f},
            {.293f,.139f,.031f},colored(linen,.87f+.16f*random01(row*271u+col)),0.f,false);
    }
    b.window(3.43f,1.97f,-4.516f,.97f,.57f);
    const V3 vanity{1.30f,.433f,-3.90f};
    b.box(Finish::Timber,vanity,{1.27f,.82f,.68f},colored(sage,1.07f));
    b.box(Finish::Tile,{1.30f,.863f,-3.89f},{1.38f,.105f,.76f},trim);
    constexpr std::array basin{UV{.002f,0},UV{.196f,0},UV{.216f,.007f},UV{.267f,.025f},UV{.308f,.051f},
        UV{.322f,.071f},UV{.323f,.081f},UV{.317f,.087f},UV{.307f,.087f},UV{.299f,.079f},UV{.286f,.061f},
        UV{.260f,.044f},UV{.208f,.027f},UV{.133f,.019f},UV{.034f,.015f},UV{.002f,.015f}};
    b.vessel(Finish::Porcelain,{1.30f,.915f,-3.824f},.72f,{.88f,.91f,.86f,1},basin);
    b.round(Finish::Chrome,{1.30f,.935f,-3.782f},{.054f,.006f,.054f},steel);
    b.round(Finish::Matte,{1.30f,.939f,-3.782f},{.034f,.004f,.034f},{.086f,.084f,.078f,1});
    b.round(Finish::Chrome,{1.30f,.947f,-4.121f},{.097f,.066f,.097f},steel);
    b.tube(Finish::Chrome,.0185f,{.70f,.73f,.75f,1},std::array{V3{1.30f,.941f,-4.115f},
        V3{1.30f,1.102f,-4.114f},V3{1.30f,1.138f,-4.111f},V3{1.30f,1.154f,-4.102f},
        V3{1.30f,1.165f,-4.088f},V3{1.30f,1.171f,-4.063f},V3{1.30f,1.168f,-3.938f},
        V3{1.30f,1.165f,-3.809f},V3{1.30f,1.155f,-3.782f},V3{1.30f,1.138f,-3.768f},
        V3{1.30f,1.117f,-3.762f},V3{1.30f,1.090f,-3.760f}});
    b.round(Finish::Chrome,{1.30f,1.089f,-3.761f},{.045f,.017f,.046f},{.53f,.56f,.58f,1});
    b.round(Finish::Matte,{1.30f,1.079f,-3.761f},{.031f,.005f,.031f},{.14f,.155f,.17f,1});
    b.round(Finish::Chrome,{1.459f,.936f,-4.102f},{.096f,.041f,.097f},steel);
    b.round(Finish::Chrome,{1.459f,.963f,-4.102f},{.058f,.037f,.057f},{.57f,.60f,.62f,1});
    b.vane(Finish::Chrome,{1.458f,.982f,-4.108f},{1.515f,1.002f,-4.06f},.024f,.019f,steel);
    for (float x:{1.00f,1.61f}) {
        b.box(Finish::Timber,{x,.54f,-3.547f},{.53f,.52f,.053f},colored(sage,.92f));
        b.box(Finish::Chrome,{x+.08f,.63f,-3.51f},{.098f,.020f,.037f},steel);
    }
    b.box(Finish::Timber,{1.30f,1.68f,-4.45f},{1.05f,.91f,.079f},cedar);
    b.box(Finish::Chrome,{1.30f,1.68f,-4.40f},{.95f,.81f,.029f},{.77f,.81f,.79f,1});
    b.box(Finish::Lamp,{1.30f,2.205f,-4.44f},{.87f,.084f,.14f},trim);
    constexpr std::array bathroomCup{UV{.001f,0},UV{.054f,0},UV{.062f,.007f},UV{.069f,.116f},UV{.068f,.128f},
        UV{.064f,.130f},UV{.061f,.126f},UV{.056f,.016f},UV{.001f,.014f}};
    b.vessel(Finish::Porcelain,{.82f,.915f,-3.90f},1.f,sage,bathroomCup);
    b.vane(Finish::Matte,{.82f,1.00f,-3.90f},{.75f,1.142f,-3.94f},.016f,.016f,blue);
    b.vane(Finish::Matte,{.87f,1.00f,-3.90f},{.92f,1.15f,-3.88f},.016f,.016f,clay);
    b.box(Finish::Tile,{1.84f,.929f,-3.77f},{.19f,.034f,.133f},stone);
    b.box(Finish::Matte,{1.84f,.955f,-3.77f},{.128f,.042f,.083f},ivory,.13f);
    b.round(Finish::Matte,{1.87f,1.012f,-4.06f},{.102f,.188f,.105f},{.44f,.64f,.61f,1});
    b.round(Finish::Chrome,{1.87f,1.126f,-4.06f},{.040f,.052f,.041f},steel);
    b.vane(Finish::Matte,{1.87f,1.155f,-4.06f},{1.87f,1.155f,-4.011f},.023f,.019f,trim);
    b.vane(Finish::Chrome,{2.10f,1.30f,-4.16f},{2.82f,1.30f,-4.16f},.027f,.027f,steel);
    for(unsigned fold=0;fold<13u;++fold)
        b.box(Finish::Cloth,{2.47f+float(fold)*.044f-.28f,1.09f,-4.11f+.016f*float(fold%2u)},
            {.05f,.46f,.028f},colored(sage,.92f+.12f*float(fold%3u)));
    b.box(Finish::Tile,{3.70f,.63f,-3.45f},{.58f,.86f,.25f},trim);
    b.ball(Finish::Tile,{3.71f,.42f,-3.12f},{.58f,.51f,.65f},linen);
    b.ball(Finish::Tile,{3.71f,.69f,-3.12f},{.48f,.078f,.50f},trim);
    b.box(Finish::Cloth,{1.29f,.027f,-2.98f},{.85f,.029f,.69f},colored(blue,.86f));
}

void kitchen(Builder& b) {
    planks(b,-4.36f,4.35f,-.36f,4.68f);
    b.box(Finish::Plaster,{-4.28f,1.36f,2.26f},{.12f,2.73f,4.92f},ivory);
    b.box(Finish::Plaster,{4.29f,1.36f,2.26f},{.12f,2.73f,4.92f},ivory);
    b.windowWall(-4.305f,4.305f,2.73f,4.60f,1.82f,1.46f,1.12f,std::array{-.21f,2.42f},ivory);
    windowLandscape(b,1.f);
    b.box(Finish::Plaster,{-2.60f,1.36f,-.27f},{3.29f,2.73f,.12f},ivory,0.f,false);
    b.box(Finish::Plaster,{2.21f,1.36f,-.27f},{4.18f,2.73f,.12f},ivory,0.f,false);
    b.box(Finish::Timber,{-.46f,2.256f,-.24f},{1.11f,.26f,.148f},trim);
    b.box(Finish::Plaster,{.02f,2.75f,2.16f},{8.58f,.12f,5.04f},trim,0.f,false);
    b.box(Finish::Timber,{0,.114f,4.515f},{8.60f,.21f,.059f},trim);
    for (float x:{-.21f,2.42f}) {
        b.window(x,1.82f,4.51f,1.46f,1.12f,true,-1.f);
    }
    b.photo({-2.40f,1.82f,4.50f},{.50f,.37f,.039f},sage,soil);
    b.photo({-3.04f,1.67f,4.50f},{.44f,.31f,.042f},blue,clay);
    for (float z:{.33f,1.02f,1.71f,2.40f,3.09f}) {
        b.box(Finish::Timber,{3.94f,.431f,z},{.67f,.84f,.66f},sage);
        b.box(Finish::Timber,{3.583f,.431f,z},{.046f,.67f,.585f},colored(sage,.86f));
        b.box(Finish::Chrome,{3.551f,.649f,z},{.042f,.021f,.148f},steel);
        if (z<2.8f) {
            b.box(Finish::Timber,{4.00f,2.15f,z},{.54f,.64f,.65f},oak);
            b.box(Finish::Timber,{3.710f,2.15f,z},{.045f,.594f,.600f},colored(oak,1.06f));
            b.box(Finish::Timber,{3.685f,2.17f,z},{.023f,.450f,.459f},colored(cedar,1.15f));
            b.vane(Finish::Chrome,{3.655f,1.908f,z+.14f},{3.655f,1.908f,z-.14f},.014f,.016f,steel);
        }
    }
    b.box(Finish::Tile,{3.91f,.894f,1.71f},{.79f,.092f,3.55f},stone);
    b.box(Finish::Chrome,{3.92f,.949f,1.09f},{.54f,.034f,.69f},steel);
    b.box(Finish::Matte,{3.95f,.971f,1.09f},{.38f,.019f,.49f},colored(steel,.45f));
    b.vane(Finish::Chrome,{4.15f,.94f,1.09f},{4.15f,1.21f,1.09f},.028f,.03f,steel);
    b.vane(Finish::Chrome,{4.15f,1.21f,1.09f},{3.92f,1.20f,1.09f},.028f,.03f,steel);
    b.box(Finish::Matte,{3.95f,.952f,2.42f},{.63f,.043f,.60f},colored(steel,.36f));
    for (float z:{2.29f,2.55f}) for (float x:{3.79f,4.08f})
        b.round(Finish::Chrome,{x,.98f,z},{.19f,.025f,.19f},colored(steel,.53f));
    b.box(Finish::Tile,{3.77f,1.01f,3.90f},{.93f,2.01f,.94f},linen);
    b.box(Finish::Tile,{3.265f,1.29f,3.90f},{.11f,1.37f,.88f},trim);
    b.box(Finish::Chrome,{3.188f,1.24f,3.61f},{.061f,.46f,.035f},steel);
    b.box(Finish::Matte,{3.201f,1.65f,3.74f},{.010f,.21f,.14f},clay,.0f);
    b.round(Finish::Tile,{3.71f,1.08f,.29f},{.16f,.268f,.16f},clay);
    b.round(Finish::Timber,{3.71f,1.22f,.29f},{.174f,.027f,.174f},cedar);
    b.box(Finish::Timber,{3.94f,1.031f,3.084f},{.384f,.157f,.490f},colored(oak,.94f));
    b.box(Finish::Timber,{3.738f,1.067f,3.084f},{.030f,.080f,.447f},colored(cedar,1.09f));
    for (unsigned piece=0;piece<4u;++piece) {
        const float z=2.970f+.079f*float(piece);
        b.ball(Finish::Matte,{3.963f,1.137f,z},{.096f,.098f,.093f},colored(clay,.85f+.14f*float(piece)));
        b.vane(Finish::Timber,{3.965f,1.185f,z},{3.979f,1.205f,z+.008f},.008f,.009f,cedar);
    }

    constexpr float tableX=1.05f,tableZ=2.58f;
    b.box(Finish::Timber,{tableX,.743f,tableZ},{1.86f,.093f,.99f},oak);
    for (float x:{tableX-.789f,tableX+.789f}) for (float z:{tableZ-.393f,tableZ+.393f})
        b.box(Finish::Timber,{x,.357f,z},{.104f,.716f,.104f},cedar);
    for (float z:{tableZ-.412f,tableZ+.412f})
        b.box(Finish::Timber,{tableX,.654f,z},{1.62f,.128f,.073f},cedar);
    for (float z:{3.37f,1.70f}) {
        b.box(Finish::Timber,{tableX,.455f,z},{.53f,.076f,.54f},oak);
        b.box(Finish::Cloth,{tableX,.501f,z},{.479f,.045f,.482f},sage);
        for (float x:{tableX-.207f,tableX+.207f}) for (float leg:{-.20f,.20f})
            b.box(Finish::Timber,{x,.235f,z+leg},{.052f,.47f,.052f},cedar);
        const float rear=z+(z>tableZ?.264f:-.264f);
        b.box(Finish::Timber,{tableX,.829f,rear},{.479f,.227f,.066f},oak);
        for (float x:{tableX-.208f,tableX+.208f}) b.box(Finish::Timber,{x,.699f,rear},{.062f,.548f,.065f},cedar);
    }
    b.box(Finish::Cloth,{.86f,.793f,2.76f},{.68f,.007f,.40f},colored(sage,.70f),.03f);
    constexpr std::array plate{UV{.001f,0},UV{.097f,0},UV{.118f,.008f},UV{.160f,.014f},UV{.176f,.023f},
        UV{.177f,.027f},UV{.171f,.028f},UV{.148f,.021f},UV{.119f,.014f},UV{.001f,.013f}};
    constexpr std::array bowl{UV{.001f,0},UV{.055f,0},UV{.063f,.005f},UV{.083f,.013f},UV{.104f,.034f},
        UV{.121f,.058f},UV{.128f,.072f},UV{.126f,.077f},UV{.121f,.078f},UV{.117f,.073f},UV{.110f,.059f},
        UV{.097f,.034f},UV{.078f,.021f},UV{.054f,.015f},UV{.001f,.014f}};
    constexpr Color glaze{.78f,.85f,.81f,1};
    b.vessel(Finish::Porcelain,{.965f,.797f,2.76f},1.f,glaze,plate);
    b.vessel(Finish::Porcelain,{.965f,.809f,2.76f},1.f,{.84f,.87f,.80f,1},bowl);
    b.ball(Finish::Matte,{.965f,.856f,2.76f},{.209f,.029f,.209f},{.66f,.55f,.39f,1});
    for (unsigned crumb=0;crumb<48u;++crumb) {
        const float angle=float(crumb)*2.3999632f,r=.097f*std::sqrt(random01(crumb*171u));
        const float height=.872f-.014f*(r/.106f)*(r/.106f)+.005f*random01(crumb*489u+17u);
        const Color grain=crumb%11u?ivory:Color{.34f,.24f,.27f,1};
        b.ball(Finish::Matte,{.965f+r*std::cos(angle),height,2.76f+r*std::sin(angle)},
            {.017f,.007f,.010f},colored(grain,.67f+.23f*random01(crumb+7u)));
    }
    constexpr std::array mug{UV{.001f,0},UV{.045f,0},UV{.053f,.007f},UV{.059f,.018f},UV{.063f,.112f},
        UV{.061f,.117f},UV{.058f,.116f},UV{.056f,.109f},UV{.051f,.023f},UV{.043f,.009f},UV{.002f,.009f}};
    b.vessel(Finish::Porcelain,{.53f,.794f,2.54f},.98f,colored(clay,1.12f),mug);
    b.round(Finish::Tile,{.53f,.895f,2.54f},{.109f,.004f,.107f},{.094f,.052f,.030f,1});
    b.tube(Finish::Porcelain,.009f,clay,std::array{V3{.582f,.89f,2.54f},V3{.61f,.887f,2.54f},
        V3{.632f,.869f,2.54f},V3{.631f,.849f,2.54f},V3{.61f,.828f,2.54f},V3{.581f,.822f,2.54f}});
    b.ball(Finish::Chrome,{1.18f,.803f,2.61f},{.032f,.009f,.048f},{.68f,.71f,.72f,1});
    b.vane(Finish::Chrome,{1.18f,.803f,2.635f},{1.225f,.802f,2.801f},.012f,.005f,steel);
    b.box(Finish::Timber,notebook+V3{0,-.013f,0},{.365f,.016f,.432f},cedar);
    b.box(Finish::Matte,notebook+V3{0,.0001f,0},{.351f,.014f,.412f},linen);
    for (unsigned ring=0;ring<13u;++ring) {
        const float z=notebook.z-.18f+float(ring)*.028f;
        std::array<V3,11> wire;
        for (unsigned i=0;i<wire.size();++i) {
            const float a=1.98f*rf::pi*float(i)/float(wire.size()-1u);
            wire[i]={notebook.x-.168f+.015f*std::cos(a),notebook.y+.019f*std::sin(a),z+.006f*float(i)/float(wire.size())};
        }
        b.tube(Finish::Chrome,.0019f,{.51f,.54f,.55f,1},wire);
    }
    b.tube(Finish::Matte,.005f,colored(blue,.60f),std::array{V3{1.76f,.802f,2.334f},V3{1.927f,.802f,2.390f}});
    b.tube(Finish::Chrome,.0054f,steel,std::array{V3{1.748f,.802f,2.330f},V3{1.778f,.802f,2.341f}});
    b.round(Finish::Lamp,{1.03f,2.40f,2.53f},{.373f,.238f,.373f},ivory);
}

void roof(Builder& b,float x,float z,float width,float depth,float eave,float rise,Color paint) {
    b.at(Finish::Matte).triangle({x-width*.5f,eave,z+depth*.5f},{x,eave+rise,z+depth*.5f},
        {x+width*.5f,eave,z+depth*.5f},paint,{0,0,1});
    b.at(Finish::Matte).triangle({x+width*.5f,eave,z-depth*.5f},{x,eave+rise,z-depth*.5f},
        {x-width*.5f,eave,z-depth*.5f},paint,{0,0,-1});
    for (float side:{-1.f,1.f}) {
        const V3 ridge{x,eave+rise,z},edge{x+side*(width*.5f+.24f),eave-.07f,z};
        b.vane(Finish::Roof,ridge,edge,.161f,depth+.46f,{.44f,.44f,.43f,1});
        for (float end:{-1.f,1.f}) {
            const V3 offset{0,.055f,end*(depth*.5f+.225f)};
            b.vane(Finish::Timber,ridge+offset,edge+offset,.12f,.131f,trim);
        }
        b.vane(Finish::Chrome,edge+V3{0,-.067f,-depth*.51f},edge+V3{0,-.067f,depth*.51f},.107f,.118f,steel);
    }
}

void garage(Builder& b) {
    pasture(b,-100.f,103.f,-95.f,61.f);
    const auto roadPoint=[](float x,float offset) {
        const float z=11.50f+4.0f*smooth(0.f,53.f,std::abs(x))*std::sin(.041f*x)+offset;
        return V3{x,grade(x,z)+.023f,z};
    };
    for (float x=-99.f;x<102.f;x+=2.25f) {
        const auto strip=[&](Finish finish,float left,float right,Color color) {
            b.at(finish).quad(roadPoint(x,left),roadPoint(x,right),roadPoint(x+2.25f,right),roadPoint(x+2.25f,left),color,{0,1,0});
        };
        strip(Finish::Concrete,-3.04f,-2.49f,{.58f,.56f,.48f,1});
        strip(Finish::Road,-2.49f,2.49f,{.69f,.70f,.67f,1});
        strip(Finish::Concrete,2.49f,3.04f,{.58f,.56f,.48f,1});
    }
    b.box(Finish::Concrete,{0,-.053f,7.23f},{4.92f,.113f,5.48f},stone,0.f,false);
    b.box(Finish::Concrete,{0,-.023f,-.78f},{7.26f,.084f,11.93f},stone,0.f,false);
    constexpr Color garageWall{.65f,.625f,.552f,1}, siding{.43f,.51f,.56f,1};
    constexpr float front=5.f,back=-6.6f,ceiling=2.91f;
    for (float x:{-3.43f,3.43f})
        b.box(Finish::Concrete,{x,ceiling*.5f,(front+back)*.5f},{.24f,ceiling,front-back},garageWall);
    b.box(Finish::Concrete,{0,ceiling*.5f,back},{7.09f,ceiling,.23f},garageWall);
    for (float side:{-1.f,1.f}) {
        b.box(Finish::Concrete,{side*2.965f,1.45f,front},{1.25f,ceiling,.26f},garageWall);
        b.box(Finish::Timber,{side*2.335f,1.232f,front+.10f},{.080f,2.46f,.16f},trim);
    }
    b.box(Finish::Concrete,{0,2.695f,front},{7.08f,.426f,.29f},garageWall);
    b.box(Finish::Timber,{0,2.46f,front+.13f},{4.84f,.092f,.19f},trim);
    for (unsigned strip=0;strip<6u;++strip) {
        b.box(Finish::Chrome,{0,2.66f,front-.32f*float(strip)},{4.58f,.049f,.306f},steel);
        b.box(Finish::Timber,{0,2.834f,-3.90f+float(strip)*1.51f},{6.80f,.119f,.13f},cedar);
    }
    roof(b,0,-.8f,7.25f,11.85f,ceiling,1.08f,garageWall);
    for (float z:{-3.45f,1.24f})
        b.box(Finish::Lamp,{0,2.746f,z},{3.25f,.059f,.106f},linen);
    for (float x:{-3.28f,3.28f}) {
        b.box(Finish::Timber,{x,.139f,-.83f},{.058f,.17f,11.00f},cedar);
        b.box(Finish::Chrome,{x,2.28f,-.99f},{.036f,.037f,10.43f},steel);
    }
    b.box(Finish::Timber,{-2.22f,1.22f,-5.75f},{2.08f,.077f,.90f},oak);
    for (float x:{-3.09f,-1.33f}) b.box(Finish::Timber,{x,.60f,-5.74f},{.077f,1.19f,.72f},cedar);
    b.box(Finish::Matte,{-2.21f,1.81f,-6.14f},{2.01f,.91f,.050f},oak);
    for (unsigned row=0;row<12u;++row) for (unsigned col=0;col<22u;++col)
        b.box(Finish::Matte,{-3.12f+float(col)*.085f,1.41f+float(row)*.072f,-6.11f},
            {.013f,.013f,.010f},colored(cedar,.35f),0.f,false);
    for (float x:{-2.85f,-2.22f,-1.67f}) {
        b.vane(Finish::Chrome,{x,1.47f,-6.06f},{x+.09f,1.72f,-6.05f},.033f,.024f,steel);
        b.ball(Finish::Chrome,{x+.09f,1.73f,-6.05f},{.076f,.079f,.037f},steel);
    }
    for (unsigned shelf=0;shelf<3u;++shelf) {
        const float y=.43f+float(shelf)*.50f;
        b.box(Finish::Timber,{2.25f,y,-6.05f},{1.62f,.076f,.54f},oak);
        for (unsigned can=0;can<4u;++can) {
            const float x=1.74f+float(can)*.25f;
            b.round(Finish::Matte,{x,y+.131f,-6.02f},{.165f,.218f,.165f},can%2u?sage:colored(clay,.69f));
            b.round(Finish::Chrome,{x,y+.245f,-6.02f},{.071f,.034f,.071f},steel);
        }
    }
    b.box(Finish::Matte,{-2.76f,.40f,-5.18f},{.79f,.72f,.56f},colored(clay,.65f));
    for (float y:{.254f,.438f,.61f}) b.box(Finish::Chrome,{-2.76f,y,-4.889f},{.47f,.029f,.034f},steel);
    b.box(Finish::Concrete,{3.25f,1.029f,-.89f},{.107f,.71f,5.27f},{.39f,.48f,.44f,1});
    b.box(Finish::Timber,{3.21f,1.405f,-.89f},{.17f,.057f,5.29f},cedar);
    b.box(Finish::Timber,{2.83f,1.28f,-2.62f},{1.07f,.055f,.45f},oak);
    b.box(Finish::Matte,{2.78f,1.395f,-2.62f},{.47f,.178f,.312f},colored(sage,.71f));
    b.box(Finish::Chrome,{2.78f,1.484f,-2.60f},{.13f,.032f,.070f},steel);
    for (unsigned can=0;can<3u;++can) {
        const float x=2.52f+.18f*float(can);
        const V3 base{x,.022f,2.52f};
        b.round(Finish::Matte,base+V3{0,.146f,0},{.155f,.29f,.157f},can%2u?colored(clay,1.11f):sage);
        b.round(Finish::Chrome,base+V3{0,.299f,0},{.056f,.032f,.056f},steel);
    }
    std::array<V3,49> hose;
    for (unsigned i=0;i<hose.size();++i) {
        const float t=float(i)/float(hose.size()-1u),a=t*5.25f*rf::pi;
        hose[i]={2.76f+(.299f-.098f*t)*std::cos(a),.039f+.019f*t,1.50f+(.349f-.114f*t)*std::sin(a)};
    }
    b.tube(Finish::Matte,.0125f,{.31f,.29f,.141f,1},hose);
    for (unsigned i=0;i<8u;++i) {
        const float x=(random01(i*417u)-.5f)*2.9f,z=(random01(i*61u)-.5f)*7.0f;
        b.ball(Finish::Concrete,{x,.024f,z},{.24f+.42f*random01(i*83u),.003f,.12f+.27f*random01(i*61u+1u)},colored(steel,.61f));
    }

    const float homeX=8.20f,homeZ=.88f;
    b.box(Finish::Siding,{homeX,1.33f,homeZ},{7.93f,2.64f,9.20f},siding);
    for (float y=.18f;y<2.66f;y+=.151f) {
        const auto faded=colored(siding,.89f+.20f*random01(unsigned(y*1000.f)));
        b.box(Finish::Siding,{homeX,y,homeZ+4.622f},{8.0f,.133f,.067f},faded,0.f,false);
        b.box(Finish::Siding,{homeX-4.007f,y,homeZ},{.065f,.133f,9.25f},faded,0.f,false);
    }
    roof(b,homeX,homeZ,8.08f,9.29f,2.66f,1.68f,siding);
    b.box(Finish::Concrete,{homeX+2.06f,3.44f,homeZ-.84f},{.61f,2.51f,.58f},clay);
    b.box(Finish::Matte,{homeX+2.06f,4.73f,homeZ-.84f},{.72f,.148f,.69f},stone);
    for(float x:{homeX-2.38f,homeX+2.25f}) {
        b.box(Finish::Matte,{x,1.42f,homeZ+4.66f},{1.16f,1.09f,.033f},{.18f,.22f,.19f,1});
        b.window(x,1.42f,homeZ+4.706f,1.17f,1.09f);
    }
    b.box(Finish::Timber,{homeX,1.07f,homeZ+4.74f},{1.03f,2.18f,.16f},trim);
    b.box(Finish::Timber,{homeX,1.04f,homeZ+4.83f},{.86f,2.01f,.087f},sage);
    b.box(Finish::Chrome,{homeX+.31f,1.02f,homeZ+4.889f},{.14f,.032f,.037f},steel);
    b.box(Finish::Timber,{homeX,.28f,homeZ+5.25f},{3.06f,.36f,1.51f},cedar);
    b.box(Finish::Timber,{homeX,.11f,homeZ+6.01f},{1.19f,.24f,.51f},oak);
    b.box(Finish::Timber,{homeX,2.37f,homeZ+5.19f},{3.29f,.139f,1.67f},steel);
    for (float side:{-1.f,1.f})
        b.box(Finish::Timber,{homeX+side*1.35f,1.34f,homeZ+5.83f},{.103f,2.11f,.103f},trim);
    b.box(Finish::Lamp,{homeX-1.05f,1.68f,homeZ+4.79f},{.15f,.23f,.115f},ivory);
    for (unsigned i=0;i<4u;++i) {
        const float x=5.1f+1.7f*float(i),z=5.77f+.21f*std::sin(float(i));
        const auto color=colored(Color{.69f,.83f,.51f,1},.91f+.08f*random01(i*155u));
        b.box(Finish::Timber,{x,.052f,z},{.73f,.13f,.62f},cedar);
        for (unsigned spray=0;spray<9u;++spray) {
            const float a=2.399963f*float(spray)+float(i)*.78f;
            const V3 position{x+.29f*std::sin(a),.25f+.14f*random01(i*31u+spray),z+.22f*std::cos(a)};
            leafCard(b,position,{.49f*std::cos(a),.045f,.49f*std::sin(a)},
                {.105f*std::sin(a),.47f,.058f*std::cos(a)},(i+spray)%4u,color);
        }
    }
    for (unsigned i=0;i<43u;++i) {
        const float x=-82.f+float(i)*3.95f,z=-15.f-21.f*random01(i*50u+19u),h=4.1f+5.4f*random01(i*67u);
        oakTree(b,{x,grade(x,z),z},h,9193u+i*223u);
    }
    for (unsigned side=0;side<2u;++side) for (unsigned post=0;post<16u;++post) {
        const float x=(side?13.75f:-35.f)+2.f*float(post),z=7.85f+.11f*std::sin(x*.48f);
        const auto root=V3{x,grade(x,z),z};
        b.box(Finish::Timber,root+V3{0,.50f,0},{.145f,1.06f,.132f},oak);
        if (post<15u) for (float y:{.38f,.76f})
            b.vane(Finish::Timber,root+V3{0,y,-.021f},{x+2,grade(x+2,z)+y,z},.072f,.071f,cedar);
    }
    oakTree(b,{-7.0f,grade(-7.f,5.37f),5.37f},6.6f,7699u);
    oakTree(b,{15.1f,grade(15.1f,1.8f),1.8f},8.0f,5197u);
    for (unsigned i=0;i<360u;++i) {
        const float x=-36.f+72.f*random01(i*717u+463u);
        if (std::abs(x)<3.15f || (x>6.65f && x<11.15f)) continue;
        const float z=(i%2u?7.46f:14.40f)+(random01(i*119u+349u)-.5f)*.80f;
        const float h=.18f+.36f*random01(i*47u+119u);
        const V3 root{x,grade(x,z),z};
        for (unsigned stem=0;stem<3u;++stem) {
            const float lean=(float(stem)-1.f)*.21f;
            b.at(Finish::Grass).triangle(root+V3{-.025f,0,.03f},root+V3{.036f,0,-.025f},
                root+V3{lean,h*(1.f-.19f*std::abs(float(stem)-1.f)),.066f},colored({.77f,.81f,.54f,1},
                .76f+.24f*random01(i+stem*33u)),{0,.73f,1});
        }
        if (i%9u==0u) b.ball(Finish::Matte,root+V3{0,h,0},{.034f,.028f,.036f},{.93f,.74f,.38f,1});
    }
}

struct Glyph {
    int width{},height{},x{},y{};
    float advance{};
    std::span<const unsigned char> alpha;
};

gfx::TextureId notebookPage(Assets& assets) {
    constexpr int width=640,height=750;
    std::vector<unsigned char> paper(std::size_t(width)*height*4u);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        const auto p=(std::size_t(y)*width+x)*4u;
        const unsigned grain=unsigned(4.f*random01(unsigned(x+y*width)));
        const bool rule=y>46 && y%49<2;
        const bool gutter=x>=77 && x<81;
        paper[p]=static_cast<unsigned char>((rule?185u:gutter?201u:237u)-grain);
        paper[p+1u]=static_cast<unsigned char>((rule?193u:gutter?143u:226u)-grain);
        paper[p+2u]=static_cast<unsigned char>((rule?185u:gutter?129u:189u)-grain);
        paper[p+3u]=255u;
    }
    const auto bytes=jsd::readAssetFile(rf::executableDirectory()/"assets"/"type.rlf",2u*1024u*1024u);
    std::span<const unsigned char> input(bytes);
    if (input.size()<8 || std::string_view(reinterpret_cast<const char*>(input.data()),4)!="RLF1")
        throw std::runtime_error("Career introduction needs the game typeface");
    input=input.subspan(4);
    const auto value=[&] {
        if (input.size()<2) throw std::runtime_error("Career introduction typeface is incomplete");
        const unsigned result=unsigned(input[0])+256u*unsigned(input[1]);
        input=input.subspan(2);
        return result;
    };
    const auto size=value();
    (void)value();
    if (size<12u || size>128u) throw std::runtime_error("Career introduction typeface has an invalid size");
    std::array<Glyph,95> glyphs;
    for (auto& g:glyphs) {
        g.width=int(value());
        g.height=int(value());
        g.x=static_cast<int16_t>(value());
        g.y=static_cast<int16_t>(value());
        g.advance=float(value())/64.f;
        const auto length=std::size_t(g.width)*std::size_t(g.height);
        if (input.size()<length) throw std::runtime_error("Career introduction typeface glyph is incomplete");
        g.alpha=input.first(length);
        input=input.subspan(length);
    }
    const auto line=[&](std::string_view phrase,float top,float sizeInPixels,const std::array<unsigned,3>& ink) {
        const float scale=sizeInPixels/float(size);
        const auto glyph=[&](char c)->const Glyph& {return glyphs[unsigned(static_cast<unsigned char>(c))-32u];};
        float advance=0.f;
        for (char c:phrase) advance+=glyph(c).advance;
        float pen=.5f*(float(width)+64.f-advance*scale);
        unsigned gesture=3u;
        for (char c:phrase) {
            const auto& g=glyph(c);
            const float settle=2.8f*std::sin(float(gesture)*1.74f)+.005f*(pen-float(width)*.5f);
            const auto left=int(std::floor(pen+float(g.x)*scale)),y0=int(std::floor(top+float(g.y)*scale+settle));
            const int glyphHeight=int(float(g.height)*scale);
            for (int j=0;j<glyphHeight;++j) for (int i=0;i<int(float(g.width)*scale);++i) {
                const int x=left+i+int(.113f*float(glyphHeight-j)),y=y0+j;
                if (x<0 || x>=width || y<0 || y>=height) continue;
                const float coverage=float(g.alpha[std::size_t(int(float(j)/scale))*g.width+int(float(i)/scale)])/255.f;
                auto* pixel=paper.data()+(std::size_t(y)*width+x)*4u;
                for (unsigned ch=0;ch<3u;++ch)
                    pixel[ch]=static_cast<unsigned char>(rf::mix(float(pixel[ch]),float(ink[ch]),coverage));
            }
            pen+=g.advance*scale;
            ++gesture;
        }
    };
    constexpr std::string_view message="start a new life today!";
    line("06:34",129.f,27.f,{105,82,60});
    line(message.substr(0,11),270.f,69.f,{30,42,60});
    line(message.substr(12),365.f,72.f,{30,42,60});
    for (int x=176;x<508;++x) {
        const int y=491+int(4.f*std::sin(float(x)*.016f));
        for (int thickness=0;thickness<4;++thickness) {
            auto* p=paper.data()+(std::size_t(y+thickness)*width+x)*4u;
            p[0]=57;p[1]=69;p[2]=82;
        }
    }
    return assets.texture(width,height,paper);
}

} // namespace

Set::Set(Assets& assets) {
    const auto finish=materials(assets);
    for (unsigned roomIndex=0;roomIndex<unsigned(Room::Count);++roomIndex) {
        const auto room=Room(roomIndex);
        Builder b;
        switch(room) {
        case Room::Bedroom: bedroom(b); break;
        case Room::Bath: bathroom(b); break;
        case Room::Kitchen: kitchen(b); break;
        case Room::Garage: garage(b); break;
        default: break;
        }
        for (unsigned i=0;i<b.batches.size();++i) if (!b.batches[i].vertices.empty())
            parts_[roomIndex].push_back({assets.mesh(b.batches[i].vertices),finish[i]});
    }
    MeshBuilder page;
    const auto paper=[&](unsigned row,unsigned col) {
        const float u=float(col)/24.f,v=float(row)/24.f;
        const float curl=.0048f*smooth(.85f,1.f,u)*smooth(.60f,1.f,v);
        const float texture=.00185f*std::sin(12.f*u+3.1f*v);
        return gfx::Vertex{{notebook.x+.34f*(u-.5f),notebook.y+.0135f+curl+texture,notebook.z+.40f*(v-.5f)},
            {0,1,0},{},u,v};
    };
    for (unsigned r=0;r<24u;++r) for (unsigned c=0;c<24u;++c)
        page.smoothQuad(paper(r,c),paper(r+1u,c),paper(r+1u,c+1u),paper(r,c+1u));
    gfx::Material print;
    print.albedo={.71f,.71f,.71f,1};
    print.albedoTexture=notebookPage(assets);
    print.roughness=.92f;
    print.indirectSpecular=0.f;
    print.castLocalShadow=false;
    parts_[unsigned(Room::Kitchen)].push_back({assets.mesh(page.vertices),print});
    blanket_=assets.mesh(blanketMesh());
    tapDrop_=assets.mesh(gfx::makeSphere(8,5));
    const auto add=[&](Room room,V3 source,float lumens,float radius,Color color) {
        lights_[unsigned(room)].push_back(gfx::pointLightLumens(source,lumens,radius,color));
    };
    add(Room::Bedroom,{-2.73f,1.94f,-4.15f},82.f,6.2f,{1.f,.87f,.75f,1});
    lights_[unsigned(Room::Bedroom)].back().sourceSpan={.79f,0,0};
    lights_[unsigned(Room::Bedroom)].back().sourceCrossSpan={0,.42f,0};
    add(Room::Bedroom,{-2.11f,1.07f,-3.54f},8.f,2.4f,{1.f,.66f,.43f,1});
    add(Room::Bedroom,{.95f,2.53f,-.01f},35.f,4.6f,{1.f,.91f,.74f,1});
    add(Room::Bedroom,{-1.59f,1.75f,-2.26f},40.f,3.4f,{.88f,.94f,1.f,1});
    add(Room::Bedroom,{-1.01f,1.80f,-.85f},28.f,4.4f,{.85f,.92f,1.f,1});
    add(Room::Bath,{1.30f,2.16f,-4.22f},72.f,4.8f,{1.f,.90f,.77f,1});
    lights_[unsigned(Room::Bath)].back().sourceSpan={.41f,0,0};
    add(Room::Bath,{3.46f,1.97f,-4.21f},68.f,5.0f,{.77f,.88f,1.f,1});
    add(Room::Bath,{.95f,2.53f,-.01f},39.f,5.f,{1.f,.91f,.74f,1});
    add(Room::Bath,{2.14f,1.53f,-1.80f},36.f,4.4f,{.87f,.95f,1.f,1});
    add(Room::Kitchen,{1.25f,2.17f,3.99f},83.f,7.f,{1.f,.86f,.68f,1});
    lights_[unsigned(Room::Kitchen)].back().sourceSpan={1.16f,0,0};
    lights_[unsigned(Room::Kitchen)].back().sourceCrossSpan={0,.38f,0};
    add(Room::Kitchen,{1.03f,2.29f,2.53f},53.f,4.f,{1.f,.87f,.72f,1});
    add(Room::Kitchen,{2.14f,1.43f,2.21f},45.f,3.4f,{.98f,.95f,.86f,1});
    add(Room::Kitchen,{-.44f,1.88f,1.49f},33.f,4.8f,{.80f,.89f,1.f,1});
    add(Room::Garage,{0,2.65f,-2.7f},123.f,6.f,{1.f,.88f,.70f,1});
    lights_[unsigned(Room::Garage)].back().sourceSpan={1.42f,0,0};
    add(Room::Garage,{0,2.65f,1.24f},128.f,6.f,{.82f,.89f,1.f,1});
    lights_[unsigned(Room::Garage)].back().sourceSpan={1.42f,0,0};
    add(Room::Garage,{-3.6f,2.91f,5.48f},61.f,6.2f,{1.f,.88f,.78f,1});
    add(Room::Garage,{-2.35f,1.85f,3.78f},62.f,4.8f,{.80f,.88f,1.f,1});
    add(Room::Garage,{2.74f,2.19f,3.14f},82.f,5.9f,{.89f,.94f,1.f,1});
    lights_[unsigned(Room::Garage)].back().sourceCrossSpan={0,.47f,0};
}

void Set::draw(gfx::Renderer& renderer,Room room,float seconds) const {
    uint64_t id=11486000u+unsigned(room)*100u;
    for (const auto& model:parts_[unsigned(room)]) {
        gfx::Draw draw{model.mesh,{},model.material,++id};
        draw.staticTransform=true;
        renderer.submit(draw);
    }
    for (const auto& source:lights_[unsigned(room)]) renderer.light(source);
    if (room==Room::Bedroom) {
        const float slide=smooth(2.13f,4.52f,seconds);
        const auto cloth=material(Finish::Cloth);
        auto blanket=cloth;
        blanket.albedo={.32f,.45f,.48f,1};
        scene_detail::submit(renderer,blanket_,blanket,
            rf::compose({-3.01f-.23f*slide,.815f-.163f*slide,-2.50f+.49f*slide},{},
                {1.36f-.42f*slide,.44f+.09f*slide,1.62f-.34f*slide}),11486500u);
    }
    if (room==Room::Bath && seconds>arriveBath+.70f && seconds<leaveBath-.49f) {
        gfx::Material water{{.74f,.85f,.88f,.59f}};
        water.roughness=.16f;
        water.clearcoat=.79f;
        water.alphaMode=gfx::AlphaMode::Blend;
        water.castShadow=water.castLocalShadow=false;
        for (unsigned i=0;i<14u;++i) {
            const float t=std::fmod(seconds*2.75f+.071f*float(i),1.f);
            const float dribble=.006f*std::sin(float(i)*2.4f+seconds*4.3f);
            const V3 center{1.30f+dribble,1.080f-.142f*t*t,-3.762f+.025f*t};
            scene_detail::submit(renderer,tapDrop_,water,rf::compose(center,{}, {.007f,.013f+.009f*t,.007f}),11486550u+i,false);
        }
        std::array<gfx::ParticleSprite,10> splash;
        for (unsigned i=0;i<splash.size();++i) {
            const float t=std::fmod(3.9f*seconds+.132f*float(i),1.f),angle=float(i)*2.399963f;
            auto& drop=splash[i];
            drop.position={1.30f+.073f*t*std::cos(angle),.942f+.080f*t*(1.f-t),-3.739f+.073f*t*std::sin(angle)};
            drop.color={.72f,.85f,.94f,.42f*(1.f-t)};
            drop.size=.009f+.012f*t;
            drop.age=t;
            drop.style=gfx::ParticleStyle::WaterDrop;
        }
        renderer.particles(splash);
    }
    if (room==Room::Kitchen && seconds>arriveTable-.70f && seconds<garageCut) {
        std::array<gfx::ParticleSprite,6> steam;
        for (unsigned i=0;i<steam.size();++i) {
            const float t=std::fmod(.45f*seconds+.16f*float(i),1.f);
            auto& curl=steam[i];
            curl.position={.530f+.047f*t*std::sin(seconds*2.f+5.f*t),.909f+.19f*t,2.540f+.031f*t*t};
            curl.color={.88f,.92f,.93f,.086f*(1.f-t)*smooth(0.f,.13f,t)};
            curl.size=.024f+.084f*t;
            curl.stretch=.35f;
            curl.age=t;
            curl.style=gfx::ParticleStyle::Steam;
        }
        renderer.particles(steam);
    }
}

} // namespace relay::career_intro

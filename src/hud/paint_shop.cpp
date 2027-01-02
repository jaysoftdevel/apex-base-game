#include "hud_detail.hpp"
#include "body_catalog.hpp"

namespace relay {
using namespace hud_detail;

Choice Interface::paintShop(const MenuState& menu,const BodyProgress& progress,unsigned category,unsigned preview,
                            const UiInput& input,int& focus,unsigned level,const WorkshopAccess& access,
                            bool pack,unsigned lens,bool comparing,BodyMaterial material) {
    constexpr Color accent{.42f,.83f,.96f,1.f};
    const auto& spec=carSpec(menu.model);
    const auto offer=body_shop::quote(progress,category,preview,pack,material);
    if (!offer.valid) return {PaintBack};
    const auto& finish=offer.item;
    const auto installed=offer.installed;
    const auto part=body_shop::partAt(category,pack);
    const bool paint=category==body_shop::paint;
    const bool full=body_shop::complete(category,pack);
    const bool hood=pack && part==BodyPart::Hood;
    const bool materials=body_shop::materialAvailable(category,pack);
    const auto installedName=paint?paintFinishes[paintBase(installed)].name:
        full?body_shop::kitNames[installed]:pack?bodyKit(part,installed).name:originalBodyFinish(part,installed).name;
    const auto price=finish.price;
    const bool stocked=access.stocks(offer.stage);
    const bool unlocked=offer.released(access,level);
    const bool affordable=!menu.careerMode || menu.careerFunds>=price;
    const auto value=!offer.changed?"FITTED":!stocked?"HIGHER-GRADE SHOP":
        !unlocked?"LEVEL "+std::to_string(std::max(finish.level,access.enterLevel)):
        !affordable?"NEED "+dollars(price-menu.careerFunds):price?dollars(price):
        materials && installed==preview?"INCLUDED":(!paint && preview)?"OWNED":"FREE";
    header(access.name.empty()?"REFINISHING":access.name,"Body workshop");
    panel({43,117,338,539},ink,accent);
    const auto fit=[&](std::string_view text,float size,Face face=Regular) {
        return std::min(size,size*298.f/std::max(1.f,measure(text,size,face)));
    };
    label(spec.name,60,130,fit(spec.name,23.f,Display),white,Display);
    const auto current=careerCarRating(menu.model,menu.tune,progress.installed);
    const auto next=careerCarRating(menu.model,menu.tune,offer.proposed.installed);
    label("CLASS "+std::to_string(current.raceClass)+" / SCORE "+std::to_string(current.score)+
        (next.score==current.score?"":" > "+std::to_string(next.score)),61,161,12,accent,Mono);
    auto fitted="FITTED  "+std::string(installedName);
    if (paint) fitted+=" / "+std::string(paintModes[paintMode(installed)].name);
    if (materials && installed)
        fitted+=" / "+std::string(body_shop::materialName(body_shop::currentMaterial(progress.installed,category,pack)));
    label(fitted,61,187,fit(fitted,14.f),muted);
    const auto balance=menu.careerMode?"LEVEL "+std::to_string(level)+"  /  "+dollars(menu.careerFunds):
        pack?std::string("ALL GRADES AVAILABLE"):std::string("PAINT AND FINISHES");
    label(balance,61,210,fit(balance,12,Mono),accent,Mono);
    Choice shortcut;
    if (paint) {
        // The GLB factory colour can be a multicolour atlas. Mark that
        // swatch with an F instead of promising a guessed catalogue RGB.
        constexpr float spacing=300.f/paintColorCount;
        for (unsigned i=0;i<paintColorCount;++i) {
            const float x=63.f+spacing*i;
            const bool hovered=pointsAt(input,x,239.f,spacing-2.f,34.f);
            renderer_.rect(x,239,spacing-2.f,34,hovered?accent:i==paintBase(preview)?white:rule);
            if (hovered && input.click) {
                focus=1;
                shortcut={PaintSelect,int(i)-int(paintBase(preview))};
            }
            renderer_.rect(x+2,241,spacing-6.f,30,paintColor(selectPaint(i,0u),slate,spec.defaultPaint));
            if (i==factorySwatch) label("F",x+spacing*.5f-5.f,248,13,white,Mono);
        }
    } else {
        const auto description=finish.description;
        constexpr float detailSize=13.f;
        auto split=description.size();
        while (split>0 && measure(description.substr(0,split),detailSize,Regular)>298.f) {
            const auto previous=description.rfind(' ',split-1u);
            if (previous==description.npos) break;
            split=previous;
        }
        label(description.substr(0,split),61,236,detailSize,muted);
        if (split<description.size()) {
            const auto second=description.substr(split+1u);
            label(second,61,255,fit(second,detailSize),muted);
        }
    }
    const auto state=!offer.changed?"FITTED":comparing?"CURRENT SETUP":"PREVIEW";
    renderer_.roundedRect(401,117,158,31,5.f,ink);
    label(state,415,124,13,comparing?white:lime,Mono);
    if (full) {
        // Direct inspection keeps the full six-piece candidate on the car.
        constexpr std::array<std::string_view,6> titles{"FRONT","REAR","SKIRTS","WING","HOOD","ARCHES"};
        for (unsigned i=0;i<bodyAeroParts.size();++i) {
            const auto item=bodyAeroParts[i];
            const unsigned shot=unsigned(bodyPartShot(item));
            const bool selected=lens==shot || (item==BodyPart::Flares && lens==unsigned(BodyShot::RearArch));
            const float x=401.f+float(i)*140.f;
            const bool hover=pointsAt(input,x,606,134,50);
            const auto& look=comparing?progress.installed:offer.proposed.installed;
            const auto option=look[item];
            renderer_.roundedRect(x,606,134,50,5.f,hover?slate:ink);
            if (selected) renderer_.rect(x+5,606,124,2,lime);
            label(titles[i],x+11,613,12,selected?lime:hover?white:muted,Mono);
            if (look.carbon(item)) label("CARBON",x+81,614,10,accent,Mono);
            const auto descriptor=bodyKit(item,option).name;
            label(descriptor,x+11,629,std::min(14.f,14.f*112.f/std::max(1.f,measure(descriptor,14.f,Regular))),white);
            if (hover && input.click) {
                const auto nextShot=lens==shot && item==BodyPart::Flares?unsigned(BodyShot::RearArch):shot;
                shortcut={PaintInspect,int(nextShot)-int(lens)};
                focus=3;
            }
        }
    }
    std::array<Button,8> rows{};
    std::array<PaintRow,8> actions{};
    unsigned count=0;
    auto add=[&](PaintRow action,Button button) {
        actions[count]=action;
        rows[count++]=std::move(button);
    };
    add(PaintCategory,{"Part",std::string(body_shop::name(category,pack)),true});
    add(PaintSelect,{paint?"Color":"Design",std::string(hood?body_shop::kitNames[bodyTierFor(part,preview)]:finish.name),true});
    if (paint) add(PaintCoating,{"Finish",std::string(paintModes[paintMode(preview)].name),true});
    if (hood) add(PaintCoating,{"Intake",preview>3u?"Open":preview?"Closed":"Factory",true,preview>0u});
    if (materials) {
        const auto shown=body_shop::currentMaterial(offer.proposed.installed,category,pack);
        add(PaintMaterial,{"Finish",preview?std::string(body_shop::materialName(shown)):"Factory",true,preview>0u});
    }
    add(PaintInspect,{"Camera",std::string(bodyShotNames.at(lens)),true});
    add(PaintCompare,{"Compare",comparing?"Fitted":"Preview",true,offer.changed});
    add(PaintApply,{paint?"Apply":full?"Fit kit":"Fit part",value,false,
        !comparing && offer.changed && unlocked && affordable});
    add(PaintBack,{"Back",""});
    const bool compact=count>7;
    auto choice=buttons(std::span(rows).first(count),{58,286,308,compact?33.f:36.f},compact?37.f:42.f,input,focus);
    if (choice.row>=0) choice.row=actions[unsigned(choice.row)];
    if (menu.careerMode) {
        const auto shop=upper(access.grade)+" SHOP  /  "+upper(upgradeTiers[unsigned(access.highest)])+" KITS";
        label(shop,61,586,fit(shop,11,Mono),muted,Mono);
    }
    if (!menu.status.empty()) label(menu.status,61,611,fit(menu.status,14),accent);
    footer("LEFT / RIGHT  PREVIEW    SCROLL  ZOOM    RIGHT DRAG  PAN    MIDDLE DRAG  ORBIT    ESC  BACK");
    return shortcut.row>=0?shortcut:choice;
}
}

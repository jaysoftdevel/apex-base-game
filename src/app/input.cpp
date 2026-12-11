#include "input.hpp"

#include <algorithm>
#include <cmath>

namespace relay::app {

namespace {
bool radioSymbol(int symbol,bool mapOpen,Input& input) {
    switch (symbol) {
    case '+':
        if (mapOpen) ++input.ui.mapZoom;
        else input.radioNext=true;
        return true;
    case '-':
        if (mapOpen) --input.ui.mapZoom;
        else input.radioMute=!input.radioMute;
        return true;
    case '#':
        if (!mapOpen) input.radioStation=true;
        return true;
    default: return false;
    }
}
}

Controls::Controls(rf::Platform& platform) : platform_(platform) {
    if (SDL_InitSubSystem(vl::sdl::gameController)==0) openPad();
    if (platform_.window && !SDL_IsTextInputActive()) {
        SDL_StartTextInput();
        startedTextInput_=true;
    }
}

Controls::~Controls() {
    stopOrbit();
    if (startedTextInput_) SDL_StopTextInput();
    if (pad_) SDL_GameControllerClose(pad_);
}

void Controls::openPad() {
    if (pad_) return;
    for (int i=0;i<SDL_NumJoysticks() && !pad_;++i)
        if (SDL_IsGameController(i)) pad_=SDL_GameControllerOpen(i);
}
Input Controls::poll(bool allowOrbit,bool driving,bool mapOpen) {
    Input input;
    const bool preview=allowOrbit && !driving && !mapOpen;
    if (!allowOrbit || mapOpen || (dragButton_==sdl::rightMouse && !preview)) stopOrbit();
    if (!mapOpen) mapHeld_=false;
    if (!driving || mapOpen) hornHeld_=false;
    int width=0,height=0;
    SDL_GetWindowSize(platform_.window,&width,&height);
    const float sx=1280.f/float(std::max(1,width)),sy=720.f/float(std::max(1,height));
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (event.type==vl::sdl::quit) input.quit=true;
        if (event.type==vl::sdl::window) {
            if (event.window.event==sdl::windowClose) input.quit=true;
            if (event.window.event==vl::sdl::focusLost) {
                input.lostFocus=true;
                stopOrbit();
                mapHeld_=false;
                lookBackHeld_=false;
                hornHeld_=false;
                textKey_=0;
            }
            if (event.window.event==sdl::displayChanged) input.displayChanged=true;
        }
        if (event.type==vl::sdl::keyDown || event.type==vl::sdl::keyUp) {
            const int key=event.key.keysym.scancode;
            if (event.type==vl::sdl::keyDown || key==textKey_) textKey_=0;
            if (key==vl::sdl::key::c)
                lookBackHeld_=event.type==vl::sdl::keyDown && !input.lostFocus;
            if (key==sdl::keyF && event.type==vl::sdl::keyUp) hornHeld_=false;
        }
        if (event.type==vl::sdl::textInput && textKey_) {
            if (event.text.text[1]=='\0') radioSymbol(event.text.text[0],mapOpen,input);
            textKey_=0;
        }
        if (event.type==vl::sdl::keyDown && event.key.repeat && !driving && !mapOpen) {
            if (event.key.keysym.scancode==vl::sdl::key::left) input.ui.adjust=-1;
            if (event.key.keysym.scancode==vl::sdl::key::right) input.ui.adjust=1;
        }
        if (event.type==vl::sdl::keyDown && !event.key.repeat && !input.lostFocus) {
            const auto key=event.key.keysym;
            const bool shifted=(key.mod&sdl::shiftMod)!=0;
            const bool command=(key.mod&sdl::commandMod)!=0;
            const bool altGr=(key.mod&sdl::modeMod) ||
                ((key.mod&sdl::rightAltMod) && !(key.mod&sdl::leftAltOrGuiMod));
            if (!(key.mod&(sdl::shiftMod|sdl::commandMod|sdl::modeMod))) {
                const int symbol=key.scancode==sdl::keypadPlus?'+':key.scancode==sdl::keypadMinus?'-':key.sym;
                if (radioSymbol(symbol,mapOpen,input)) continue;
            }
            // SDL's text event resolves shifted and AltGr keys using the active keyboard layout.
            if ((!command || altGr) && key.sym>=32 && key.sym<0x110000) textKey_=key.scancode;
            switch (key.scancode) {
            case vl::sdl::key::up: input.ui.navigate=-1; break;
            case vl::sdl::key::down: input.ui.navigate=1; break;
            case vl::sdl::key::left: input.ui.adjust=-1; break;
            case vl::sdl::key::right: input.ui.adjust=1; break;
            case vl::sdl::key::enter: case sdl::keypadEnter: input.ui.accept=true; break;
            case vl::sdl::key::esc: input.ui.back=true; break;
            case vl::sdl::key::v: input.camera=true; break;
            case sdl::keyZ:
            case sdl::keyX:
            case sdl::keyH:
                if (driving && !mapOpen && !input.lostFocus)
                    input.indicator=key.scancode==sdl::keyZ?2u:key.scancode==sdl::keyX?1u:3u;
                break;
            case sdl::keyL: input.lights=!input.lights; break;
            case sdl::keyM: input.map=true; break;
            case sdl::keyDelete: input.ui.clearWaypoint=true; break;
            case sdl::keyF:
                if (mapOpen) input.ui.fastTravel=true;
                else hornHeld_=input.horn=driving && !input.lostFocus;
                break;
            case sdl::keyEquals:
                if (mapOpen && !shifted && !command && key.sym=='=') {
                    ++input.ui.mapZoom;
                    textKey_=0;
                }
                break;
            case sdl::keyHome: input.ui.centerMap=mapOpen; break;
            case sdl::keyT:
                if (!command && shifted) input.transmission=true;
                else if (!command && !mapOpen) input.radioToggle=!input.radioToggle;
                break;
            case sdl::keyF3: input.fps=true; break;
            case vl::sdl::key::f12: input.screenshot=driving && !mapOpen; break;
            case vl::sdl::key::r: input.recover=true; break;
            case vl::sdl::key::tab: input.ui.tab=shifted?-1:1; break;
            case vl::sdl::key::q: input.shift=-1; break;
            case vl::sdl::key::e: input.shift=1; break;
            default: break;
            }
        }
        if (event.type==vl::sdl::mouseDown && !input.lostFocus) {
            const U8 button=event.button.button;
            if (!dragButton_ && ((allowOrbit && !mapOpen && button==vl::sdl::buttonMiddle) ||
                                (preview && button==sdl::rightMouse))) {
                dragButton_=button;
                input.orbit.dragging|=button==vl::sdl::buttonMiddle;
                input.orbit.panning|=button==sdl::rightMouse;
                relativeMouse_=SDL_SetRelativeMouseMode(1)==0;
            } else if (mapOpen && button==vl::sdl::buttonMiddle) {
                mapHeld_=MapView::contains(float(event.button.x)*sx,float(event.button.y)*sy,12.f);
            } else if (mapOpen && button==sdl::rightMouse) input.ui.clearWaypoint=true;
        }
        if (event.type==vl::sdl::mouseUp) {
            if (event.button.button==dragButton_) stopOrbit();
            if (event.button.button==vl::sdl::buttonMiddle) mapHeld_=false;
        }
        if (event.type==vl::sdl::mouseMotion) {
            if (dragButton_==vl::sdl::buttonMiddle) {
                input.orbit.dragging=true;
                input.orbit.horizontal+=float(event.motion.xrel);
                input.orbit.vertical+=float(event.motion.yrel);
            } else if (dragButton_==sdl::rightMouse) {
                input.orbit.panning=true;
                input.orbit.panX+=float(event.motion.xrel)*sy;
                input.orbit.panY+=float(event.motion.yrel)*sy;
            } else if (mapHeld_) {
                input.ui.mapPanX+=float(event.motion.xrel)*sx;
                input.ui.mapPanY+=float(event.motion.yrel)*sy;
            } else input.ui.moved=true;
        }
        if (event.type==vl::sdl::mouseWheel && (mapOpen || preview) && !input.lostFocus) {
            const int steps=(event.wheel.direction==1u?-1:1)*std::clamp(event.wheel.y,-6,6);
            if (mapOpen) {
                input.ui.mapZoom+=steps;
                input.ui.zoomAtCursor=true;
            } else input.orbit.zoom+=float(steps);
        }
        if (event.type==vl::sdl::mouseDown && event.button.button==vl::sdl::buttonLeft && !dragButton_ && !input.lostFocus) {
            input.ui.click=true;
            input.ui.x=float(event.button.x)*sx;
            input.ui.y=float(event.button.y)*sy;
        }
        if (event.type==vl::sdl::controllerAdded) openPad();
        if (event.type==vl::sdl::controllerRemoved && pad_ && !SDL_GameControllerGetAttached(pad_)) {
            SDL_GameControllerClose(pad_);
            pad_=nullptr;
            openPad();
        }
        if (event.type==vl::sdl::controllerButton) {
            switch (event.cbutton.button) {
            case vl::sdl::pad::up: input.ui.navigate=-1; break;
            case vl::sdl::pad::down:
                if (driving) input.map=true;
                else input.ui.navigate=1;
                break;
            case vl::sdl::pad::left: input.ui.adjust=-1; break;
            case vl::sdl::pad::right: input.ui.adjust=1; break;
            case vl::sdl::pad::a: input.ui.accept=true; break;
            case sdl::controllerX: input.ui.fastTravel=mapOpen; break;
            case vl::sdl::pad::b: case vl::sdl::pad::start: input.ui.back=true; break;
            case sdl::controllerBack: input.recover=true; break;
            case vl::sdl::pad::y: input.transmission=true; break;
            case sdl::rightStick: if (mapOpen) input.ui.centerMap=true; else input.camera=true; break;
            case vl::sdl::pad::leftShoulder: if (mapOpen) --input.ui.mapZoom; else input.shift=input.ui.tab=-1; break;
            case vl::sdl::pad::rightShoulder: if (mapOpen) ++input.ui.mapZoom; else input.shift=input.ui.tab=1; break;
            default: break;
            }
        }
    }
    input.orbit.dragging|=dragButton_==vl::sdl::buttonMiddle;
    input.orbit.panning|=dragButton_==sdl::rightMouse;
    if (input.lostFocus) input.orbit={};
    input.frontView=driving && !mapOpen && !input.lostFocus && lookBackHeld_;
    input.horn=driving && !mapOpen && !input.lostFocus && (input.horn || hornHeld_);
    if (!input.ui.click) {
        int x=0,y=0;
        SDL_GetMouseState(&x,&y);
        input.ui.x=float(x)*sx;
        input.ui.y=float(y)*sy;
    }
    const auto* keys=SDL_GetKeyboardState(nullptr);
    input.gas=keys[vl::sdl::key::w] || keys[vl::sdl::key::up]?1.f:0.f;
    input.brake=keys[vl::sdl::key::s] || keys[vl::sdl::key::down]?1.f:0.f;
    input.steer=float(bool(keys[vl::sdl::key::a] || keys[vl::sdl::key::left]))-float(bool(keys[vl::sdl::key::d] || keys[vl::sdl::key::right]));
    input.digitalSteering=input.steer!=0.f;
    input.hand=keys[vl::sdl::key::space]?1.f:0.f;
    input.overdrive=keys[vl::sdl::key::shiftLeft] || keys[vl::sdl::key::shiftRight]?1.f:0.f;
    if (pad_) {
        const auto trigger=[this](int axis){return rf::clamp(float(SDL_GameControllerGetAxis(pad_,axis))/32767.f);};
        input.gas=std::max(input.gas,trigger(vl::sdl::pad::rightTrigger));
        input.brake=std::max(input.brake,trigger(vl::sdl::pad::leftTrigger));
        const float stick=steeringFromStick(-float(SDL_GameControllerGetAxis(pad_,vl::sdl::pad::leftX))/32767.f);
        if (stick!=0.f && !input.digitalSteering) {
            input.steer=stick;
        }
        if (SDL_GameControllerGetButton(pad_,vl::sdl::pad::x)) input.hand=1.f;
        if (SDL_GameControllerGetButton(pad_,vl::sdl::pad::stick)) input.overdrive=1.f;
    }
    return input;
}

} // namespace relay::app

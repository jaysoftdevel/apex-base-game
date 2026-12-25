#include "input.hpp"

#include <algorithm>
#include <cmath>

extern "C" U32 SDL_GetWindowID(SDL_Window*);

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
    closePad();
}

void Controls::openPad() {
    if (pad_) return;
    for (int i=0;i<SDL_NumJoysticks();++i) {
        if (!SDL_IsGameController(i)) continue;
        pad_=SDL_GameControllerOpen(i);
        if (!pad_) continue;
        padInstance_=SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad_));
        if (padInstance_>=0) return;
        closePad();
    }
}

void Controls::closePad() {
    if (pad_) SDL_GameControllerClose(pad_);
    pad_=nullptr;
    padInstance_=-1;
    padNavigate_=padAdjust_=0;
    padViewHeld_=padViewUsed_=false;
}

void Controls::padButtons(U8 button,bool pressed,bool driving,bool mapOpen,Input& input) {
    using namespace vl::sdl::pad;
    if (button==sdl::controllerBack) {
        if (pressed) {
            padViewHeld_=true;
            padViewUsed_=false;
        } else {
            if (padViewHeld_ && !padViewUsed_) {
                if (mapOpen) input.ui.clearWaypoint=true;
                else if (driving) input.recover=true;
                else input.ui.back=true;
            }
            padViewHeld_=padViewUsed_=false;
        }
        return;
    }
    if (!pressed) return;
    if (padViewHeld_ && !mapOpen) {
        switch (button) {
        case up: input.radioToggle=!input.radioToggle; break;
        case down: input.radioMute=!input.radioMute; break;
        case left: input.radioNext=true; break;
        case right: input.radioStation=true; break;
        default: break;
        }
        if (button>=up && button<=right) {
            padViewUsed_=true;
            return;
        }
    }
    switch (button) {
    case up: if (driving) input.lights=!input.lights; else input.ui.navigate=-1; break;
    case down: if (driving) input.map=true; else input.ui.navigate=1; break;
    case left: if (driving) input.radioNext=true; else input.ui.adjust=-1; break;
    case right: if (driving) input.radioStation=true; else input.ui.adjust=1; break;
    case a: input.ui.accept=true; break;
    case x: input.ui.fastTravel=mapOpen; break;
    case b: case start: input.ui.back=true; break;
    case y: if (mapOpen) input.ui.tab=1; else input.transmission=driving; break;
    case sdl::rightStick: if (mapOpen) input.ui.centerMap=true; else input.camera=driving; break;
    case leftShoulder: case rightShoulder: {
        const int direction=button==leftShoulder?-1:1;
        if (mapOpen) input.ui.mapZoom+=direction;
        else if (driving) input.shift=direction;
        else input.ui.tab=direction;
        break;
    }
    default: break;
    }
}

void Controls::padAxes(float dt,bool preview,bool driving,bool mapOpen,Input& input) {
    using namespace vl::sdl::pad;
    const auto axis=[&](int id) { return rf::clamp(float(SDL_GameControllerGetAxis(pad_,id))/32767.f,-1.f,1.f); };
    const auto trigger=[&](int id) { return rf::clamp((axis(id)-.035f)/.965f); };
    const auto pressed=[&](int id) { return SDL_GameControllerGetButton(pad_,id)!=0; };
    const float horizontal=axis(rightX),vertical=axis(rightY);
    if (driving) {
        input.gas=std::max(input.gas,trigger(rightTrigger));
        input.brake=std::max(input.brake,trigger(leftTrigger));
        if (!input.digitalSteering) input.steer=steeringFromStick(-axis(leftX));
        if (pressed(x)) input.hand=1.f;
        if (pressed(stick)) input.overdrive=1.f;
        input.frontView|=vertical>.78f;
        input.horn|=vertical<-.78f;
        padAdjust_=padNavigate_=0;
        return;
    }

    // Let the same stick operate menu rows and the destination/filter list.
    const float lr=axis(leftX),ud=axis(leftY);
    const int navigate=std::abs(ud)>.56f && std::abs(ud)>=std::abs(lr)?(ud>0.f?1:-1):0;
    const int adjust=std::abs(lr)>.56f && !navigate?(lr>0.f?1:-1):0;
    const bool newDirection=navigate!=padNavigate_ || adjust!=padAdjust_;
    if ((navigate || adjust) && (newDirection || lastPoll_>=repeatAt_)) {
        if (!input.ui.navigate) input.ui.navigate=navigate;
        if (!input.ui.adjust) input.ui.adjust=adjust;
        repeatAt_=lastPoll_+std::chrono::milliseconds(newDirection?310:112);
    }
    padNavigate_=navigate;
    padAdjust_=adjust;

    const auto motion=[](float value) { return std::copysign(rf::clamp((std::abs(value)-.18f)/.82f),value); };
    const float xMotion=motion(horizontal),yMotion=motion(vertical);
    if (mapOpen && (xMotion!=0.f || yMotion!=0.f)) {
        input.ui.mapPanX-=xMotion*dt*450.f;
        input.ui.mapPanY-=yMotion*dt*450.f;
    }
    if (!preview) return;
    input.orbit.zoom+=dt*8.f*(trigger(rightTrigger)-trigger(leftTrigger));
    if (xMotion==0.f && yMotion==0.f) return;
    if (pressed(sdl::rightStick)) {
        input.orbit.panning=true;
        input.orbit.panX+=xMotion*dt*270.f;
        input.orbit.panY+=yMotion*dt*270.f;
    } else {
        input.orbit.dragging=true;
        input.orbit.horizontal+=xMotion*dt*148.f;
        input.orbit.vertical+=yMotion*dt*116.f;
    }
}

Input Controls::poll(bool allowOrbit,bool driving,bool mapOpen) {
    Input input;
    const auto now=std::chrono::steady_clock::now();
    const float dt=std::clamp(std::chrono::duration<float>(now-lastPoll_).count(),0.f,.05f);
    lastPoll_=now;
    driving=driving && !mapOpen;
    const bool preview=allowOrbit && !driving && !mapOpen;
    if (!allowOrbit || mapOpen || (dragButton_==sdl::rightMouse && !preview)) stopOrbit();
    if (!mapOpen) mapHeld_=false;
    if (!driving || mapOpen) hornHeld_=false;
    int width=0,height=0;
    SDL_GetWindowSize(platform_.window,&width,&height);
    const float sx=1280.f/float(std::max(1,width)),sy=720.f/float(std::max(1,height));
    // Closing a separate startup window can leave focus-loss events in
    // the queue after the driving window has already gained focus.
    const U32 windowId=SDL_GetWindowID(platform_.window);
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (event.type==vl::sdl::window && event.window.windowID && event.window.windowID!=windowId) continue;
        if ((event.type==vl::sdl::keyDown || event.type==vl::sdl::keyUp) &&
            event.key.windowID && event.key.windowID!=windowId) continue;
        if (event.type==vl::sdl::quit) input.quit=true;
        if (event.type==vl::sdl::window) {
            if (event.window.event==sdl::windowClose) input.quit=true;
            if (event.window.event==vl::sdl::focusLost) {
                input.lostFocus=true;
                focused_=false;
                padViewHeld_=padViewUsed_=false;
                padNavigate_=padAdjust_=0;
                stopOrbit();
                mapHeld_=false;
                lookBackHeld_=false;
                hornHeld_=false;
                textKey_=0;
            }
            if (event.window.event==sdl::windowFocusGained) focused_=true;
            if (event.window.event==sdl::displayChanged) input.displayChanged=true;
        }
        if (event.type==vl::sdl::keyDown || event.type==vl::sdl::keyUp) {
            const int key=event.key.keysym.scancode;
            if (event.type==vl::sdl::keyDown || key==textKey_) textKey_=0;
            if (key==vl::sdl::key::c)
                lookBackHeld_=event.type==vl::sdl::keyDown && focused_ && !input.lostFocus;
            if (key==sdl::keyF && event.type==vl::sdl::keyUp) hornHeld_=false;
        }
        if (event.type==vl::sdl::textInput && textKey_ && focused_ && !input.lostFocus) {
            if (event.text.text[1]=='\0') radioSymbol(event.text.text[0],mapOpen,input);
            textKey_=0;
        }
        if (event.type==vl::sdl::keyDown && event.key.repeat && focused_ && !input.lostFocus && !driving && !mapOpen) {
            if (event.key.keysym.scancode==vl::sdl::key::left) input.ui.adjust=-1;
            if (event.key.keysym.scancode==vl::sdl::key::right) input.ui.adjust=1;
        }
        if (event.type==vl::sdl::keyDown && !event.key.repeat && focused_ && !input.lostFocus) {
            const auto key=event.key.keysym;
            const bool shifted=(key.mod&sdl::shiftMod)!=0;
            const bool command=(key.mod&sdl::commandMod)!=0;
            if (benchmark_ && !command && !(key.mod&sdl::modeMod)) {
                if (auto action=drive::benchmarkKey(key.scancode,key.sym)) {
                    benchmark_->push_back(*action);
                    continue;
                }
            }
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
            case vl::sdl::key::f12: input.screenshot=true; break;
            case vl::sdl::key::r: input.recover=driving && !mapOpen; break;
            case sdl::keyO: input.service=driving && !mapOpen && !command; break;
            case vl::sdl::key::tab: input.ui.tab=shifted?-1:1; break;
            case vl::sdl::key::q: input.shift=-1; break;
            case vl::sdl::key::e: input.shift=1; break;
            default: break;
            }
        }
        if (event.type==vl::sdl::mouseDown && focused_ && !input.lostFocus) {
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
        if (event.type==vl::sdl::mouseWheel && (mapOpen || preview) && focused_ && !input.lostFocus) {
            const int steps=(event.wheel.direction==1u?-1:1)*std::clamp(event.wheel.y,-6,6);
            if (mapOpen) {
                input.ui.mapZoom+=steps;
                input.ui.zoomAtCursor=true;
            } else input.orbit.zoom+=float(steps);
        }
        if (event.type==vl::sdl::mouseDown && event.button.button==vl::sdl::buttonLeft && !dragButton_ && focused_ && !input.lostFocus) {
            input.ui.click=true;
            input.ui.x=float(event.button.x)*sx;
            input.ui.y=float(event.button.y)*sy;
        }
        if (event.type==vl::sdl::controllerRemoved && pad_ && event.cdevice.which==padInstance_) {
            closePad();
            openPad();
        }
        if (event.type==vl::sdl::controllerAdded) openPad();
        if ((event.type==sdl::controllerButtonDown || event.type==sdl::controllerButtonUp) &&
            pad_ && event.cbutton.which==padInstance_ && focused_ && !input.lostFocus)
            padButtons(event.cbutton.button,event.type==sdl::controllerButtonDown,driving,mapOpen,input);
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
    if (!focused_ || input.lostFocus) return input;
    const auto* keys=SDL_GetKeyboardState(nullptr);
    input.gas=keys[vl::sdl::key::w] || keys[vl::sdl::key::up]?1.f:0.f;
    input.brake=keys[vl::sdl::key::s] || keys[vl::sdl::key::down]?1.f:0.f;
    input.steer=float(bool(keys[vl::sdl::key::a] || keys[vl::sdl::key::left]))-float(bool(keys[vl::sdl::key::d] || keys[vl::sdl::key::right]));
    input.digitalSteering=input.steer!=0.f;
    input.hand=keys[vl::sdl::key::space]?1.f:0.f;
    input.overdrive=keys[vl::sdl::key::shiftLeft] || keys[vl::sdl::key::shiftRight]?1.f:0.f;
    if (pad_) padAxes(dt,preview,driving,mapOpen,input);
    return input;
}

} // namespace relay::app

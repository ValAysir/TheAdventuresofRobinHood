#include "input.h"

#include <algorithm>
#include <cstdlib>

namespace rh {

namespace {
constexpr int DEADZONE = 12000;

bool keyAction(SDL_Scancode sc, Action& out) {
    switch (sc) {
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: case SDL_SCANCODE_KP_8: out = Action::Up; return true;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: case SDL_SCANCODE_KP_2: out = Action::Down; return true;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: case SDL_SCANCODE_KP_4: out = Action::Left; return true;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: case SDL_SCANCODE_KP_6: out = Action::Right; return true;
        case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RCTRL: case SDL_SCANCODE_LCTRL: out = Action::Fire; return true;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_E: out = Action::Action2; return true;
        case SDL_SCANCODE_Q: out = Action::IconPrev; return true;
        case SDL_SCANCODE_R: out = Action::IconNext; return true;
        case SDL_SCANCODE_F: out = Action::IconUse; return true;
        case SDL_SCANCODE_P: out = Action::Pause; return true;
        case SDL_SCANCODE_M: case SDL_SCANCODE_TAB: out = Action::Map; return true;
        case SDL_SCANCODE_ESCAPE: out = Action::Menu; return true;
        case SDL_SCANCODE_PAGEUP: case SDL_SCANCODE_1: out = Action::SeasonPrev; return true;
        case SDL_SCANCODE_PAGEDOWN: case SDL_SCANCODE_2: out = Action::SeasonNext; return true;
        default: return false;
    }
}

bool buttonAction(Uint8 b, Action& out) {
    switch (b) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: out = Action::Up; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: out = Action::Down; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: out = Action::Left; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: out = Action::Right; return true;
        case SDL_CONTROLLER_BUTTON_A: out = Action::Fire; return true;
        case SDL_CONTROLLER_BUTTON_B: out = Action::Action2; return true;
        case SDL_CONTROLLER_BUTTON_X: out = Action::IconUse; return true;
        case SDL_CONTROLLER_BUTTON_Y: out = Action::Map; return true;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: out = Action::IconPrev; return true;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: out = Action::IconNext; return true;
        case SDL_CONTROLLER_BUTTON_START: out = Action::Pause; return true;
        case SDL_CONTROLLER_BUTTON_BACK: out = Action::Menu; return true;
        default: return false;
    }
}
}  // namespace

void Input::init() {
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) openController(i);
}

void Input::shutdown() {
    for (auto* p : pads_) SDL_GameControllerClose(p);
    pads_.clear();
}

void Input::openController(int deviceIndex) {
    if (SDL_GameController* p = SDL_GameControllerOpen(deviceIndex)) {
        const SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(p));
        for (auto* q : pads_)
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(q)) == id) {
                SDL_GameControllerClose(p);
                return;
            }
        pads_.push_back(p);
    }
}

void Input::beginFrame() { prev_ = cur_; }

void Input::handleEvent(const SDL_Event& e) {
    Action a;
    switch (e.type) {
        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (!e.key.repeat && keyAction(e.key.keysym.scancode, a)) keys_[idx(a)] = (e.type == SDL_KEYDOWN);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
            if (buttonAction(e.cbutton.button, a)) buttons_[idx(a)] = (e.type == SDL_CONTROLLERBUTTONDOWN);
            break;
        case SDL_CONTROLLERAXISMOTION: {
            const int v = e.caxis.value;
            const int d = v > DEADZONE ? 1 : (v < -DEADZONE ? -1 : 0);
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) axisX_ = d;
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) axisY_ = d;
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) buttons_[idx(Action::SeasonPrev)] = v > 16000;
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) buttons_[idx(Action::SeasonNext)] = v > 16000;
            break;
        }
        case SDL_CONTROLLERDEVICEADDED: openController(e.cdevice.which); break;
        case SDL_CONTROLLERDEVICEREMOVED:
            pads_.erase(std::remove_if(pads_.begin(), pads_.end(),
                                       [&](SDL_GameController* p) {
                                           if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(p)) ==
                                               e.cdevice.which) {
                                               SDL_GameControllerClose(p);
                                               return true;
                                           }
                                           return false;
                                       }),
                        pads_.end());
            buttons_.fill(false);
            axisX_ = axisY_ = 0;
            break;
        default: break;
    }
    recompute();
}

void Input::recompute() {
    for (size_t i = 0; i < cur_.size(); ++i) cur_[i] = keys_[i] || buttons_[i];
    if (axisY_ < 0) cur_[idx(Action::Up)] = true;
    if (axisY_ > 0) cur_[idx(Action::Down)] = true;
    if (axisX_ < 0) cur_[idx(Action::Left)] = true;
    if (axisX_ > 0) cur_[idx(Action::Right)] = true;
}

void Input::direction(int& dx, int& dy) const {
    dx = (held(Action::Right) ? 1 : 0) - (held(Action::Left) ? 1 : 0);
    dy = (held(Action::Down) ? 1 : 0) - (held(Action::Up) ? 1 : 0);
}

void Input::rumble(float strength, int ms) {
    const Uint16 s = static_cast<Uint16>(std::clamp(strength, 0.f, 1.f) * 0xFFFF);
    for (auto* p : pads_) SDL_GameControllerRumble(p, s, s, static_cast<Uint32>(ms));
}

}  // namespace rh

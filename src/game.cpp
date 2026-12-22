#include "game.h"

#include <SDL.h>

#include <algorithm>

namespace rh {

static const char* kGallery[] = {"TITLE.GFX",  "CREDITS.GFX", "SPRING.GFX", "SUMMER.GFX", "AUTUMN.GFX",
                                 "WINTER.GFX", "WIZARD.GFX",  "SOUL.GFX",   "PAUSE.GFX",  "AERIAL.GFX",
                                 "DYING.GFX",  "FIRE.GFX",    "GALLOWS.GFX", "WON1.GFX",  "WON2.GFX"};

Game::Game(DataDir dir, char language) : dir_(std::move(dir)), language_(language) {
    title_ = loadPicture(dir_, "TITLE.GFX");
    frame_ = loadPicture(dir_, "SCREEN.GFX");
    aerial_ = loadPicture(dir_, "AERIAL.GFX");
    pause_ = loadPicture(dir_, "PAUSE.GFX");
    for (const char* n : kGallery)
        if (dir_.exists(n)) gallery_.emplace_back(n, loadPicture(dir_, n));
    for (int s = 0; s < 4; ++s) cubes_[s] = loadCubes(dir_, s);
    men_ = loadSprites(dir_, "MEN.VGA", 0xF000);
    men2_ = loadSprites(dir_, "MEN2.VGA", 0xF000);
    ideograms_ = loadSprites(dir_, "IDEOGRAM.VGA", 0x6400);
    map_ = loadIsoMap(dir_);
    rules_ = loadRules(dir_, language_);
    view_.setBackdrop(frame_.pixels);
    view_.setCubeAttributes(rules_.block223D);
    buildViewCharacters();

    // Centre the view on the first visible placed character.
    for (const auto& c : rules_.characters) {
        if (c.x == 0xFFFF || c.baseFrame == 0xFFFF) continue;
        setCamera(c.x - 3, c.y - 3);
        break;
    }
}

void Game::buildViewCharacters() {
    // Initial state as loaded (0080:3C40), resolved the way 0080:5A17/5DB1 do.
    const auto& src = rules_.characters;
    std::vector<int> wx(src.size()), wy(src.size()), hz(src.size()), dir(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        wx[i] = src[i].x == 0xFFFF ? -1 : src[i].x * 8 + 4;
        wy[i] = src[i].y == 0xFFFF ? -1 : src[i].y * 8 + 4;
        hz[i] = src[i].height;
        dir[i] = src[i].direction();
    }
    for (size_t i = 0; i < src.size(); ++i) {  // riders follow their parent
        const uint8_t p = src[i].parent();
        if (p == 0xFF || p >= src.size() || wx[p] < 0) continue;
        hz[i] = hz[p] + src[i].parentHeight();
        dir[i] = dir[p];
        const int off = src[i].parentOffset();
        wx[i] = wx[p];
        wy[i] = wy[p];
        switch (dir[i]) {
            case 0: wx[i] -= off; break;
            case 1: wy[i] += off; break;
            case 2: wy[i] -= off; break;
            default: wx[i] += off; break;
        }
    }
    viewChars_.clear();
    for (size_t i = 0; i < src.size(); ++i) {
        if (wx[i] < 0 || src[i].baseFrame == 0xFFFF) continue;
        ViewCharacter v;
        v.wx = wx[i];
        v.wy = wy[i];
        v.height = hz[i];
        v.frame = src[i].baseFrame + ((dir[i] & 1) ? src[i].facingOffset() : 0);
        v.mirrored = (dir[i] & 2) != 0;
        viewChars_.push_back(v);
    }
}

void Game::start(State s) { enter(s); }

void Game::setSeason(int s) { season_ = (s % 4 + 4) % 4; }

void Game::setCamera(int x, int y) {
    camX_ = std::clamp(x, 0, IsoMap::SIZE - IsoView::VIEW);
    camY_ = std::clamp(y, 0, IsoMap::SIZE - IsoView::VIEW);
}

void Game::enter(State s) {
    state_ = s;
    ticks_ = 0;
}

void Game::tick(Input& in) {
    ++ticks_;
    if (updateCountdown_ > 0) {
        --updateCountdown_;
    } else {
        updateCountdown_ = 10;  // 0080:266B
        animPhase_ ^= 1;
    }
    switch (state_) {
        case State::Title:
            if (in.pressed(Action::Fire) || in.pressed(Action::Action2) || in.pressed(Action::Pause)) enter(State::World);
            if (in.pressed(Action::Menu)) enter(State::Quit);
            if (in.pressed(Action::IconUse)) enter(State::Gallery);
            break;

        case State::World: {
            // Screen-relative scrolling: right = +x-y, down = +x+y in map cells.
            int dx, dy;
            in.direction(dx, dy);
            if (dx || dy) {
                if (moveRepeat_ == 0) {
                    int mx = 0, my = 0;
                    if (dx && dy) { mx = (dx + dy) / 2; my = (dy - dx) / 2; }
                    else if (dx) { mx = dx; my = -dx; }
                    else { mx = dy; my = dy; }
                    setCamera(camX_ + mx, camY_ + my);
                    moveRepeat_ = 6;
                } else {
                    --moveRepeat_;
                }
            } else {
                moveRepeat_ = 0;
            }
            if (in.pressed(Action::SeasonNext)) setSeason(season_ + 1);
            if (in.pressed(Action::SeasonPrev)) setSeason(season_ - 1);
            if (in.pressed(Action::Map)) enter(State::Aerial);
            if (in.pressed(Action::Pause)) enter(State::Paused);
            if (in.pressed(Action::IconUse)) enter(State::Gallery);
            if (in.pressed(Action::Menu)) enter(State::Title);
            break;
        }

        case State::Aerial:
            if (in.pressed(Action::Map) || in.pressed(Action::Action2) || in.pressed(Action::Menu)) enter(State::World);
            break;

        case State::Paused:
            if (in.pressed(Action::Pause) || in.pressed(Action::Fire) || in.pressed(Action::Menu)) enter(State::World);
            break;

        case State::Gallery:
            if (gallery_.empty()) { enter(State::World); break; }
            if (in.pressed(Action::Right) || in.pressed(Action::IconNext) || in.pressed(Action::Fire))
                galleryIndex_ = (galleryIndex_ + 1) % gallery_.size();
            if (in.pressed(Action::Left) || in.pressed(Action::IconPrev))
                galleryIndex_ = (galleryIndex_ + gallery_.size() - 1) % gallery_.size();
            if (in.pressed(Action::Menu) || in.pressed(Action::Action2)) enter(State::World);
            break;

        case State::Quit: break;
    }
}

void Game::showPicture(Video& v, const Picture& p) {
    v.setPalette(p.palette);
    v.blit(p.pixels);
}

void Game::render(Video& v) {
    switch (state_) {
        case State::Title: showPicture(v, title_); break;
        case State::Aerial: showPicture(v, aerial_); break;
        case State::Paused: showPicture(v, pause_); break;
        case State::Gallery:
            if (!gallery_.empty()) showPicture(v, gallery_[galleryIndex_].second);
            break;
        case State::World:
            showPicture(v, frame_);
            view_.render(map_, cubes_[season_], camX_, camY_, animPhase_, viewChars_, men_, men2_, ideograms_);
            view_.present(v.pixels());
            break;
        case State::Quit: break;
    }
}

}  // namespace rh

#include "controller.h"

#include <algorithm>
#include <cmath>

#include "recomp/machine.h"

namespace rh {

namespace {
// Data-segment addresses (see docs/CONTROLS.md / ENGINE.md).
constexpr uint16_t ICON_COUNT = 0x2768;  // word
constexpr uint16_t ICON_X = 0x276A;      // word[20]
constexpr uint16_t ICON_Y = 0x2792;      // word[20]
constexpr uint16_t ICON_STATE = 0x1AE9;  // byte[]: <2 hidden, 2 shown, 3 pressed
constexpr uint16_t ICON_ARMED = 0x27CE;  // 1 = a "use on someone" icon is waiting for a target
constexpr uint16_t ICON_LAST = 0x27E4;   // icon last pressed
constexpr uint16_t CHAR_COUNT = 0x0007;
constexpr uint16_t PLAYER = 0x0004;      // Robin's character index
constexpr uint16_t CHAR_X = 0x0009, CHAR_Y = 0x0059;   // word[]: world 1/8 cells
constexpr uint16_t CHAR_FRAME = 0x0261;                // word[]: 0xFFFF = invisible
constexpr uint16_t CHAR_VIEWX = 0x5973;                // byte[]: 0xFF = not in view
constexpr uint16_t CHAR_SX = 0x59C3, CHAR_SY = 0x59EB; // byte[]: sprite pos in view buffer
constexpr uint16_t ICON_TARGETED = 0x27BA;  // byte[]: 1 = "use on someone" (arms, then a character click)
constexpr int ICON_BOW = 0, ICON_HEART = 3, ICON_PORTRAIT = 18;
constexpr int LAST_ACTION = 13;
constexpr float PENDING_TIMEOUT = 2.0f;  // seconds to wait for the game to arm an icon

bool edge(bool now, bool before) { return now && !before; }

uint8_t nearestColour(const Palette& p, int r, int g, int b) {
    int best = 0, bestD = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = p.rgb[i * 3] - r, dg = p.rgb[i * 3 + 1] - g, db = p.rgb[i * 3 + 2] - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < bestD) { bestD = d; best = i; }
    }
    return uint8_t(best);
}

void box(uint8_t* f, int fw, int x0, int y0, int w, int h, uint8_t c, bool corners) {
    auto put = [&](int x, int y) {
        if (x >= 0 && x < fw && y >= 0 && y < 200) f[y * fw + x] = c;
    };
    for (int k = 0; k < w; ++k) {
        if (corners && k > 3 && k < w - 4) continue;
        put(x0 + k, y0);
        put(x0 + k, y0 + h - 1);
    }
    for (int k = 0; k < h; ++k) {
        if (corners && k > 3 && k < h - 4) continue;
        put(x0, y0 + k);
        put(x0 + w - 1, y0 + k);
    }
}
}  // namespace

int ControllerScheme::sectorFor(float x, float y) {
    if (x * x + y * y < 0.35f * 0.35f) return -1;
    const float a = std::atan2(-y, x);  // screen y grows downwards
    int s = int(std::lround(a / (3.14159265f / 4)));
    return (s % 8 + 8) % 8;
}

namespace {
// Map axes (the game's directions) and the arrow icon that walks along each.
// On screen: 0 = +x down-right, 1 = -y up-right, 2 = +y down-left, 3 = -x up-left.
constexpr int kArrowForDir[4] = {17, 15, 16, 14};
// For each screen sector: the axis or pair of axes it combines.
struct SectorAxes { int a, b; };
constexpr SectorAxes kSector[8] = {
    {0, 1},   // right      = +x and -y
    {1, -1},  // up-right   = -y (the isometric diagonal)
    {3, 1},   // up         = -x and -y
    {3, -1},  // up-left    = -x
    {3, 2},   // left       = -x and +y
    {2, -1},  // down-left  = +y
    {0, 2},   // down       = +x and +y
    {0, -1},  // down-right = +x
};
}  // namespace

bool ControllerScheme::mapMode(const recomp::Machine& m) { return m.ds8(0x6708) == 1; }

bool ControllerScheme::anyIconShown(const recomp::Machine& m) const {
    const int n = std::min<int>(m.ds16(ICON_COUNT), 20);
    for (int i = 0; i <= LAST_ACTION && i < n; ++i)
        if (m.ds8(uint16_t(ICON_STATE + i)) >= 2) return true;
    return false;
}

bool ControllerScheme::inView(const recomp::Machine& m, int ch) const {
    if (ch < 0 || ch >= std::min<int>(m.ds16(CHAR_COUNT), 40) || ch == m.ds16(PLAYER)) return false;
    return m.ds8(uint16_t(CHAR_VIEWX + ch)) != 0xFF && m.ds16(uint16_t(CHAR_FRAME + 2 * ch)) != 0xFFFF;
}

std::vector<int> ControllerScheme::visibleTargets(const recomp::Machine& m) const {
    std::vector<int> v;
    const int n = std::min<int>(m.ds16(CHAR_COUNT), 40);
    const int player = m.ds16(PLAYER);
    for (int i = 0; i < n; ++i) {
        if (i != player && inView(m, i)) v.push_back(i);
    }
    // left to right on screen, so cycling feels spatial
    std::sort(v.begin(), v.end(), [&](int a, int b) {
        return m.ds8(uint16_t(CHAR_SX + a)) < m.ds8(uint16_t(CHAR_SX + b));
    });
    return v;
}

int ControllerScheme::nearestTarget(const recomp::Machine& m) const {
    const auto t = visibleTargets(m);
    if (t.empty()) return -1;
    const int p = m.ds16(PLAYER);
    const int px = m.ds16(uint16_t(CHAR_X + 2 * p)), py = m.ds16(uint16_t(CHAR_Y + 2 * p));
    int best = t[0];
    int64_t bestD = INT64_MAX;
    for (int c : t) {
        const int64_t dx = m.ds16(uint16_t(CHAR_X + 2 * c)) - px, dy = m.ds16(uint16_t(CHAR_Y + 2 * c)) - py;
        if (dx * dx + dy * dy < bestD) { bestD = dx * dx + dy * dy; best = c; }
    }
    return best;
}

bool ControllerScheme::targeting(const recomp::Machine& m) const { return m.ds8(ICON_ARMED) == 1; }

void ControllerScheme::clickIcon(recomp::Machine& m, int icon, bool press) {
    if (icon < 0 || icon >= 20) return;
    if (!press) return m.queueRelease(icon);
    const int x = m.ds16(uint16_t(ICON_X + 2 * icon)) + 8, y = m.ds16(uint16_t(ICON_Y + 2 * icon)) + 8;
    m.queueClick(x, y, true);
}

void ControllerScheme::releaseWalk(recomp::Machine& m) {
    if (!m.playerWalks()) return;
    // Which icon was pressed isn't in the save.
    m.queueRelease(kArrowForDir[m.ds8(uint16_t(0x00D1 + m.ds16(PLAYER))) & 3]);
}

void ControllerScheme::clickCharacter(recomp::Machine& m, int ch) {
    m.queueTarget(ch);  // he may have moved by the time the game reads it
    m.queueClick(0, 0, false);
}

void ControllerScheme::pickToward(recomp::Machine& m, const std::vector<int>& targets, float dx, float dy) {
    std::vector<Cand> cands;
    for (int c : targets)
        cands.push_back({c, float(m.ds8(uint16_t(CHAR_SX + c)) + 8), float(m.ds8(uint16_t(CHAR_SY + c)) + 8)});
    const int pl = m.ds16(PLAYER);
    float ox = 128, oy = 88;  // middle of the view if Robin isn't in it
    if (pl < 40 && m.ds8(uint16_t(CHAR_VIEWX + pl)) != 0xFF) {
        ox = float(m.ds8(uint16_t(CHAR_SX + pl)) + 8);
        oy = float(m.ds8(uint16_t(CHAR_SY + pl)) + 8);
    }
    target_ = pickInDirection(ox, oy, cands, dx, dy, target_, sameDirection(pickDx_, pickDy_, dx, dy));
    pickDx_ = dx;
    pickDy_ = dy;
}

void ControllerScheme::faceButton(recomp::Machine& m, Face f, bool now, bool before) {
    if (!now || before) return;
    const int icon = iconFor(layer_, f);
    if (icon < 0) {
        // No icon on this slot. A with no icons at all: "click to continue".
        if (f == Face::A && layer_ == BASE && !anyIconShown(m)) {
            m.queueClick(160, 100, true);
            m.queueClick(160, 100, false);
        }
        return;
    }
    if (m.ds8(uint16_t(ICON_STATE + icon)) < 2) {  // not available (hidden)
        if (f == Face::A && layer_ == BASE && !anyIconShown(m)) {
            m.queueClick(160, 100, true);
            m.queueClick(160, 100, false);
        }
        return;
    }
    if (m.ds8(uint16_t(ICON_TARGETED + icon)) == 1) {
        // One press: arm the icon, then click the target once armed. Nobody
        // in view: do nothing (no arming left behind).
        if (pendingIcon_ >= 0) return;
        if (targeting(m)) return useWaiting(m, icon);
        if (!inView(m, target_)) return;
        clickIcon(m, icon, true);
        pendingIcon_ = icon;
        pendingTarget_ = target_;
        pendingAge_ = 0;
        return;
    }
    if (icon == ICON_BOW) {  // held while the button is held
        clickIcon(m, icon, true);
        heldIcon_[icon] = true;
        return;
    }
    clickIcon(m, icon, true);
    clickIcon(m, icon, false);
}

// An icon has been waiting for its target: its own button uses it on whoever is marked now.
// Without anybody, or by another's button, it is put away, as the game does it for any icon.
void ControllerScheme::useWaiting(recomp::Machine& m, int icon) {
    if (!m.clicksRead()) return;  // it may be used already: the button twice in quick succession
    if (icon == m.ds8(ICON_LAST) && inView(m, target_)) return clickCharacter(m, target_);
    clickIcon(m, icon, true);
    clickIcon(m, icon, false);
}

void ControllerScheme::updatePending(recomp::Machine& m, float dt) {
    if (pendingIcon_ < 0) return;
    pendingAge_ += dt;
    if (targeting(m)) {
        if (inView(m, pendingTarget_)) {
            clickCharacter(m, pendingTarget_);
        } else {
            clickIcon(m, pendingIcon_, true);  // pressing it again disarms (0080:28DD)
            clickIcon(m, pendingIcon_, false);
        }
        pendingIcon_ = -1;
    } else if (pendingAge_ > PENDING_TIMEOUT) {
        pendingIcon_ = -1;  // the game never armed it (e.g. a scene change)
    }
}

void ControllerScheme::update(recomp::Machine& m, const PadState& p, float dt) {
    blink_ += dt;
    const PadState& q = prev_;
    const bool any = p.a || p.b || p.x || p.y || p.lb || p.rb || p.start || p.back || p.up || p.down || p.left ||
                     p.right || std::fabs(p.lx) > 0.35f || std::fabs(p.ly) > 0.35f || std::fabs(p.rx) > 0.35f ||
                     std::fabs(p.ry) > 0.35f || p.lt > 0.5f || p.rt > 0.5f;
    if (any) active_ = true;

    // On the crystal-ball map the frontend drives the pointer with the left
    // stick; stop walking and leave the face buttons to it.
    if (mapMode(m)) {
        if (walkIcon_ >= 0) clickIcon(m, walkIcon_, false);
        walkIcon_ = walkSector_ = walkPrimary_ = -1;
        m.setExtraStep(-1, -1, recomp::Machine::StepSpeed::World);
        prev_ = p;
        return;
    }

    // Keep the target valid as the scene changes.
    const auto targets = visibleTargets(m);
    if (std::find(targets.begin(), targets.end(), target_) == targets.end()) {
        target_ = nearestTarget(m);
        pickDx_ = pickDy_ = 0;
    }

    // Walking, screen-relative in eight directions. Diagonal sectors are the
    // game's own axes (hold that arrow). Straight sectors combine two axes:
    // hold the arrow for the one Robin already faces (so he doesn't turn) and
    // let the step routine add the other (Machine::setExtraStep).
    float dx = p.lx, dy = p.ly;
    if (p.keyX || p.keyY) { dx = float(p.keyX); dy = float(p.keyY); }
    const int sector = sectorFor(dx, dy);
    int primary = -1, extra = -1;
    if (sector >= 0) {
        const SectorAxes ax = kSector[sector];
        if (ax.b < 0) {
            primary = ax.a;
        } else if (sector == walkSector_ && (walkPrimary_ == ax.a || walkPrimary_ == ax.b)) {
            primary = walkPrimary_;  // keep the facing chosen when this direction started
            extra = primary == ax.a ? ax.b : ax.a;
        } else {
            const int facing = m.ds8(uint16_t(0x00D1 + m.ds16(PLAYER)));
            primary = (facing == ax.b) ? ax.b : (walkPrimary_ == ax.b ? ax.b : ax.a);
            extra = primary == ax.a ? ax.b : ax.a;
        }
    }
    const int want = primary >= 0 ? kArrowForDir[primary] : -1;
    if (want != walkIcon_) {
        // Switching arrows: press the new one only. The game un-presses the
        // old icon itself (0080:28B6), so this saves a whole game update and
        // the stop-and-stand between directions.
        if (walkIcon_ >= 0 && want < 0) clickIcon(m, walkIcon_, false);
        if (want >= 0) {
            // While Robin is already walking, turn him now: his walk program
            // reads the facing on every step (0080:6331), so the next step goes
            // the new way without waiting for the press to be processed.
            const int pl = m.ds16(PLAYER);
            // The heart un-presses the arrow without ending the walk.
            const bool walksThisWay = walkIcon_ >= 0 && (m.ds8(uint16_t(ICON_STATE + walkIcon_)) == 3 ||
                                                         m.ds8(ICON_LAST) == ICON_HEART);
            if (walksThisWay && m.playerWalks())
                m.setByte(uint16_t(0x00D1 + pl), uint8_t(primary));
            clickIcon(m, want, true);
        }
        walkIcon_ = want;
    }
    walkSector_ = sector;
    walkPrimary_ = primary;
    m.setExtraStep(primary, extra,
                   screenSpeed_ ? recomp::Machine::StepSpeed::Screen : recomp::Machine::StepSpeed::World);

    // Target selection: the d-pad, or a push of the right stick, picks the
    // nearest character that way; the same way again moves on to the next.
    if (edge(p.right, q.right)) pickToward(m, targets, 1, 0);
    else if (edge(p.up, q.up)) pickToward(m, targets, 0, -1);
    else if (edge(p.left, q.left)) pickToward(m, targets, -1, 0);
    else if (edge(p.down, q.down)) pickToward(m, targets, 0, 1);
    {
        const float rm = std::sqrt(p.rx * p.rx + p.ry * p.ry), qm = std::sqrt(q.rx * q.rx + q.ry * q.ry);
        if (rm > 0.6f && qm <= 0.6f) pickToward(m, targets, p.rx, p.ry);
    }

    // Face buttons fire the icon of the held trigger layer (padmap.h).
    layer_ = layerFor(p.lt > 0.5f, p.rt > 0.5f);
    faceButton(m, Face::Y, p.y, q.y);
    faceButton(m, Face::X, p.x, q.x);
    faceButton(m, Face::B, p.b, q.b);
    faceButton(m, Face::A, p.a, q.a);
    // The bow is held while Y is held, released when Y goes up whatever the
    // layer is by then (and even if the mouse took over meanwhile).
    if (!p.y && q.y && heldIcon_[ICON_BOW]) {
        clickIcon(m, ICON_BOW, false);
        heldIcon_[ICON_BOW] = false;
    }
    updatePending(m, dt);
    if (edge(p.start, q.start) && m.ds8(uint16_t(ICON_STATE + ICON_PORTRAIT)) >= 2) {
        clickIcon(m, ICON_PORTRAIT, true);
        clickIcon(m, ICON_PORTRAIT, false);
    }

    prev_ = p;
}

void ControllerScheme::drawOverlay(const recomp::Machine& m, uint8_t* f, int fw, const Palette& pal, int panelX,
                                   int viewX, int viewY) const {
    (void)panelX;
    if (target_ < 0) return;
    drawBracket(m, f, fw, pal, m.ds8(uint16_t(CHAR_SX + target_)) + viewX, m.ds8(uint16_t(CHAR_SY + target_)) + viewY);
}

ControllerScheme::Bracket ControllerScheme::bracket(const recomp::Machine& m) const {
    if (!active_ || target_ < 0 || m.ds8(uint16_t(CHAR_VIEWX + target_)) == 0xFF) return {};
    const bool armed = targeting(m) || pendingIcon_ >= 0;
    return {!armed || std::fmod(blink_, 0.5f) < 0.3f, armed};
}

void ControllerScheme::drawBracket(const recomp::Machine& m, uint8_t* f, int fw, const Palette& pal, int x,
                                   int y) const {
    const Bracket b = bracket(m);
    if (b.shown)
        box(f, fw, x - 2, y - 2, 20, 20, b.armed ? nearestColour(pal, 255, 230, 40) : nearestColour(pal, 255, 255, 255),
            true);
}

}  // namespace rh

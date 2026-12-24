#include "widescreen.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rh {

using recomp::ViewSnapshot;

namespace {
constexpr int VW = ViewSnapshot::VW, VH = ViewSnapshot::VH;
constexpr int VIEW_SCREEN_X = 64, VIEW_SCREEN_Y = 16;
constexpr int H = 200;

void blit(uint8_t* dst, int dw, int dh, const uint8_t* src, int sw, int sh, int x0, int y0, bool mirror) {
    for (int y = 0; y < sh; ++y) {
        const int py = y0 + y;
        if (py < 0 || py >= dh) continue;
        uint8_t* row = dst + py * dw;
        const uint8_t* s = src + y * sw;
        for (int x = 0; x < sw; ++x) {
            const int px = x0 + x;
            if (px < 0 || px >= dw) continue;
            const uint8_t c = s[mirror ? sw - 1 - x : x];
            if (c) row[px] = c;
        }
    }
}
}  // namespace

namespace {
// Horizontal centre of the feet (lowest three rows) of a 16x16 frame, or -1.
float feetCentre(const uint8_t* px) {
    int bottom = -1;
    for (int y = 15; y >= 0 && bottom < 0; --y)
        for (int x = 0; x < 16; ++x)
            if (px[y * 16 + x]) { bottom = y; break; }
    if (bottom < 0) return -1;
    int lo = 16, hi = -1;
    for (int y = std::max(0, bottom - 2); y <= bottom; ++y)
        for (int x = 0; x < 16; ++x)
            if (px[y * 16 + x]) { lo = std::min(lo, x); hi = std::max(hi, x); }
    return (lo + hi) / 2.0f;
}
}  // namespace

// Shift that puts the feet of the facing's standing frame at the box centre
// (7.5); mirrored frames need the opposite shift.
int standingShift(const uint8_t* mem, const ViewSnapshot& s, int f) {
    if (f < 0) return 0;
    const uint8_t* src = f < 0xF0 ? mem + s.men + f * 256 : (f - 0xF0 < 240 ? mem + s.men2 + (f - 0xF0) * 256 : nullptr);
    if (!src) return 0;
    const float a = feetCentre(src);
    return a < 0 ? 0 : std::clamp(int(std::lround(7.5f - a)), -6, 6);
}

int spriteShift(const uint8_t* mem, const ViewSnapshot& s, int idx) {
    const auto& c = s.chars[size_t(idx)];
    if (c.parent >= 0 && c.parent != idx) return spriteShift(mem, s, c.parent) * (c.mirrored == s.chars[size_t(c.parent)].mirrored ? 1 : -1);
    if (c.frame < 0) return 0;
    const int shift = standingShift(mem, s, c.anchorFrame);
    return c.mirrored ? -shift : shift;
}

void renderWorld(uint8_t* dst, int dw, int dh, int ox, int oy, const uint8_t* mem, const ViewSnapshot& s,
                 bool onlyView, bool centreSprites) {
    const uint8_t* cubes = mem + s.cubes;
    auto inView = [&](int mx, int my) {
        return mx >= s.camX && mx < s.camX + 8 && my >= s.camY && my < s.camY + 8;
    };
    auto cubeAt = [&](int mx, int my, int layer, uint8_t c) {
        // 0080:49A9: x = (7+cx-cy)*16, y = (4+cx+cy-2*layer)*8 relative to the camera
        const int cx = mx - s.camX, cy = my - s.camY;
        const int x0 = ox + (7 + cx - cy) * 16, y0 = oy + (4 + cx + cy - 2 * layer) * 8;
        if (x0 + 32 <= 0 || x0 >= dw || y0 + 32 <= 0 || y0 >= dh) return;
        blit(dst, dw, dh, cubes + (c % 60) * 1024, 32, 32, x0, y0, false);
    };
    auto animated = [&](uint8_t c) { return (c < 60 && (s.attrs[c] & 0x80)) ? uint8_t(c + s.phase) : c; };

    // Ground layer for every cell first (0080:5C59 draws it into the cache).
    for (int my = 0; my < 64; ++my)
        for (int mx = 0; mx < 64; ++mx) {
            if (onlyView && !inView(mx, my)) continue;
            const uint8_t g = s.map[size_t((my * 64 + mx) * 4)];
            if (g != 0xFF) cubeAt(mx, my, 0, g);
        }

    // Characters: project and sort like 0080:5A17 / 5B23.
    struct Placed { int idx, mx, my, px, py; };
    std::vector<Placed> placed;
    for (int i = 0; i < int(s.chars.size()); ++i) {
        const auto& c = s.chars[size_t(i)];
        const int mx = c.wx >> 3, my = c.wy >> 3;
        if (mx < 0 || my < 0 || mx >= 64 || my >= 64) continue;
        if (onlyView && !inView(mx, my)) continue;
        const int rx = c.wx - s.camX * 8, ry = c.wy - s.camY * 8;
        int px = (60 + rx - ry) * 2, py = 20 + rx + ry - c.height;
        if (onlyView) { px &= 0xFF; py &= 0xFF; }  // the original keeps these in bytes
        placed.push_back({i, mx, my, px, py});
    }
    std::stable_sort(placed.begin(), placed.end(), [&](const Placed& a, const Placed& b) {
        if (a.my != b.my) return a.my < b.my;
        if (a.mx != b.mx) return a.mx < b.mx;
        const int ha = s.chars[size_t(a.idx)].height, hb = s.chars[size_t(b.idx)].height;
        if (ha != hb) return ha < hb;
        // As signed bytes in the original: 128 and lower down go behind 127.
        const int ya = onlyView ? int8_t(a.py) : a.py, yb = onlyView ? int8_t(b.py) : b.py;
        if (ya != yb) return ya < yb;
        return s.chars[size_t(a.idx)].order < s.chars[size_t(b.idx)].order;
    });

    size_t next = 0;
    for (int my = 0; my < 64; ++my) {
        for (int mx = 0; mx < 64; ++mx) {
            const bool cellOn = !onlyView || inView(mx, my);
            const uint8_t* cell = &s.map[size_t((my * 64 + mx) * 4)];
            const bool layer1 = cellOn && cell[1] != 0xFF;
            if (layer1) cubeAt(mx, my, 1, animated(cell[1]));
            const bool hidden = layer1 && cell[1] < 60 && !(s.attrs[cell[1]] & 0x10);
            while (next < placed.size() && placed[next].my == my && placed[next].mx == mx) {
                const Placed& p = placed[next++];
                const auto& c = s.chars[size_t(p.idx)];
                if (p.idx == s.marker && p.py >= 0) {
                    // 0080:4C6F: a beam of colour 0x11 from the top of the view,
                    // columns halving in height away from the centre. None if the
                    // character is above the top (halving a negative never ends).
                    auto column = [&](int x, int len) {
                        for (int y = 0; y <= len; ++y)
                            if (ox + x >= 0 && ox + x < dw && oy + y >= 0 && oy + y < dh) dst[(oy + y) * dw + ox + x] = 0x11;
                    };
                    for (int k = 0, len = p.py; ; ++k, len >>= 1) {
                        column(p.px + 8 - k, len);
                        if ((len >> 1) == 0) break;
                    }
                    for (int k = 1, len = p.py >> 1; len; ++k, len >>= 1) column(p.px + 8 + k, len);
                }
                if (hidden || c.frame == 0xFFFF) continue;
                const uint8_t* src = nullptr;
                if (c.frame < 0) {
                    if (-c.frame < 100) src = mem + s.ideo + (-c.frame) * 256;
                } else if (c.frame < 0xF0) {
                    src = mem + s.men + c.frame * 256;
                } else if (c.frame - 0xF0 < 240) {
                    src = mem + s.men2 + (c.frame - 0xF0) * 256;
                }
                const int shift = (centreSprites && c.frame >= 0) ? spriteShift(mem, s, p.idx) : 0;
                if (src) blit(dst, dw, dh, src, 16, 16, ox + p.px + shift, oy + p.py, c.mirrored);
            }
            if (cellOn && cell[2] != 0xFF) cubeAt(mx, my, 2, animated(cell[2]));
        }
    }
}

int Widescreen::Layout::toOriginalX(int x) const {
    if (!world) return std::clamp(x - pictureX, 0, 319);
    if (panel && x < VIEW_SCREEN_X) return x;
    return std::clamp(x - (viewX - VIEW_SCREEN_X), VIEW_SCREEN_X, 319);
}

int Widescreen::Layout::fromOriginalX(int x) const {
    if (!world) return pictureX + x;
    if (x >= VIEW_SCREEN_X) return x - VIEW_SCREEN_X + viewX;
    return panel ? x : -1;
}

void Widescreen::updateScroll(const ViewSnapshot& s, float dt, Layout& L) {
    // The game recentres by stepping its camera a cell at a time inside one
    // update (0080:5BF0), and scene changes set it outright (791B); both look
    // like a jump. Ease a visual camera toward it instead; snap on big jumps.
    const double tx = s.camX, ty = s.camY;
    if (!smooth_ || !visValid_ || std::abs(tx - visX_) > 8 || std::abs(ty - visY_) > 8) {
        visX_ = tx;
        visY_ = ty;
        velX_ = velY_ = 0;
        visValid_ = true;
    } else {
        // Critically damped spring: velocity carries across the game's steps,
        // so a pan of several steps glides instead of pulsing, and a single
        // recentre settles in ~0.35 s without overshoot.
        const double w = 13.0;
        double t = std::clamp(double(dt), 0.0, 0.1);
        while (t > 0) {
            const double h = std::min(t, 1.0 / 240);
            velX_ += (w * w * (tx - visX_) - 2 * w * velX_) * h;
            velY_ += (w * w * (ty - visY_) - 2 * w * velY_) * h;
            visX_ += velX_ * h;
            visY_ += velY_ * h;
            t -= h;
        }
    }
    // Drawing with camera T at origin o + off looks like camera V at o when
    // off = -(dx-dy)*16, -(dx+dy)*8 with d = V - T (0080:49A9 projection).
    const double dx = visX_ - tx, dy = visY_ - ty;
    L.scrollFx = -(dx - dy) * 16;
    L.scrollFy = -(dx + dy) * 8;
    int sx = int(std::lround(L.scrollFx)), sy = int(std::lround(L.scrollFy));
    if (sx == 0 && sy == 0 && std::abs(velX_) < 0.05 && std::abs(velY_) < 0.05) {
        visX_ = tx;
        visY_ = ty;
        velX_ = velY_ = 0;
        L.scrollFx = L.scrollFy = 0;
    }
    // Look-around: the same spring, in pixels, toward the stick's offset.
    const double gx = std::clamp(double(lookInX_), -1.0, 1.0) * LOOK_X;
    const double gy = std::clamp(double(lookInY_), -1.0, 1.0) * LOOK_Y;
    {
        const double w = 13.0;
        double t = std::clamp(double(dt), 0.0, 0.1);
        while (t > 0) {
            const double h = std::min(t, 1.0 / 240);
            lookVX_ += (w * w * (gx - lookX_) - 2 * w * lookVX_) * h;
            lookVY_ += (w * w * (gy - lookY_) - 2 * w * lookVY_) * h;
            lookX_ += lookVX_ * h;
            lookY_ += lookVY_ * h;
            t -= h;
        }
        if (std::abs(gx - lookX_) < 0.5 && std::abs(gy - lookY_) < 0.5 && std::abs(lookVX_) < 0.5 &&
            std::abs(lookVY_) < 0.5) {
            lookX_ = gx;
            lookY_ = gy;
            lookVX_ = lookVY_ = 0;
        }
    }
    sx -= int(std::lround(lookX_));  // looking right moves the world left
    sy -= int(std::lround(lookY_));
    L.scrollX = sx;
    L.scrollY = sy;
    L.scrollFx -= lookX_;
    L.scrollFy -= lookY_;
}

// Native render of just the original 8x8 view over the game's own backdrop:
// wherever it differs from the game's buffer, the game drew something extra;
// those pixels are kept.
void Widescreen::findExtras(const recomp::Machine& m) {
    const ViewSnapshot& s = m.viewSnapshot();
    std::vector<uint8_t> view8 = s.backdrop;
    renderWorld(view8.data(), VW, VH, 0, 0, const_cast<recomp::Machine&>(m).memory(), s, true);
    mismatch_ = 0;
    for (size_t k = 0; k < extras_.size(); ++k) {
        const bool extra = view8[k] != s.buffer[k];
        extras_[k] = extra ? int16_t(s.buffer[k]) : int16_t(-1);
        mismatch_ += extra;
    }
    extrasSerial_ = s.serial;
}

void Widescreen::rebuild(const recomp::Machine& m, int width, int viewX, int scrollX, int scrollY) {
    const ViewSnapshot& s = m.viewSnapshot();
    const uint8_t* mem = const_cast<recomp::Machine&>(m).memory();

    // 1. Backdrop for the whole width: the frame art's view column, mirrored
    //    tile by tile so the original position gets the unmirrored copy.
    base_.assign(size_t(width) * H, 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < width; ++x) {
            const int u = x - viewX;
            const int tile = u >= 0 ? u / VW : -((VW - 1 - u) / VW);
            int off = u - tile * VW;
            if (tile & 1) off = VW - 1 - off;
            base_[size_t(y * width + x)] = frame_.pixels[size_t(y * 320 + VIEW_SCREEN_X + off)];
        }

    // 2. The whole world, then the extras at the original spot.
    renderWorld(base_.data(), width, H, viewX + scrollX, VIEW_SCREEN_Y + scrollY, mem, s, false, centre_);
    for (int y = 0; y < VH; ++y)
        for (int x = 0; x < VW; ++x) {
            const int16_t c = extras_[size_t(y * VW + x)];
            const int ox = viewX + scrollX + x, oy = VIEW_SCREEN_Y + scrollY + y;
            if (c >= 0 && ox >= 0 && ox < width && oy >= 0 && oy < H) base_[size_t(oy * width + ox)] = uint8_t(c);
        }
    serial_ = s.serial;
    baseWidth_ = width;
    builtScrollX_ = scrollX;
    builtScrollY_ = scrollY;
    builtViewX_ = viewX;
}

bool Widescreen::worldVisible(const recomp::Machine& m, const uint8_t* screen, float dt) {
    const uint32_t serial = m.viewSnapshot().serial;
    if (serial != lastSerialSeen_) { lastSerialSeen_ = serial; viewAge_ = 0; }
    else viewAge_ += std::clamp(double(dt), 0.0, 0.1);  // a stall (window dragged) stops the game too
    if (serial == 0 || viewAge_ > VIEW_TIMEOUT + 1e-4) return false;  // view not being updated (1e-4: rounding)
    // The game's last view must be what's on screen (speech and the pointer
    // cover only part of it); a full-screen picture won't match.
    const auto& buf = m.viewSnapshot().buffer;
    int same = 0, total = 0;
    for (int y = 0; y < VH; y += 2)
        for (int x = 0; x < VW; x += 2, ++total)
            same += screen[(y + VIEW_SCREEN_Y) * 320 + x + VIEW_SCREEN_X] == buf[size_t(y * VW + x)];
    return same * 2 >= total;
}

// A row of the screen from column 64 on, as it is when the view has just been copied.
const uint8_t* Widescreen::expectedRow(const recomp::Machine& m, int y) const {
    const int vy = y - VIEW_SCREEN_Y;
    return vy >= 0 && vy < VH ? m.viewSnapshot().buffer.data() + vy * VW
                              : frame_.pixels.data() + y * 320 + VIEW_SCREEN_X;
}

// The game's view as it would be with nobody speaking.
const std::vector<uint8_t>& Widescreen::viewWithoutBeam(const recomp::Machine& m) {
    const ViewSnapshot& s = m.viewSnapshot();
    if (s.marker < 0) return s.buffer;
    if (noBeamSerial_ == s.serial) return noBeam_;
    if (extrasSerial_ != s.serial) findExtras(m);
    ViewSnapshot silent = s;
    silent.marker = -1;
    noBeam_ = s.backdrop;
    renderWorld(noBeam_.data(), VW, VH, 0, 0, const_cast<recomp::Machine&>(m).memory(), silent, true);
    for (size_t k = 0; k < extras_.size(); ++k)
        if (extras_[k] >= 0) noBeam_[k] = uint8_t(extras_[k]);
    noBeamSerial_ = s.serial;
    return noBeam_;
}

// Pixels the game drew over the view or its frame after copying the view, `shift`
// to the right.
void Widescreen::findOverlays(const recomp::Machine& m, const uint8_t* screen, int shift,
                              const std::vector<int16_t>& speech) {
    int x0 = 320, x1 = 0, y0 = H, y1 = 0;
    for (int y = 0; y < H; ++y) {
        const uint8_t* const expect = expectedRow(m, y);
        const uint8_t* const seen = screen + y * 320 + VIEW_SCREEN_X;
        if (std::memcmp(expect, seen, VW) == 0) continue;  // nearly always
        int16_t* const out = top_.overlays.data() + y * layout_.width + VIEW_SCREEN_X + shift;
        for (int x = 0; x < VW; ++x) {
            if (seen[x] == expect[x]) continue;
            out[x] = int16_t(seen[x]);
            x0 = std::min(x0, x);
            x1 = std::max(x1, x + 1);
            y0 = std::min(y0, y);
            y1 = y + 1;
        }
    }
    if (x1 > x0) top_.box = {VIEW_SCREEN_X + shift + x0, y0, x1 - x0, y1 - y0};
    if (speech.empty()) return;
    top_.speech = true;
    top_.rest = top_.overlays;
    const OnTop::Box& b = top_.box;
    x0 = b.x + b.w, x1 = b.x, y0 = b.y + b.h, y1 = b.y;
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x) {
            int16_t& c = top_.rest[size_t(y * layout_.width + x)];
            if (c < 0) continue;
            const size_t k = size_t(y * 320 + x - shift);
            if (k < speech.size() && speech[k] == c) {
                c = -1;
                continue;
            }
            x0 = std::min(x0, x);
            x1 = std::max(x1, x + 1);
            y0 = std::min(y0, y);
            y1 = y + 1;
        }
    if (x1 > x0) top_.restBox = {x0, y0, x1 - x0, y1 - y0};
}

Widescreen::Layout Widescreen::prepare(const recomp::Machine& m, const uint8_t* screen, int width, float dt,
                                       const std::vector<ScreenPixel>& pointer, const std::vector<int16_t>& speech,
                                       const uint8_t* picture) {
    Layout& L = layout_;
    L = Layout();
    L.width = width = std::max(320, width);
    live_ = worldVisible(m, screen, dt);
    top_.overlays.assign(size_t(width) * H, -1);
    top_.box = top_.restBox = OnTop::Box();
    top_.speech = false;
    top_.pointer.clear();
    uncaptioned_.clear();
    auto placePointer = [&] {
        for (const ScreenPixel& p : pointer) {
            // In 4:3 without the panel too: something else is drawn there.
            if (live_ && hidePanel_ && p.at % 320 < VIEW_SCREEN_X) continue;
            // Of the same colour as the game's view there: as ever, our view shows,
            // which may be a little further on.
            if (L.world && p.at % 320 >= VIEW_SCREEN_X &&
                expectedRow(m, p.at / 320)[p.at % 320 - VIEW_SCREEN_X] == p.colour)
                continue;
            if (const int x = L.fromOriginalX(p.at % 320); x >= 0)
                top_.pointer.push_back({p.at / 320 * width + x, p.colour});
        }
    };
    if (width == 320 || !live_) {
        visValid_ = false;  // entering the world view again starts without a scroll
        lookX_ = lookY_ = lookVX_ = lookVY_ = 0;
        L.pictureX = (width - 320) / 2;
        if (live_ && m.viewSnapshot().buffer.size() == size_t(VW) * VH) findOverlays(m, screen, L.pictureX, speech);
        if (!live_ && picture)
            for (int k = 0; k < int(speech.size()); ++k)
                if (speech[size_t(k)] >= 0)
                    uncaptioned_.push_back({k / 320 * width + L.pictureX + k % 320, picture[k]});
        placePointer();
        return L;
    }
    L.world = true;
    L.viewX = hidePanel_ ? (width - VW) / 2 : VIEW_SCREEN_X + (width - VIEW_SCREEN_X - VW) / 2;
    L.panel = !hidePanel_;
    updateScroll(m.viewSnapshot(), dt, L);
    if (m.viewSnapshot().serial != extrasSerial_) findExtras(m);
    findOverlays(m, screen, L.viewX - VIEW_SCREEN_X, speech);
    placePointer();
    return L;
}

void Widescreen::paint(const recomp::Machine& m, const uint8_t* screen, uint8_t* out, Without without) {
    const Layout& L = layout_;
    const int width = L.width;
    if (!L.world) {
        std::memset(out, 0, size_t(width) * H);
        for (int y = 0; y < H; ++y) std::memcpy(out + y * width + L.pictureX, screen + y * 320, 320);
        if (without.speech)
            for (const ScreenPixel& p : uncaptioned_) out[p.at] = p.colour;
        if (without.speech && live_) {
            if (top_.speech)  // what is beneath the bubble
                for (int y = top_.box.y; y < top_.box.y + top_.box.h; ++y)
                    for (int x = top_.box.x; x < top_.box.x + top_.box.w; ++x)
                        if (const size_t k = size_t(y * width + x); top_.overlays[k] >= 0 && top_.rest[k] < 0)
                            out[k] = expectedRow(m, y)[x - L.pictureX - VIEW_SCREEN_X];
            if (m.viewSnapshot().marker >= 0) {
                const std::vector<uint8_t>& with = m.viewSnapshot().buffer;
                const std::vector<uint8_t>& view = viewWithoutBeam(m);
                for (int y = 0; y < VH; ++y)
                    for (int x = 0; x < VW; ++x)
                        if (const size_t k = size_t(y * VW + x); view[k] != with[k]) {
                            uint8_t& p = out[(VIEW_SCREEN_Y + y) * width + L.pictureX + VIEW_SCREEN_X + x];
                            if (p == with[k]) p = view[k];  // else the game drew something over it
                        }
            }
        }
        if (!without.pointer)
            for (const ScreenPixel& p : top_.pointer) out[p.at] = p.colour;
        return;
    }
    if (m.viewSnapshot().serial != serial_ || baseWidth_ != width || L.scrollX != builtScrollX_ ||
        L.scrollY != builtScrollY_ || L.viewX != builtViewX_)
        rebuild(m, width, L.viewX, L.scrollX, L.scrollY);
    std::memcpy(out, base_.data(), base_.size());
    paintOverlays(out, screen, without);
}

void Widescreen::paintOverlays(uint8_t* out, const uint8_t* screen, Without without) const {
    const int width = layout_.width;
    // Left panel straight from the game (unless something replaces it).
    if (layout_.panel && !without.panel)
        for (int y = 0; y < H; ++y) std::memcpy(out + y * width, screen + y * 320, VIEW_SCREEN_X);
    const OnTop::Box& b = top_.boxOf(without.speech);
    const std::vector<int16_t>& overlays = top_.over(without.speech);
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x)
            if (const int16_t c = overlays[size_t(y * width + x)]; c >= 0) out[y * width + x] = uint8_t(c);
    if (!without.pointer)
        for (const ScreenPixel& p : top_.pointer) out[p.at] = p.colour;
}

}  // namespace rh

#include "scenedraw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>

#include "report.h"
#include "video.h"

namespace rh {

using recomp::ViewSnapshot;

namespace {
constexpr int H = 200;
constexpr int VW = ViewSnapshot::VW, VH = ViewSnapshot::VH;
constexpr int VIEW_X = 64, VIEW_Y = 16;  // of the view on the original screen

// All sprites share one texture, so SDL can draw the whole scene in one go:
// two rows of cubes, then every 16x16 frame beside its mirror image. (Mirrored
// copies rather than SDL's flip: scaled up, that isn't pixel-exact in the software renderer.)
constexpr int CUBES = 60, MEN = 480, ICONS = 100;
constexpr int ATLAS_W = 1024, CUBE_ROW = ATLAS_W / 32, FRAME_ROW = ATLAS_W / 16;
constexpr int FRAMES_Y = (CUBES + CUBE_ROW - 1) / CUBE_ROW * 32;
constexpr int ATLAS_H = FRAMES_Y + ((MEN + ICONS) * 2 + FRAME_ROW - 1) / FRAME_ROW * 16;

SDL_Rect atlasRect(Art art, int index, bool mirrored) {
    if (art == Art::Cube) return {index % CUBE_ROW * 32, index / CUBE_ROW * 32, 32, 32};
    const int cell = ((art == Art::Icon ? MEN : 0) + index) * 2 + (mirrored ? 1 : 0);
    return {cell % FRAME_ROW * 16, FRAMES_Y + cell / FRAME_ROW * 16, 16, 16};
}

// The game's sheets one after another: cubes, MEN, MEN2, icons.
std::vector<uint8_t> gatherArt(const uint8_t* mem, const ViewSnapshot& s) {
    std::vector<uint8_t> art;
    art.reserve(CUBES * 1024 + (MEN + ICONS) * 256);
    auto add = [&](uint32_t at, int size) { art.insert(art.end(), mem + at, mem + at + size); };
    add(s.cubes, CUBES * 1024);
    add(s.men, MEN / 2 * 256);
    add(s.men2, MEN / 2 * 256);
    add(s.ideo, ICONS * 256);
    return art;
}

std::vector<uint32_t> paintAtlas(const std::vector<uint8_t>& art, const std::array<uint32_t, 256>& argb) {
    std::vector<uint32_t> px(size_t(ATLAS_W) * ATLAS_H, 0);
    const uint8_t* src = art.data();
    auto add = [&](Art kind, int index, bool mirrored) {
        const SDL_Rect r = atlasRect(kind, index, mirrored);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                if (const uint8_t c = src[y * r.w + (mirrored ? r.w - 1 - x : x)])
                    px[size_t((r.y + y) * ATLAS_W + r.x + x)] = argb[c];
    };
    for (int i = 0; i < CUBES; ++i, src += 1024) add(Art::Cube, i, false);
    for (int i = 0; i < MEN + ICONS; ++i, src += 256)
        for (const bool mirrored : {false, true}) add(i < MEN ? Art::Man : Art::Icon, i < MEN ? i : i - MEN, mirrored);
    return px;
}

// Where a piece's full-colour version is kept.
constexpr size_t HD_BACKDROP = CUBES + MEN + ICONS, HD_SLOTS = HD_BACKDROP + 1;
size_t hdSlot(Art art, int index) {
    return size_t(art == Art::Cube ? index : art == Art::Man ? CUBES + index : CUBES + MEN + index);
}

// Of a character picture, as cache_ numbers them.
size_t slotOf(int id) { return id < MEN ? size_t(CUBES + id) : HD_SLOTS + size_t(id - MEN); }
int cacheId(size_t slot) { return int(slot < HD_SLOTS ? slot - CUBES : slot - HD_SLOTS + MEN); }
bool isMan(size_t slot) { return slot >= HD_SLOTS || (slot >= size_t(CUBES) && slot < size_t(CUBES + MEN)); }
static_assert(MEN == ArtCache::FRAMES);

// The frames of each view, before the in-betweens.
constexpr int KEYS = MEN * VIEWS;
int keyId(View view, int frame) { return int(view) * MEN + frame; }
View viewOfKey(int id) { return View(id / MEN); }

std::vector<uint32_t> argbPixels(const Image& img) {
    std::vector<uint32_t> px(size_t(img.w) * size_t(img.h));
    const uint8_t* src = img.rgba.data();
    for (uint32_t& c : px) {
        c = uint32_t(src[3]) << 24 | uint32_t(src[0]) << 16 | uint32_t(src[1]) << 8 | src[2];
        src += 4;
    }
    return px;
}
}  // namespace

SceneDraw::SceneDraw(SDL_Renderer* renderer) : renderer_(renderer), hd_(HD_SLOTS) {
    ok_ = supported_ = renderer_ && SDL_RenderTargetSupported(renderer_);
    if (!ok_) logLine("Graphics: the driver has no render targets, using the classic renderer");
}

SDL_Color SceneDraw::dimming(const Palette& pal, const Palette& usual) {
    uint32_t now[3] = {}, full[3] = {};
    for (size_t i = 0; i < pal.rgb.size(); ++i) {
        now[i % 3] += pal.rgb[i];
        full[i % 3] += usual.rgb[i];
    }
    auto ratio = [&](int c) {
        return now[c] >= full[c] ? uint8_t(255) : uint8_t((now[c] * 255 + full[c] / 2) / full[c]);
    };
    return {ratio(0), ratio(1), ratio(2), 255};
}

void SceneDraw::devicesReset() {
    canvas_.reset();
    ui_.reset();
    over_.reset();
    dropHd(0, hd_.size());
    cache_.clear();
    machineRestarted();
}

void SceneDraw::targetsReset() {
    canvas_.reset();
    ok_ = supported_;
}

void SceneDraw::machineRestarted() {
    atlas_.reset();  // without it, the next draw reads the game's art afresh
    backdrop_.reset();
    extras_.reset();
    for (HdPiece& hd : hd_)  // give the textures the driver refused another try
        if (!hd.texture) hd.tried = false;
    cache_.retry();
    hdFailed_ = betweensFailed_ = false;
    ok_ = supported_;
}

void SceneDraw::setArtPack(ArtPack* pack) {
    if (pack && pack != hdFrom_) {
        changes_.clear();
        size_t slots = slotOf(KEYS);
        for (const ArtPack::Change& c : pack->changes()) {
            changes_.push_back({c.from, c.to, c.count, c.view, slots});
            slots += size_t(c.count);
        }
        dropHd(0, hd_.size());
        hd_.resize(slots);
        hdFrom_ = pack;
        startCache();
    }
    pack_ = pack;  // textures stay when it's switched off, ready for its return
}

void SceneDraw::startCache() {
    std::vector<bool> frames(size_t(KEYS), false);
    for (int i = 0; i < KEYS; ++i) frames[size_t(i)] = hdFrom_->hasMan(i % MEN, viewOfKey(i));
    cache_.reset(frames, hdFrom_->changes(), artLimit_ / MAN_BYTES);
    betweensFailed_ = false;
}

void SceneDraw::setArtLimit(size_t bytes) {
    artLimit_ = bytes;
    cache_.setLimit(bytes / MAN_BYTES);
}

void SceneDraw::dropHd(size_t from, size_t count) {
    for (size_t i = from; i < from + count; ++i) hd_[i] = HdPiece();
    hdFailed_ = false;
}

// The frame a character is at: the one for his heading if the pack has a file for
// it, loaded or not, else the ordinary one. As cache_ numbers them.
int SceneDraw::keyOf(const Piece& p) const {
    if (pack_ && p.heading != Heading::None && p.front >= 0)
        if (const int id = keyId(viewOf(p.heading), p.front); cache_.has(id)) return id;
    return p.index;
}

// The step or change of frame a character is in the middle of, if the pack has pictures for it.
SceneDraw::Playing SceneDraw::playingOf(const Piece& p) const {
    if (!pack_ || p.art != Art::Man) return {nullptr, 1};
    auto find = [&](View view, int from, int to, double progress) -> const Change* {
        if (from < 0 || progress >= 1) return nullptr;
        const auto wanted = std::tuple(view, from, to);
        const auto at = std::lower_bound(changes_.begin(), changes_.end(), wanted,
                                         [](const Change& c, const std::tuple<View, int, int>& w) {
                                             return std::tuple(c.view, c.from, c.to) < w;
                                         });
        return at != changes_.end() && std::tuple(at->view, at->from, at->to) == wanted ? &*at : nullptr;
    };
    const View view = viewOfKey(keyOf(p));
    const int now = view == View::Own ? p.index : p.front;
    if (const Change* const step = find(view, now, now, p.step)) return {step, p.step};
    // For a heading only if it has both frames. A turn away or back is no change there.
    if (view != View::Own && p.from >= 0 && cache_.has(keyId(view, p.frontFrom)))
        return {p.frontFrom == p.front ? nullptr : find(view, p.frontFrom, p.front, p.progress), p.progress};
    return {find(View::Own, p.from, p.index, p.progress), p.progress};
}

SceneDraw::Shown SceneDraw::pictureOf(const Piece& p) const {
    const int key = p.art == Art::Man ? keyOf(p) : 0;
    const View view = viewOfKey(key);
    const size_t slot = p.art == Art::Man ? slotOf(key) : hdSlot(p.art, p.index);
    SDL_Texture* const own = hdTexture(slot);
    auto frame = [&](Heading of, int number, int index) {
        const size_t at = slotOf(keyId(viewOf(of), number));
        return Shown{hdTexture(at), index, at, of};
    };
    auto headingOf = [&](View of) { return of == View::Own ? Heading::None : p.heading; };
    const auto [change, progress] = playingOf(p);
    if (change) {
        const int n = inBetween(progress, change->count);
        if (n >= 1 && n <= change->count) {
            const size_t between = change->slot + size_t(n - 1);
            if (SDL_Texture* const hd = hdTexture(between)) return {hd, p.index, between, headingOf(change->view)};
        }
        // One of the two frames: the nearer, unless only the other is painted.
        const Shown from = frame(headingOf(change->view), change->from, change->view == View::Own ? change->from : p.index);
        if (from.hd && (progress < 0.5 || !own)) return from;
    }
    // Not in yet: better the picture before it than the game's art.
    // The same for the ordinary frame in place of a heading's bad one.
    if (!own && p.art == Art::Man && (awaited(key) || (view != View::Own && awaited(p.index)))) {
        if (view != View::Own && p.frontBefore >= 0 && awaited(key))
            if (const Shown before = frame(p.heading, p.frontBefore, p.before); before.hd) return before;
        if (view != View::Own)
            if (const Shown ordinary = frame(Heading::None, p.index, p.index); ordinary.hd) return ordinary;
        if (p.before >= 0)
            if (const Shown before = frame(Heading::None, p.before, p.before); before.hd) return before;
        // After a turn, what showed the way he went until now.
        if (p.headingBefore != Heading::None)
            for (const int number : {p.frontFrom, p.front, p.frontBefore})
                if (number >= 0)
                    if (const Shown before = frame(p.headingBefore, number, p.index); before.hd) return before;
    }
    // The game's art has no pictures for headings.
    if (!own && change && change->view == View::Own && progress < 0.5)
        return {nullptr, change->from, hdSlot(Art::Man, change->from)};
    if (!own && view != View::Own) return frame(Heading::None, p.index, p.index);
    return {own, p.index, slot, headingOf(view)};
}

void SceneDraw::markDrawn(const Shown& shown) {
    if (shown.hd && isMan(shown.slot)) cache_.drawn(cacheId(shown.slot));
}

void SceneDraw::loadHd(const std::vector<Piece>& pieces) {
    if (!pack_ || hdFailed_) return;
    const Uint64 start = SDL_GetPerformanceCounter();
    const double limit = artBudget_ * double(SDL_GetPerformanceFrequency());
    bool worked = false;  // a file was read, not just found missing
    auto timeIsUp = [&] { return worked && double(SDL_GetPerformanceCounter() - start) >= limit; };
    auto read = [&](auto&& ask) {
        const int problems = pack_->problems();
        const Image* img = ask();
        worked = worked || img || pack_->problems() != problems;
        return img;
    };
    auto keep = [&](HdPiece& hd, const Image* img, bool between) {
        if (!upload(hd.texture, img->w, img->h, SDL_BLENDMODE_BLEND, argbPixels(*img)) ||
            SDL_SetTextureScaleMode(hd.texture.get(), SDL_ScaleModeLinear) != 0) {
            logLine((std::string("Art pack: ") + SDL_GetError() +
                     (between ? ", loading no more in-betweens" : ", using the original art for the rest")).c_str());
            hd.texture.reset();
            (between ? betweensFailed_ : hdFailed_) = true;  // pieces still to come into view matter more
        }
    };
    auto load = [&](size_t slot, auto&& ask) {
        HdPiece& hd = hd_[slot];
        if (hd.tried || hdFailed_ || timeIsUp()) return;
        hd.tried = true;
        if (const Image* const img = read(ask)) keep(hd, img, false);
    };
    // False if there is no more time or room.
    auto loadMan = [&](int id, bool inView, auto&& ask) {
        const bool between = id >= KEYS;
        if (!cache_.pending(id)) return true;
        if (hdFailed_ || timeIsUp()) return false;
        if (between && betweensFailed_) {
            cache_.failed(id);
            return true;
        }
        int drop = -1;
        if (!cache_.makeRoom(id, inView, drop)) return false;
        const Image* const img = read(ask);
        if (!img) {  // a bad file pushes nothing out
            cache_.failed(id);
            return true;
        }
        if (drop >= 0) {
            hd_[slotOf(drop)] = HdPiece();
            cache_.dropped(drop);
        }
        HdPiece& hd = hd_[slotOf(id)];
        keep(hd, img, between);
        if (hd.texture) cache_.loaded(id);
        else cache_.failed(id);
        return true;
    };
    auto askMan = [&](int id) { return [this, id] { return pack_->man(id % MEN, viewOfKey(id)); }; };
    auto loadBetween = [&](const Change& c, int n, bool inView) {
        return loadMan(cacheId(c.slot) + n - 1, inView, [&] { return pack_->between(c.from, c.to, n, c.view); });
    };

    // What is on screen now must not make room for something else.
    for (const Piece& p : pieces) {
        if (p.kind != Piece::Sprite || p.art != Art::Man) continue;
        cache_.drawn(keyOf(p));
        if (const Change* const c = playingOf(p).change) {
            cache_.drawn(keyId(c->view, c->from));
            cache_.playing(cacheId(c->slot), c->count);
        }
        markDrawn(pictureOf(p));
    }
    load(HD_BACKDROP, [&] { return pack_->backdrop(); });
    for (const Piece& p : pieces) {
        if (p.kind != Piece::Sprite) continue;
        if (p.art == Art::Man) {
            const int key = keyOf(p);
            loadMan(key, true, askMan(key));
            if (key != p.index && !hdTexture(slotOf(key))) loadMan(p.index, true, askMan(p.index));  // a bad file
            if (const Change* const c = playingOf(p).change) {
                const int from = keyId(c->view, c->from);
                loadMan(from, true, askMan(from));
            }
        } else {
            load(hdSlot(p.art, p.index),
                 [&] { return p.art == Art::Cube ? pack_->cube(season_, p.index) : pack_->icon(p.index); });
        }
    }
    // Then the in-betweens that are playing, the ones to show now first.
    for (const bool now : {true, false})
        for (const Piece& p : pieces) {
            if (p.kind != Piece::Sprite) continue;
            const auto [c, progress] = playingOf(p);
            if (!c) continue;
            const int due = inBetween(progress, c->count);
            for (int n = 1; n <= c->count; ++n)
                if (!now || n == due) loadBetween(*c, n, true);
        }
    for (int id; (id = cache_.next()) >= 0;) {
        if (id < KEYS) {
            if (!loadMan(id, false, askMan(id))) break;
            continue;
        }
        const auto after = std::upper_bound(changes_.begin(), changes_.end(), slotOf(id),
                                            [](size_t s, const Change& c) { return s < c.slot; });
        const Change& c = *std::prev(after);
        if (!loadBetween(c, int(slotOf(id) - c.slot) + 1, false)) break;
    }
    if (worked) pack_->freeImages();  // the textures hold them now
}

void SceneDraw::fail() {
    logLine((std::string("Graphics: ") + SDL_GetError() + ", using the classic renderer").c_str());
    devicesReset();
    ok_ = false;
}

SDL_Point SceneDraw::viewOrigin(const Widescreen::Layout& layout) {
    return {layout.viewX * SX + int(std::lround(SX * layout.scrollFx)),
            VIEW_Y * SY + int(std::lround(SY * layout.scrollFy))};
}

bool SceneDraw::makeTexture(Texture& t, SDL_TextureAccess access, int w, int h, SDL_BlendMode blend) {
    t.reset();  // before making the new one: a canvas is 9 MB
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(renderer_, &info) != 0) return false;
    // 0 = no limit given
    if ((info.max_texture_width > 0 && w > info.max_texture_width) ||
        (info.max_texture_height > 0 && h > info.max_texture_height)) {
        SDL_SetError("a %dx%d canvas is too large for the driver", w, h);
        return false;
    }
    t.reset(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, access, w, h));
    return t && SDL_SetTextureBlendMode(t.get(), blend) == 0 &&
           SDL_SetTextureScaleMode(t.get(), SDL_ScaleModeNearest) == 0;
}

bool SceneDraw::upload(Texture& t, int w, int h, SDL_BlendMode blend, const std::vector<uint32_t>& pixels) {
    if (!t && !makeTexture(t, SDL_TEXTUREACCESS_STATIC, w, h, blend)) return false;
    return SDL_UpdateTexture(t.get(), nullptr, pixels.data(), w * 4) == 0;
}

bool SceneDraw::resize(int width) {
    if (canvas_ && ui_ && width == width_) return true;
    width_ = width;
    over_.reset();
    return makeTexture(canvas_, SDL_TEXTUREACCESS_TARGET, width * SX, H * SY, SDL_BLENDMODE_NONE) &&
           makeTexture(ui_, SDL_TEXTUREACCESS_STREAMING, width, H, SDL_BLENDMODE_BLEND);
}

bool SceneDraw::updateArt(const recomp::Machine& m, const std::vector<int16_t>& extras, const Picture& frameArt,
                          const Palette& pal) {
    const ViewSnapshot& s = m.viewSnapshot();
    const bool newPalette = pal.rgb != artPal_.rgb;
    // The game loads a season's cubes over the old ones: look at its art only
    // along with the view it was drawn for, never half way through a load.
    const bool newView = !atlas_ || s.serial != artSerial_;
    bool newArt = false;
    if (newView) {
        std::vector<uint8_t> art = gatherArt(const_cast<recomp::Machine&>(m).memory(), s);
        newArt = art != art_;
        if (newArt) art_ = std::move(art);
        if (season_ != m.season()) {
            season_ = m.season();
            dropHd(0, CUBES);
        }
    }
    const std::array<uint32_t, 256> argb = argbColours(pal);
    if ((!atlas_ || newArt || newPalette) &&
        !upload(atlas_, ATLAS_W, ATLAS_H, SDL_BLENDMODE_BLEND, paintAtlas(art_, argb)))
        return false;
    if (!backdrop_ || newPalette) {  // the frame art's view column and its mirror image
        std::vector<uint32_t> px(size_t(VW) * 2 * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < VW; ++x)
                px[size_t(y * VW * 2 + x)] = px[size_t(y * VW * 2 + VW * 2 - 1 - x)] =
                    argb[frameArt.pixels[size_t(y * 320 + VIEW_X + x)]];
        if (!upload(backdrop_, VW * 2, H, SDL_BLENDMODE_NONE, px)) return false;
    }
    if (!extras_ || newView || newPalette) {
        std::vector<uint32_t> px(extras.size(), 0);
        for (size_t k = 0; k < extras.size(); ++k)
            if (extras[k] >= 0) px[k] = argb[size_t(extras[k])];
        anyExtras_ = std::any_of(extras.begin(), extras.end(), [](int16_t c) { return c >= 0; });
        if (!upload(extras_, VW, VH, SDL_BLENDMODE_BLEND, px)) return false;
    }
    artPal_ = pal;
    artSerial_ = s.serial;
    return true;
}

bool SceneDraw::updateUi(const Palette& pal, const uint8_t* ui, const uint8_t* uiMask) {
    const std::array<uint32_t, 256> argb = argbColours(pal);
    std::vector<uint32_t> px(size_t(width_) * H, 0);
    for (size_t k = 0; k < px.size(); ++k)
        if (!uiMask || uiMask[k]) px[k] = argb[ui[k]];
    return SDL_UpdateTexture(ui_.get(), nullptr, px.data(), width_ * 4) == 0;
}

SDL_Texture* SceneDraw::draw(const recomp::Machine& m, const std::vector<Piece>& pieces,
                             const Widescreen::Layout& layout, const std::vector<int16_t>& extras,
                             const Picture& frameArt, const Palette& pal, const uint8_t* ui, const uint8_t* uiMask) {
    if (!ok_) return nullptr;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    if (!resize(layout.width) || !updateArt(m, extras, frameArt, pal) || (ui && !updateUi(pal, ui, uiMask))) {
        fail();
        return nullptr;
    }
    loadHd(pieces);
    if (SDL_SetRenderTarget(renderer_, canvas_.get()) != 0) {
        fail();
        return nullptr;
    }
    const SDL_Color dim = dimming(pal, frameArt.palette);
    // At its own size in whole pixels, flipping is exact in SDL's renderers.
    auto copyHd = [&](SDL_Texture* t, const SDL_Rect& src, const SDL_Rect& dst, bool mirrored = false) {
        return SDL_SetTextureColorMod(t, dim.r, dim.g, dim.b) == 0 &&
               SDL_RenderCopyEx(renderer_, t, &src, &dst, 0, nullptr,
                                mirrored ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE) == 0;
    };
    waiting_ = tilesWaiting_ = 0;

    // Backdrop: the original view column at its place, mirrored tile by tile
    // to both sides. It covers the whole canvas, so there's nothing to clear
    // unless a full-colour one has see-through parts.
    bool drawn = true;
    SDL_Texture* const hdBackdrop = hdTexture(HD_BACKDROP);
    if (hdBackdrop) {
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
        drawn &= SDL_RenderClear(renderer_) == 0;
    }
    for (int tile = -((layout.viewX + VW - 1) / VW); layout.viewX + tile * VW < layout.width; ++tile) {
        const SDL_Rect src{tile & 1 ? VW : 0, 0, VW, H};
        const SDL_Rect dst{(layout.viewX + tile * VW) * SX, 0, VW * SX, H * SY};
        if (hdBackdrop) drawn &= copyHd(hdBackdrop, {0, 0, VW * SX, H * SY}, dst, tile & 1);
        else drawn &= SDL_RenderCopy(renderer_, backdrop_.get(), &src, &dst) == 0;
    }

    const SDL_Color beam{pal.rgb[0x11 * 3], pal.rgb[0x11 * 3 + 1], pal.rgb[0x11 * 3 + 2], 255};
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, beam.r, beam.g, beam.b, beam.a);
    for (const Piece& p : pieces) {
        SDL_Rect dst{p.x, p.y, p.w, p.h};
        if (p.kind == Piece::Beam) {
            drawn &= SDL_RenderFillRect(renderer_, &dst) == 0;
            continue;
        }
        const Shown shown = pictureOf(p);
        if (shown.hd) {
            const bool ordinary = shown.heading == Heading::None;
            if (!ordinary) dst.x = shown.heading == p.heading ? p.headingX : p.beforeX;
            drawn &= copyHd(shown.hd, {0, 0, p.w, p.h}, dst, ordinary ? p.mirrored : shown.heading == Heading::Left);
            if (p.art == Art::Man) markDrawn(shown);
            continue;
        }
        if (p.art == Art::Cube && pack_ && !hdFailed_ && !hd_[hdSlot(p.art, p.index)].tried) ++tilesWaiting_;
        if (p.art == Art::Man && (awaited(keyOf(p)) || awaited(p.index) || awaited(shown.index))) ++waiting_;
        const SDL_Rect src = atlasRect(p.art, shown.index, p.mirrored);
        drawn &= SDL_RenderCopy(renderer_, atlas_.get(), &src, &dst) == 0;
    }

    if (anyExtras_) {
        const SDL_Point at = viewOrigin(layout);
        const SDL_Rect dst{at.x, at.y, VW * SX, VH * SY};
        drawn &= SDL_RenderCopy(renderer_, extras_.get(), nullptr, &dst) == 0;
    }
    if (ui) drawn &= SDL_RenderCopy(renderer_, ui_.get(), nullptr, nullptr) == 0;
    // SDL only queues all this: drawn now, a refusal still shows here.
    drawn &= SDL_RenderFlush(renderer_) == 0;
    drawn &= SDL_SetRenderTarget(renderer_, before) == 0;
    if (!drawn) {
        fail();
        return nullptr;
    }
    return canvas_.get();
}

SDL_Texture* SceneDraw::drawFrame(const uint8_t* frame, int width, const Palette& pal) {
    if (!ok_) return nullptr;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    bool drawn = resize(width) && updateUi(pal, frame, nullptr) && SDL_SetRenderTarget(renderer_, canvas_.get()) == 0;
    if (drawn) {
        drawn = SDL_RenderCopy(renderer_, ui_.get(), nullptr, nullptr) == 0;
        drawn &= SDL_RenderFlush(renderer_) == 0;
        drawn &= SDL_SetRenderTarget(renderer_, before) == 0;
    }
    if (!drawn) {
        fail();
        return nullptr;
    }
    return canvas_.get();
}

bool SceneDraw::drawOver(const SDL_Rect& part, const std::vector<int16_t>& overlays, const Palette& pal) {
    if (!ok_ || !canvas_) return false;
    const SDL_Rect whole{0, 0, width_, H};
    SDL_Rect r;
    if (overlays.size() != size_t(width_) * H || !SDL_IntersectRect(&part, &whole, &r)) return true;
    auto at = [&](int x, int y) { return overlays[size_t((r.y + y) * width_ + r.x + x)]; };
    const std::array<uint32_t, 256> argb = argbColours(pal);
    std::vector<uint32_t> px(size_t(r.w) * size_t(r.h), 0);
    bool any = false;
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x)
            if (const int16_t c = at(x, y); c >= 0) {
                px[size_t(y * r.w + x)] = argb[size_t(c)];
                any = true;
            }
    if (!any) return true;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    const SDL_Rect dst{r.x * SX, r.y * SY, r.w * SX, r.h * SY};
    bool drawn = (over_ || makeTexture(over_, SDL_TEXTUREACCESS_STREAMING, width_, H, SDL_BLENDMODE_BLEND)) &&
                 SDL_UpdateTexture(over_.get(), &r, px.data(), r.w * 4) == 0 &&
                 SDL_SetRenderTarget(renderer_, canvas_.get()) == 0;
    if (drawn) {
        drawn = SDL_RenderCopy(renderer_, over_.get(), &r, &dst) == 0;
        drawn &= SDL_RenderFlush(renderer_) == 0;
        drawn &= SDL_SetRenderTarget(renderer_, before) == 0;
    }
    if (!drawn) fail();
    return drawn;
}

bool SceneDraw::shrunk(const SDL_Rect& part, int w, int h, Image& out) {
    if (!ok_ || !canvas_) return false;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    // By halves, then the rest: smooth scaling looks at two pixels each way only.
    Texture from, to;
    SDL_Rect src = part;
    bool done = true;
    for (;;) {
        const int nw = std::max(w, src.w / 2), nh = std::max(h, src.h / 2);
        SDL_Texture* const t = from ? from.get() : canvas_.get();
        done = SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear) == 0 &&
               makeTexture(to, SDL_TEXTUREACCESS_TARGET, nw, nh, SDL_BLENDMODE_NONE) &&
               SDL_SetRenderTarget(renderer_, to.get()) == 0 && SDL_RenderCopy(renderer_, t, &src, nullptr) == 0;
        src = {0, 0, nw, nh};
        if (done && (nw > w || nh > h)) from = std::move(to);
        else break;
    }
    if (done) {
        out.w = w;
        out.h = h;
        out.rgba.resize(size_t(w) * size_t(h) * 4);
        done = SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_RGBA32, out.rgba.data(), w * 4) == 0;
        for (size_t k = 3; k < out.rgba.size(); k += 4) out.rgba[k] = 255;
    }
    return SDL_SetRenderTarget(renderer_, before) == 0 && done;
}

bool SceneDraw::drawPixels(const std::vector<ScreenPixel>& pixels, const Palette& pal) {
    if (pixels.empty()) return true;
    if (!ok_ || !canvas_) return false;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    bool drawn = SDL_SetRenderTarget(renderer_, canvas_.get()) == 0 &&
                 SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE) == 0;
    for (const ScreenPixel& p : pixels) {
        const uint8_t* const c = pal.rgb.data() + p.colour * 3;
        const SDL_Rect dst{p.at % width_ * SX, p.at / width_ * SY, SX, SY};
        drawn = drawn && SDL_SetRenderDrawColor(renderer_, c[0], c[1], c[2], 255) == 0 &&
                SDL_RenderFillRect(renderer_, &dst) == 0;
    }
    drawn &= SDL_RenderFlush(renderer_) == 0;
    drawn &= SDL_SetRenderTarget(renderer_, before) == 0;
    if (!drawn) fail();
    return drawn;
}

}  // namespace rh

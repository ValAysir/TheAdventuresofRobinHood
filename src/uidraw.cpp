#include "uidraw.h"

#include <algorithm>
#include <iterator>
#include <vector>

#include "report.h"

namespace rh {

void UiDraw::devicesReset() {
    pictures_.clear();
    lines_.clear();
    pixels_.clear();
    std::fill(std::begin(whole_), std::end(whole_), false);
    ok_ = true;
}

int UiDraw::textWidth(const std::string& words, int size) {
    const UiFont* const font = art_.font();
    return font ? font->width(words, size) : 0;
}

UiDraw::Texture UiDraw::upload(int w, int h, const uint32_t* argb) {
    Texture t(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h));
    ++made_;
    if (!t || SDL_SetTextureBlendMode(t.get(), SDL_BLENDMODE_BLEND) != 0 ||
        SDL_SetTextureScaleMode(t.get(), SDL_ScaleModeLinear) != 0 ||
        SDL_UpdateTexture(t.get(), nullptr, argb, w * 4) != 0)
        t.reset();
    return t;
}

UiDraw::Texture UiDraw::upload(const Image& img) {
    std::vector<uint32_t> px(size_t(img.w) * size_t(img.h));
    const uint8_t* src = img.rgba.data();
    for (uint32_t& c : px) {
        c = uint32_t(src[3]) << 24 | uint32_t(src[0]) << 16 | uint32_t(src[1]) << 8 | src[2];
        src += 4;
    }
    return upload(img.w, img.h, px.data());
}

void UiDraw::refused() {
    if (ok_) logLine((std::string("Graphics: ") + SDL_GetError() + ", using the original interface").c_str());
    ok_ = false;
}

bool UiDraw::giveUp(const std::string& what, const std::string& why) {
    if (!givenUp_.insert(what).second) return true;
    if (!why.empty()) logLine(("Interface: " + what + ": " + why + ", leaving it out").c_str());
    return false;
}

bool UiDraw::ready(UiGroup group) {
    if (!ok_) return false;
    // First, as it lets go of the pictures has() has read when it is done.
    if (group != UiGroup::Base && group != UiGroup::Pointer && !ready(UiGroup::Base)) return false;
    if (!art_.has(group)) return false;
    bool& whole = whole_[size_t(group)];
    if (whole) return true;
    const int before = made_;
    whole = true;
    for (const UiPiece& p : uiPieces())
        if (std::find(p.groups.begin(), p.groups.end(), group) != p.groups.end())
            whole = whole && (picture(p) || (p.optional && ok_));
    if (made_ != before) art_.release();  // the textures hold them now
    return whole;
}

bool UiDraw::hasPicture(const std::string& name) {
    const UiPiece* const piece = UiArt::piece(name);
    return piece && ok_ && picture(*piece);
}

SDL_Texture* UiDraw::memory(const std::shared_ptr<const Image>& img) {
    Texture& t = pixels_[img];
    if (!t) t = upload(*img);
    if (!t) refused();
    return t.get();
}

SDL_Texture* UiDraw::picture(const UiPiece& piece) {
    Texture& t = pictures_[piece.name];
    if (t) return t.get();
    const Image* const img = art_.image(piece);
    if (!img) return nullptr;
    t = upload(*img);
    if (!t) refused();
    return t.get();
}

UiDraw::Line* UiDraw::line(const std::string& words, int size) {
    const auto key = std::make_pair(words, size);
    const auto found = lines_.find(key);
    if (found != lines_.end()) return &found->second;
    const UiFont* const font = art_.font();
    if (!font) return nullptr;
    const UiFont::Line drawn = font->draw(words, size);
    Line line;
    line.at = {drawn.left, drawn.top, drawn.w, drawn.h};
    if (drawn.w > 0) {
        std::vector<uint32_t> px(drawn.alpha.size());
        for (size_t k = 0; k < px.size(); ++k) px[k] = uint32_t(drawn.alpha[k]) << 24 | 0xFFFFFF;
        line.texture = upload(drawn.w, drawn.h, px.data());
        if (!line.texture) {
            refused();
            return nullptr;
        }
    }
    return &(lines_[key] = std::move(line));
}

// The corners as they are, the edges stretched one way, the middle both ways. A
// plate too small for its corners has smaller ones.
bool UiDraw::copyPlate(SDL_Texture* t, const UiPiece& piece, const SDL_Rect& at) {
    const int bx = std::min(piece.borderX, at.w / 2), by = std::min(piece.borderY, at.h / 2);
    const int sx[4] = {0, piece.borderX, piece.w - piece.borderX, piece.w};
    const int sy[4] = {0, piece.borderY, piece.h - piece.borderY, piece.h};
    const int dx[4] = {at.x, at.x + bx, at.x + at.w - bx, at.x + at.w};
    const int dy[4] = {at.y, at.y + by, at.y + at.h - by, at.y + at.h};
    bool drawn = true;
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            const SDL_Rect src{sx[i], sy[j], sx[i + 1] - sx[i], sy[j + 1] - sy[j]};
            const SDL_Rect dst{dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j]};
            if (dst.w > 0 && dst.h > 0) drawn &= SDL_RenderCopy(renderer_, t, &src, &dst) == 0;
        }
    return drawn;
}

// Row by row: SDL has had the means to draw any other shape only since 2.0.18.
bool UiDraw::copyLeaning(SDL_Texture* t, const UiPiece& piece, const SDL_Rect& at, int lean) {
    bool drawn = true;
    for (int y = 0; y < at.h; ++y) {
        const SDL_Rect src{0, (2 * y + 1) * piece.h / (2 * at.h), piece.w, 1};
        const float x = float(at.x) + float(lean) * (float(y) + 0.5f) / float(at.h);
        const SDL_FRect dst{x, float(at.y + y), float(at.w), 1};
        drawn &= SDL_RenderCopyF(renderer_, t, &src, &dst) == 0;
    }
    return drawn;
}

bool UiDraw::drawItem(const UiItem& item, SDL_Color light) {
    auto lit = [](uint8_t c, uint8_t l) { return uint8_t((c * l + 127) / 255); };
    const SDL_Color colour{lit(item.colour.r, light.r), lit(item.colour.g, light.g), lit(item.colour.b, light.b),
                           uint8_t(std::clamp(item.opacity, 0.0, 1.0) * 255 + 0.5)};
    SDL_Rect at{item.at.x, item.at.y, item.at.w, item.at.h};
    if (item.kind == UiItem::Fill) {
        if (SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND) != 0 ||
            SDL_SetRenderDrawColor(renderer_, colour.r, colour.g, colour.b, colour.a) != 0 ||
            SDL_RenderFillRect(renderer_, &at) != 0)
            refused();
        return ok_;
    }
    const UiPiece* piece = nullptr;
    SDL_Texture* t = nullptr;
    if (item.kind == UiItem::Text) {
        Line* const found = line(item.name, item.size);
        if (!found) return ok_ && giveUp("text", "there is no typeface");
        found->used = draws_;
        if (!found->texture) return true;
        t = found->texture.get();
        at = {at.x + found->at.x, at.y + found->at.y, found->at.w, found->at.h};
    } else if (item.kind == UiItem::Pixels) {
        const Image* const img = item.pixels.get();
        if (!img || img->w <= 0 || img->h <= 0 || img->rgba.size() != size_t(img->w) * size_t(img->h) * 4)
            return giveUp("a picture from memory", "it isn't whole");
        t = memory(item.pixels);
        if (!t) return false;
    } else {
        piece = UiArt::piece(item.name);
        if (!piece) return giveUp("\"" + item.name + "\"", "there is no such piece");
        t = picture(*piece);
        if (!t) return ok_ && giveUp(item.name, "");  // the pack has said why
    }
    const SDL_Rect part{item.from.x, item.from.y, item.from.w, item.from.h};
    const SDL_Rect* const from = part.w > 0 ? &part : nullptr;
    bool drawn = SDL_SetTextureColorMod(t, colour.r, colour.g, colour.b) == 0 &&
                 SDL_SetTextureAlphaMod(t, colour.a) == 0;
    if (item.kind == UiItem::Plate) {
        drawn = drawn && copyPlate(t, *piece, at);
    } else if (item.lean && piece) {
        drawn = drawn && copyLeaning(t, *piece, at, item.lean);
    } else if (item.turned) {
        // Turned about its top left corner, which comes to the top right one.
        const SDL_Rect upright{at.x + at.w, at.y, at.h, at.w};
        const SDL_Point corner{0, 0};
        drawn = drawn && SDL_RenderCopyEx(renderer_, t, from, &upright, 90, &corner, SDL_FLIP_NONE) == 0;
    } else {
        drawn = drawn && SDL_RenderCopy(renderer_, t, from, &at) == 0;
    }
    if (!drawn) refused();
    return drawn;
}

bool UiDraw::draw(const UiList& list, SDL_Texture* canvas, SDL_Color light) {
    if (!ok_) return false;
    ++draws_;
    const int madeBefore = made_;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    if (SDL_SetRenderTarget(renderer_, canvas) != 0) refused();
    bool drawn = ok_;
    for (const UiItem& item : list) drawn = drawn && drawItem(item, light);
    // SDL only queues all this: drawn now, a refusal still shows here.
    if (SDL_RenderFlush(renderer_) != 0) refused();
    if (SDL_SetRenderTarget(renderer_, before) != 0) refused();
    drawn = drawn && ok_;
    for (auto it = pixels_.begin(); it != pixels_.end();) it = it->first.expired() ? pixels_.erase(it) : std::next(it);
    if (made_ != madeBefore) {
        art_.release();  // the textures hold them now
        for (auto it = lines_.begin(); it != lines_.end();)
            it = draws_ - it->second.used > KEEP_LINES ? lines_.erase(it) : std::next(it);
    }
    return drawn;
}

}  // namespace rh

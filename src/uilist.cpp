#include "uilist.h"

#include <utility>

namespace rh {

UiItem uiPicture(std::string name, UiRect at) {
    UiItem item;
    item.name = std::move(name);
    item.at = at;
    return item;
}

UiItem uiPart(std::string name, UiRect from, UiRect at) {
    UiItem item = uiPicture(std::move(name), at);
    item.from = from;
    return item;
}

UiItem uiTurned(std::string name, UiRect at) {
    UiItem item = uiPicture(std::move(name), at);
    item.turned = true;
    return item;
}

UiItem uiPixels(std::shared_ptr<const Image> pixels, UiRect at) {
    UiItem item;
    item.kind = UiItem::Pixels;
    item.at = at;
    item.pixels = std::move(pixels);
    return item;
}

UiItem uiPlate(std::string name, UiRect at) {
    UiItem item = uiPicture(std::move(name), at);
    item.kind = UiItem::Plate;
    return item;
}

UiItem uiFill(UiRect at, UiColour colour, double opacity) {
    UiItem item;
    item.kind = UiItem::Fill;
    item.at = at;
    item.colour = colour;
    item.opacity = opacity;
    return item;
}

UiItem uiText(std::string words, int x, int baseline, int size, UiColour colour) {
    UiItem item = uiPicture(std::move(words), {x, baseline, 0, 0});
    item.kind = UiItem::Text;
    item.size = size;
    item.colour = colour;
    return item;
}

UiRect addNotice(UiList& list, int canvasW, int top, const std::string& words, int season, const UiMeasure& measure) {
    constexpr int SIZE = 42, MARGIN = 22, RIGHT = 30, BASELINE = 46;
    constexpr int EMBLEM = 44, EMBLEM_X = 13, EMBLEM_Y = 11, EMBLEM_ROOM = 46;
    const bool emblem = season >= 0;
    const int w = measure(words, SIZE) + 2 * MARGIN + (emblem ? EMBLEM_ROOM + 6 : 0);  // 6: air after the date
    const UiRect at{canvasW - RIGHT - w, top, w, SLIP_H};
    list.push_back(uiPlate("slip", {at.x - SLIP_MARGIN, at.y - SLIP_MARGIN, w + 2 * SLIP_MARGIN,
                                    SLIP_H + 2 * SLIP_MARGIN}));
    if (emblem)
        list.push_back(uiPicture("season-" + std::to_string(season),
                                 {at.x + EMBLEM_X, at.y + EMBLEM_Y, EMBLEM, EMBLEM}));
    list.push_back(uiText(words, at.x + MARGIN + (emblem ? EMBLEM_ROOM : 0), at.y + BASELINE, SIZE, UI_INK));
    return at;
}

UiRect addCalendar(UiList& list, int canvasW, const GameDate& date, const UiMeasure& measure) {
    return addNotice(list, canvasW, CALENDAR_TOP, formatDate(date, 3), date.season, measure);
}

}  // namespace rh

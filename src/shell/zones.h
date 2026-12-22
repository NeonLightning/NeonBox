#pragma once
#include "../common/nb.h"
// Percentages shared between the preview, shortcuts and compositor configuration.
inline QList<QRect> snapZones(J config) {
    auto mode = config["zones"].toString();
    int x = qBound(15, config["zoneX"].toInt(50), 85), y = qBound(15, config["zoneY"].toInt(50), 85);
    if (mode == "columns")
        return {{0, 0, x, 100}, {x, 0, 100 - x, 100}};
    if (mode == "rows")
        return {{0, 0, 100, y}, {0, y, 100, 100 - y}};
    if (mode == "thirds")
        return {{0, 0, 33, 100}, {33, 0, 34, 100}, {67, 0, 33, 100}};
    if (mode == "quarters")
        return {{0, 0, x, y}, {x, 0, 100 - x, y}, {0, y, x, 100 - y}, {x, y, 100 - x, 100 - y}};
    if (mode == "main")
        return {{0, 0, x, 100}, {x, 0, 100 - x, y}, {x, y, 100 - x, 100 - y}};
    return {};
}

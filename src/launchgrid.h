#pragma once

#include <algorithm>

// The grid of apps under the empty search box of the launcher: which app the keys go to, and which rows show.
namespace launchgrid {

constexpr int kCols = 5, kRows = 4;
enum class Go { Left, Right, Up, Down, PageUp, PageDown, Home, End };

// -1: no app is selected (as when the launcher opens, so that Enter does nothing by accident).
inline int move(int at, int count, Go go) {
    if (count <= 0) return -1;
    if (go == Go::Home) return 0;
    if (go == Go::End) return count - 1;
    if (at < 0) return go == Go::Right || go == Go::Down || go == Go::PageDown ? 0 : -1;
    if (go == Go::Left) return std::max(0, at - 1);
    if (go == Go::Right) return std::min(count - 1, at + 1);
    for (int i = go == Go::PageUp || go == Go::PageDown ? kRows : 1; i > 0; i--) {
        if (go == Go::Up || go == Go::PageUp) {
            if (at < kCols) return go == Go::Up ? -1 : at;
            at -= kCols;
        } else if (at / kCols < (count - 1) / kCols) at = std::min(count - 1, at + kCols);
    }
    return at;
}
inline int maxScroll(int count) { return std::max(0, (count + kCols - 1) / kCols - kRows); }
// The first row that shows, so that the selected app is in sight.
inline int scrollTo(int at, int scroll) {
    if (at < 0) return 0;
    const int row = at / kCols;
    return row < scroll ? row : row >= scroll + kRows ? row - kRows + 1 : scroll;
}

}  // namespace launchgrid

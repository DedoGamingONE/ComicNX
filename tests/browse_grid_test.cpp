#include "browse_grid.hpp"
#include <cassert>
#include <iostream>

int main() {
    using namespace browsegrid;
    assert(columnCount(2) == 2);
    assert(rowCount(9, 2) == 5);
    assert(visibleItemCount(2, 2) == 4);
    assert(visibleItemCount(1, 2) == 2);
    assert(rowCount(7, 1) == 7);

    assert(hitTest(100, 170, 88, 152, 1170, 220, 0, 2, 2, 8) == 0);
    assert(hitTest(700, 170, 88, 152, 1170, 220, 0, 2, 2, 8) == 1);
    assert(hitTest(100, 390, 88, 152, 1170, 220, 0, 2, 2, 8) == 2);
    assert(hitTest(700, 390, 88, 152, 1170, 220, 0, 2, 2, 8) == 3);
    assert(hitTest(1258, 170, 88, 152, 1170, 220, 0, 2, 2, 8) == -1);
    assert(hitTest(700, 610, 88, 152, 1170, 220, 0, 2, 2, 8) == -1);

    assert(scrollFirstItem(0, 1, 9, 2, 2) == 2);
    assert(scrollFirstItem(6, 1, 9, 2, 2) == 6);
    assert(keepVisibleSelection(0, 2, 9, 2, 2) == 2);
    assert(keepVisibleSelection(8, 4, 9, 2, 2) == 6);
    assert(firstItemForSelection(5, 10, 2, 2) == 2);
    assert(firstItemForSelection(9, 10, 2, 2) == 6);

    assert(stepVertical(1, 8, 2, 1) == 3);
    assert(stepVertical(3, 5, 2, 1) == 4);
    assert(stepVertical(4, 5, 2, 1) == 0);
    assert(stepVertical(0, 5, 2, -1) == 4);
    assert(stepVertical(3, 8, 2, -1) == 1);
    assert(stepHorizontal(0, 8, 2, 1) == 1);
    assert(stepHorizontal(1, 8, 2, 1) == 1);
    assert(stepHorizontal(2, 8, 2, -1) == 2);

    const auto thumb = scrollbarThumb(10, 4, 2, 2, 440, 152);
    assert(thumb.y == 328 && thumb.height == 176);
    const auto listThumb = scrollbarThumb(10, 2, 2, 1, 440, 10);
    assert(listThumb.y == 98 && listThumb.height == 88);
    const auto unevenListThumb = scrollbarThumb(7, 3, 2, 1, 440, 10);
    assert(unevenListThumb.y == 196);
    std::cout << "browse grid geometry contracts passed\n";
}

#pragma once

#include <algorithm>

namespace browsegrid {
struct ScrollbarThumb { int y = 0; int height = 0; };

inline constexpr int columnCount(int columns) {
    return columns < 1 ? 1 : columns;
}

inline constexpr int rowCount(int itemCount, int columns) {
    if(itemCount <= 0) return 0;
    const int cols = columnCount(columns);
    return (itemCount + cols - 1) / cols;
}

inline constexpr int visibleItemCount(int visibleRows, int columns) {
    return std::max(0, visibleRows) * columnCount(columns);
}

inline constexpr int hitTest(int pointX, int pointY, int x, int y,
                             int contentWidth, int rowHeight, int firstItem,
                             int visibleRows, int columns, int totalItems) {
    const int cols = columnCount(columns);
    if(rowHeight <= 0 || contentWidth <= 0 || visibleRows <= 0 ||
       totalItems <= 0 || firstItem < 0 ||
       pointX < x || pointX >= x + contentWidth ||
       pointY < y || pointY >= y + rowHeight * visibleRows) {
        return -1;
    }
    const int cellWidth = contentWidth / cols;
    if(cellWidth <= 0) return -1;
    const int column = (pointX - x) / cellWidth;
    const int row = (pointY - y) / rowHeight;
    if(column >= cols) return -1;
    const int index = firstItem + row * cols + column;
    return index < totalItems ? index : -1;
}

inline constexpr int scrollFirstItem(int firstItem, int rowDelta,
                                     int totalItems, int visibleRows,
                                     int columns) {
    const int cols = columnCount(columns);
    const int rows = rowCount(totalItems, cols);
    const int maxFirstRow = std::max(0, rows - std::max(0, visibleRows));
    const int currentRow = std::max(0, firstItem / cols);
    const int nextRow = std::clamp(currentRow + rowDelta, 0, maxFirstRow);
    return nextRow * cols;
}

inline constexpr int keepVisibleSelection(int selectedItem, int firstItem,
                                          int totalItems, int visibleRows,
                                          int columns) {
    const int cols = columnCount(columns);
    const int rows = rowCount(totalItems, cols);
    if(rows <= 0 || visibleRows <= 0) return -1;
    const int firstRow = std::max(0, firstItem / cols);
    const int lastRow = std::min(rows - 1, firstRow + visibleRows - 1);
    const int selected = std::clamp(selectedItem, 0, totalItems - 1);
    const int selectedRow = selected / cols;
    const int selectedColumn = selected % cols;
    if(selectedRow < firstRow)
        return std::min(totalItems - 1, firstRow * cols + selectedColumn);
    if(selectedRow > lastRow)
        return std::min(totalItems - 1, lastRow * cols + selectedColumn);
    return selected;
}

inline constexpr int firstItemForSelection(int selectedItem, int totalItems,
                                           int visibleRows, int columns) {
    const int cols = columnCount(columns);
    const int rows = rowCount(totalItems, cols);
    if(rows <= 0 || visibleRows <= 0) return 0;
    const int selected = std::clamp(selectedItem, 0, totalItems - 1);
    const int selectedRow = selected / cols;
    const int maxFirstRow = std::max(0, rows - visibleRows);
    const int firstRow = std::clamp(selectedRow - visibleRows + 1, 0, maxFirstRow);
    return firstRow * cols;
}

inline constexpr int stepVertical(int selectedItem, int totalItems,
                                  int columns, int rowDelta) {
    if(totalItems <= 0) return -1;
    const int cols = columnCount(columns);
    if(rowDelta == 0) return std::clamp(selectedItem, 0, totalItems - 1);
    const int selected = std::clamp(selectedItem, 0, totalItems - 1);
    if(rowDelta > 0) {
        if(selected == totalItems - 1) return 0;
        return std::min(totalItems - 1, selected + cols);
    }
    if(selected == 0) return totalItems - 1;
    return std::max(0, selected - cols);
}

inline constexpr int stepHorizontal(int selectedItem, int totalItems,
                                    int columns, int columnDelta) {
    if(totalItems <= 0) return -1;
    const int cols = columnCount(columns);
    const int selected = std::clamp(selectedItem, 0, totalItems - 1);
    if(columnDelta == 0) return selected;
    const int column = selected % cols;
    if(columnDelta > 0 && column + 1 < cols && selected + 1 < totalItems)
        return selected + 1;
    if(columnDelta < 0 && column > 0)
        return selected - 1;
    return selected;
}

inline constexpr ScrollbarThumb scrollbarThumb(int totalItems, int firstItem,
                                                int visibleRows, int columns,
                                                int trackHeight, int trackY) {
    const int totalRows = rowCount(totalItems, columns);
    if(totalRows <= 0 || trackHeight <= 0) return {trackY, 0};
    const int shownRows = std::min(totalRows, std::max(0, visibleRows));
    const int firstRow = std::clamp(firstItem / columnCount(columns), 0,
                                    std::max(0, totalRows - 1));
    const int thumbY = columnCount(columns) == 1
        ? trackY + std::max(0, firstItem) * (trackHeight / totalItems)
        : trackY + (firstRow * trackHeight) / totalRows;
    return {thumbY, (shownRows * trackHeight) / totalRows};
}
} // namespace browsegrid

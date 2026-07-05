#include "effect.h"

#include "core/output.h"
#include "effect/effecthandler.h"
#include "effect/effectwindow.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Tiles
{

namespace
{

qreal distanceToRectSquared(const QPointF &point, const QRectF &rect)
{
    const qreal x = point.x();
    const qreal y = point.y();
    const qreal dx = x < rect.left() ? rect.left() - x : (x > rect.right() ? x - rect.right() : 0.0);
    const qreal dy = y < rect.top() ? rect.top() - y : (y > rect.bottom() ? y - rect.bottom() : 0.0);
    return dx * dx + dy * dy;
}

bool rectsIntersect(const QRectF &first, const QRectF &second)
{
    return !first.isEmpty()
        && !second.isEmpty()
        && first.left() < second.right()
        && first.right() > second.left()
        && first.top() < second.bottom()
        && first.bottom() > second.top();
}

} // namespace

bool Effect::beginSelection(const QPointF &point)
{
    if (!m_dragWindow || !m_dragWindow->window()) {
        return false;
    }

    QPointer<KWin::EffectWindow> snapWindow = m_dragWindow;
    KWin::Output *anchorOutput = outputForPoint(point);
    if (!anchorOutput) {
        return false;
    }

    const OutputSettings anchorSettings = settingsForOutput(anchorOutput);
    const Tile anchorTile = cellAt(anchorOutput, anchorSettings, point);
    if (!endNativeDragForSelection(snapWindow)) {
        return false;
    }
    if (!snapWindow || !snapWindow->window()) {
        return false;
    }

    m_selection = SelectionSession{
        snapWindow,
        SelectionEndpoint{anchorOutput, anchorSettings, anchorTile},
        SelectionEndpoint{anchorOutput, anchorSettings, anchorTile},
    };

    moveWindowToSelection();
    updateOverlayViews();
    return true;
}

void Effect::updateSelection(const QPointF &point)
{
    if (!m_selection || !m_selection->window) {
        return;
    }

    KWin::Output *output = outputForPoint(point);
    if (!output) {
        return;
    }

    const OutputSettings nextSettings = settingsForOutput(output);
    const Tile nextTile = cellAt(output, nextSettings, point);
    const bool outputChanged = output != m_selection->focus.output;
    if (!outputChanged && nextTile == m_selection->focus.tile) {
        return;
    }

    m_selection->focus = SelectionEndpoint{output, nextSettings, nextTile};
    moveWindowToSelection();
    updateOverlayViews();
}

void Effect::finishSelection(const QPointF &point)
{
    if (!m_selection) {
        return;
    }

    updateSelection(point);
    clearSelectionState();
    updateOverlayViews();
    KWin::effects->addRepaintFull();
}

void Effect::cancelSelection()
{
    if (!m_selection) {
        return;
    }

    clearSelectionState();
    updateOverlayViews();
    KWin::effects->addRepaintFull();
}

void Effect::clearSelectionState()
{
    m_selection.reset();
}

KWin::Output *Effect::outputForPoint(const QPointF &point) const
{
    if (KWin::Output *output = KWin::effects->screenAt(point.toPoint())) {
        return output;
    }

    KWin::Output *nearest = nullptr;
    qreal nearestDistance = std::numeric_limits<qreal>::max();
    const auto screens = KWin::effects->screens();
    for (KWin::Output *screen : screens) {
        const qreal distance = distanceToRectSquared(point, screen->geometryF());
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = screen;
        }
    }
    return nearest;
}

QRectF Effect::workAreaForOutput(KWin::Output *output) const
{
    if (!output) {
        return QRectF();
    }

    QRectF area = KWin::effects->clientArea(KWin::MaximizeArea, output, nullptr);
    if (area.isEmpty()) {
        area = output->geometryF();
    }
    return area;
}

OutputSettings Effect::settingsForOutput(KWin::Output *output) const
{
    if (!output) {
        return OutputSettings{
            QStringLiteral("unknown-output"),
            QStringLiteral("Unknown monitor"),
            TileGrid{2, 2},
        };
    }

    const QString key = outputKey(output->name(), output->manufacturer(), output->model(), output->serialNumber());
    const QString label = outputLabel(output->name(), output->manufacturer(), output->model(), output->serialNumber());
    return readOutputSettings(m_config ? m_config : openKWinConfig(), key, label, output->geometryF());
}

Tile Effect::cellAt(KWin::Output *output, const OutputSettings &settings, const QPointF &point) const
{
    const QRectF area = workAreaForOutput(output);
    const TileGrid grid = sanitizeGrid(settings.grid.columns, settings.grid.rows);

    if (area.isEmpty()) {
        return Tile{0, 0};
    }

    const qreal x = std::clamp(point.x(), area.left(), std::nextafter(area.right(), area.left()));
    const qreal y = std::clamp(point.y(), area.top(), std::nextafter(area.bottom(), area.top()));
    const qreal relativeX = x - area.left();
    const qreal relativeY = y - area.top();

    int column = static_cast<int>(std::floor(relativeX * grid.columns / area.width()));
    int row = static_cast<int>(std::floor(relativeY * grid.rows / area.height()));
    column = std::clamp(column, 0, grid.columns - 1);
    row = std::clamp(row, 0, grid.rows - 1);
    return Tile{column, row};
}

QRectF Effect::cellRectForOutput(KWin::Output *output, const OutputSettings &settings, const Tile &cell) const
{
    const QRectF area = workAreaForOutput(output);
    if (area.isEmpty()) {
        return QRectF();
    }

    const TileGrid grid = sanitizeGrid(settings.grid.columns, settings.grid.rows);
    const int column = std::clamp(cell.column, 0, grid.columns - 1);
    const int row = std::clamp(cell.row, 0, grid.rows - 1);

    const qreal left = area.left() + area.width() * column / grid.columns;
    const qreal right = area.left() + area.width() * (column + 1) / grid.columns;
    const qreal top = area.top() + area.height() * row / grid.rows;
    const qreal bottom = area.top() + area.height() * (row + 1) / grid.rows;
    return QRectF(left, top, right - left, bottom - top);
}

bool Effect::shouldPaintOverlayForOutput(KWin::Output *output) const
{
    if (!output || !m_selection) {
        return false;
    }

    if (output == m_selection->anchor.output || output == m_selection->focus.output) {
        return true;
    }

    const auto selection = currentSelectionRect();
    return selection && rectsIntersect(*selection, workAreaForOutput(output));
}

std::optional<QRectF> Effect::currentSelectionRect() const
{
    if (!m_selection || !m_selection->anchor.output || !m_selection->focus.output) {
        return std::nullopt;
    }

    const QRectF anchorRect = cellRectForOutput(m_selection->anchor.output, m_selection->anchor.settings, m_selection->anchor.tile);
    const QRectF focusRect = cellRectForOutput(m_selection->focus.output, m_selection->focus.settings, m_selection->focus.tile);
    if (anchorRect.isEmpty() || focusRect.isEmpty()) {
        return std::nullopt;
    }

    const qreal left = std::min(anchorRect.left(), focusRect.left());
    const qreal top = std::min(anchorRect.top(), focusRect.top());
    const qreal right = std::max(anchorRect.right(), focusRect.right());
    const qreal bottom = std::max(anchorRect.bottom(), focusRect.bottom());
    return QRectF(left, top, right - left, bottom - top);
}

} // namespace Tiles

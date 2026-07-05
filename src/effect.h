#pragma once

#include "settings.h"
#include "effect/effect.h"
#include "input.h"
#include <QRectF>

#include <QPointer>
#include <QRegion>
#include <memory>
#include <optional>
#include <chrono>

#include <KConfigWatcher>

namespace Tiles
{

class InputFilter;

struct Tile {
    int column = 0;
    int row = 0;

    bool operator==(const Tile &) const = default;
};

class Effect final : public KWin::Effect
{
    Q_OBJECT

public:
    Effect();
    ~Effect() override;

    static bool supported();
    static bool enabledByDefault();

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(KWin::ScreenPrePaintData &data, std::chrono::milliseconds presentTime) override;
    void paintScreen(const KWin::RenderTarget &renderTarget,
                     const KWin::RenderViewport &viewport,
                     int mask,
                     const QRegion &deviceRegion,
                     KWin::Output *screen) override;
    bool isActive() const override;
    bool blocksDirectScanout() const override;

private:
    friend class InputFilter;

    void reloadConfig();

    // Input and native drag tracking.
    bool filterPointerMotion(KWin::PointerMotionEvent *event);
    bool filterPointerButton(KWin::PointerButtonEvent *event);
    void wireWindow(KWin::EffectWindow *window);
    void unwireWindow(KWin::EffectWindow *window);
    void onMoveResizeStarted(KWin::EffectWindow *window);
    void onMoveResizeStepped(KWin::EffectWindow *window, const QRectF &geometry);
    void onMoveResizeFinished(KWin::EffectWindow *window);

    // Grid selection and window placement.
    bool beginSelection(const QPointF &point);
    void updateSelection(const QPointF &point);
    void finishSelection(const QPointF &point);
    void cancelSelection();
    void clearSelectionState();
    bool endNativeDragForSelection(KWin::EffectWindow *window);
    void moveWindowToSelection();

    // Overlay rendering.
    void updateOverlayViews();
    void drawOverlay(const KWin::RenderViewport &viewport, KWin::Output *screen);
    void drawGlRect(const KWin::RenderViewport &viewport, const QRectF &rect, const QColor &color);
    void drawGridGeometry(const KWin::RenderViewport &viewport, KWin::Output *screen);

    // Output/grid helpers.
    KWin::Output *outputForPoint(const QPointF &point) const;
    QRectF workAreaForOutput(KWin::Output *output) const;
    OutputSettings settingsForOutput(KWin::Output *output) const;
    Tile cellAt(KWin::Output *output, const OutputSettings &settings, const QPointF &point) const;
    QRectF cellRectForOutput(KWin::Output *output, const OutputSettings &settings, const Tile &cell) const;
    bool shouldPaintOverlayForOutput(KWin::Output *output) const;
    std::optional<QRectF> currentSelectionRect() const;

    struct SelectionEndpoint {
        QPointer<KWin::Output> output;
        OutputSettings settings;
        Tile tile;
    };

    struct SelectionSession {
        QPointer<KWin::EffectWindow> window;
        SelectionEndpoint anchor;
        SelectionEndpoint focus;
    };

    QPointer<KWin::EffectWindow> m_dragWindow;
    std::unique_ptr<InputFilter> m_inputFilter;
    KSharedConfigPtr m_config;
    KConfigWatcher::Ptr m_configWatcher;
    OverlayColors m_colors = defaultOverlayColors();
    std::optional<SelectionSession> m_selection;
    bool m_suppressNextRightRelease = false;
};

} // namespace Tiles

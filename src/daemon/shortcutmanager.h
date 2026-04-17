// SPDX-FileCopyrightText: 2026 fuddlesworth
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorShortcuts/IAdhocRegistrar.h>

#include <QKeySequence>
#include <QObject>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

namespace Phosphor::Shortcuts {
class IBackend;
class Registry;
} // namespace Phosphor::Shortcuts

namespace PlasmaZones {

class Settings;
class LayoutManager;

/**
 * @brief Navigation direction for keyboard navigation
 */
enum class NavigationDirection {
    Left,
    Right,
    Up,
    Down
};

/**
 * @brief Manages global keyboard shortcuts for PlasmaZones.
 *
 * Thin glue layer on top of Phosphor::Shortcuts::Registry. Owns one entry per
 * PlasmaZones action, wires each entry's current sequence to the matching
 * Settings getter, and fans activation into the domain-specific Q_SIGNALS
 * below. The actual key-grab mechanism (KGlobalAccel / XDG Portal /
 * D-Bus trigger) is selected inside the PhosphorShortcuts library.
 */
class ShortcutManager : public QObject, public Phosphor::Shortcuts::IAdhocRegistrar
{
    Q_OBJECT

public:
    explicit ShortcutManager(Settings* settings, LayoutManager* layoutManager, QObject* parent = nullptr);
    ~ShortcutManager() override;

    void registerShortcuts();
    void updateShortcuts();
    void unregisterShortcuts();

    /**
     * Register an ad-hoc shortcut that lives outside the main settings-driven
     * table. Used by subsystems that need a transient grab bound to a code
     * path (e.g. WindowDragAdaptor's Escape cancel during a drag). Batches
     * with an immediate flush to the backend. Idempotent — re-registering the
     * same id updates the callback and description in place.
     */
    void registerAdhocShortcut(const QString& id, const QKeySequence& sequence, const QString& description,
                               std::function<void()> callback) override;

    /**
     * Release an ad-hoc shortcut previously bound via registerAdhocShortcut().
     * Idempotent; unknown ids are ignored.
     */
    void unregisterAdhocShortcut(const QString& id) override;

Q_SIGNALS:
    void openEditorRequested();
    void openSettingsRequested();
    void previousLayoutRequested();
    void nextLayoutRequested();

    /**
     * @brief Emitted when quick layout shortcut is triggered
     * @param number PhosphorZones::Layout number (1-9)
     */
    void quickLayoutRequested(int number);

    void moveWindowRequested(NavigationDirection direction);
    void focusZoneRequested(NavigationDirection direction);
    void pushToEmptyZoneRequested();
    void restoreWindowSizeRequested();
    void toggleWindowFloatRequested();
    void swapWindowRequested(NavigationDirection direction);

    /**
     * @brief Emitted when snap to zone by number is requested
     * @param zoneNumber PhosphorZones::Zone number (1-9)
     */
    void snapToZoneRequested(int zoneNumber);
    void rotateWindowsRequested(bool clockwise);
    void cycleWindowsInZoneRequested(bool forward);
    void resnapToNewLayoutRequested();
    void snapAllWindowsRequested();
    void layoutPickerRequested();
    void toggleLayoutLockRequested();

    void toggleAutotileRequested();
    void focusMasterRequested();
    void swapWithMasterRequested();
    void increaseMasterRatioRequested();
    void decreaseMasterRatioRequested();
    void increaseMasterCountRequested();
    void decreaseMasterCountRequested();
    void retileRequested();

    void swapVirtualScreenRequested(NavigationDirection direction);
    void rotateVirtualScreensRequested(bool clockwise);

    /**
     * @brief Emitted when deferred shortcut registration completes
     */
    void shortcutsRegistered();

private Q_SLOTS:
    void onOpenEditor();
    void onOpenSettings();
    void onPreviousLayout();
    void onNextLayout();
    void onQuickLayout(int number);
    void updateEditorShortcut();
    void updateSettingsShortcut();
    void updatePreviousLayoutShortcut();
    void updateNextLayoutShortcut();
    void updateQuickLayoutShortcut(int index);

    // Keyboard navigation slots
    void onMoveWindowLeft();
    void onMoveWindowRight();
    void onMoveWindowUp();
    void onMoveWindowDown();
    void onFocusZoneLeft();
    void onFocusZoneRight();
    void onFocusZoneUp();
    void onFocusZoneDown();
    void onPushToEmptyZone();
    void onRestoreWindowSize();
    void onToggleWindowFloat();

    // Swap window slots
    void onSwapWindowLeft();
    void onSwapWindowRight();
    void onSwapWindowUp();
    void onSwapWindowDown();

    // Swap virtual screen slots
    void onSwapVirtualScreenLeft();
    void onSwapVirtualScreenRight();
    void onSwapVirtualScreenUp();
    void onSwapVirtualScreenDown();

    // Rotate virtual screens slots
    void onRotateVirtualScreensClockwise();
    void onRotateVirtualScreensCounterclockwise();

    // Update navigation shortcuts from settings
    void updateMoveWindowLeftShortcut();
    void updateMoveWindowRightShortcut();
    void updateMoveWindowUpShortcut();
    void updateMoveWindowDownShortcut();
    void updateFocusZoneLeftShortcut();
    void updateFocusZoneRightShortcut();
    void updateFocusZoneUpShortcut();
    void updateFocusZoneDownShortcut();
    void updatePushToEmptyZoneShortcut();
    void updateRestoreWindowSizeShortcut();
    void updateToggleWindowFloatShortcut();

    // Update swap window shortcuts from settings
    void updateSwapWindowLeftShortcut();
    void updateSwapWindowRightShortcut();
    void updateSwapWindowUpShortcut();
    void updateSwapWindowDownShortcut();

    // Update swap virtual screen shortcuts from settings
    void updateSwapVirtualScreenLeftShortcut();
    void updateSwapVirtualScreenRightShortcut();
    void updateSwapVirtualScreenUpShortcut();
    void updateSwapVirtualScreenDownShortcut();

    // Update rotate virtual screens shortcuts from settings
    void updateRotateVirtualScreensClockwiseShortcut();
    void updateRotateVirtualScreensCounterclockwiseShortcut();

    // Snap to PhosphorZones::Zone by Number
    void onSnapToZone(int zoneNumber);
    void updateSnapToZoneShortcut(int index);

    // Rotate Windows
    void onRotateWindowsClockwise();
    void onRotateWindowsCounterclockwise();
    void updateRotateWindowsClockwiseShortcut();
    void updateRotateWindowsCounterclockwiseShortcut();

    // Cycle Windows in PhosphorZones::Zone
    void onCycleWindowForward();
    void onCycleWindowBackward();
    void updateCycleWindowForwardShortcut();
    void updateCycleWindowBackwardShortcut();

    // Resnap to New PhosphorZones::Layout
    void onResnapToNewLayout();
    void updateResnapToNewLayoutShortcut();

    // Snap All Windows
    void onSnapAllWindows();
    void updateSnapAllWindowsShortcut();

    // PhosphorZones::Layout Picker
    void onLayoutPicker();
    void updateLayoutPickerShortcut();

    // Toggle PhosphorZones::Layout Lock
    void onToggleLayoutLock();
    void updateToggleLayoutLockShortcut();

    // Autotile shortcuts
    void onToggleAutotile();
    void onFocusMaster();
    void onSwapWithMaster();
    void onIncreaseMasterRatio();
    void onDecreaseMasterRatio();
    void onIncreaseMasterCount();
    void onDecreaseMasterCount();
    void onRetile();

    // Update autotile shortcuts from settings
    void updateToggleAutotileShortcut();
    void updateFocusMasterShortcut();
    void updateSwapMasterShortcut();
    void updateIncMasterRatioShortcut();
    void updateDecMasterRatioShortcut();
    void updateIncMasterCountShortcut();
    void updateDecMasterCountShortcut();
    void updateRetileShortcut();

private:
    struct Entry
    {
        QString id;
        QKeySequence defaultSeq;
        QString description;
        // Reads the current key sequence from m_settings (handles per-slot
        // getters for the quick-layout / snap-to-zone arrays).
        std::function<QKeySequence()> currentSeq;
        // Emits the domain Q_SIGNAL corresponding to this id.
        std::function<void()> fire;
    };

    void buildEntries();
    void rebindAll();

    Settings* m_settings = nullptr;
    LayoutManager* m_layoutManager = nullptr;

    std::unique_ptr<Phosphor::Shortcuts::IBackend> m_backend;
    std::unique_ptr<Phosphor::Shortcuts::Registry> m_registry;

    // Keyboard navigation actions
    QAction* m_moveWindowLeftAction = nullptr;
    QAction* m_moveWindowRightAction = nullptr;
    QAction* m_moveWindowUpAction = nullptr;
    QAction* m_moveWindowDownAction = nullptr;
    QAction* m_focusZoneLeftAction = nullptr;
    QAction* m_focusZoneRightAction = nullptr;
    QAction* m_focusZoneUpAction = nullptr;
    QAction* m_focusZoneDownAction = nullptr;
    QAction* m_pushToEmptyZoneAction = nullptr;
    QAction* m_restoreWindowSizeAction = nullptr;
    QAction* m_toggleWindowFloatAction = nullptr;

    // Swap window actions
    QAction* m_swapWindowLeftAction = nullptr;
    QAction* m_swapWindowRightAction = nullptr;
    QAction* m_swapWindowUpAction = nullptr;
    QAction* m_swapWindowDownAction = nullptr;

    // Swap virtual screen actions
    QAction* m_swapVirtualScreenLeftAction = nullptr;
    QAction* m_swapVirtualScreenRightAction = nullptr;
    QAction* m_swapVirtualScreenUpAction = nullptr;
    QAction* m_swapVirtualScreenDownAction = nullptr;

    // Rotate virtual screens actions
    QAction* m_rotateVirtualScreensClockwiseAction = nullptr;
    QAction* m_rotateVirtualScreensCounterclockwiseAction = nullptr;

    // Snap to PhosphorZones::Zone by Number actions
    QVector<QAction*> m_snapToZoneActions;

    // Rotate Windows actions
    QAction* m_rotateWindowsClockwiseAction = nullptr;
    QAction* m_rotateWindowsCounterclockwiseAction = nullptr;

    // Cycle Windows in PhosphorZones::Zone actions
    QAction* m_cycleWindowForwardAction = nullptr;
    QAction* m_cycleWindowBackwardAction = nullptr;

    // Resnap to New PhosphorZones::Layout action
    QAction* m_resnapToNewLayoutAction = nullptr;

    // Snap All Windows action
    QAction* m_snapAllWindowsAction = nullptr;

    // PhosphorZones::Layout Picker action
    QAction* m_layoutPickerAction = nullptr;

    // Toggle PhosphorZones::Layout Lock action
    QAction* m_toggleLayoutLockAction = nullptr;

    // Autotile actions
    QAction* m_toggleAutotileAction = nullptr;
    QAction* m_focusMasterAction = nullptr;
    QAction* m_swapMasterAction = nullptr;
    QAction* m_incMasterRatioAction = nullptr;
    QAction* m_decMasterRatioAction = nullptr;
    QAction* m_incMasterCountAction = nullptr;
    QAction* m_decMasterCountAction = nullptr;
    QAction* m_retileAction = nullptr;

    // Shortcut backend (KGlobalAccel, Portal, or D-Bus trigger fallback)
    std::unique_ptr<IShortcutBackend> m_shortcutBackend;

    bool m_registrationInProgress = false;
    bool m_settingsDirty = false;
};

} // namespace PlasmaZones

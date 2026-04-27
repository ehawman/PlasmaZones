// SPDX-FileCopyrightText: 2026 fuddlesworth
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import org.plasmazones.common as QFZCommon

/**
 * Layout Picker Overlay Window — Wayland layer-shell host for LayoutPickerContent.
 *
 * Thin shell that owns the QQuickWindow lifecycle, exposes the C++ signal
 * contract (layoutSelected, dismissed), and forwards C++ writeQmlProperty
 * calls to the embedded content via aliases. All animations, dismiss state,
 * keyboard navigation, and the visible content tree (backdrop + popup frame
 * + grid of layout cards) live in LayoutPickerContent.qml so the same body
 * can be hosted by the unified NotificationOverlay (Loader-driven) when
 * Phase 2 of the surface-collapse refactor lands.
 *
 * Window configuration mirrors the pre-extraction file: the surface stays
 * Qt-visible across hide/show cycles to preserve the Wayland VkSwapchainKHR
 * (Qt's Vulkan backend can't reliably reinit one after a wl_surface tear-
 * down), and Qt.WindowTransparentForInput is folded into the window flags
 * while logically dismissed so the still-mapped layer surface doesn't eat
 * clicks at its screen position.
 */
Window {
    // Aliases let the C++ writeQmlProperty(window, "...", ...) callsites in
    // overlayservice/snapassist.cpp continue to address the same names
    // without knowing they're now stored on the inner content Item.
    // `_pickerDismissed` keeps its underscored name to match snapassist.cpp:417's
    // existing read; the inner content's property is `dismissed`, uniform
    // with the OSD content components.

    id: root

    // Layout data (array of layout objects with id, name, zones, category, autoAssign)
    property var layouts: []
    property string activeLayoutId: ""
    // Mirrors the global "Auto-assign for all layouts" master toggle (#370).
    // Forwarded into LayoutCard so the category badge shows effective state.
    property bool globalAutoAssign: false
    // Screen info for aspect ratio
    property real screenAspectRatio: 16 / 9
    readonly property real safeAspectRatio: Math.max(0.5, Math.min(4, screenAspectRatio))
    // Theme colors
    property color backgroundColor: Kirigami.Theme.backgroundColor
    property color textColor: Kirigami.Theme.textColor
    property color highlightColor: Kirigami.Theme.highlightColor
    // Zone appearance (set from C++ settings for consistency with zone selector)
    property color inactiveColor: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.4)
    property color borderColor: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.9)
    property real activeOpacity: 0.5
    property real inactiveOpacity: 0.3
    // Font properties for zone number labels
    property string fontFamily: ""
    property real fontSizeScale: 1
    property int fontWeight: Font.Bold
    property bool fontItalic: false
    property bool fontUnderline: false
    property bool fontStrikeout: false
    property bool locked: false
    /// Logically-shown state, written by C++ alongside Surface::show/hide so
    /// the QML-side keyboard Shortcuts below can be disabled while the
    /// surface is hidden. With keepMappedOnHide=true the QQuickWindow stays
    /// Qt-visible across hide/show cycles, so QML Shortcuts attached to the
    /// root remain registered with Qt's accelerator pipeline; without this
    /// gate, a stray accelerator delivery (focus stealer, programmatic key
    /// event) could trigger Enter/arrows on a logically-hidden picker.
    property bool _shortcutsActive: false
    /// Idempotency latch for `dismissRequested`. Multiple rapid backdrop
    /// clicks during the keepMappedOnHide=true fade-out window can fire
    /// `dismissRequested` more than once before `Qt.WindowTransparentForInput`
    /// lands at the QWindow level (the lib sets it inside the hide dispatch,
    /// async wrt the QML event loop). Without this, C++ runs Surface::hide()
    /// on an already-Hidden surface and the library logs a `qCWarning` per
    /// spurious click. Same shape as the latches in LayoutOsd.qml /
    /// NavigationOsd.qml — the picker has no auto-dismiss timer, so the
    /// reset is bound to the C++-driven `_shortcutsActive` flip below.
    property bool _dismissed: false
    // Phase 5: surface lifecycle + show/hide animations are entirely library-
    // driven. PhosphorAnimationLayer::SurfaceAnimator (registered for
    // PzRoles::LayoutPicker) drives this Window's content opacity + container
    // scale via its `osd.show` / `osd.pop` / `osd.hide` profiles; the
    // PhosphorLayer::Surface state machine handles `Qt.WindowTransparentForInput`
    // on the underlying QWindow during the hide cycle. The previous
    // `_pickerDismissed` flag + `showAnimation` / `hideAnimation` blocks are
    // gone.
    // Current keyboard selection index — binding is intentionally broken on first
    // keyboard/mouse interaction; the picker is recreated each time so this is safe.
    property int selectedIndex: {
        for (var i = 0; i < layouts.length; i++) {
            if (layouts[i].id === activeLayoutId)
                return i;

    // Public C++ signal contract — connected at snapassist.cpp:662-663.
    signal layoutSelected(string layoutId)
    /// User-initiated dismiss request (backdrop click, Escape). C++ event
    /// filter and the OverlayService::hideLayoutPicker slot translate this
    /// into Surface::hide() — which then drives the library animator.
    /// Named to match LayoutOsd / NavigationOsd for consistency across
    /// dismissable overlays.
    signal dismissRequested()

    /// Internal: emit dismissRequested at most once per show cycle.
    function _requestDismiss() {
        if (_dismissed)
            return ;

        _dismissed = true;
        root.dismissRequested();
    }

    function moveSelection(dx, dy) {
        if (layoutCount === 0 || root.locked)
            return ;

        var col = selectedIndex % gridColumns;
        var row = Math.floor(selectedIndex / gridColumns);
        col = (col + dx + gridColumns) % gridColumns;
        row = (row + dy + gridRows) % gridRows;
        var newIndex = row * gridColumns + col;
        if (newIndex >= layoutCount) {
            // Clamp to last valid item in the target row
            var lastColInRow = Math.min(gridColumns, layoutCount - row * gridColumns) - 1;
            newIndex = row * gridColumns + Math.min(col, lastColInRow);
        }
        selectedIndex = Math.max(0, Math.min(layoutCount - 1, newIndex));
    }

    function confirmSelection() {
        if (root.locked)
            return ;

        if (selectedIndex >= 0 && selectedIndex < layoutCount) {
            var layout = layouts[selectedIndex];
            root.layoutSelected(layout.id);
        }
    }

    /// Reset the dismiss latch on every transition into a logically-shown
    /// state. C++ writes `_shortcutsActive = true` from showLayoutPicker
    /// before Surface::show(); writes `false` from hideLayoutPicker before
    /// Surface::hide(). The false→true transition is the canonical "the
    /// picker is becoming user-active again" signal, so the latch reset
    /// rides it. Any path that flips `_shortcutsActive` (current or
    /// future) keeps the latch in sync without a forgetful caller.
    onShortcutsActiveChanged: {
        if (_shortcutsActive)
            _dismissed = false;

    }
    // Window configuration. Static flags — Phase 5 surface lifecycle owns
    // `Qt.WindowTransparentForInput` on the underlying QWindow during the
    // hide cycle (Surface::Impl::drive sets the flag when keepMappedOnHide
    // routes through beginHide). A QML binding here would fight the
    // library's setFlag.
    flags: Qt.FramelessWindowHint | Qt.Tool
    color: "transparent"
    // Start hidden; show() flips this once and never back. The layer surface
    // stays mapped after first show so the next show() reuses the warmed
    // Vulkan swapchain — see file-level comment.
    visible: false

    // Layout constants — match ZoneSelectorLayout (zoneselectorlayout.h)
    QtObject {
        id: metrics

        // Container chrome
        readonly property int containerPadding: Kirigami.Units.gridUnit * 2
        readonly property int paddingSide: Kirigami.Units.gridUnit
        readonly property int containerRadius: Kirigami.Units.largeSpacing * 2
        readonly property int indicatorSpacing: Kirigami.Units.gridUnit
        // Card preview
        readonly property int previewWidth: 160
    }

    // Keyboard handling (Escape is handled by C++ eventFilter for reliable Wayland support).
    // All Shortcuts gate on root._shortcutsActive — see the property doc for
    // why this matters under keepMappedOnHide=true.
    Shortcut {
        sequence: "Return"
        enabled: root._shortcutsActive
        onActivated: confirmSelection()
    }

    Shortcut {
        sequence: "Enter"
        enabled: root._shortcutsActive
        onActivated: confirmSelection()
    }

    Shortcut {
        sequence: "Left"
        enabled: root._shortcutsActive
        onActivated: moveSelection(-1, 0)
    }

    Shortcut {
        sequence: "Right"
        enabled: root._shortcutsActive
        onActivated: moveSelection(1, 0)
    }

    Shortcut {
        sequence: "Up"
        enabled: root._shortcutsActive
        onActivated: moveSelection(0, -1)
    }

    Shortcut {
        sequence: "Down"
        enabled: root._shortcutsActive
        onActivated: moveSelection(0, 1)
    }

    // Content wrapper. Opacity defaults to 1 — the SurfaceAnimator drives
    // window.contentItem opacity for show/hide so this child stays at 1
    // and inherits visibility from the parent fade.
    Item {
        id: contentWrapper

        anchors.fill: parent

        // Backdrop — click outside to dismiss (transparent, no dim). The
        // C++ side hooks dismissRequested() to OverlayService::hideLayoutPicker,
        // which calls Surface::hide() and drives the animator. Route through
        // _requestDismiss so rapid clicks during the fade-out window collapse
        // into a single dismissRequested per show cycle.
        MouseArea {
            anchors.fill: parent
            onClicked: root._requestDismiss()
            Accessible.name: i18n("Dismiss layout picker")
            Accessible.role: Accessible.Button
        }
        // Re-emit dismissed() exactly once when the hide animation's
        // ScriptAction flips the content's dismissed back to true. Matches
        // the original file's behavior where dismissed() fired alongside
        // _pickerDismissed = true in the same ScriptAction. Initial value
        // (true) does not trigger this handler.
        onDismissedChanged: {
            if (content.dismissed)
                root.dismissed();

        }
    }

}

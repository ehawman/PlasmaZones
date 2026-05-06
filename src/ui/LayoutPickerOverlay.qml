// SPDX-FileCopyrightText: 2026 fuddlesworth
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami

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
    // Data properties live on root (not aliased to the inner content)
    // because the Loader-driven LayoutPickerContent is destroyed +
    // recreated on every show — aliases would break each time the
    // content is unloaded. The inner content's bindings reach for
    // root.* via QML lexical scope inside the Component below.

    id: root

    // OSD-style content lifecycle gate — see ZoneSelectorWindow's
    // `loaded` property for the rationale. C++ toggles this false→true
    // around each surface->show() so the LayoutPickerContent inside the
    // Loader is re-instantiated and its inner shaderAnchor is a fresh
    // QQuickItem per show. Without this, the persistent shaderAnchor's
    // QQuickItemLayer state survives across shows and subsequent
    // vertex-shader transitions sample stale FBO content.
    property bool loaded: false
    // Defaults mirror LayoutPickerContent.qml so the visible state
    // between an early Loader instantiation and the first C++
    // property push lands on Kirigami theme colours and the right
    // font weight/scale — not literal "white"/"black" sentinels.
    property var layouts: []
    property string activeLayoutId: ""
    property bool globalAutoAssign: false
    property real screenAspectRatio: 16 / 9
    property color backgroundColor: Kirigami.Theme.backgroundColor
    property color textColor: Kirigami.Theme.textColor
    property color highlightColor: Kirigami.Theme.highlightColor
    property color inactiveColor: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.4)
    property color borderColor: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.9)
    property real activeOpacity: 0.5
    property real inactiveOpacity: 0.3
    property string fontFamily: ""
    property real fontSizeScale: 1
    property int fontWeight: Font.Bold
    property bool fontItalic: false
    property bool fontUnderline: false
    property bool fontStrikeout: false
    property bool locked: false
    property int selectedIndex: -1
    /// Logically-shown gate — written by C++ alongside Surface::show/hide
    /// so a logically-hidden picker (still Qt-visible under
    /// keepMappedOnHide=true) doesn't silently respond to stray
    /// accelerator deliveries.
    property bool _shortcutsActive: false
    /// Idempotency latch for `dismissRequested`. Reset by C++ on every
    /// show (QML's `on<Name>Changed` handler form does not work for
    /// underscore-prefixed properties, so the reset can't be tied to
    /// `_shortcutsActive`'s change signal).
    property bool _dismissed: false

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
    /// reset is driven explicitly from C++: OverlayService::showLayoutPicker
    /// writes `_dismissed = false` alongside `_shortcutsActive = true`
    /// before calling `Surface::show()`. (QML's `on<Name>Changed` handler
    /// form does not work for underscore-prefixed properties, so the
    /// natural-looking binding-from-QML path isn't an option.)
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

    // `asynchronous: true` keeps the GUI thread responsive while the
    // LayoutPickerContent body (grid of layout cards + previews +
    // metrics bindings) is instantiated. See ZoneSelectorWindow's
    // matching Loader block for the full rationale (avoids stalling a
    // sibling surface's animation when both shows are dispatched in
    // the same C++ event handler).
    Loader {
        anchors.fill: parent
        active: root.loaded
        asynchronous: true
        sourceComponent: contentComp
    }

    Component {
        id: contentComp

        LayoutPickerContent {
            anchors.fill: parent
            // Bind data from root via QML lexical scope (the Component
            // is declared inside ZoneSelectorWindow / LayoutPickerOverlay,
            // so `root` resolves at component-instantiation time).
            layouts: root.layouts
            activeLayoutId: root.activeLayoutId
            globalAutoAssign: root.globalAutoAssign
            screenAspectRatio: root.screenAspectRatio
            backgroundColor: root.backgroundColor
            textColor: root.textColor
            highlightColor: root.highlightColor
            inactiveColor: root.inactiveColor
            borderColor: root.borderColor
            activeOpacity: root.activeOpacity
            inactiveOpacity: root.inactiveOpacity
            fontFamily: root.fontFamily
            fontSizeScale: root.fontSizeScale
            fontWeight: root.fontWeight
            fontItalic: root.fontItalic
            fontUnderline: root.fontUnderline
            fontStrikeout: root.fontStrikeout
            locked: root.locked
            selectedIndex: root.selectedIndex
            _shortcutsActive: root._shortcutsActive
            _dismissed: root._dismissed
            // Forward content's internal signals to the Window's public ones
            // — preserves snapassist.cpp's existing
            // SIGNAL(layoutSelected(QString)) / SIGNAL(dismissRequested())
            // connection targets.
            onLayoutSelected: function(layoutId) {
                root.layoutSelected(layoutId);
            }
            onDismissRequested: root.dismissRequested()
        }

    }

}

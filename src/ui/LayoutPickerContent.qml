// SPDX-FileCopyrightText: 2026 fuddlesworth
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import org.kde.kirigami as Kirigami
import org.phosphor.animation
import org.plasmazones.common as QFZCommon

/**
 * Layout picker content — Item-rooted body for use either inside the
 * standalone LayoutPickerOverlay Window or inside the unified
 * NotificationOverlay host that swaps OSD/picker modes via Loader.
 *
 * Owns the modal picker's data properties, animations, dismiss state, show /
 * hide functions, keyboard navigation, and content tree (backdrop + popup
 * frame + title + grid of layout cards). The hosting Window is a thin shell
 * that forwards C++ property writes via aliases, exposes a legacy
 * `_pickerDismissed` alias for snapassist.cpp:417's existing read, binds
 * Qt.WindowTransparentForInput to `dismissed`, and re-emits the
 * `layoutSelected(string)` and `dismissed()` signals to C++.
 */
Item {
    // Keyboard handling. All Shortcuts gate on root._shortcutsActive — see
    // the property doc for why this matters under keepMappedOnHide=true.
    // Escape originally relied on a C++ QObject::eventFilter on the picker
    // QQuickWindow. That works reliably for SnapAssist (which destroys on
    // hide) but on the keep-mapped picker the wl_surface lifecycle + the
    // Qt.WindowTransparentForInput flip during hide leaves the eventFilter
    // path inconsistent — KeyPress events don't always reach the QWindow
    // on the warm path. SnapAssistOverlay uses a QML Shortcut and that
    // path is robust against the same lifecycle, so use it here too.
    // Escape is dismissed via the daemon's KGlobalAccel cancel-overlay
    // shortcut — KWin's wlr-layer-shell does not deliver keyboard events
    // to this layer surface in our Qt/KWin combination, so a QML
    // `Shortcut { sequence: "Escape" }` would never fire (verified via
    // Keys.onPressed diagnostic). See start.cpp's layoutPickerRequested
    // handler, which calls WindowDragAdaptor::ensureCancelOverlayShortcut
    // -Registered() so the picker piggybacks on cancelSnap()'s existing
    // Escape grab. cancelSnap() dismisses the picker first when visible.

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
    /// Logically-shown gate for keyboard Shortcuts. Written by C++ alongside
    /// `Surface::show()` / `Surface::hide()` so a logically-hidden picker
    /// (still Qt-visible under keepMappedOnHide=true) doesn't silently
    /// respond to stray accelerator deliveries. See LayoutPickerOverlay.qml's
    /// alias forwarding and snapassist.cpp's matching writes.
    property bool _shortcutsActive: false
    /// Idempotency latch for `dismissRequested`. Multiple rapid backdrop
    /// clicks during the keepMappedOnHide=true fade-out window can fire
    /// `dismissRequested` more than once before `Qt.WindowTransparentForInput`
    /// lands at the QWindow level. Without this, C++ runs Surface::hide()
    /// on an already-Hidden surface and the library logs a qCWarning per
    /// spurious click. Reset by C++ explicitly on every show (QML's
    /// `on<Name>Changed` handler form does not work for underscore-
    /// prefixed properties).
    ///
    /// Sibling latch — OsdDismissable.qml: same at-most-once-per-show
    /// idempotency, but driven by a Timer (auto-dismiss) and reset on
    /// the timer's `runningChanged` transition. The trigger surface and
    /// reset mechanism differ enough that the two are deliberately
    /// separate components; see OsdDismissable.qml for the rationale.
    property bool _dismissed: false
    // Current keyboard selection index — binding is intentionally broken on first
    // keyboard/mouse interaction; the picker is recreated each time so this is safe.
    property int selectedIndex: {
        for (var i = 0; i < layouts.length; i++) {
            if (layouts[i].id === activeLayoutId)
                return i;

        }
        return 0;
    }
    // Grid dimensions
    readonly property int layoutCount: layouts.length
    readonly property int gridColumns: Math.min(layoutCount, Math.max(3, Math.min(5, Math.ceil(Math.sqrt(layoutCount * 1.5)))))
    readonly property int gridRows: gridColumns > 0 ? Math.ceil(layoutCount / gridColumns) : 0
    // Card dimensions
    readonly property int previewWidth: metrics.previewWidth
    readonly property int previewHeight: Math.round(previewWidth / safeAspectRatio)
    readonly property int cardWidth: previewWidth + metrics.paddingSide * 2
    readonly property int cardHeight: previewHeight + metrics.containerPadding + metrics.paddingSide
    readonly property int cardSpacing: metrics.indicatorSpacing

    // Internal signal — host Window re-emits to its public layoutSelected(string).
    signal layoutSelected(string layoutId)

    // Show with animation. After warm-up the host Window stays Qt-visible
    // for its entire lifetime; show() flips dismissed off (so input is
    // accepted again) and runs the fade-in animation. Window.requestActivate
    // is called by the host's show() — this content function intentionally
    // doesn't reach for it (Item is not a Window).
    function show() {
        showAnimation.stop();
        hideAnimation.stop();
        root.opacity = 0;
        container.scale = metrics.showScaleFrom;
        root.dismissed = false;
        showAnimation.start();
    }

    // Hide with animation. Surface stays alive for the next show; the dismiss
    // ScriptAction flips dismissed back on so the host Window's flags binding
    // re-includes WindowTransparentForInput.
    function hide() {
        showAnimation.stop();
        if (root.dismissed)
            return ;

        hideAnimation.start();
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

    // Animated by show/hide animations. Item.opacity works on Wayland where
    // Window.opacity does not — the previous standalone LayoutPickerOverlay
    // wrapped the content in a contentWrapper Item for exactly this reason;
    // now that the root IS that Item, the wrapper layer is gone.
    opacity: 0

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
        // Show/hide animation. Bound to durationOverride below so the picker
        // honours Plasma's system-wide animation-speed preference (the osd.*
        // profiles ship hardcoded fallbacks tuned for the in-shell OSD).
        readonly property int showDuration: Kirigami.Units.shortDuration
        readonly property int hideDuration: Math.round(Kirigami.Units.shortDuration * 0.8)
        readonly property real showScaleFrom: 0.9
        readonly property real hideScaleTo: 0.95
        readonly property real showOvershoot: 1.1
    }

    // Scale uses osd.pop (OutBack overshoot) to preserve the
    // "pop" feel from the pre-PhosphorMotion easing.type=OutBack
    // overshoot=1.2 design.
    ParallelAnimation {
        id: showAnimation

        PhosphorMotionAnimation {
            target: root
            properties: "opacity"
            from: 0
            to: 1
            profile: "osd.show"
            durationOverride: metrics.showDuration
        }

        PhosphorMotionAnimation {
            target: container
            properties: "scale"
            from: metrics.showScaleFrom
            to: 1
            profile: "osd.pop"
            durationOverride: metrics.showDuration
        }

    }

    // Hide animation
    SequentialAnimation {
        id: hideAnimation

        ParallelAnimation {
            PhosphorMotionAnimation {
                target: root
                properties: "opacity"
                to: 0
                profile: "osd.hide"
                durationOverride: metrics.hideDuration
            }

            PhosphorMotionAnimation {
                target: container
                properties: "scale"
                to: metrics.hideScaleTo
                profile: "osd.hide"
                durationOverride: metrics.hideDuration
            }

        }

        ScriptAction {
            script: {
                // Flip dismissed so the host Window's flags binding engages
                // Qt.WindowTransparentForInput. The host listens for the
                // dismissedChanged transition to true and re-emits its own
                // public dismissed() signal to C++ — preserves the existing
                // signal contract without duplicating it on the content.
                root.dismissed = true;
            }
        }

    }

    Shortcut {
        sequence: "Return"
        onActivated: confirmSelection()
    }

    Shortcut {
        sequence: "Enter"
        onActivated: confirmSelection()
    }

    Shortcut {
        sequence: "Left"
        onActivated: moveSelection(-1, 0)
    }

    Shortcut {
        sequence: "Right"
        onActivated: moveSelection(1, 0)
    }

    Shortcut {
        sequence: "Up"
        onActivated: moveSelection(0, -1)
    }

    Shortcut {
        sequence: "Down"
        onActivated: moveSelection(0, 1)
    }

    // Backdrop — click outside to dismiss (transparent, no dim)
    MouseArea {
        anchors.fill: parent
        onClicked: root.hide()
        Accessible.name: i18n("Dismiss layout picker")
        Accessible.role: Accessible.Button
    }

    // Main container card
    QFZCommon.PopupFrame {
        id: container

        // Shader-anchor opt-in: SurfaceAnimator's shader leg walks the
        // animator target's visual children for a `shaderAnchor: true`
        // property tag and parents the transition shader to whatever it
        // finds (sized after it). The backdrop above fills the entire
        // wayland surface; without this tag the shader would render its
        // pixelate / glitch / dissolve effect across the whole screen
        // instead of confining it to the visible popup card the user
        // actually reads as "the picker". Property-based tag (vs
        // objectName) keeps distinct surfaces' anchors independently
        // identifiable under any shared traversal.
        property bool shaderAnchor: true

        anchors.centerIn: parent
        width: gridView.width + metrics.containerPadding
        // top padding + title + gap below title + grid + bottom padding
        height: titleLabel.height + gridView.height + metrics.paddingSide * 3
        backgroundColor: root.backgroundColor
        textColor: root.textColor
        containerRadius: metrics.containerRadius

        // Absorb clicks inside container to prevent backdrop dismiss
        MouseArea {
            anchors.fill: parent
            onClicked: function(mouse) {
                mouse.accepted = true;
            }
        }

        // Title
        Label {
            id: titleLabel

            anchors.top: parent.top
            anchors.topMargin: metrics.paddingSide
            anchors.horizontalCenter: parent.horizontalCenter
            text: i18n("Choose Layout")
            font.pixelSize: Kirigami.Theme.defaultFont.pixelSize * 1.4
            font.weight: Font.DemiBold
            color: root.textColor
        }

        // Layout grid
        Grid {
            id: gridView

            anchors.top: titleLabel.bottom
            anchors.topMargin: metrics.paddingSide
            anchors.horizontalCenter: parent.horizontalCenter
            columns: root.gridColumns
            spacing: root.cardSpacing

            Repeater {
                model: root.layouts

                Item {
                    id: layoutCard

                    property var layoutData: modelData
                    property bool isSelected: index === root.selectedIndex
                    property bool isActive: layoutData.id === root.activeLayoutId
                    property bool isHovered: cardMouse.containsMouse

                    width: root.cardWidth
                    height: root.cardHeight
                    Accessible.role: Accessible.Button
                    Accessible.name: layoutData.name || ""
                    Accessible.focusable: true

                    QFZCommon.LayoutCard {
                        anchors.fill: parent
                        layoutData: layoutCard.layoutData
                        isActive: layoutCard.isActive
                        isSelected: layoutCard.isSelected
                        isHovered: layoutCard.isHovered
                        globalAutoAssign: root.globalAutoAssign
                        showMasterDot: layoutCard.layoutData.isAutotile === true && layoutCard.layoutData.supportsMasterCount === true
                        producesOverlappingZones: layoutCard.layoutData.producesOverlappingZones === true
                        zoneNumberDisplay: layoutCard.layoutData.zoneNumberDisplay || "all"
                        previewWidth: root.previewWidth
                        previewHeight: root.previewHeight
                        // Layout picker features
                        showCardBackground: true
                        interactive: false
                        // Zone appearance (consistent with zone selector)
                        zonePadding: 1
                        edgeGap: 1
                        minZoneSize: 8
                        zoneHighlightColor: root.highlightColor
                        zoneInactiveColor: root.inactiveColor
                        zoneBorderColor: root.borderColor
                        activeOpacity: root.activeOpacity
                        inactiveOpacity: root.inactiveOpacity
                        // Theme
                        highlightColor: root.highlightColor
                        textColor: root.textColor
                        backgroundColor: root.backgroundColor
                        // Font
                        fontFamily: root.fontFamily
                        fontSizeScale: root.fontSizeScale
                        fontWeight: root.fontWeight
                        fontItalic: root.fontItalic
                        fontUnderline: root.fontUnderline
                        fontStrikeout: root.fontStrikeout
                        animationDuration: Kirigami.Units.shortDuration
                    }

                    // Lock overlay for non-active layouts — absorbs all mouse events
                    Rectangle {
                        anchors.fill: parent
                        visible: root.locked && !layoutCard.isActive
                        z: 100
                        color: Qt.rgba(0, 0, 0, 0.5)
                        radius: Kirigami.Units.largeSpacing

                        Kirigami.Icon {
                            anchors.centerIn: parent
                            source: "object-locked"
                            width: Math.min(parent.width, parent.height) * 0.3
                            height: width
                            color: "white"
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.ForbiddenCursor
                            onClicked: function(mouse) {
                                mouse.accepted = true;
                            }
                            onPressed: function(mouse) {
                                mouse.accepted = true;
                            }
                        }

                    }

                    MouseArea {
                        id: cardMouse

                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: !(root.locked && !layoutCard.isActive)
                        cursorShape: root.locked && !layoutCard.isActive ? Qt.ForbiddenCursor : Qt.PointingHandCursor
                        onClicked: {
                            if (root.locked)
                                return ;

                            root.selectedIndex = index;
                            root.confirmSelection();
                        }
                        onEntered: {
                            if (root.locked && !layoutCard.isActive)
                                return ;

                            root.selectedIndex = index;
                        }
                    }

                }

            }

        }

    }

}

import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import qs.Commons
import qs.Ui

// Fullscreen shutdown/reboot cover: fades smoothly to #000000 across all
// screens, holds a brief pure-black beat so the PanelWindow settles, then
// plays ONE random geometric KAYE animation ONCE on the internal laptop panel
// (eDP/LVDS/DSI; external outputs remain pure black and DPMS-off) and settles
// onto the static wordmark pixel-matched with arch-shutdown-splash.
Item {
  id: root

  // Must match LOGO_HEIGHT_FRACTION in /usr/local/bin/arch-shutdown-splash
  // (glyph spans y=30..110 = 80 units of the 520x140 viewBox).
  readonly property real logoHeightFraction: 0.09
  readonly property real animationSpeed: 1.1
  readonly property int settleDelayMs: 220

  property bool active: false
  property bool fadeStarted: false
  property bool animTriggered: false
  property real coverOpacity: 0
  property int activeAnimDurationMs: 2200
  property string activePreset: "expand"

  readonly property string logoScreenName: {
    var screens = Quickshell.screens
    for (var i = 0; i < screens.length; i++) {
      var n = String(screens[i].name || "")
      if (/^(eDP|LVDS|DSI)/i.test(n)) return n
    }
    return screens.length > 0 ? String(screens[0].name || "") : ""
  }

  function pickPreset() {
    var presets = ["expand", "construct", "wireframe"]
    return presets[Math.floor(Math.random() * presets.length)]
  }

  function durationForPreset(name) {
    var base = name === "wireframe" ? 1920 : (name === "construct" ? 1820 : 1450)
    return Math.max(100, Math.round(base * animationSpeed))
  }

  function show() {
    Hyprland.refreshMonitors()
    if (!active) {
      fadeIn.stop()
      coverOpacity = 0
      fadeStarted = false
      animTriggered = false
      activePreset = pickPreset()
      activeAnimDurationMs = fadeIn.duration + settleDelayMs + durationForPreset(activePreset)
      active = true
      safetyTimer.restart()
      Qt.callLater(startFadeIfReady)
    }
    return String(activeAnimDurationMs)
  }

  // Snap straight back to the desktop if reboot/shutdown is aborted or fails.
  function hide() {
    safetyTimer.stop()
    fadeIn.stop()
    active = false
    fadeStarted = false
    animTriggered = false
    coverOpacity = 0
  }

  function startFadeIfReady() {
    if (!active || fadeStarted) return
    if (Quickshell.screens.length > 0 && covers.instances.length < Quickshell.screens.length) return
    fadeStarted = true
    if (fadeIn.duration > 0) fadeIn.restart()
    else {
      coverOpacity = 1
      animTriggered = true
    }
  }

  NumberAnimation {
    id: fadeIn
    target: root
    property: "coverOpacity"
    from: 0
    to: 1
    duration: Style.duration(220)
    easing.type: Easing.OutCubic
    onFinished: if (root.active) root.animTriggered = true
  }

  // Never leave the desktop permanently covered if the exit request fails.
  Timer {
    id: safetyTimer
    interval: 15000
    onTriggered: root.hide()
  }

  Variants {
    id: covers
    model: root.active ? Quickshell.screens : []

    PanelWindow {
      id: panel
      required property var modelData
      readonly property bool showLogoHere: String(modelData.name || "") === root.logoScreenName

      screen: modelData
      color: "transparent"
      anchors { top: true; bottom: true; left: true; right: true }
      exclusionMode: ExclusionMode.Ignore
      WlrLayershell.layer: WlrLayer.Overlay
      WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive
      WlrLayershell.namespace: "desktop-shutdown"

      MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        cursorShape: Qt.BlankCursor
      }

      Component.onCompleted: {
        if ("cursorShape" in WlrLayershell) WlrLayershell.cursorShape = Qt.BlankCursor
        root.startFadeIfReady()
      }

      Rectangle {
        anchors.fill: parent
        color: "#000000"
        opacity: root.coverOpacity
        clip: true

        Loader {
          id: logoLoader
          active: panel.showLogoHere
          anchors.centerIn: parent

          sourceComponent: KayeAnimatedLogo {
            id: animLogo
            readonly property real dpr: Math.max(1, panel.screen ? panel.screen.devicePixelRatio : 1)
            readonly property real physH: panel.screen ? Math.round(panel.screen.height * dpr) : 1080
            // Visible KAYE glyph spans y=30..110 (80 units of the 520x140 viewBox).
            readonly property real glyphPhysH: Math.max(16, Math.round(physH * root.logoHeightFraction))
            readonly property real vbScale: glyphPhysH / 80.0

            width: (520.0 * vbScale) / dpr
            height: (140.0 * vbScale) / dpr
            color: "#eaeaea"
            autoPlay: false
            speedMultiplier: root.animationSpeed
            startDelayMs: root.settleDelayMs
            forcedPreset: root.activePreset

            Component.onCompleted: {
              if (root.animTriggered) playRandomOnce()
            }

            Connections {
              target: root
              function onAnimTriggeredChanged() {
                if (root.animTriggered) animLogo.playRandomOnce()
              }
            }
          }
        }
      }
    }
  }
}

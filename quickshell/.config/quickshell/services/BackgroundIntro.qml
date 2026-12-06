import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Io
import qs.Commons

// Lightweight first-entry startup veil: holds #000000 briefly on fresh Hyprland
// login while Quickshell & bar widgets settle, then fades smoothly 1 -> 0 and
// tears down its Loader completely. Never runs on mid-session qs restarts
// (keyed on HYPRLAND_INSTANCE_SIGNATURE) and never captures input.
Item {
  id: root

  property var host: null
  readonly property bool cover: false
  readonly property bool startupPending: false
  readonly property bool desktopReady: true
  readonly property bool revealing: veilFading
  readonly property string currentSessionId: Quickshell.env("DESKTOP_SESSION_ID") || Quickshell.env("HYPRLAND_INSTANCE_SIGNATURE") || ""
  readonly property bool sessionConsumed: currentSessionId !== "" && String(sessionMarker.text() || "").trim() === currentSessionId

  property bool veilActive: !sessionConsumed && currentSessionId !== ""
  property real veilOpacity: veilActive ? 1 : 0
  property bool veilFading: false
  property string transitionImage: ""
  property string transitionOldImage: ""
  property real transitionProgress: 0
  property bool transitionActive: false
  property bool transitionAnimStarted: false

  function startTransition(path, oldPath) {
    if (!path || root.veilActive || Style.reduceMotion) return
    transitionAnim.stop()
    transitionSafetyTimer.stop()
    transitionImage = path
    transitionOldImage = oldPath || ""
    transitionProgress = 0
    transitionAnimStarted = false
    transitionActive = true
    transitionSafetyTimer.restart()
  }

  function beginTransitionAnim() {
    if (!root.transitionActive || root.transitionAnimStarted) return
    root.transitionAnimStarted = true
    transitionDelayTimer.restart()
  }

  function finishTransition() {
    transitionDelayTimer.stop()
    transitionAnim.stop()
    transitionSafetyTimer.stop()
    transitionActive = false
    transitionAnimStarted = false
    transitionImage = ""
    transitionOldImage = ""
    transitionProgress = 0
  }

  Timer {
    id: transitionDelayTimer
    interval: 60
    repeat: false
    onTriggered: if (root.transitionActive) transitionAnim.restart()
  }

  NumberAnimation {
    id: transitionAnim
    target: root
    property: "transitionProgress"
    from: 0
    to: 1
    duration: Style.duration(600)
    easing.type: Easing.InOutCubic
    onStopped: if (root.transitionActive && root.transitionProgress >= 0.999) root.finishTransition()
  }

  Timer {
    id: transitionSafetyTimer
    interval: 1500
    repeat: false
    onTriggered: root.finishTransition()
  }

  function beginVeilFade() {
    if (!veilActive || veilFading) return
    veilFading = true
    veilWaitTimer.stop()
    veilFadeOut.restart()
  }

  function finishVeil() {
    veilWaitTimer.stop()
    veilSafetyTimer.stop()
    veilFadeOut.stop()
    veilActive = false
    veilFading = false
    veilOpacity = 0
  }

  NumberAnimation {
    id: veilFadeOut
    target: root
    property: "veilOpacity"
    from: 1
    to: 0
    duration: Style.duration(400)
    easing.type: Easing.OutCubic
    onStopped: if (root.veilFading && root.veilOpacity <= 0.001) root.finishVeil()
  }

  Timer {
    id: veilWaitTimer
    interval: 260
    running: root.veilActive
    repeat: false
    onTriggered: root.beginVeilFade()
  }

  Timer {
    id: veilSafetyTimer
    interval: 1400
    running: root.veilActive
    repeat: false
    onTriggered: root.finishVeil()
  }

  Connections {
    target: root.host && root.host.bar ? root.host.bar : null
    ignoreUnknownSignals: true
    function onStartupRevealedChanged() {
      if (root.host && root.host.bar && root.host.bar.startupRevealed) {
        root.beginVeilFade()
      }
    }
  }

  FileView {
    id: sessionMarker
    path: Quickshell.env("HOME") + "/.local/state/desktop/background-intro.session-id"
    blockLoading: true
    watchChanges: false
    printErrors: false
  }

  Process {
    id: sessionMarkerWrite
    command: ["sh", "-c", "mkdir -p \"$HOME/.local/state/desktop\" && printf '%s\\n' \"$1\" > \"$HOME/.local/state/desktop/background-intro.session-id\"", "session-marker", root.currentSessionId]
  }

  Component.onCompleted: {
    if (veilActive && currentSessionId !== "") sessionMarkerWrite.running = true
  }

  // Loader destroys the Variants + PanelWindow surfaces immediately once
  // fade-out completes (0 idle surfaces, 0 idle memory).
  Loader {
    active: root.veilActive
    sourceComponent: Component {
      Variants {
        model: Quickshell.screens

        PanelWindow {
          required property var modelData
          screen: modelData
          color: "transparent"
          mask: Region {}
          anchors { top: true; bottom: true; left: true; right: true }
          exclusionMode: ExclusionMode.Ignore
          WlrLayershell.layer: WlrLayer.Overlay
          WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
          WlrLayershell.namespace: "desktop-startup-veil"

          Rectangle {
            anchors.fill: parent
            color: "#000000"
            opacity: root.veilOpacity
          }
        }
      }
    }
  }

  // Lightweight expanding-box wallpaper transition: unloads when idle (0 RAM).
  Loader {
    active: root.transitionActive && root.transitionImage !== ""
    sourceComponent: Component {
      Variants {
        model: Quickshell.screens

        PanelWindow {
          id: bgPanel
          required property var modelData
          screen: modelData
          color: "transparent"
          mask: Region {}
          anchors { top: true; bottom: true; left: true; right: true }
          exclusionMode: ExclusionMode.Ignore
          WlrLayershell.layer: WlrLayer.Bottom
          WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
          WlrLayershell.namespace: "desktop-bg-transition"

          Image {
            anchors.fill: parent
            visible: root.transitionOldImage !== ""
            fillMode: Image.PreserveAspectCrop
            source: root.transitionOldImage !== "" ? "file://" + root.transitionOldImage : ""
            asynchronous: false
            cache: false
          }

          Item {
            anchors.centerIn: parent
            width: Math.round(parent.width * root.transitionProgress)
            height: Math.round(parent.height * root.transitionProgress)
            clip: true

            Image {
              anchors.centerIn: parent
              width: bgPanel.width
              height: bgPanel.height
              fillMode: Image.PreserveAspectCrop
              source: "file://" + root.transitionImage
              asynchronous: true
              cache: false
              onStatusChanged: if (status === Image.Ready) root.beginTransitionAnim()
              Component.onCompleted: if (status === Image.Ready) root.beginTransitionAnim()
            }
          }
        }
      }
    }
  }
}

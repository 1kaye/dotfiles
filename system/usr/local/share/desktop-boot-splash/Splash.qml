import QtQuick
import Quickshell
import Quickshell.Wayland

// Fullscreen boot splash surface per output: centered custom logo on #000000,
// password unlock field below it, and smooth loading progress bar after Enter.
PanelWindow {
  id: window

  required property var shell
  readonly property var colors: shell.colors
  readonly property Password password: shell.password
  readonly property Layouts layouts: shell.layouts

  anchors {
    top: true
    bottom: true
    left: true
    right: true
  }
  exclusionMode: ExclusionMode.Ignore
  WlrLayershell.layer: WlrLayer.Overlay
  WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive
  WlrLayershell.namespace: "desktop-boot-splash"
  color: colors.background

  FontLoader {
    id: mono
    source: "file:///usr/share/fonts/noto/NotoSansMono-Regular.ttf"
  }

  MouseArea {
    id: pointer

    property point last: Qt.point(NaN, NaN)
    property bool moved: false

    anchors.fill: parent
    acceptedButtons: Qt.NoButton
    hoverEnabled: true
    cursorShape: field.visible && moved ? Qt.ArrowCursor : Qt.BlankCursor
    onPositionChanged: mouse => {
      if (field.visible && !isNaN(last.x) && (mouse.x !== last.x || mouse.y !== last.y)) moved = true
      last = Qt.point(mouse.x, mouse.y)
    }
    onMovedChanged: if (moved) window.shell.showPointer()
  }

  function reveal(shown, held) {
    password.revealHeld = !!held && shown && field.visible
    password.revealed = shown && field.visible
  }

  // Exact logoHeightFraction = 0.09 matching ShutdownCover.qml and
  // /usr/local/bin/arch-shutdown-splash (520x140 viewBox; glyph y=30..110 = 80u).
  Logo {
    id: logo
    readonly property real logoHeightFraction: 0.09
    readonly property real glyphH: Math.max(40, Math.round(window.height * logoHeightFraction))
    readonly property real vbScale: glyphH / 80.0
    anchors.centerIn: parent
    width: Math.round(520.0 * vbScale)
    height: Math.round(140.0 * vbScale)
    color: window.colors.foreground
    autoPlay: true
    speedMultiplier: 1.1
    startDelayMs: 260
  }

  Item {
    id: field
    visible: window.shell.phase === "password"
    onVisibleChanged: if (!visible) {
      pointer.moved = false
      window.reveal(false)
    }
    width: 286
    height: 48
    x: (parent.width - width) / 2
    // Place 40px below the visible glyph bottom (glyph spans y=30..110 of 140).
    y: logo.y + Math.round(logo.height * 110 / 140) + 40

    readonly property color color: window.password.failed ? window.colors.error : window.colors.foreground
    readonly property real contentEnd: width - eye.anchors.rightMargin - eye.width - 8

    Lock {
      anchors.right: parent.left
      anchors.rightMargin: 15
      anchors.verticalCenter: parent.verticalCenter
      height: parent.height * 0.8
      color: field.color
      cutout: window.colors.background
    }

    Rectangle {
      anchors.fill: parent
      color: Qt.rgba(1, 1, 1, 0.04)
      border.width: 2
      border.color: field.color
    }

    Eye {
      id: eye
      anchors.right: parent.right
      anchors.rightMargin: 16
      anchors.verticalCenter: parent.verticalCenter
      height: 14
      color: field.color
      cutout: Qt.tint(window.colors.background, Qt.rgba(1, 1, 1, 0.04))
      crossed: !window.password.revealed

      MouseArea {
        anchors.fill: parent
        anchors.margins: -8
        onClicked: window.reveal(!window.password.revealed)
      }
    }

    Item {
      x: 18
      width: field.contentEnd - x
      height: parent.height
      clip: true
      visible: window.password.revealed

      Text {
        id: shown
        x: Math.min(0, parent.width - width)
        anchors.verticalCenter: parent.verticalCenter
        text: window.password.text
        textFormat: Text.PlainText
        font.family: mono.name
        font.pixelSize: 20
        color: window.colors.foreground
      }
    }

    Repeater {
      model: window.password.revealed ? 0 : Math.max(0, Math.min(Math.floor((field.contentEnd - 27) / 12) + 1, [...window.password.text].length))

      Rectangle {
        required property int index
        x: 20 + index * 12
        y: (field.height - height) / 2
        width: 7
        height: 7
        radius: 3.5
        color: window.colors.foreground
      }
    }
  }

  Item {
    id: layoutIndicator
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.margins: 32
    width: toggle.width
    height: toggle.height
    visible: field.visible && window.layouts.count > 1

    property color tint: window.colors.foreground

    ColorAnimation {
      id: layoutFlash
      target: layoutIndicator
      property: "tint"
      from: window.colors.accent
      to: window.colors.foreground
      duration: 450
      easing.type: Easing.OutQuad
    }

    Connections {
      target: window.layouts
      function onIndexChanged() {
        if (field.visible) layoutFlash.restart()
      }
    }

    Row {
      id: toggle
      spacing: 10

      Text {
        anchors.verticalCenter: parent.verticalCenter
        text: window.layouts.label
        textFormat: Text.PlainText
        font.family: mono.name
        font.pixelSize: 16
        color: layoutIndicator.tint
      }

      Keyboard {
        anchors.verticalCenter: parent.verticalCenter
        height: 14
        color: layoutIndicator.tint
      }
    }

    MouseArea {
      anchors.fill: parent
      anchors.margins: -8
      onClicked: {
        window.layouts.next()
        window.password.touchReveal()
      }
    }
  }

  // Smooth 300x10 progress bar shown after Enter while unlocking & booting.
  Rectangle {
    visible: window.shell.phase === "progress"
    width: 300
    height: 10
    radius: 5
    x: (parent.width - width) / 2
    y: field.y + (field.height - height) / 2
    color: Qt.tint(window.colors.background, Qt.alpha(window.colors.foreground, 0.12))

    Rectangle {
      width: Math.max(1, Math.round(parent.width * window.shell.progress))
      height: parent.height
      radius: parent.radius
      color: window.colors.accent
    }
  }

  Text {
    x: (parent.width - width) / 2
    y: field.y + field.height + 24
    width: Math.min(implicitWidth, parent.width - 80)
    text: window.shell.message ?? ""
    textFormat: Text.PlainText
    elide: Text.ElideRight
    font.family: mono.name
    font.pixelSize: 16
    color: window.colors.foreground
  }

  TextInput {
    width: 1
    height: 1
    opacity: 0
    focus: true
    echoMode: TextInput.Password

    onTextChanged: {
      if (text === "") return
      window.password.append(text)
      text = ""
    }

    Keys.onReleased: event => {
      if (event.key === Qt.Key_F8 && !event.isAutoRepeat && window.password.revealHeld) {
        window.reveal(false)
      }
    }
    Keys.onPressed: event => {
      event.accepted = true
      const action = window.password.actionForKey(
        event.key, event.modifiers, event.text, event.isAutoRepeat,
        field.visible, window.layouts.count
      )
      if (action === "toggleReveal") {
        window.reveal(!window.password.revealed)
      } else if (action === "nextLayout") {
        window.layouts.next()
        window.password.touchReveal()
      } else if (action === "reveal") {
        window.reveal(true, true)
      } else if (action === "dismiss") {
        window.shell.dismiss()
      } else if (action === "submit") {
        window.shell.submit()
      } else if (action === "removeLast") {
        window.password.removeLast()
      } else if (action === "clear") {
        window.password.clear()
      } else if (action === "append") {
        window.password.append(event.text)
      }
    }
  }
}

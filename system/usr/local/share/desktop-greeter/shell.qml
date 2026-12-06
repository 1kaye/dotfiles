import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Services.Greetd
import Quickshell.Wayland

ShellRoot {
  id: root

  readonly property color bg: "#000000"
  readonly property color cardBg: "#1a1b26"
  readonly property color inputBg: "#13141c"
  readonly property color fg: "#a9b1d6"
  readonly property color fgBright: "#c0caf5"
  readonly property color fgDim: "#565f89"
  readonly property color accent: "#7aa2f7"
  readonly property color red: "#f7768e"
  readonly property color borderSubtle: "#292e42"
  readonly property string fontFamily: "JetBrainsMono Nerd Font"
  readonly property url logoSource: Qt.resolvedUrl("kaye-wordmark.svg")

  readonly property var sessionCommand: ["uwsm", "start", "-e", "-D", "Hyprland", "hyprland.desktop"]

  property string username: "ikaye"
  property string password: ""
  property string pendingPassword: ""
  property bool busy: false
  property bool revealPassword: false
  property string errorMessage: ""
  property string statusMessage: ""

  function submit() {
    var user = String(username || "").trim()
    if (!user) {
      errorMessage = "Enter a username"
      return
    }
    if (busy) return
    errorMessage = ""
    statusMessage = "Authenticating…"
    busy = true
    pendingPassword = password
    password = ""
    Greetd.createSession(user)
  }

  function resetWithError(msg) {
    busy = false
    pendingPassword = ""
    statusMessage = ""
    errorMessage = msg || "Authentication failed"
  }

  Connections {
    target: Greetd

    function onAuthMessage(message, error, responseRequired, echoResponse) {
      if (error && message) {
        root.errorMessage = String(message)
      }
      if (!responseRequired) return
      if (root.pendingPassword === "" && !echoResponse) {
        Greetd.cancelSession()
        root.resetWithError(message || "Password required")
        return
      }
      var reply = root.pendingPassword
      root.pendingPassword = ""
      Greetd.respond(reply)
    }

    function onReadyToLaunch() {
      root.statusMessage = "Starting Hyprland…"
      Greetd.launch(root.sessionCommand, [], true)
    }

    function onAuthFailure(message) {
      Greetd.cancelSession()
      root.resetWithError(message || "Invalid password")
    }

    function onError(err) {
      Greetd.cancelSession()
      root.resetWithError(err || "Login service error")
    }
  }

  // Clock ticker for subtle top-center time readout
  property date now: new Date()
  Timer {
    interval: 1000
    running: true
    repeat: true
    onTriggered: root.now = new Date()
  }

  Variants {
    model: Quickshell.screens

    PanelWindow {
      id: win
      required property var modelData
      readonly property bool primary: Quickshell.screens.length > 0 && modelData === Quickshell.screens[0]

      screen: modelData
      anchors { top: true; bottom: true; left: true; right: true }
      color: root.bg
      exclusionMode: ExclusionMode.Ignore
      WlrLayershell.namespace: "desktop-greeter"
      WlrLayershell.layer: WlrLayer.Overlay
      WlrLayershell.keyboardFocus: primary ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

      // Subtle clock at top center on primary screen
      Text {
        visible: win.primary
        anchors.top: parent.top
        anchors.topMargin: 28
        anchors.horizontalCenter: parent.horizontalCenter
        text: Qt.formatDateTime(root.now, "dddd, d MMMM · HH:mm")
        color: root.fgDim
        font.family: root.fontFamily
        font.pixelSize: 13
        renderType: Text.NativeRendering
      }

      // Secondary screens show pure black
      // Primary screen centered login column
      ColumnLayout {
        visible: win.primary
        anchors.centerIn: parent
        width: 320
        spacing: 20

        // KAYE geometric wordmark (520x140)
        Image {
          Layout.alignment: Qt.AlignHCenter
          Layout.preferredWidth: 260
          Layout.preferredHeight: 70
          sourceSize.width: 520
          sourceSize.height: 140
          source: root.logoSource
          fillMode: Image.PreserveAspectFit
          smooth: true
        }

        // Tokyo Night login card
        Rectangle {
          Layout.fillWidth: true
          implicitHeight: formCol.implicitHeight + 28
          color: root.cardBg
          border.color: root.errorMessage !== "" ? root.red : root.accent
          border.width: 2

          ColumnLayout {
            id: formCol
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            // Username field
            ColumnLayout {
              Layout.fillWidth: true
              spacing: 4

              Text {
                text: "USER"
                color: root.fgDim
                font.family: root.fontFamily
                font.pixelSize: 10
                font.bold: true
                renderType: Text.NativeRendering
              }

              Rectangle {
                Layout.fillWidth: true
                implicitHeight: 34
                color: root.inputBg
                border.color: userInput.activeFocus ? root.accent : root.borderSubtle
                border.width: 1

                TextInput {
                  id: userInput
                  anchors.fill: parent
                  anchors.leftMargin: 10
                  anchors.rightMargin: 10
                  verticalAlignment: Text.AlignVCenter
                  text: root.username
                  enabled: !root.busy
                  color: root.fgBright
                  selectionColor: root.accent
                  selectedTextColor: root.inputBg
                  font.family: root.fontFamily
                  font.pixelSize: 13
                  clip: true
                  onTextChanged: root.username = text
                  Keys.onTabPressed: passInput.forceActiveFocus()
                  Keys.onReturnPressed: passInput.forceActiveFocus()
                  Keys.onEnterPressed: passInput.forceActiveFocus()
                }
              }
            }

            // Password field
            ColumnLayout {
              Layout.fillWidth: true
              spacing: 4

              Text {
                text: "PASSWORD"
                color: root.fgDim
                font.family: root.fontFamily
                font.pixelSize: 10
                font.bold: true
                renderType: Text.NativeRendering
              }

              Rectangle {
                Layout.fillWidth: true
                implicitHeight: 34
                color: root.inputBg
                border.color: root.errorMessage !== "" ? root.red : (passInput.activeFocus ? root.accent : root.borderSubtle)
                border.width: 1

                RowLayout {
                  anchors.fill: parent
                  anchors.leftMargin: 10
                  anchors.rightMargin: 8
                  spacing: 6

                  TextInput {
                    id: passInput
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    verticalAlignment: Text.AlignVCenter
                    text: root.password
                    enabled: !root.busy
                    echoMode: root.revealPassword ? TextInput.Normal : TextInput.Password
                    color: root.fgBright
                    selectionColor: root.accent
                    selectedTextColor: root.inputBg
                    font.family: root.fontFamily
                    font.pixelSize: 13
                    clip: true
                    focus: win.primary

                    onTextChanged: {
                      root.password = text
                      if (text.length > 0 && root.errorMessage !== "") root.errorMessage = ""
                    }

                    Component.onCompleted: {
                      if (win.primary) Qt.callLater(function() { passInput.forceActiveFocus() })
                    }

                    Connections {
                      target: root
                      function onBusyChanged() {
                        if (!root.busy && win.primary) {
                          passInput.text = ""
                          Qt.callLater(function() { passInput.forceActiveFocus() })
                        }
                      }
                    }

                    Keys.onEscapePressed: {
                      root.password = ""
                      passInput.text = ""
                      root.errorMessage = ""
                    }
                    Keys.onBacktabPressed: userInput.forceActiveFocus()
                    Keys.onReturnPressed: root.submit()
                    Keys.onEnterPressed: root.submit()

                    Text {
                      anchors.fill: parent
                      verticalAlignment: Text.AlignVCenter
                      text: "Enter password…"
                      color: root.fgDim
                      font: passInput.font
                      visible: passInput.text === "" && !root.busy
                      renderType: Text.NativeRendering
                    }
                  }

                  Text {
                    text: root.revealPassword ? "󰈉" : "󰈈"
                    color: eyeArea.containsMouse ? root.fgBright : root.fgDim
                    font.family: root.fontFamily
                    font.pixelSize: 13
                    renderType: Text.NativeRendering

                    MouseArea {
                      id: eyeArea
                      anchors.fill: parent
                      hoverEnabled: true
                      cursorShape: Qt.PointingHandCursor
                      onClicked: root.revealPassword = !root.revealPassword
                    }
                  }
                }
              }
            }

            // Status / Error line
            Text {
              visible: root.errorMessage !== "" || root.statusMessage !== ""
              Layout.fillWidth: true
              text: root.errorMessage !== "" ? root.errorMessage : root.statusMessage
              color: root.errorMessage !== "" ? root.red : root.accent
              font.family: root.fontFamily
              font.pixelSize: 11
              wrapMode: Text.WordWrap
              renderType: Text.NativeRendering
            }

            // Submit button
            Rectangle {
              Layout.fillWidth: true
              implicitHeight: 32
              color: root.busy ? root.borderSubtle : (loginArea.containsMouse ? "#8bb0ff" : root.accent)

              Text {
                anchors.centerIn: parent
                text: root.busy ? "Signing in…" : "Unlock"
                color: root.inputBg
                font.family: root.fontFamily
                font.pixelSize: 12
                font.bold: true
                renderType: Text.NativeRendering
              }

              MouseArea {
                id: loginArea
                anchors.fill: parent
                hoverEnabled: true
                enabled: !root.busy
                cursorShape: Qt.PointingHandCursor
                onClicked: root.submit()
              }
            }
          }
        }
      }

      // Bottom Reboot / Shutdown buttons on primary screen
      Row {
        visible: win.primary
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 16

        Rectangle {
          width: rebootRow.implicitWidth + 20
          height: 30
          color: rebootArea.containsMouse ? root.cardBg : "transparent"
          border.color: rebootArea.containsMouse ? root.accent : root.borderSubtle
          border.width: 1

          Row {
            id: rebootRow
            anchors.centerIn: parent
            spacing: 6
            Text {
              text: "󰜉"
              color: root.fg
              font.family: root.fontFamily
              font.pixelSize: 12
              renderType: Text.NativeRendering
            }
            Text {
              text: "Reboot"
              color: root.fg
              font.family: root.fontFamily
              font.pixelSize: 11
              renderType: Text.NativeRendering
            }
          }

          MouseArea {
            id: rebootArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Quickshell.execDetached(["systemctl", "reboot"])
          }
        }

        Rectangle {
          width: poweroffRow.implicitWidth + 20
          height: 30
          color: poweroffArea.containsMouse ? root.cardBg : "transparent"
          border.color: poweroffArea.containsMouse ? root.red : root.borderSubtle
          border.width: 1

          Row {
            id: poweroffRow
            anchors.centerIn: parent
            spacing: 6
            Text {
              text: "󰐥"
              color: root.red
              font.family: root.fontFamily
              font.pixelSize: 12
              renderType: Text.NativeRendering
            }
            Text {
              text: "Shutdown"
              color: root.fg
              font.family: root.fontFamily
              font.pixelSize: 11
              renderType: Text.NativeRendering
            }
          }

          MouseArea {
            id: poweroffArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Quickshell.execDetached(["systemctl", "poweroff"])
          }
        }
      }
    }
  }
}

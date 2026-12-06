import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import qs.Commons
import qs.Commons as Commons
import qs.Ui

Item {
  id: root

  property string shellRootPath: Quickshell.shellDir
  property var shell: null
  property var manifest: null

  property bool opened: false
  property string subview: ""
  property int selectedIndex: 0
  property bool cursorActive: true

  // First-party services backing reactive toggles.
  readonly property var nightlightService: root.shell ? root.shell.firstPartyServiceFor("desktop.nightlight") : null
  readonly property var idleService: root.shell ? root.shell.firstPartyServiceFor("desktop.idle") : null
  readonly property var notificationService: root.shell ? root.shell.firstPartyServiceFor("desktop.notifications") : null

  // Live toggle states.
  readonly property bool nightlightOn: nightlightService ? nightlightService.enabled === true : false
  readonly property bool stayAwakeOn: idleService ? idleService.stayAwake === true : false
  readonly property bool dndOn: notificationService ? notificationService.doNotDisturb === true : false
  property bool barOffFallback: false
  readonly property bool barVisible: root.shell && root.shell.bar
    ? root.shell.bar.barHidden !== true
    : !root.barOffFallback
  property bool gapsOn: true
  property bool transparencyOn: false
  property bool sudoGranted: false
  property string sudoDetail: ""
  property bool sudoRefreshPending: false

  // Shares the [menu] surface tokens so themes styling the menu style toggles identically.
  property color background: Commons.Color.menu.background
  property color foreground: Commons.Color.menu.text
  property color border: Commons.Color.menu.border
  property var borderSpec: Border.surfaceSpec("menu", "border", border, Math.max(1, Style.space(2)))
  property color scrim: Commons.Color.menu.scrim
  property color selectedBackground: Commons.Color.menu.selectedBackground
  property color selectedText: Commons.Color.menu.selectedText
  property color selectedBorder: Commons.Color.menu.selectedBorder
  property var selectedBorderSpec: Border.surfaceSpec("menu", "selected-border", selectedBorder, 0)
  readonly property int cornerRadius: Style.cornerRadius
  property string fontFamily: Style.font.menuFamily
  property int contentMargin: Style.spacing.panelPadding
  property int headerHeight: Math.max(Style.space(34), Style.font.title + Style.spacing.controlPaddingY * 2)
  property int contentSpacing: Style.spacing.md
  property int rowHeight: Math.max(Style.space(48), Style.font.body + Style.font.caption + Style.spacing.rowPaddingX * 2)
  property int rowSpacing: Style.spacing.xs
  property int cardWidth: Math.min(Style.space(380), panel.width - Style.gapsOut * 2)

  readonly property var toggleRows: [
    {
      id: "nightlight",
      icon: "󰔎",
      label: Commons.I18n.t("toggle.nightlight"),
      detail: root.nightlightOn ? Commons.I18n.t("toggle.nightlightOn") : Commons.I18n.t("toggle.nightlightOff"),
      checked: root.nightlightOn,
      isSwitch: true,
      urgent: false
    },
    {
      id: "stay-awake",
      icon: "",
      label: Commons.I18n.t("toggle.stayAwake"),
      detail: root.stayAwakeOn ? Commons.I18n.t("toggle.stayAwakeOn") : Commons.I18n.t("toggle.stayAwakeOff"),
      checked: root.stayAwakeOn,
      isSwitch: true,
      urgent: false
    },
    {
      id: "dnd",
      icon: "󰂛",
      label: Commons.I18n.t("toggle.dnd"),
      detail: root.dndOn ? Commons.I18n.t("toggle.dndOn") : Commons.I18n.t("toggle.dndOff"),
      checked: root.dndOn,
      isSwitch: true,
      urgent: false
    },
    {
      id: "bar",
      icon: "󰍜",
      label: Commons.I18n.t("toggle.bar"),
      detail: root.barVisible ? Commons.I18n.t("toggle.barShown") : Commons.I18n.t("toggle.barHidden"),
      checked: root.barVisible,
      isSwitch: true,
      urgent: false
    },
    {
      id: "gaps",
      icon: "󰹑",
      label: Commons.I18n.t("toggle.gaps"),
      detail: root.gapsOn ? Commons.I18n.t("toggle.gapsOn") : Commons.I18n.t("toggle.gapsOff"),
      checked: root.gapsOn,
      isSwitch: true,
      urgent: false
    },
    {
      id: "transparency",
      icon: "󰂵",
      label: Commons.I18n.t("toggle.transparency"),
      detail: root.transparencyOn ? Commons.I18n.t("toggle.transparencyOn") : Commons.I18n.t("toggle.transparencyOff"),
      checked: root.transparencyOn,
      isSwitch: true,
      urgent: false
    },
    {
      id: "sudo",
      icon: "󰟵",
      label: Commons.I18n.t("toggle.sudo"),
      detail: root.sudoGranted
        ? (root.sudoDetail || Commons.I18n.t("toggle.sudoActive"))
        : Commons.I18n.t("toggle.sudoOff"),
      checked: root.sudoGranted,
      isSwitch: true,
      urgent: true
    }
  ]

  readonly property var sudoDurationRows: [
    { id: "15", icon: "󰔟", label: Commons.I18n.t("toggle.sudo15m"), detail: "", checked: false, isSwitch: false, urgent: false },
    { id: "30", icon: "󰔟", label: Commons.I18n.t("toggle.sudo30m"), detail: "", checked: false, isSwitch: false, urgent: false },
    { id: "60", icon: "󰔟", label: Commons.I18n.t("toggle.sudo1h"), detail: "", checked: false, isSwitch: false, urgent: false },
    { id: "1440", icon: "󰔟", label: Commons.I18n.t("toggle.sudo1d"), detail: "", checked: false, isSwitch: false, urgent: false },
    { id: "permanent", icon: "󰌿", label: Commons.I18n.t("toggle.sudoPermanent"), detail: "", checked: false, isSwitch: false, urgent: true }
  ]

  readonly property var currentRows: root.subview === "passwordless-sudo" ? root.sudoDurationRows : root.toggleRows
  readonly property int listHeight: currentRows.length * rowHeight + Math.max(0, currentRows.length - 1) * rowSpacing
  readonly property int verticalBorderInset: Math.round(Border.top(root.borderSpec) + Border.bottom(root.borderSpec))
  readonly property int cardHeight: Math.min(
    verticalBorderInset + contentMargin * 2 + headerHeight + contentSpacing + listHeight,
    panel.height - Style.gapsOut * 2
  )

  function open(payloadJson) {
    var payload = ({})
    try { payload = JSON.parse(payloadJson || "{}") } catch (e) { payload = ({}) }

    root.subview = payload.subview === "passwordless-sudo" ? "passwordless-sudo" : ""
    root.selectedIndex = 0
    root.cursorActive = true
    root.disarmPointer()
    root.refreshStates()
    root.opened = true
    Qt.callLater(function() { keyCatcher.forceActiveFocus() })
  }

  function close() {
    root.opened = false
    root.subview = ""
  }

  function dismiss() {
    root.opened = false
    root.subview = ""
    if (root.shell && typeof root.shell.hide === "function")
      root.shell.hide((root.manifest && root.manifest.id) || "desktop.toggle")
  }

  function toggle() {
    if (root.opened) root.dismiss()
    else root.open("{}")
  }

  function refreshStates() {
    if (root.nightlightService && typeof root.nightlightService.refresh === "function")
      root.nightlightService.refresh()
    if (!root.shell || !root.shell.bar) {
      if (!barOffProbe.running) barOffProbe.running = true
    }
    if (!gapsProbe.running) gapsProbe.running = true
    if (!transparencyProbe.running) transparencyProbe.running = true
    root.refreshSudoStatus()
  }

  function refreshSudoStatus() {
    if (sudoStatusProc.running) {
      root.sudoRefreshPending = true
      return
    }
    root.sudoRefreshPending = false
    sudoStatusProc.running = true
  }

  function disarmPointer() {
    pointerGate.reset()
  }

  function select(delta) {
    var count = root.currentRows.length
    if (count === 0) return
    root.disarmPointer()
    if (!root.cursorActive) {
      root.cursorActive = true
      root.selectedIndex = delta < 0 ? count - 1 : 0
    } else {
      root.selectedIndex = (root.selectedIndex + delta + count) % count
    }
    rowList.positionViewAtIndex(root.selectedIndex, ListView.Contain)
  }

  function selectAbsolute(index) {
    var count = root.currentRows.length
    if (count === 0) return
    root.disarmPointer()
    root.cursorActive = true
    root.selectedIndex = Math.max(0, Math.min(index, count - 1))
    rowList.positionViewAtIndex(root.selectedIndex, ListView.Contain)
  }

  function enterSudoPicker() {
    root.subview = "passwordless-sudo"
    root.selectedIndex = 0
    root.cursorActive = true
    root.disarmPointer()
  }

  function leaveSudoPicker() {
    root.subview = ""
    root.selectedIndex = root.toggleRows.length - 1
    root.cursorActive = true
    root.disarmPointer()
  }

  function activateIndex(index) {
    var rows = root.currentRows
    if (index < 0 || index >= rows.length) return
    var entry = rows[index]

    if (root.subview === "passwordless-sudo") {
      // Dismiss before invoking pkexec so PolkitAgent receives clean focus.
      root.dismiss()
      Util.execArgv(["sudo-passwordless", entry.id])
      return
    }

    if (entry.id === "nightlight") {
      if (root.nightlightService) root.nightlightService.setNightlight(!root.nightlightOn)
      else Util.execArgv(["toggle-nightlight"])
    } else if (entry.id === "stay-awake") {
      if (root.idleService) root.idleService.setIdleEnabled(root.stayAwakeOn)
      else Util.execArgv(["toggle-idle"])
    } else if (entry.id === "dnd") {
      if (root.notificationService) root.notificationService.setDoNotDisturb(!root.dndOn)
      else Util.execArgv(["toggle-dnd"])
    } else if (entry.id === "bar") {
      Util.execArgv(["toggle-bar"])
      if (!root.shell || !root.shell.bar) root.barOffFallback = !root.barOffFallback
    } else if (entry.id === "gaps") {
      if (!gapsToggleProc.running) {
        root.gapsOn = !root.gapsOn
        gapsToggleProc.running = true
      }
    } else if (entry.id === "transparency") {
      if (!transparencyToggleProc.running) {
        root.transparencyOn = !root.transparencyOn
        transparencyToggleProc.running = true
      }
    } else if (entry.id === "sudo") {
      if (root.sudoGranted) {
        if (!sudoDisableProc.running) {
          root.sudoGranted = false
          root.sudoDetail = ""
          sudoDisableProc.running = true
        }
      } else {
        root.enterSudoPicker()
      }
    }
  }

  PointerMoveGate {
    id: pointerGate
    referenceItem: card
  }

  Process {
    id: barOffProbe
    command: ["bash", "-c", "[[ -f $HOME/.local/state/desktop/toggles/bar-off ]] && echo yes || echo no"]
    stdout: StdioCollector {
      waitForEnd: true
      onStreamFinished: root.barOffFallback = String(text || "").trim() === "yes"
    }
  }

  Process {
    id: gapsProbe
    command: ["hyprctl", "-j", "getoption", "general:gaps_out"]
    stdout: StdioCollector {
      waitForEnd: true
      onStreamFinished: {
        var raw = String(text || "").trim()
        if (!raw) return
        var parsed, str, num
        try {
          parsed = JSON.parse(raw)
          str = parsed.css || parsed.custom || ""
          if (str) {
            num = parseInt(str, 10)
            if (!isNaN(num)) { root.gapsOn = num !== 0; return }
          }
          if (typeof parsed.int === "number") root.gapsOn = parsed.int !== 0
        } catch (e) { }
      }
    }
  }

  Process {
    id: gapsToggleProc
    command: ["hypr-window-gaps"]
    onExited: if (!gapsProbe.running) gapsProbe.running = true
  }

  Process {
    id: transparencyProbe
    command: ["bash", "-c",
      "addr=$(hyprctl -j activewindow 2>/dev/null | sed -n 's/.*\"address\": *\"\\([^\"]*\\)\".*/\\1/p' | head -n1)\n" +
      "[[ -n $addr ]] || { echo unknown; exit 0; }\n" +
      "opaque=$(hyprctl getprop \"address:$addr\" opaque 2>/dev/null | tr -d '[:space:]')\n" +
      "if [[ $opaque == 1 || $opaque == true ]]; then echo off; exit 0; fi\n" +
      "op=$(hyprctl getprop \"address:$addr\" opacity 2>/dev/null | tr -d '[:space:]')\n" +
      "inact=$(hyprctl getprop \"address:$addr\" opacity_inactive 2>/dev/null | tr -d '[:space:]')\n" +
      "if [[ $op =~ ^1(\\.0+)?$ && $inact =~ ^1(\\.0+)?$ ]]; then echo off; else echo on; fi"
    ]
    stdout: StdioCollector {
      waitForEnd: true
      onStreamFinished: {
        var val = String(text || "").trim()
        if (val === "on") root.transparencyOn = true
        else if (val === "off") root.transparencyOn = false
      }
    }
  }

  Process {
    id: transparencyToggleProc
    command: ["hypr-window-transparency"]
    onExited: if (!transparencyProbe.running) transparencyProbe.running = true
  }

  Process {
    id: sudoStatusProc
    command: ["sudo-passwordless", "--status"]
    stdout: StdioCollector {
      waitForEnd: true
      onStreamFinished: root.sudoDetail = String(text || "").trim()
    }
    onExited: function(exitCode, exitStatus) {
      root.sudoGranted = exitCode === 0 && exitStatus === 0
      if (!root.sudoGranted) root.sudoDetail = ""
      if (root.sudoRefreshPending) Qt.callLater(root.refreshSudoStatus)
    }
  }

  Process {
    id: sudoDisableProc
    command: ["sudo-passwordless", "--disable"]
    onExited: root.refreshSudoStatus()
  }

  OverlayWindow {
    id: panel
    shown: root.opened
    WlrLayershell.namespace: "desktop-toggle"

    Rectangle {
      anchors.fill: parent
      color: root.scrim
    }

    MouseArea {
      anchors.fill: parent
      onClicked: root.dismiss()
    }

    BorderSurface {
      id: card
      width: root.cardWidth
      height: root.cardHeight
      radius: root.cornerRadius
      anchors.centerIn: parent
      color: root.background
      borderSpec: root.borderSpec
      padding: root.contentMargin

      MouseArea { anchors.fill: parent; onClicked: {} }

      Item {
        id: keyCatcher
        anchors.fill: parent
        focus: true

        Keys.priority: Keys.BeforeItem
        Keys.onPressed: function(event) {
          if (event.key === Qt.Key_Escape) {
            if (root.subview !== "") root.leaveSudoPicker()
            else root.dismiss()
            event.accepted = true
          } else if (event.key === Qt.Key_Backspace || event.key === Qt.Key_Left || event.key === Qt.Key_H) {
            if (root.subview !== "") {
              root.leaveSudoPicker()
              event.accepted = true
            }
          } else if (event.key === Qt.Key_Right || event.key === Qt.Key_L) {
            if (root.subview === "" && root.cursorActive && root.selectedIndex >= 0 && root.selectedIndex < root.currentRows.length) {
              if (root.currentRows[root.selectedIndex].id === "sudo") {
                root.enterSudoPicker()
                event.accepted = true
              }
            }
          } else if (event.key === Qt.Key_Up || event.key === Qt.Key_K) {
            root.select(-1)
            event.accepted = true
          } else if (event.key === Qt.Key_Down || event.key === Qt.Key_J) {
            root.select(1)
            event.accepted = true
          } else if (event.key === Qt.Key_Home) {
            root.selectAbsolute(0)
            event.accepted = true
          } else if (event.key === Qt.Key_End) {
            root.selectAbsolute(root.currentRows.length - 1)
            event.accepted = true
          } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            if (root.cursorActive) root.activateIndex(root.selectedIndex)
            else if (root.currentRows.length > 0) root.cursorActive = true
            event.accepted = true
          }
        }
      }

      Column {
        anchors.fill: parent
        anchors.topMargin: card.contentTopInset
        anchors.rightMargin: card.contentRightInset
        anchors.bottomMargin: card.contentBottomInset
        anchors.leftMargin: card.contentLeftInset
        spacing: root.contentSpacing

        Rectangle {
          width: parent.width
          height: root.headerHeight
          color: "transparent"

          Row {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Style.spacing.sm

            Text {
              visible: root.subview !== ""
              textFormat: Text.PlainText
              text: "←"
              color: root.selectedText
              font.family: root.fontFamily
              font.pixelSize: Style.font.heading
              anchors.verticalCenter: parent.verticalCenter

              MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.leaveSudoPicker()
              }
            }

            Text {
              textFormat: Text.PlainText
              text: root.subview === "passwordless-sudo"
                ? Commons.I18n.t("toggle.sudo")
                : Commons.I18n.t("toggle.title")
              color: root.foreground
              font.family: root.fontFamily
              font.pixelSize: Style.font.heading
              elide: Text.ElideRight
              anchors.verticalCenter: parent.verticalCenter
            }
          }
        }

        ListView {
          id: rowList
          width: parent.width
          height: parent.height - root.headerHeight - root.contentSpacing
          model: root.currentRows
          clip: true
          spacing: root.rowSpacing
          boundsBehavior: Flickable.StopAtBounds

          delegate: BorderSurface {
            id: row
            required property int index
            required property var modelData

            readonly property bool hasCursor: root.cursorActive && index === root.selectedIndex

            width: ListView.view.width
            height: root.rowHeight
            radius: root.cornerRadius
            color: hasCursor ? root.selectedBackground : "transparent"
            borderSpec: hasCursor ? root.selectedBorderSpec : Border.none()

            Row {
              anchors.fill: parent
              anchors.leftMargin: Style.spacing.rowPaddingX
              anchors.rightMargin: Style.spacing.rowPaddingX
              spacing: Style.spacing.md

              Text {
                textFormat: Text.PlainText
                width: Style.space(22)
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.icon
                color: row.modelData.urgent && row.modelData.checked
                  ? Commons.Color.urgent
                  : (row.hasCursor ? root.selectedText : root.foreground)
                font.family: root.fontFamily
                font.pixelSize: Style.font.title
                horizontalAlignment: Text.AlignHCenter
              }

              Column {
                width: parent.width - Style.space(22) - (row.modelData.isSwitch ? toggleControl.width + parent.spacing : 0) - parent.spacing
                anchors.verticalCenter: parent.verticalCenter
                spacing: Style.space(2)

                Text {
                  textFormat: Text.PlainText
                  width: parent.width
                  text: row.modelData.label
                  color: row.hasCursor ? root.selectedText : root.foreground
                  font.family: root.fontFamily
                  font.pixelSize: Style.font.title
                  elide: Text.ElideRight
                }

                Text {
                  textFormat: Text.PlainText
                  visible: row.modelData.detail.length > 0
                  width: parent.width
                  text: row.modelData.detail
                  color: row.modelData.urgent && row.modelData.checked
                    ? Commons.Color.urgent
                    : (row.hasCursor ? root.selectedText : root.foreground)
                  opacity: row.modelData.urgent && row.modelData.checked ? 0.92 : 0.62
                  font.family: root.fontFamily
                  font.pixelSize: Style.font.caption
                  elide: Text.ElideRight
                }
              }

              ToggleSwitch {
                id: toggleControl
                visible: row.modelData.isSwitch
                anchors.verticalCenter: parent.verticalCenter
                interactive: false
                checked: row.modelData.checked
                foreground: row.hasCursor ? root.selectedText : root.foreground
                accent: row.modelData.urgent && row.modelData.checked ? Commons.Color.urgent : root.selectedText
                trackHeight: Math.max(20, Math.round(Style.spacing.controlHeight * 0.5))
              }
            }

            MouseArea {
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onPositionChanged: function(mouse) {
                if (!pointerGate.moved(row, mouse)) return
                root.cursorActive = true
                root.selectedIndex = row.index
              }
              onClicked: {
                root.cursorActive = true
                root.selectedIndex = row.index
                root.activateIndex(row.index)
              }
            }
          }
        }
      }
    }
  }
}

import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import qs.Commons
import qs.Ui

BarWidget {
  id: root
  moduleName: "desktop.workspaces"

  // Every monitor has workspaces 1-10 of its own, which Hyprland numbers in a
  // block of ten per monitor: 1-10, 11-20, and so on (see
  // default/hypr/monitor-workspaces.lua). Each bar shows its own monitor's block,
  // numbered 1-10, and the one that monitor shows, whichever monitor has focus.
  readonly property int slots: 10

  readonly property var monitor: {
    var window = root.QsWindow.window
    var screen = window ? window.screen : null
    return screen ? Hyprland.monitorFor(screen) : Hyprland.focusedMonitor
  }
  readonly property string monitorName: root.monitor ? root.monitor.name : ""

  // Connector -> block, from the file Hyprland keeps them in.
  property var blocks: ({})

  function readBlocks(text) {
    var next = {}
    var lines = String(text || "").split("\n")
    for (var i = 0; i < lines.length; i++) {
      var fields = lines[i].split("\t")
      if (fields.length >= 3 && fields[1] !== "") next[fields[1]] = parseInt(fields[0], 10)
    }
    root.blocks = next
  }

  FileView {
    path: (Quickshell.env("XDG_STATE_HOME") || Quickshell.env("HOME") + "/.local/state") + "/desktop/monitors/workspaces"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.readBlocks(text())
    onLoadFailed: root.readBlocks("")
  }

  function blockOf(id) {
    return Math.floor((id - 1) / root.slots)
  }

  function slotOf(id) {
    return (id - 1) % root.slots + 1
  }

  function activeWorkspaceId() {
    return root.monitor && root.monitor.activeWorkspace ? root.monitor.activeWorkspace.id : -1
  }

  // Until Hyprland has written the file, the workspace a monitor shows is in
  // its own block.
  readonly property int block: {
    var block = root.blocks[root.monitorName]
    if (block !== undefined) return block
    var active = root.activeWorkspaceId()
    return active > 0 ? root.blockOf(active) : 0
  }

  // Quickshell 0.3.2 ignores changeworkspaceid and Hyprland.refreshWorkspaces()
  // does not purge old workspace IDs after an in-place renumber (which emits no
  // destroyworkspacev2). Track retired IDs until Hyprland reports the ID again.
  property var retiredWorkspaceIds: ({})

  function parsePositiveInt(text) {
    var trimmed = String(text || "").trim()
    if (!/^\d+$/.test(trimmed)) return -1
    var value = parseInt(trimmed, 10)
    return value > 0 ? value : -1
  }

  function parseEventWorkspaceId(name, data) {
    var raw = String(data || "")
    if (!raw) return -1
    var token = ""
    if (name === "focusedmonv2") {
      var comma = raw.lastIndexOf(",")
      if (comma === -1) return -1
      token = raw.slice(comma + 1)
    } else {
      var firstComma = raw.indexOf(",")
      token = firstComma === -1 ? raw : raw.slice(0, firstComma)
    }
    return root.parsePositiveInt(token)
  }

  function retireWorkspaceId(oldId, newId) {
    var next = Object.assign({}, root.retiredWorkspaceIds)
    var changed = false
    if (oldId > 0 && newId > 0 && oldId !== newId && !next[oldId]) {
      next[oldId] = true
      changed = true
    }
    if (newId > 0 && next[newId]) {
      delete next[newId]
      changed = true
    }
    if (changed) root.retiredWorkspaceIds = next
  }

  function clearRetiredWorkspaceId(id) {
    if (id <= 0 || !root.retiredWorkspaceIds[id]) return
    var next = Object.assign({}, root.retiredWorkspaceIds)
    delete next[id]
    root.retiredWorkspaceIds = next
  }

  function syncRetiredFromPeers() {
    if (!root.bar || typeof root.bar.moduleWidgets !== "function") return
    var items = root.bar.moduleWidgets(root.moduleName)
    var merged = Object.assign({}, root.retiredWorkspaceIds)
    var changed = false
    for (var i = 0; i < items.length; i++) {
      var peer = items[i]
      if (!peer || peer === root || !peer.retiredWorkspaceIds) continue
      for (var key in peer.retiredWorkspaceIds) {
        if (peer.retiredWorkspaceIds[key] && !merged[key]) {
          merged[key] = true
          changed = true
        }
      }
    }
    if (changed) root.retiredWorkspaceIds = merged
  }

  property int reconcileGeneration: 0
  property int reconcileProcGeneration: 0
  property var confirmedGuestIds: ({})

  function isReconcileLeader() {
    if (!root.bar || typeof root.bar.moduleWidgets !== "function") return true
    var items = root.bar.moduleWidgets(root.moduleName)
    return items.length === 0 || items[0] === root
  }

  function retiredMapsEqual(a, b) {
    for (var key in a) {
      if (a[key] && !b[key]) return false
    }
    for (var key2 in b) {
      if (b[key2] && !a[key2]) return false
    }
    return true
  }

  function applyLiveWorkspaceIds(liveIds, liveMonitors) {
    var next = {}
    var nextGuests = {}
    var values = Hyprland.workspaces.values
    for (var i = 0; i < values.length; i++) {
      var id = values[i].id
      if (id > 0 && !liveIds[id]) next[id] = true
    }
    if (liveMonitors) {
      for (var idKey in liveMonitors) {
        var wid = Number(idKey)
        if (wid > 0 && root.blockOf(wid) !== root.block && liveMonitors[idKey] === root.monitorName) {
          nextGuests[wid] = true
        }
      }
    }
    if (!root.retiredMapsEqual(root.retiredWorkspaceIds, next)) {
      root.retiredWorkspaceIds = next
    }
    if (!root.retiredMapsEqual(root.confirmedGuestIds, nextGuests)) {
      root.confirmedGuestIds = nextGuests
    }
  }

  function broadcastLiveWorkspaceIds(liveIds, liveMonitors) {
    var items = root.bar && typeof root.bar.moduleWidgets === "function"
      ? root.bar.moduleWidgets(root.moduleName) : [root]
    for (var i = 0; i < items.length; i++) {
      if (items[i] && typeof items[i].applyLiveWorkspaceIds === "function") {
        items[i].applyLiveWorkspaceIds(liveIds, liveMonitors)
      }
    }
  }

  function scheduleReconcile() {
    if (root.isReconcileLeader()) reconcileTimer.restart()
  }

  function workspaceById(id) {
    if (root.retiredWorkspaceIds[id]) return null
    var values = Hyprland.workspaces.values
    for (var i = 0; i < values.length; i++) {
      if (values[i].id === id) return values[i]
    }

    return null
  }

  // The first five of the monitor's own, and any of the rest that exist. After
  // them come workspaces that are only visiting: those of a monitor that is
  // unplugged, which had no room to join this one's.
  function workspaceIds() {
    var base = root.block * root.slots
    var ids = [base + 1, base + 2, base + 3, base + 4, base + 5]
    var guests = []
    var retired = root.retiredWorkspaceIds
    var values = Hyprland.workspaces.values

    for (var i = 0; i < values.length; i++) {
      var id = values[i].id
      if (id <= 0 || retired[id]) continue
      if (root.blockOf(id) === root.block) {
        if (ids.indexOf(id) === -1) ids.push(id)
      } else if (root.confirmedGuestIds[id] && values[i].monitor && values[i].monitor.name === root.monitorName) {
        if (guests.indexOf(id) === -1) guests.push(id)
      }
    }

    ids.sort(function(left, right) { return left - right })
    guests.sort(function(left, right) { return left - right })
    return ids.concat(guests)
  }

  function dispatch(expression) {
    Hyprland.dispatch(expression)
  }

  function focusWorkspace(id) {
    if (root.blockOf(id) === root.block) {
      root.dispatch("desktop.workspaces.focus(" + root.slotOf(id) + ", \"" + root.monitorName + "\")")
    } else {
      root.dispatch("hl.dsp.focus({ workspace = \"" + id + "\" })")
    }
  }

  // A wheel notch moves one entry along the row, and a touchpad adds up its
  // smaller deltas until they make a notch's worth.
  property real wheelAccumulator: 0

  function scrollWorkspaces(delta) {
    var wheel = Util.wheelSteps(root.wheelAccumulator, delta)
    root.wheelAccumulator = wheel.remainder
    if (wheel.steps === 0) return

    // Holds at either end rather than wrapping, so a touchpad swipe that runs
    // long stops on the last workspace.
    var ids = root.workspaceIds()
    var index = ids.indexOf(root.activeWorkspaceId())
    if (index === -1) return
    var target = ids[Util.clamp(index - wheel.steps, 0, ids.length - 1)]
    if (target !== ids[index]) root.focusWorkspace(target)
  }

  // The workspace each monitor shows carries its layout: a circle scrolls and
  // a square tiles. Clicking it toggles between them, as Super + L does.
  property string activeMode: "scrolling"
  property bool modeStale: false

  function modeGlyph(mode) {
    if (mode === "scrolling") return "s"
    return "t"
  }

  // A layout only changes through the layout commands, which ask for a refresh,
  // or a config reload, so each workspace's mode is read once and cached rather
  // than running the script on every workspace switch.
  property var modeCache: ({})
  property int modeGeneration: 0
  property int modeProcWorkspace: -1
  property int modeProcGeneration: 0

  function showActiveMode() {
    var mode = root.modeCache[root.activeWorkspaceId()]
    if (mode !== undefined) root.activeMode = mode
    else readMode()
  }

  function readMode() {
    if (modeProc.running) {
      root.modeStale = true
      return
    }
    var id = root.activeWorkspaceId()
    if (id === -1) return
    root.modeProcWorkspace = id
    root.modeProcGeneration = root.modeGeneration
    modeProc.command = ["hypr-workspace-layout-current", String(id)]
    modeProc.running = true
  }

  function refresh() {
    root.modeCache = ({})
    root.modeGeneration++
    readMode()
  }

  // The layout commands act on the focused workspace, so a click on another
  // monitor's bar focuses that monitor first.
  function cycleLayout() {
    if (!root.bar) return
    var command = "hypr-workspace-layout-toggle"
    if (root.monitor && !root.monitor.focused) {
      command = "hyprctl dispatch " + Util.shellQuote("hl.dsp.focus({ monitor = \"" + root.monitorName + "\" })") + " >/dev/null && " + command
    }
    root.bar.run(command)
  }

  Component.onCompleted: {
    syncRetiredFromPeers()
    scheduleReconcile()
    refresh()
  }
  onMonitorChanged: root.showActiveMode()

  Connections {
    target: root.monitor
    function onActiveWorkspaceChanged() { root.showActiveMode() }
  }

  Connections {
    target: Hyprland
    function onRawEvent(event) {
      var name = event ? String(event.name) : ""
      var data = event ? String(event.data || "") : ""
      if (name === "configreloaded") root.refresh()

      if (name === "changeworkspaceid") {
        root.reconcileGeneration++
        var parts = data.split(",")
        if (parts.length >= 2) {
          var oldId = root.parsePositiveInt(parts[0])
          var newId = root.parsePositiveInt(parts[1])
          root.retireWorkspaceId(oldId, newId)
          if (oldId > 0) delete root.modeCache[oldId]
          if (newId > 0) delete root.modeCache[newId]
        }
      } else if (name === "createworkspacev2"
        || name === "workspacev2"
        || name === "focusedmonv2"
        || name === "moveworkspacev2"
        || name === "destroyworkspacev2") {
        root.reconcileGeneration++
        root.clearRetiredWorkspaceId(root.parseEventWorkspaceId(name, data))
      }

      // Quickshell credits every workspace switch to the focused monitor, as
      // the event doesn't say which one switched, and misses the workspace a
      // monitor falls back to when its own is moved away. Moving workspaces
      // between monitors switches the others, so ask Hyprland for the truth.
      // A workspace that changes number is only learned by asking too. Every
      // bar shares what Hyprland answers, so one asks after a plain switch.
      var switched = name === "workspacev2" && root.monitor !== null && root.monitor.focused
      if (switched || name === "moveworkspacev2" || name === "changeworkspaceid") {
        Hyprland.refreshMonitors()
        Hyprland.refreshWorkspaces()
        if (name === "changeworkspaceid") Hyprland.refreshToplevels()
      }
      if (name === "moveworkspacev2" || name === "changeworkspaceid") {
        root.scheduleReconcile()
      }
    }
  }

  Timer {
    id: reconcileTimer
    interval: 150
    repeat: false
    onTriggered: {
      if (reconcileProc.running) {
        reconcileTimer.restart()
        return
      }
      root.reconcileProcGeneration = root.reconcileGeneration
      reconcileProc.running = true
    }
  }

  Process {
    id: reconcileProc
    command: ["hyprctl", "workspaces", "-j"]
    stdout: StdioCollector {
      onStreamFinished: {
        if (root.reconcileProcGeneration !== root.reconcileGeneration) {
          reconcileTimer.restart()
          return
        }
        var parsed
        try {
          parsed = JSON.parse(text)
        } catch (error) {
          return
        }
        if (!Array.isArray(parsed)) return
        var liveIds = {}
        var liveMonitors = {}
        for (var i = 0; i < parsed.length; i++) {
          var id = parsed[i] && typeof parsed[i].id === "number" ? parsed[i].id : -1
          if (id > 0) {
            liveIds[id] = true
            if (parsed[i].monitor) liveMonitors[id] = parsed[i].monitor
          }
        }
        root.broadcastLiveWorkspaceIds(liveIds, liveMonitors)
      }
    }
  }

  Process {
    id: modeProc
    stdout: StdioCollector {
      onStreamFinished: {
        var mode = text.trim()
        // A read that started before a refresh may predate the change.
        if (!mode || root.modeProcGeneration !== root.modeGeneration) return
        root.modeCache[root.modeProcWorkspace] = mode
        if (root.modeProcWorkspace === root.activeWorkspaceId()) root.activeMode = mode
      }
    }
    onExited: {
      if (!root.modeStale) return
      root.modeStale = false
      // Deferred: the process still reports running while it signals exit.
      Qt.callLater(root.showActiveMode)
    }
  }

  // Super + L and the default layout change the mode without a focus change,
  // so they ask every bar to read it again.
  ShellIpc {
    target: "desktop.workspaces"

    function refresh(): void { root.broadcast("refresh") }
  }

readonly property real trailingGap: root.vertical ? 0 : Style.spaceReal(1.5)

  implicitWidth: grid.implicitWidth + trailingGap
  implicitHeight: grid.implicitHeight

  GridLayout {
    id: grid
    readonly property color fgColor: root.bar ? root.bar.barForeground : "#ffffff"

    anchors.fill: parent
    anchors.rightMargin: root.trailingGap
    columns: root.vertical ? 1 : (root.workspaceIds().length + 2)
    columnSpacing: root.vertical ? 0 : Style.space(2)
    rowSpacing: root.vertical ? Style.space(2) : 0

    Repeater {
      model: root.workspaceIds()

      WidgetButton {
        required property int modelData
        required property int index

        readonly property var workspace: root.workspaceById(modelData)
        readonly property bool occupied: workspace !== null && workspace.toplevels.values.length > 0
        readonly property bool shown: root.monitor !== null && root.monitor.activeWorkspace !== null && root.monitor.activeWorkspace.id === modelData
        readonly property int slot: root.slotOf(modelData)
        readonly property string slotLabel: slot === root.slots ? "0" : String(slot)
        readonly property bool firstGuest: root.blockOf(modelData) !== root.block && index > 0 && root.blockOf(root.workspaceIds()[index - 1]) === root.block

        // Pemisah untuk guest workspace dari monitor lain yang dicabut
        Layout.leftMargin: firstGuest && !root.vertical ? Style.space(6) : 0
        Layout.topMargin: firstGuest && root.vertical ? Style.space(6) : 0

        bar: root.bar
        text: slotLabel
        active: shown
        activeColor: grid.fgColor
        opacity: shown ? 1.0 : (occupied ? 0.85 : 0.35)
        horizontalMargin: 4
        verticalPadding: 4
        fixedWidth: root.vertical ? root.barSize : Style.space(24)
        fixedHeight: root.barSize

        // Pill halus sebagai highlight workspace aktif
        Rectangle {
          anchors.centerIn: parent
          width: root.vertical ? Style.space(20) : Style.space(22)
          height: Style.space(18)
          radius: Style.cornerRadius
          z: -1
          color: grid.fgColor
          opacity: shown ? 0.14 : 0
          Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        }

        // Indikator bawah: garis tegas saat aktif, titik kecil saat terisi window
        Rectangle {
          anchors.horizontalCenter: root.vertical ? undefined : parent.horizontalCenter
          anchors.bottom: root.vertical ? undefined : parent.bottom
          anchors.bottomMargin: root.vertical ? 0 : Style.space(2)
          anchors.verticalCenter: root.vertical ? parent.verticalCenter : undefined
          anchors.left: root.vertical ? parent.left : undefined
          anchors.leftMargin: root.vertical ? Style.space(2) : 0

          width: root.vertical
            ? Math.max(2, Style.space(2))
            : (shown ? Style.space(12) : (occupied ? Style.space(4) : 0))
          height: root.vertical
            ? (shown ? Style.space(12) : (occupied ? Style.space(4) : 0))
            : Math.max(2, Style.space(2))
          radius: 0
          color: grid.fgColor
          opacity: shown ? 1.0 : (occupied ? 0.65 : 0)

          Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
          Behavior on height { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
          Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
        }

        onPressed: function() {
          if (shown) root.cycleLayout()
          else root.focusWorkspace(modelData)
        }
        onWheelMoved: function(delta) { root.scrollWorkspaces(delta) }
      }
    }

    // Pemisah tipis antara angka workspace dan indikator layout
    Rectangle {
      Layout.alignment: Qt.AlignCenter
      Layout.leftMargin: root.vertical ? 0 : Style.space(2)
      Layout.rightMargin: root.vertical ? 0 : Style.space(2)
      Layout.topMargin: root.vertical ? Style.space(2) : 0
      Layout.bottomMargin: root.vertical ? Style.space(2) : 0
      implicitWidth: root.vertical ? Style.space(10) : 1
      implicitHeight: root.vertical ? 1 : Style.space(10)
      color: grid.fgColor
      opacity: 0.18
    }

    // Tombol indikator layout (scrolling vs tiling) dengan ikon geometris bawaan
    Item {
      id: layoutToggle
      Layout.alignment: Qt.AlignCenter
      implicitWidth: root.vertical ? root.barSize : Style.space(22)
      implicitHeight: root.vertical ? Style.space(22) : root.barSize

      Rectangle {
        anchors.centerIn: parent
        width: Style.space(20)
        height: Style.space(18)
        radius: Style.cornerRadius
        color: grid.fgColor
        opacity: layoutMouse.containsMouse ? 0.16 : 0.07
        Behavior on opacity { NumberAnimation { duration: 120 } }
      }

      // Ikon scrolling layout (kolom tengah + sisi kiri/kanan)
      Item {
        visible: root.activeMode === "scrolling"
        anchors.centerIn: parent
        width: 12
        height: 10

        Rectangle { x: 0; y: 1; width: 2; height: 8; radius: 0; color: grid.fgColor; opacity: 0.45 }
        Rectangle { x: 4; y: 0; width: 4; height: 10; radius: 0; color: grid.fgColor; opacity: 0.9 }
        Rectangle { x: 10; y: 1; width: 2; height: 8; radius: 0; color: grid.fgColor; opacity: 0.45 }
      }

      // Ikon tiling layout (master-stack)
      Item {
        visible: root.activeMode !== "scrolling"
        anchors.centerIn: parent
        width: 10
        height: 10

        Rectangle { x: 0; y: 0; width: 4; height: 10; radius: 0; color: grid.fgColor; opacity: 0.9 }
        Rectangle { x: 6; y: 0; width: 4; height: 4; radius: 0; color: grid.fgColor; opacity: 0.9 }
        Rectangle { x: 6; y: 6; width: 4; height: 4; radius: 0; color: grid.fgColor; opacity: 0.55 }
      }

      MouseArea {
        id: layoutMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.cycleLayout()
      }
    }
  }
}

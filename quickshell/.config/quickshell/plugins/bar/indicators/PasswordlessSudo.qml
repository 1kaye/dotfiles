import QtQuick
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui

BarIndicator {
  id: root

  property bool granted: false
  property string statusDetail: ""
  property bool refreshPending: false

  active: granted
  activeText: "󰟵"
  inactiveText: "󰟵"
  activeTooltipText: statusDetail
    ? I18n.t("bar.disablePasswordlessSudo") + " (" + statusDetail + ")"
    : I18n.t("bar.disablePasswordlessSudo")
  inactiveTooltipText: I18n.t("bar.enablePasswordlessSudo")
  useActiveColor: true
  activeColor: Commons.Color.urgent
  revealWhenInactive: true

  function refresh() {
    if (!root.bar) return
    if (statusProc.running) {
      root.refreshPending = true
      return
    }
    root.refreshPending = false
    statusProc.running = true
  }

  onBarChanged: refresh()
  Component.onCompleted: refresh()

  // No polling: sudo-passwordless pushes desktop.indicators refresh on enable,
  // disable, and scheduled expiry.
  Connections {
    target: root.indicatorHost
    ignoreUnknownSignals: true
    function onRefreshRequested() { root.refresh() }
  }

  Process {
    id: statusProc
    command: ["sudo-passwordless", "--status"]
    stdout: StdioCollector {
      waitForEnd: true
      onStreamFinished: root.statusDetail = String(text || "").trim()
    }
    onExited: function(exitCode, exitStatus) {
      root.granted = exitCode === 0 && exitStatus === 0
      if (!root.granted) root.statusDetail = ""
      if (root.refreshPending) Qt.callLater(root.refresh)
    }
  }

  Process {
    id: disableProc
    command: ["sudo-passwordless", "--disable"]
    onExited: function(exitCode, exitStatus) {
      if ((exitCode !== 0 || exitStatus !== 0) && root.bar)
        Util.execArgv(["notify-send", "-u", "normal", I18n.t("bar.passwordlessSudoDisableFailed"), I18n.t("bar.passwordlessSudoDisableFailedBody")])
      if (root.indicatorHost) root.indicatorHost.refresh()
      else root.refresh()
    }
  }

  onPressed: function() {
    if (!root.bar) return
    if (root.granted) {
      if (!disableProc.running) disableProc.running = true
    } else if (root.bar.shell && typeof root.bar.shell.summon === "function") {
      root.bar.shell.summon("desktop.toggle", JSON.stringify({ subview: "passwordless-sudo" }))
    } else {
      Util.execArgv(["qs", "ipc", "call", "menu", "open", "passwordless-sudo"])
    }
  }
}

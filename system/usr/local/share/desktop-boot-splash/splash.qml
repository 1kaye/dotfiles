import QtQuick
import Quickshell
import Quickshell.I3
import Quickshell.Io

// Plymouth-free boot splash and LUKS unlock prompt running in initramfs under
// sway (see /etc/initcpio/hooks/desktop-splash). Draws the centered custom logo,
// password prompt, and post-unlock progress bar.
ShellRoot {
  id: root

  // switch_root removes initramfs files while the splash stays alive; disable
  // hot-reload watching so IPC keeps working cleanly in the real root.
  settings.watchFiles: false

  readonly property string run: "/run/desktop-splash"

  // splash: logo only. password: the unlock field. progress: after Enter.
  property string phase: "splash"
  readonly property Password password: Password {
    editable: root.phase === "password"
  }

  readonly property Layouts layouts: Layouts {
    layout: Quickshell.env("DESKTOP_SPLASH_XKBLAYOUT") ?? ""
    variant: Quickshell.env("DESKTOP_SPLASH_XKBVARIANT") ?? ""
    onIndexChanged: I3.dispatch(`input type:keyboard xkb_switch_layout ${index}`)
  }

  property int requestId: 0
  property int submittedId: 0
  property int unlockedId: 0
  property var requestCommand: []
  property real progress: 0
  property string message: ""

  readonly property var colors: theme.colors

  property bool pointerShown: false

  function showPointer() {
    if (pointerShown) return
    pointerShown = true
    centerPointer()
    I3.dispatch("seat * hide_cursor 3000")
  }

  function centerPointer() {
    const screens = Array.from(Quickshell.screens)
    if (screens.length === 0) return
    const left = Math.min(...screens.map(s => s.x))
    const top = Math.min(...screens.map(s => s.y))
    const screen = screens.find(s => s.x === left && s.y === top) ?? screens[0]
    I3.dispatch(`seat * cursor set ${Math.round(screen.x - left + screen.width / 2)} ${Math.round(screen.y - top + screen.height / 2)}`)
  }

  function submit() {
    if (phase !== "password" || requestId === submittedId) return
    submittedId = requestId
    unlock.pending = password.take()
    phase = "progress"
    fakeProgress.restart()
    unlock.command = ["/usr/lib/desktop-splash/answer", String(requestId)].concat(requestCommand)
    unlock.running = true
  }

  // Escape (or Ctrl+[) ends the graphical splash and hands the prompt back to
  // console cryptsetup.
  function dismiss() {
    dismissedFile.setText("1\n")
    Qt.quit()
  }

  function unlockedElsewhere(id) {
    if (id !== requestId) return
    unlockedId = id
    if (unlock.running) return
    submittedId = id
    password.take()
    phase = "progress"
    settle()
  }

  function readRequest() {
    const fields = {}
    for (const line of requestFile.text().split("\n")) {
      const split = line.indexOf("=")
      if (split > 0) fields[line.slice(0, split)] = line.slice(split + 1)
    }
    const id = parseInt(fields.id, 10)
    if (!(id > requestId) || !fields.command) return
    requestId = id
    requestCommand = fields.command.split(" ").filter(argument => argument.length > 0)
    if (unlock.running) return
    if (parseInt(answeringFile.text(), 10) === id) {
      submittedId = id
      phase = "progress"
      fakeProgress.restart()
    } else {
      phase = "password"
    }
  }

  SplashColors {
    id: theme
    path: root.run + "/colors"
  }

  FileView {
    id: requestFile
    path: root.run + "/request"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.readRequest()
  }

  FileView {
    path: root.run + "/unlocked"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.unlockedElsewhere(parseInt(text(), 10))
  }

  FileView {
    path: root.run + "/message"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.message = text().trim()
  }

  FileView {
    id: answeringFile
    path: root.run + "/answering"
    blockLoading: true
    printErrors: false
  }

  FileView {
    id: readyFile
    path: root.run + "/ready"
    preload: false
    printErrors: false
  }

  FileView {
    id: dismissedFile
    path: root.run + "/dismissed"
    preload: false
    blockWrites: true
    printErrors: false
  }

  Process {
    id: unlock

    property string pending: ""

    stdinEnabled: true
    onStarted: {
      write(pending)
      pending = ""
      stdinEnabled = false
    }
    onExited: exitCode => {
      stdinEnabled = true
      if ((exitCode === 0 || root.unlockedId === root.requestId) && root.requestId === root.submittedId) {
        root.settle()
        return
      }
      root.password.failed = exitCode !== 0
      root.phase = "password"
    }
  }

  // Ease out from 0 -> 70% over 4.4s after Enter while unlocking/booting.
  NumberAnimation {
    id: fakeProgress
    target: root
    property: "progress"
    from: 0
    to: 0.7
    duration: 4400
    easing.type: Easing.OutQuad
  }

  // Smoothly decelerate into >= 65% once the LUKS volume is unlocked while
  // real-root systemd brings up the desktop.
  function settle() {
    const to = fakeProgress.to
    const pace = fakeProgress.running ? 2 * to * Math.sqrt(Math.max(0, 1 - progress / to)) / (fakeProgress.duration / 1000) : 0
    fakeProgress.stop()
    const time = settling.duration / 1000
    const rest = Math.max(0.65, progress + pace * time / 2)
    if (rest - progress < 0.001) return
    const slope = pace * time / (rest - progress)
    settling.to = rest
    settling.easing.bezierCurve = [1 / 3, slope / 3, 2 / 3, 1, 1, 1]
    settling.restart()
  }

  NumberAnimation {
    id: settling
    target: root
    property: "progress"
    duration: 1100
    easing.type: Easing.BezierSpline
    easing.bezierCurve: [1 / 3, 0, 2 / 3, 1, 1, 1]
  }

  IpcHandler {
    target: "splash"

    function progress(): string {
      return root.phase === "progress" ? String(root.progress) : "none"
    }
  }

  Variants {
    model: Quickshell.screens

    Splash {
      required property var modelData
      screen: modelData
      shell: root
    }
  }

  Component.onCompleted: readyFile.setText("1\n")
}

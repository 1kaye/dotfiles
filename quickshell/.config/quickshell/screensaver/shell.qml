import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland

ShellRoot {
  id: root

  readonly property string home: Quickshell.env("HOME")
  readonly property string artPath: home + "/.config/desktop/branding/screensaver.txt"
  readonly property string colorsPath: home + "/.local/state/desktop/current/theme/colors.toml"
  readonly property string requestedEffect: String(Quickshell.env("DESKTOP_SCREENSAVER_EFFECT") || "auto").toLowerCase()

  readonly property string fallbackArt:
    "██       ▄██▀         ████        ▀██▄      ▄██▀    ██  ███████\n" +
    "██     ▄██▀          ██  ██         ▀██▄  ▄██▀      ██         \n" +
    "██   ▄██▀           ██    ██          ▀████▀        ██         \n" +
    "██  ███            ██      ██           ██          ██  █████  \n" +
    "██   ▀██▄         ██  ████  ██          ██          ██         \n" +
    "██     ▀██▄      ██          ██         ██          ██         \n" +
    "██       ▀██▄   ██            ██        ██          ██  ███████"

  property string artText: fallbackArt
  property string bgColor: "#1a1b26"
  property string fgColor: "#c0caf5"
  property var paletteColors: ["#7aa2f7", "#bb9af7", "#7dcfff"]
  property string flashColor: "#ffffff"
  property string beamColor: "#7aa2f7"
  property bool armed: false
  property bool dismissed: false

  readonly property var effectsList: ["beams", "decrypt", "rain", "waves", "slide", "print"]
  readonly property string cipherChars: "@#$%&*01░▒▓"

  property int rowsCount: 7
  property int colsCount: 63
  property var cells: []
  property int autoIndex: 0
  property string activeEffect: "beams"
  property double effectStartMs: 0
  property var effectState: null
  property double currentNowMs: 0

  function dismiss() {
    if (dismissed) return
    dismissed = true
    Qt.quit()
  }

  function parseArt(raw) {
    var text = String(raw || "").replace(/\r\n/g, "\n").replace(/\r/g, "\n")
    var lines = text.split("\n")
    while (lines.length > 0 && lines[0].trim() === "") lines.shift()
    while (lines.length > 0 && lines[lines.length - 1].trim() === "") lines.pop()
    if (lines.length === 0) lines = fallbackArt.split("\n")

    var maxCols = 1
    for (var r = 0; r < lines.length; r++) {
      if (lines[r].length > maxCols) maxCols = lines[r].length
    }
    var rows = lines.length
    var out = []
    for (var ri = 0; ri < rows; ri++) {
      var line = lines[ri]
      for (var ci = 0; ci < line.length; ci++) {
        var ch = line.charAt(ci)
        if (ch !== " " && ch !== "\t") {
          out.push({
            r: ri,
            c: ci,
            ch: ch,
            normX: maxCols > 1 ? ci / (maxCols - 1) : 0,
            normY: rows > 1 ? ri / (rows - 1) : 0
          })
        }
      }
    }
    rowsCount = rows
    colsCount = maxCols
    cells = out
  }

  function parseHex(str) {
    var m = /^#?([0-9a-fA-F]{6})$/.exec(String(str || "").trim())
    if (!m) return null
    var v = parseInt(m[1], 16)
    return [(v >> 16) & 255, (v >> 8) & 255, v & 255]
  }

  function rgbToHex(r, g, b) {
    function h(n) {
      var s = Math.max(0, Math.min(255, Math.round(n))).toString(16)
      return s.length < 2 ? "0" + s : s
    }
    return "#" + h(r) + h(g) + h(b)
  }

  function lerpColor(hexA, hexB, t) {
    var a = parseHex(hexA)
    var b = parseHex(hexB)
    if (!a || !b) return hexA || "#ffffff"
    var u = Math.max(0, Math.min(1, t))
    return rgbToHex(a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, a[2] + (b[2] - a[2]) * u)
  }

  function gradientColor(colors, t) {
    if (!colors || colors.length === 0) return "#ffffff"
    if (colors.length === 1) return colors[0]
    var u = Math.max(0, Math.min(1, t))
    var scaled = u * (colors.length - 1)
    var idx = Math.min(Math.floor(scaled), colors.length - 2)
    return lerpColor(colors[idx], colors[idx + 1], scaled - idx)
  }

  function parseColorsToml(raw) {
    var map = {}
    var lines = String(raw || "").split("\n")
    for (var i = 0; i < lines.length; i++) {
      var line = lines[i].trim()
      if (!line || line.charAt(0) === "#") continue
      var m = /^([a-zA-Z0-9_.-]+)\s*=\s*["']?(#[0-9a-fA-F]{6})["']?/.exec(line)
      if (m) map[m[1]] = m[2]
    }
    if (map.background) bgColor = map.background
    if (map.foreground) fgColor = map.foreground
    var c1 = map.accent || map.color4 || "#7aa2f7"
    var c2 = map.color5 || map.color6 || map.foreground || c1
    var c3 = map.color6 || map.color12 || map.foreground || c2
    paletteColors = [c1, c2, c3]
    beamColor = c1
    flashColor = map.color15 || map.foreground || "#ffffff"
  }

  function initEffect(name, now) {
    var chosen = effectsList.indexOf(name) >= 0 ? name : "beams"
    activeEffect = chosen
    effectStartMs = now
    var i, r

    if (chosen === "beams") {
      var rowBeams = []
      for (r = 0; r < rowsCount; r++) {
        rowBeams.push({
          dir: r % 2 === 0 ? 1 : -1,
          delay: r * 140 + Math.random() * 80,
          duration: 950
        })
      }
      var colBeams = []
      for (i = 0; i < 5; i++) {
        colBeams.push({
          col: Math.floor((i + 0.5) * (colsCount / 5)),
          delay: 450 + i * 160,
          duration: 700
        })
      }
      effectState = { rowBeams: rowBeams, colBeams: colBeams, totalDuration: 2600, holdDuration: 2400 }
    } else if (chosen === "decrypt") {
      var dMeta = []
      for (i = 0; i < cells.length; i++) {
        dMeta.push({
          lockTime: 400 + Math.random() * 2100 + cells[i].normX * 400,
          scrambleSpeed: 40 + Math.random() * 55,
          seed: Math.floor(Math.random() * 1000)
        })
      }
      effectState = { cellMeta: dMeta, totalDuration: 3100, holdDuration: 2400 }
    } else if (chosen === "rain") {
      var rMeta = []
      for (i = 0; i < cells.length; i++) {
        rMeta.push({
          delay: Math.random() * 900 + (rowsCount - 1 - cells[i].r) * 110,
          duration: 750 + Math.random() * 550,
          dropRows: 3 + Math.random() * 14
        })
      }
      effectState = { cellMeta: rMeta, totalDuration: 2800, holdDuration: 2400 }
    } else if (chosen === "waves") {
      effectState = { totalDuration: 4200, holdDuration: 1200 }
    } else if (chosen === "slide") {
      var rowMeta = []
      for (r = 0; r < rowsCount; r++) {
        rowMeta.push({
          dir: r % 2 === 0 ? -1 : 1,
          delay: r * 110,
          duration: 1050
        })
      }
      effectState = { rowMeta: rowMeta, totalDuration: 2100, holdDuration: 2400 }
    } else {
      effectState = {
        charInterval: 14,
        totalDuration: cells.length * 14 + 450,
        holdDuration: 2400
      }
    }
  }

  function advanceClock() {
    var now = Date.now()
    currentNowMs = now
    if (!effectState) {
      var startEffect = effectsList.indexOf(requestedEffect) >= 0 ? requestedEffect : effectsList[0]
      initEffect(startEffect, now)
      return
    }
    var elapsed = now - effectStartMs
    if (elapsed >= effectState.totalDuration + effectState.holdDuration) {
      if (effectsList.indexOf(requestedEffect) >= 0) {
        initEffect(requestedEffect, now)
      } else {
        autoIndex = (autoIndex + 1) % effectsList.length
        initEffect(effectsList[autoIndex], now)
      }
    }
  }

  FileView {
    id: artFile
    path: root.artPath
    printErrors: false
    onLoaded: {
      var t = String(text() || "")
      if (t.trim() !== "") {
        root.artText = t
        root.parseArt(t)
        root.effectState = null
        root.advanceClock()
      }
    }
  }

  FileView {
    id: colorsFile
    path: root.colorsPath
    printErrors: false
    onLoaded: root.parseColorsToml(text())
  }

  Timer {
    id: armTimer
    interval: 450
    repeat: false
    running: true
    onTriggered: root.armed = true
  }

  Timer {
    id: animTimer
    interval: 33
    repeat: true
    running: !root.dismissed
    onTriggered: root.advanceClock()
  }

  Component.onCompleted: {
    parseArt(fallbackArt)
    advanceClock()
  }

  Variants {
    model: Quickshell.screens

    PanelWindow {
      id: win
      required property var modelData
      screen: modelData

      anchors { top: true; bottom: true; left: true; right: true }
      color: root.bgColor
      exclusionMode: ExclusionMode.Ignore
      WlrLayershell.layer: WlrLayer.Overlay
      WlrLayershell.namespace: "desktop-screensaver"
      WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive

      Item {
        id: focusSurface
        anchors.fill: parent
        focus: true
        Component.onCompleted: forceActiveFocus()

        Keys.onPressed: function(event) {
          event.accepted = true
          if (root.armed) root.dismiss()
        }

        Canvas {
          id: canvas
          anchors.fill: parent
          renderTarget: Canvas.Image
          renderStrategy: Canvas.Immediate

          property real lastTick: root.currentNowMs
          onLastTickChanged: requestPaint()
          onWidthChanged: requestPaint()
          onHeightChanged: requestPaint()

          function easeOutCubic(t) { return 1 - Math.pow(1 - t, 3) }
          function easeOutQuart(t) { return 1 - Math.pow(1 - t, 4) }

          onPaint: {
            var ctx = getContext("2d")
            if (!ctx || width <= 0 || height <= 0) return

            ctx.fillStyle = root.bgColor
            ctx.fillRect(0, 0, width, height)

            var es = root.effectState
            if (!es || root.cells.length === 0) return

            var hPad = width < 640 ? 24 : 80
            var maxW = Math.max(100, width - hPad)
            var maxH = Math.max(80, height * 0.45)
            var fontByW = maxW / (root.colsCount * 0.605)
            var fontByH = maxH / (root.rowsCount * 1.18)
            var fontSize = Math.max(8, Math.min(fontByW, fontByH, 34))

            ctx.font = "bold " + Math.floor(fontSize) + "px \"JetBrainsMono Nerd Font\", \"JetBrains Mono\", monospace"
            ctx.textBaseline = "top"
            ctx.textAlign = "left"

            var measured = ctx.measureText("█").width
            var charW = measured > 0 ? measured : fontSize * 0.605
            var charH = fontSize * 1.16
            var originX = Math.floor((width - charW * root.colsCount) / 2)
            var originY = Math.floor((height - charH * root.rowsCount) / 2)

            var elapsed = Math.max(0, root.currentNowMs - root.effectStartMs)
            var effect = root.activeEffect
            var cells = root.cells
            var colors = root.paletteColors
            var i, cell, x, y, baseColor

            if (effect === "beams") {
              for (i = 0; i < cells.length; i++) {
                cell = cells[i]
                var rb = es.rowBeams[cell.r]
                var prog = (elapsed - rb.delay) / rb.duration
                if (prog <= 0) continue
                var bPos = rb.dir === 1 ? prog * (root.colsCount + 4) - 2 : (1 - prog) * (root.colsCount + 4) - 2
                if (rb.dir === 1 ? cell.c > bPos : cell.c < bPos) continue
                var dist = Math.abs(cell.c - bPos)
                x = originX + cell.c * charW
                y = originY + cell.r * charH
                baseColor = root.gradientColor(colors, cell.normX * 0.8 + cell.normY * 0.2)
                ctx.fillStyle = (dist < 4.5 && prog < 1.15)
                  ? root.lerpColor(baseColor, root.flashColor, 1 - dist / 4.5)
                  : baseColor
                ctx.fillText(cell.ch, x, y)
              }
              for (var r = 0; r < root.rowsCount; r++) {
                var rbi = es.rowBeams[r]
                var rp = (elapsed - rbi.delay) / rbi.duration
                if (rp > 0 && rp < 1.05) {
                  var bCol = rbi.dir === 1 ? rp * (root.colsCount + 4) - 2 : (1 - rp) * (root.colsCount + 4) - 2
                  ctx.fillStyle = root.beamColor
                  ctx.fillRect(originX + bCol * charW - charW * 0.3, originY + r * charH + charH * 0.1, charW * 0.6, charH * 0.8)
                }
              }
              for (i = 0; i < es.colBeams.length; i++) {
                var cb = es.colBeams[i]
                var cp = (elapsed - cb.delay) / cb.duration
                if (cp > 0 && cp < 1) {
                  ctx.save()
                  ctx.globalAlpha = Math.sin(cp * Math.PI) * 0.65
                  ctx.fillStyle = root.beamColor
                  ctx.fillRect(originX + cb.col * charW, originY + (cp * (root.rowsCount + 2) - 1) * charH, charW * 0.5, charH * 1.4)
                  ctx.restore()
                }
              }
            } else if (effect === "decrypt") {
              for (i = 0; i < cells.length; i++) {
                cell = cells[i]
                var dm = es.cellMeta[i]
                x = originX + cell.c * charW
                y = originY + cell.r * charH
                baseColor = root.gradientColor(colors, cell.normX * 0.75 + cell.normY * 0.25)
                if (elapsed < dm.lockTime) {
                  var tick = Math.floor(elapsed / dm.scrambleSpeed) + dm.seed
                  var cipherCh = root.cipherChars.charAt(tick % root.cipherChars.length)
                  ctx.save()
                  ctx.globalAlpha = 0.45 + 0.25 * Math.sin(elapsed * 0.01 + i)
                  ctx.fillStyle = colors[0]
                  ctx.fillText(cipherCh, x, y)
                  ctx.restore()
                } else {
                  var sinceLock = elapsed - dm.lockTime
                  ctx.fillStyle = sinceLock < 280
                    ? root.lerpColor(baseColor, root.flashColor, 1 - sinceLock / 280)
                    : baseColor
                  ctx.fillText(cell.ch, x, y)
                }
              }
            } else if (effect === "rain") {
              for (i = 0; i < cells.length; i++) {
                cell = cells[i]
                var rm = es.cellMeta[i]
                var rt = (elapsed - rm.delay) / rm.duration
                if (rt <= 0) continue
                var clamped = Math.min(1, rt)
                var eased = easeOutCubic(clamped)
                x = originX + cell.c * charW
                var targetY = originY + cell.r * charH
                var startY = -charH * rm.dropRows
                var curY = startY + (targetY - startY) * eased
                baseColor = root.gradientColor(colors, cell.normX * 0.8 + cell.normY * 0.2)
                if (clamped < 1) {
                  ctx.save()
                  for (var tr = 1; tr <= 3; tr++) {
                    ctx.globalAlpha = (1 - clamped) * (0.28 / tr)
                    ctx.fillStyle = colors[0]
                    ctx.fillText(cell.ch, x, curY - tr * charH * 0.75)
                  }
                  ctx.restore()
                  ctx.fillStyle = root.lerpColor(baseColor, root.flashColor, 1 - clamped)
                  ctx.fillText(cell.ch, x, curY)
                } else {
                  ctx.fillStyle = baseColor
                  ctx.fillText(cell.ch, x, targetY)
                }
              }
            } else if (effect === "waves") {
              var fadeIn = Math.min(1, elapsed / 450)
              var wavePhase = elapsed * 0.0042
              for (i = 0; i < cells.length; i++) {
                cell = cells[i]
                x = originX + cell.c * charW
                y = originY + cell.r * charH
                var diag = cell.normX * 5.2 + cell.normY * 2.4
                var wave = (Math.sin(diag - wavePhase) + 1) * 0.5
                var dy = Math.sin(diag - wavePhase) * (charH * 0.08)
                ctx.save()
                ctx.globalAlpha = fadeIn * (0.65 + 0.35 * wave)
                ctx.fillStyle = root.gradientColor(colors, wave)
                ctx.fillText(cell.ch, x, y + dy)
                ctx.restore()
              }
            } else if (effect === "slide") {
              var slideDist = width * 0.65
              for (i = 0; i < cells.length; i++) {
                cell = cells[i]
                var sm = es.rowMeta[cell.r]
                var st = Math.max(0, Math.min(1, (elapsed - sm.delay) / sm.duration))
                if (st <= 0) continue
                var se = easeOutQuart(st)
                x = originX + cell.c * charW + sm.dir * slideDist * (1 - se)
                y = originY + cell.r * charH
                baseColor = root.gradientColor(colors, cell.normX * 0.8 + cell.normY * 0.2)
                ctx.save()
                ctx.globalAlpha = Math.min(1, st * 1.6)
                ctx.fillStyle = st < 0.92 ? root.lerpColor(baseColor, root.flashColor, (1 - se) * 0.5) : baseColor
                ctx.fillText(cell.ch, x, y)
                ctx.restore()
              }
            } else {
              var typed = Math.min(cells.length, Math.floor(elapsed / es.charInterval))
              for (i = 0; i < typed; i++) {
                cell = cells[i]
                x = originX + cell.c * charW
                y = originY + cell.r * charH
                baseColor = root.gradientColor(colors, cell.normX * 0.8 + cell.normY * 0.2)
                var age = typed - i
                ctx.fillStyle = (age <= 4 && typed < cells.length)
                  ? root.lerpColor(baseColor, root.flashColor, 1 - age / 4)
                  : baseColor
                ctx.fillText(cell.ch, x, y)
              }
              if (typed < cells.length) {
                var active = cells[typed]
                ctx.fillStyle = root.beamColor
                ctx.fillRect(originX + active.c * charW, originY + active.r * charH + charH * 0.08, charW * 0.9, charH * 0.84)
              } else if (Math.floor(elapsed / 420) % 2 === 0) {
                var last = cells[cells.length - 1]
                ctx.fillStyle = root.beamColor
                ctx.fillRect(originX + (last.c + 1.3) * charW, originY + last.r * charH + charH * 0.08, charW * 0.9, charH * 0.84)
              }
            }
          }
        }

        MouseArea {
          anchors.fill: parent
          cursorShape: Qt.BlankCursor
          hoverEnabled: true
          property bool hasAnchor: false
          property real anchorX: 0
          property real anchorY: 0

          onPressed: if (root.armed) root.dismiss()
          onWheel: if (root.armed) root.dismiss()
          onPositionChanged: function(mouse) {
            if (!root.armed) {
              hasAnchor = true
              anchorX = mouse.x
              anchorY = mouse.y
              return
            }
            if (!hasAnchor) {
              hasAnchor = true
              anchorX = mouse.x
              anchorY = mouse.y
              return
            }
            var dx = mouse.x - anchorX
            var dy = mouse.y - anchorY
            if (dx * dx + dy * dy > 196) root.dismiss()
          }
        }
      }
    }
  }
}

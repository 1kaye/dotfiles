import QtQuick
import QtQuick.Shapes

// Random-once geometric KAYE wordmark (520x140 coordinate space; visible glyph
// spans x=45..475, y=30..110 — symmetrically centered at (260, 70)).
// Pure QtQuick + QtQuick.Shapes PathSvg: 100% software-renderer safe, zero
// GPU shaders or offscreen effect layers, zero idle CPU after settling.
//
// Presets ported from the KAYE Geometric SVG Studio:
//   - "expand"    (1450ms base): K glides left from center; A -> Y -> E clip-wipe in.
//   - "construct" (1820ms base): K parts snap in, K glides left, then A/Y/E parts snap in.
//   - "wireframe" (1920ms base): K glides left; A/Y/E trace 2px outlines then fill solid.
//
// Each playRandomOnce() picks ONE random preset, holds frame-0 strictly hidden
// (no early A/Y/E leak) during startDelayMs, plays ONCE to completion in strict
// K -> A -> Y -> E progression, and settles permanently onto the static wordmark.
Item {
  id: logo

  property color color: "#eaeaea"
  property bool autoPlay: true
  property real speedMultiplier: 1.1
  property int startDelayMs: 260
  // Optional forced preset ("expand" | "construct" | "wireframe"); empty = random.
  property string forcedPreset: ""

  readonly property var presets: ["expand", "construct", "wireframe"]
  property string activePreset: "expand"
  property int activeDurationMs: 1595
  property real elapsedMs: 0
  property bool isSettled: false
  property bool hasStarted: false

  signal settled()

  width: 520
  height: 140

  readonly property real sx: width / 520.0
  readonly property real sy: height / 140.0
  readonly property real strokeUnit: Math.max(1.2, 2.0 / Math.max(0.25, Math.min(sx, sy)))

  // Exact cubic-bezier(0.16, 1, 0.3, 1) evaluator (matches studio CSS timing).
  function easeOutBrand(u) {
    if (u <= 0) return 0
    if (u >= 1) return 1
    var lo = 0.0, hi = 1.0, t = u
    for (var i = 0; i < 12; i++) {
      t = (lo + hi) * 0.5
      var omt = 1.0 - t
      var bx = 3.0 * omt * omt * t * 0.16 + 3.0 * omt * t * t * 0.30 + t * t * t
      if (bx < u) lo = t
      else hi = t
    }
    var omt2 = 1.0 - t
    return 3.0 * omt2 * omt2 * t * 1.0 + 3.0 * omt2 * t * t * 1.0 + t * t * t
  }

  function rawProgress(delayMs, durMs) {
    if (!hasStarted && !isSettled) return 0
    var d = delayMs * speedMultiplier
    var l = Math.max(1, durMs * speedMultiplier)
    return Math.max(0, Math.min(1, (elapsedMs - d) / l))
  }

  function eased(delayMs, durMs) {
    return easeOutBrand(rawProgress(delayMs, durMs))
  }

  function snapOpacity(delayMs, durMs) {
    var u = rawProgress(delayMs, durMs)
    if (u <= 0) return 0
    if (u >= 0.3) return 1
    return u / 0.3
  }

  function durationForPreset(name) {
    var base = name === "wireframe" ? 1920 : (name === "construct" ? 1820 : 1450)
    return Math.max(100, Math.round(base * speedMultiplier))
  }

  function pickPreset() {
    if (presets.indexOf(forcedPreset) >= 0) return forcedPreset
    return presets[Math.floor(Math.random() * presets.length)]
  }

  // Park strictly at frame 0 (A/Y/E completely hidden, K centered or unbuilt)
  // before the animation timer starts.
  function prepareFrameZero(presetName) {
    delayTimer.stop()
    playAnim.stop()
    activePreset = presets.indexOf(presetName) >= 0 ? presetName : pickPreset()
    activeDurationMs = durationForPreset(activePreset)
    hasStarted = false
    isSettled = false
    elapsedMs = 0
  }

  function playRandomOnce() {
    prepareFrameZero(forcedPreset)
    if (startDelayMs > 0) {
      delayTimer.interval = startDelayMs
      delayTimer.restart()
    } else {
      beginPlayback()
    }
    return startDelayMs + activeDurationMs
  }

  function beginPlayback() {
    if (isSettled) return
    hasStarted = true
    elapsedMs = 0
    playAnim.from = 0
    playAnim.to = activeDurationMs
    playAnim.duration = activeDurationMs
    playAnim.restart()
  }

  function resetToStatic() {
    delayTimer.stop()
    playAnim.stop()
    activeDurationMs = durationForPreset(activePreset)
    hasStarted = true
    elapsedMs = activeDurationMs
    isSettled = true
  }

  Timer {
    id: delayTimer
    repeat: false
    onTriggered: logo.beginPlayback()
  }

  NumberAnimation {
    id: playAnim
    target: logo
    property: "elapsedMs"
    from: 0
    to: logo.activeDurationMs
    duration: logo.activeDurationMs
    easing.type: Easing.Linear
    onFinished: {
      logo.elapsedMs = logo.activeDurationMs
      logo.isSettled = true
      logo.settled()
    }
  }

  Component.onCompleted: {
    if (autoPlay) playRandomOnce()
    else prepareFrameZero(forcedPreset)
  }

  // Shared K horizontal glide (centered at +177 -> settled at 0).
  readonly property real kGlideP: isSettled
    ? 1.0
    : (activePreset === "construct" ? eased(650, 850) : eased(450, 850))
  readonly property real kOffsetX: (1.0 - kGlideP) * 177.0 * sx

  // Expand clip-wipe progress for A, Y, E (strictly 0 before each letter's delay).
  readonly property bool isExpand: !isSettled && activePreset === "expand"
  readonly property real wipeA: isExpand ? eased(620, 550) : 1.0
  readonly property real wipeY: isExpand ? eased(760, 550) : 1.0
  readonly property real wipeE: isExpand ? eased(900, 550) : 1.0

  // Wireframe draw & fill progress for A, Y, E (strictly 0 before each letter's delay).
  readonly property bool isWireframe: !isSettled && activePreset === "wireframe"
  readonly property real wireDrawA: isWireframe ? eased(650, 750) : 1.0
  readonly property real wireFillA: isWireframe ? eased(1320, 280) : 1.0
  readonly property real wireDrawY: isWireframe ? eased(820, 750) : 1.0
  readonly property real wireFillY: isWireframe ? eased(1480, 280) : 1.0
  readonly property real wireDrawE: isWireframe ? eased(980, 750) : 1.0
  readonly property real wireFillE: isWireframe ? eased(1640, 280) : 1.0

  // Construct part snap progress (0 -> 1).
  readonly property bool isConstruct: !isSettled && activePreset === "construct"

  // Strict per-letter visibility gates so A/Y/E never flash on frame 0.
  readonly property bool showA: isSettled || (isExpand ? wipeA > 0.001 : (isWireframe ? wireDrawA > 0.001 : true))
  readonly property bool showY: isSettled || (isExpand ? wipeY > 0.001 : (isWireframe ? wireDrawY > 0.001 : true))
  readonly property bool showE: isSettled || (isExpand ? wipeE > 0.001 : (isWireframe ? wireDrawE > 0.001 : true))

  function letterFill(fillP) {
    if (!isWireframe) return logo.color
    if (fillP <= 0.001) return "transparent"
    return Qt.rgba(logo.color.r, logo.color.g, logo.color.b, logo.color.a * fillP)
  }

  function letterStroke(drawP, fillP) {
    if (!isWireframe || drawP <= 0.001) return "transparent"
    var alpha = Math.max(0, 1.0 - fillP)
    if (alpha <= 0.001) return "transparent"
    return Qt.rgba(logo.color.r, logo.color.g, logo.color.b, logo.color.a * alpha)
  }

  // Forward-only dash pattern (dashOffset stays 0) so Qt6 software QPen never
  // wraps a trailing dash onto the start of Y/E paths.
  function wireDashPattern(drawP) {
    var drawn = Math.max(0.001, drawP * 240.0)
    return [drawn, 600.0]
  }

  // ===================== LETTER K (translate 33, 20) =====================
  Item {
    x: 33 * logo.sx + logo.kOffsetX
    y: 20 * logo.sy
    width: 100 * logo.sx
    height: 100 * logo.sy
    visible: logo.isSettled || logo.hasStarted || !logo.isConstruct

    Shape {
      anchors.fill: parent
      opacity: logo.isConstruct ? logo.snapOpacity(50, 450) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        y: logo.isConstruct ? -28 * (1.0 - logo.eased(50, 450)) * logo.sy : 0
      }
      ShapePath {
        fillColor: logo.color
        strokeColor: "transparent"
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M12 10 H28 V90 H12 Z" }
      }
    }

    Shape {
      anchors.fill: parent
      opacity: logo.isConstruct ? logo.snapOpacity(160, 450) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        x: logo.isConstruct ? 28 * (1.0 - logo.eased(160, 450)) * logo.sx : 0
      }
      ShapePath {
        fillColor: logo.color
        strokeColor: "transparent"
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M68 10 L88 10 L57 50 L88 90 L68 90 L38 50 Z" }
      }
    }
  }

  // ===================== LETTER A (translate 151, 20) ====================
  Item {
    x: 151 * logo.sx
    y: 20 * logo.sy
    width: 100 * logo.sx * logo.wipeA
    height: 100 * logo.sy
    visible: logo.showA
    clip: logo.isExpand

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(820, 550) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        y: logo.isConstruct ? -32 * (1.0 - logo.eased(820, 550)) * logo.sy : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillA)
        strokeColor: logo.letterStroke(logo.wireDrawA, logo.wireFillA)
        strokeWidth: logo.isWireframe && logo.wireDrawA > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawA)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M42 10 L58 10 L92 90 L74 90 L50 32 L26 90 L8 90 Z" }
      }
    }

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(940, 500) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        y: logo.isConstruct ? 26 * (1.0 - logo.eased(940, 500)) * logo.sy : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillA)
        strokeColor: logo.letterStroke(logo.wireDrawA, logo.wireFillA)
        strokeWidth: logo.isWireframe && logo.wireDrawA > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawA)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M40 66 H60 V80 H40 Z" }
      }
    }
  }

  // ===================== LETTER Y (translate 269, 20) ====================
  Item {
    x: 269 * logo.sx
    y: 20 * logo.sy
    width: 100 * logo.sx * logo.wipeY
    height: 100 * logo.sy
    visible: logo.showY
    clip: logo.isExpand

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(980, 550) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        y: logo.isConstruct ? -32 * (1.0 - logo.eased(980, 550)) * logo.sy : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillY)
        strokeColor: logo.letterStroke(logo.wireDrawY, logo.wireFillY)
        strokeWidth: logo.isWireframe && logo.wireDrawY > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawY)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M10 10 L31 10 L50 34 L69 10 L90 10 L50 55 Z" }
      }
    }

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(1080, 500) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        y: logo.isConstruct ? 32 * (1.0 - logo.eased(1080, 500)) * logo.sy : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillY)
        strokeColor: logo.letterStroke(logo.wireDrawY, logo.wireFillY)
        strokeWidth: logo.isWireframe && logo.wireDrawY > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawY)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M42 63 H58 V90 H42 Z" }
      }
    }
  }

  // ===================== LETTER E (translate 387, 20) ====================
  Item {
    x: 387 * logo.sx
    y: 20 * logo.sy
    width: 100 * logo.sx * logo.wipeE
    height: 100 * logo.sy
    visible: logo.showE
    clip: logo.isExpand

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(1120, 500) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        y: logo.isConstruct ? -32 * (1.0 - logo.eased(1120, 500)) * logo.sy : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillE)
        strokeColor: logo.letterStroke(logo.wireDrawE, logo.wireFillE)
        strokeWidth: logo.isWireframe && logo.wireDrawE > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawE)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M12 10 H28 V90 H12 Z" }
      }
    }

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(1200, 480) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        x: logo.isConstruct ? 34 * (1.0 - logo.eased(1200, 480)) * logo.sx : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillE)
        strokeColor: logo.letterStroke(logo.wireDrawE, logo.wireFillE)
        strokeWidth: logo.isWireframe && logo.wireDrawE > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawE)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M38 10 H88 V26 H38 Z" }
      }
    }

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(1270, 480) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        x: logo.isConstruct ? 42 * (1.0 - logo.eased(1270, 480)) * logo.sx : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillE)
        strokeColor: logo.letterStroke(logo.wireDrawE, logo.wireFillE)
        strokeWidth: logo.isWireframe && logo.wireDrawE > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawE)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M38 42 H80 V58 H38 Z" }
      }
    }

    Shape {
      width: 100 * logo.sx
      height: 100 * logo.sy
      opacity: logo.isConstruct ? logo.snapOpacity(1340, 480) : 1.0
      visible: opacity > 0.001
      transform: Translate {
        x: logo.isConstruct ? 34 * (1.0 - logo.eased(1340, 480)) * logo.sx : 0
      }
      ShapePath {
        fillColor: logo.letterFill(logo.wireFillE)
        strokeColor: logo.letterStroke(logo.wireDrawE, logo.wireFillE)
        strokeWidth: logo.isWireframe && logo.wireDrawE > 0.001 ? logo.strokeUnit : 0
        strokeStyle: logo.isWireframe ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: logo.wireDashPattern(logo.wireDrawE)
        dashOffset: 0
        scale: Qt.size(logo.sx, logo.sy)
        PathSvg { path: "M38 74 H88 V90 H38 Z" }
      }
    }
  }
}

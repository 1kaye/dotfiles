import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland

ShellRoot {
    id: shellRoot

    readonly property string colorsPath: Quickshell.env("HOME") + "/.local/state/desktop/current/theme/colors.toml"
    property string themeBg: "#080808"
    property string themeFg: "#EBEBEB"

    function parseColors(raw) {
        var lines = String(raw || "").split("\n")
        for (var i = 0; i < lines.length; i++) {
            var m = lines[i].match(/^\s*(background|foreground)\s*=\s*"([^"]+)"/)
            if (!m) continue
            if (m[1] === "background") themeBg = m[2]
            else if (m[1] === "foreground") themeFg = m[2]
        }
    }

    FileView {
        id: colorsFile
        path: shellRoot.colorsPath
        blockLoading: true
        watchChanges: false
        printErrors: false
        onLoaded: shellRoot.parseColors(text())
    }

    Component.onCompleted: parseColors(colorsFile.text())

    readonly property var animModes: ["k_to_kaye", "stencil", "wire_scan", "shutter", "cascade", "decrypt", "glitch", "radar", "echo"]
    readonly property var layoutModes: ["wordmark", "monolith", "totem", "hud", "matrix"]
    readonly property string forcedEffect: String(Quickshell.env("DESKTOP_SCREENSAVER_EFFECT") || "auto").toLowerCase()

    property string currentAnimMode: pickRandomAnim("")
    property string currentLayoutMode: pickRandomLayout("")

    function pickRandomAnim(exclude) {
        if (forcedEffect !== "" && forcedEffect !== "auto" && animModes.indexOf(forcedEffect) !== -1) {
            return forcedEffect
        }
        var idx = Math.floor(Math.random() * animModes.length)
        if (animModes.length > 1 && animModes[idx] === exclude) {
            idx = (idx + 1 + Math.floor(Math.random() * (animModes.length - 1))) % animModes.length
        }
        return animModes[idx]
    }

    function pickRandomLayout(exclude) {
        var idx = Math.floor(Math.random() * layoutModes.length)
        if (layoutModes.length > 1 && layoutModes[idx] === exclude) {
            idx = (idx + 1 + Math.floor(Math.random() * (layoutModes.length - 1))) % layoutModes.length
        }
        return layoutModes[idx]
    }

    // 700ms launch grace period so initial key/mouse release won't dismiss immediately
    property bool armed: false
    Timer {
        interval: 700
        running: true
        repeat: false
        onTriggered: shellRoot.armed = true
    }

    Timer {
        interval: 4800
        running: true
        repeat: true
        onTriggered: {
            shellRoot.currentAnimMode = shellRoot.pickRandomAnim(shellRoot.currentAnimMode)
            shellRoot.currentLayoutMode = shellRoot.pickRandomLayout(shellRoot.currentLayoutMode)
        }
    }

    Variants {
        model: Quickshell.screens

        PanelWindow {
            id: win
            required property var modelData
            screen: modelData

            anchors {
                top: true
                bottom: true
                left: true
                right: true
            }

            color: shellRoot.themeBg
            WlrLayershell.layer: WlrLayer.Overlay
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive
            WlrLayershell.namespace: "kaye-wordmark-screensaver"
            exclusionMode: ExclusionMode.Ignore

            property real elapsedSec: 0.0
            property string layoutMode: shellRoot.currentLayoutMode
            property string animMode: shellRoot.currentAnimMode
            property string renderStyle: "solid"
            property real speed: 1.00
            property real logoScale: 1.00
            property real tracking: 1.00
            property string fgColor: shellRoot.themeFg
            property string bgColor: shellRoot.themeBg

            FrameAnimation {
                running: true
                onTriggered: {
                    win.elapsedSec += frameTime
                    saverCanvas.requestPaint()
                }
            }

            Canvas {
                id: saverCanvas
                anchors.fill: parent
                renderTarget: Canvas.Image
                renderStrategy: Canvas.Cooperative

                onPaint: {
                    var ctx = getContext("2d")
                    if (!ctx) return
                    renderKayeScene(ctx, width, height, win.elapsedSec, {
                        layoutMode: win.layoutMode,
                        animMode: win.animMode,
                        renderStyle: win.renderStyle,
                        speed: win.speed,
                        logoScale: win.logoScale,
                        tracking: win.tracking,
                        fgColor: win.fgColor,
                        bgColor: win.bgColor
                    })
                }

                function renderKayeScene(ctx, w, h, elapsedSec, cfg) {
                      var layoutMode  = cfg.layoutMode || "wordmark";
                      var animMode    = cfg.animMode || "k_to_kaye";
                      var renderStyle = cfg.renderStyle || "solid";
                      var speed       = cfg.speed || 1.0;
                      var logoScale   = cfg.logoScale || 1.0;
                      var tracking    = cfg.tracking || 1.0;
                      var bgColor     = cfg.bgColor || "#080808";
                      var fgColor     = cfg.fgColor || "#EBEBEB";
                
                      var cycleDur = 4.8;
                      var tRaw = (elapsedSec * speed) % cycleDur;
                      if (tRaw < 0) tRaw += cycleDur;
                      var p = tRaw / cycleDur; // [0..1)
                
                      // --- Snappy Non-Bouncy Easing Helpers ---
                      function clamp(v, lo, hi) { return v < lo ? lo : (v > hi ? hi : v); }
                      function easeOutExpo(t) { return t >= 1 ? 1 : 1 - Math.pow(2, -10 * t); }
                      function easeInOutQuart(t) {
                        return t < 0.5 ? 8 * t * t * t * t : 1 - Math.pow(-2 * t + 2, 4) / 2;
                      }
                      function easeOutCubic(t) { return 1 - Math.pow(1 - t, 3); }
                      function seg(v, a, b) { return clamp((v - a) / (b - a), 0, 1); }
                      function hash(n) {
                        var x = Math.sin(n * 127.1 + 311.7) * 43758.5453;
                        return x - Math.floor(x);
                      }
                
                      // --- Exact Geometric Typeface for "K A Y E" (H=100, W=86, T=16.5) ---
                      // Detached stencil DNA derived from kaye.svg
                      var GLYPHS = [
                        {
                          id: "K",
                          segs: [
                            { axis: [0, -28], pts: [[0,0],[16.5,0],[16.5,100],[0,100]] },
                            { axis: [26, -22], pts: [[27,50],[69,0],[86,0],[44,50]] },
                            { axis: [26, 22],  pts: [[27,50],[44,50],[86,100],[69,100]] }
                          ]
                        },
                        {
                          id: "A",
                          segs: [
                            { axis: [-22, -24], pts: [[0,100],[34.5,0],[43,0],[43,23],[17,100]] },
                            { axis: [22, -24],  pts: [[43,0],[51.5,0],[86,100],[69,100],[43,23]] },
                            { axis: [0, 26],    pts: [[25,68],[61,68],[61,83],[25,83]] }
                          ]
                        },
                        {
                          id: "Y",
                          segs: [
                            { axis: [-22, -26], pts: [[0,0],[17.5,0],[43,39],[43,54]] },
                            { axis: [22, -26],  pts: [[68.5,0],[86,0],[43,54],[43,39]] },
                            { axis: [0, 28],    pts: [[34.75,63],[51.25,63],[51.25,100],[34.75,100]] }
                          ]
                        },
                        {
                          id: "E",
                          segs: [
                            { axis: [-26, 0], pts: [[0,0],[16.5,0],[16.5,100],[0,100]] },
                            { axis: [28, 0],  pts: [[27,0],[86,0],[86,16.5],[27,16.5]] },
                            { axis: [34, 0],  pts: [[27,41.75],[74,41.75],[74,58.25],[27,58.25]] },
                            { axis: [28, 0],  pts: [[27,83.5],[86,83.5],[86,100],[27,100]] }
                          ]
                        }
                      ];
                
                      // --- Pure Canvas Polygon & Perimeter Interpolation Helpers ---
                      function tracePoly(pts) {
                        ctx.beginPath();
                        ctx.moveTo(pts[0][0], pts[0][1]);
                        for (var i = 1; i < pts.length; i++) {
                          ctx.lineTo(pts[i][0], pts[i][1]);
                        }
                        ctx.closePath();
                      }
                
                      function drawPartialPoly(pts, prog, sw, drawTip) {
                        var pr = clamp(prog, 0, 1);
                        if (pr <= 0) return;
                        var total = 0;
                        var lens = [];
                        for (var i = 0; i < pts.length; i++) {
                          var a = pts[i];
                          var b = pts[(i + 1) % pts.length];
                          var dx = b[0] - a[0];
                          var dy = b[1] - a[1];
                          var l = Math.sqrt(dx * dx + dy * dy);
                          lens.push(l);
                          total += l;
                        }
                        var target = total * pr;
                        var acc = 0;
                        var tx = pts[0][0];
                        var ty = pts[0][1];
                
                        ctx.beginPath();
                        ctx.moveTo(pts[0][0], pts[0][1]);
                        for (var j = 0; j < pts.length; j++) {
                          var p0 = pts[j];
                          var p1 = pts[(j + 1) % pts.length];
                          var sl = lens[j];
                          if (acc + sl <= target) {
                            ctx.lineTo(p1[0], p1[1]);
                            tx = p1[0];
                            ty = p1[1];
                            acc += sl;
                          } else {
                            var frac = sl > 0 ? (target - acc) / sl : 0;
                            tx = p0[0] + (p1[0] - p0[0]) * frac;
                            ty = p0[1] + (p1[1] - p0[1]) * frac;
                            ctx.lineTo(tx, ty);
                            break;
                          }
                        }
                        ctx.lineWidth = sw;
                        ctx.stroke();
                        if (drawTip && pr < 0.995) {
                          var ts = sw * 2.2;
                          ctx.fillRect(tx - ts * 0.5, ty - ts * 0.5, ts, ts);
                        }
                      }
                
                      function drawPolyStyled(pts, style, sw, aFill, aStroke) {
                        tracePoly(pts);
                        if (style === "solid") {
                          ctx.globalAlpha = aFill;
                          ctx.fill();
                        } else if (style === "wireframe") {
                          ctx.globalAlpha = aStroke;
                          ctx.lineWidth = sw;
                          ctx.stroke();
                        } else {
                          // hybrid: solid core + crisp 2px outer wireframe accent
                          ctx.globalAlpha = aFill * 0.85;
                          ctx.fill();
                          ctx.globalAlpha = aStroke;
                          ctx.lineWidth = sw;
                          ctx.stroke();
                        }
                      }
                
                      // Compute 4 glyph slots (x, y) and bounding box (bw, bh) for a layout
                      function computeLayout(mode, trk) {
                        var gw = 86;
                        var gh = 100;
                        var gapX = 34 * trk;
                        var gapY = 30 * trk;
                        var slots = [];
                        var bw = 0;
                        var bh = 0;
                
                        if (mode === "wordmark" || mode === "hud" || mode === "matrix") {
                          bw = gw * 4 + gapX * 3;
                          bh = gh;
                          for (var i = 0; i < 4; i++) {
                            slots.push({ x: i * (gw + gapX), y: 0, idx: i });
                          }
                        } else if (mode === "monolith") {
                          var mgx = 46 * trk;
                          var mgy = 42 * trk;
                          bw = gw * 2 + mgx;
                          bh = gh * 2 + mgy;
                          slots.push({ x: 0,        y: 0,        idx: 0 }); // K
                          slots.push({ x: gw + mgx, y: 0,        idx: 1 }); // A
                          slots.push({ x: 0,        y: gh + mgy, idx: 2 }); // Y
                          slots.push({ x: gw + mgx, y: gh + mgy, idx: 3 }); // E
                        } else if (mode === "totem") {
                          bw = gw;
                          bh = gh * 4 + gapY * 3;
                          for (var j = 0; j < 4; j++) {
                            slots.push({ x: 0, y: j * (gh + gapY), idx: j });
                          }
                        }
                        return { slots: slots, bw: bw, bh: bh, gw: gw, gh: gh };
                      }
                
                      // Core function: renders one complete K A Y E lockup with the active animation
                      function drawAnimatedWordmark(lay, localP, sw, styleOverride, alphaMult) {
                        var slots = lay.slots;
                        var bw = lay.bw;
                        var bh = lay.bh;
                        var gw = lay.gw;
                        var gh = lay.gh;
                        var st = styleOverride || renderStyle;
                        var am = alphaMult !== undefined ? alphaMult : 1.0;
                
                        // 1. K -> KAYE (K starts centered, glides to slot 0 while A, Y, E shutter in)
                        if (animMode === "k_to_kaye") {
                          var kMoveIn = easeOutExpo(seg(localP, 0.14, 0.34));
                          var kMoveOut = easeInOutQuart(seg(localP, 0.78, 0.94));
                          var kState = kMoveIn * (1 - kMoveOut); // 0 = centered alone, 1 = in wordmark slot
                
                          var centerX = bw * 0.5 - gw * 0.5;
                          var centerY = bh * 0.5 - gh * 0.5;
                
                          // Draw K
                          var kx = centerX + (slots[0].x - centerX) * kState;
                          var ky = centerY + (slots[0].y - centerY) * kState;
                          ctx.save();
                          ctx.translate(kx, ky);
                          for (var ks = 0; ks < GLYPHS[0].segs.length; ks++) {
                            drawPolyStyled(GLYPHS[0].segs[ks].pts, st, sw, am, am);
                          }
                          ctx.restore();
                
                          // Draw A, Y, E with sequential clipped shutters
                          for (var gi = 1; gi < 4; gi++) {
                            var inP = easeOutExpo(seg(localP, 0.22 + (gi - 1) * 0.06, 0.38 + (gi - 1) * 0.06));
                            var outP = easeInOutQuart(seg(localP, 0.72 + (3 - gi) * 0.03, 0.84 + (3 - gi) * 0.03));
                            var rev = inP * (1 - outP);
                            if (rev > 0.005) {
                              ctx.save();
                              ctx.translate(slots[gi].x, slots[gi].y);
                              ctx.beginPath();
                              ctx.rect(-4, -4, (gw + 8) * rev, gh + 8);
                              ctx.clip();
                              for (var sIdx = 0; sIdx < GLYPHS[gi].segs.length; sIdx++) {
                                drawPolyStyled(GLYPHS[gi].segs[sIdx].pts, st, sw, am, am);
                              }
                              ctx.restore();
                            }
                          }
                        }
                
                        // 2. STENCIL SNAP (Every detached primitive slides along its own geometric axis)
                        else if (animMode === "stencil") {
                          for (var g2 = 0; g2 < 4; g2++) {
                            var gl = GLYPHS[g2];
                            ctx.save();
                            ctx.translate(slots[g2].x, slots[g2].y);
                            for (var s2 = 0; s2 < gl.segs.length; s2++) {
                              var delay = g2 * 0.055 + s2 * 0.025;
                              var inS = easeOutExpo(seg(localP, delay, delay + 0.22));
                              var outS = easeInOutQuart(seg(localP, 0.76 + delay * 0.4, 0.94 + delay * 0.2));
                              var disp = (1 - inS) + outS;
                              var vis = clamp(inS * 1.4, 0, 1) * (1 - outS);
                              if (vis > 0.01) {
                                ctx.save();
                                ctx.translate(gl.segs[s2].axis[0] * disp, gl.segs[s2].axis[1] * disp);
                                drawPolyStyled(gl.segs[s2].pts, st, sw, vis * am, vis * am);
                                ctx.restore();
                              }
                            }
                            ctx.restore();
                          }
                        }
                
                        // 3. WIREFRAME SCAN (Pure moveTo/lineTo perimeter trace + hard razor fill shutter)
                        else if (animMode === "wire_scan") {
                          var traceOut = easeOutCubic(seg(localP, 0.86, 0.98));
                          var shutterX = -10 + easeInOutQuart(seg(localP, 0.46, 0.72)) * (bw + 20);
                
                          // Progressive 2px perimeter trace on all 4 glyphs
                          for (var g3 = 0; g3 < 4; g3++) {
                            var gl3 = GLYPHS[g3];
                            ctx.save();
                            ctx.translate(slots[g3].x, slots[g3].y);
                            for (var s3 = 0; s3 < gl3.segs.length; s3++) {
                              var tStart = g3 * 0.07 + s3 * 0.02;
                              var trP = easeOutExpo(seg(localP, tStart, tStart + 0.24));
                              ctx.globalAlpha = (1 - traceOut) * am;
                              drawPartialPoly(gl3.segs[s3].pts, trP, sw, true);
                            }
                            ctx.restore();
                          }
                
                          // Hard razor shutter fills glyphs solid behind beam
                          if (st !== "wireframe" && localP > 0.46) {
                            ctx.save();
                            ctx.beginPath();
                            ctx.rect(-10, -10, shutterX + 10, bh + 20);
                            ctx.clip();
                            for (var g3f = 0; g3f < 4; g3f++) {
                              ctx.save();
                              ctx.translate(slots[g3f].x, slots[g3f].y);
                              for (var s3f = 0; s3f < GLYPHS[g3f].segs.length; s3f++) {
                                drawPolyStyled(GLYPHS[g3f].segs[s3f].pts, st, sw, (1 - traceOut) * am, (1 - traceOut) * am);
                              }
                              ctx.restore();
                            }
                            ctx.restore();
                
                            // Razor scanline bar
                            if (localP < 0.74) {
                              ctx.save();
                              ctx.globalAlpha = 0.9 * am;
                              ctx.lineWidth = sw;
                              ctx.beginPath();
                              ctx.moveTo(shutterX, -12);
                              ctx.lineTo(shutterX, bh + 12);
                              ctx.stroke();
                              ctx.restore();
                            }
                          }
                        }
                
                        // 4. SHUTTER SLICE (Horizontal clip bands offset alternately then snap)
                        else if (animMode === "shutter") {
                          var bands = 8;
                          var bandH = bh / bands;
                          for (var b = 0; b < bands; b++) {
                            var bDelay = b * 0.025;
                            var inB = easeOutExpo(seg(localP, bDelay, bDelay + 0.24));
                            var outB = easeInOutQuart(seg(localP, 0.76 + b * 0.015, 0.96));
                            var visB = inB * (1 - outB);
                            var dir = (b % 2 === 0) ? 1 : -1;
                            var offX = ((1 - inB) * 42 * dir) + (outB * -42 * dir);
                
                            ctx.save();
                            ctx.beginPath();
                            ctx.rect(-60, b * bandH, bw + 120, bandH + 0.6);
                            ctx.clip();
                            ctx.translate(offX, 0);
                            for (var g4 = 0; g4 < 4; g4++) {
                              ctx.save();
                              ctx.translate(slots[g4].x, slots[g4].y);
                              for (var s4 = 0; s4 < GLYPHS[g4].segs.length; s4++) {
                                drawPolyStyled(GLYPHS[g4].segs[s4].pts, st, sw, visB * am, visB * am);
                              }
                              ctx.restore();
                            }
                            ctx.restore();
                          }
                        }
                
                        // 5. CASCADE (Staggered mechanical reveal across K -> A -> Y -> E)
                        else if (animMode === "cascade") {
                          for (var g5 = 0; g5 < 4; g5++) {
                            var cStart = g5 * 0.08;
                            var inC = easeOutExpo(seg(localP, cStart, cStart + 0.22));
                            var outC = easeInOutQuart(seg(localP, 0.74 + g5 * 0.04, 0.90 + g5 * 0.02));
                            var revC = inC * (1 - outC);
                            if (revC > 0.005) {
                              var slideY = (1 - inC) * 24 - outC * 24;
                              ctx.save();
                              ctx.translate(slots[g5].x, slots[g5].y);
                              ctx.beginPath();
                              ctx.rect(-4, -4, gw + 8, (gh + 8) * revC);
                              ctx.clip();
                              ctx.translate(0, slideY);
                              for (var s5 = 0; s5 < GLYPHS[g5].segs.length; s5++) {
                                drawPolyStyled(GLYPHS[g5].segs[s5].pts, st, sw, revC * am, revC * am);
                              }
                              ctx.restore();
                            }
                          }
                        }
                
                        // 6. DECRYPT LOCK (Rapidly cycles fragmented wireframe primitives then locks K -> A -> Y -> E)
                        else if (animMode === "decrypt") {
                          var tick = Math.floor(localP * 44);
                          var fadeOutD = easeOutCubic(seg(localP, 0.88, 0.98));
                
                          for (var g6 = 0; g6 < 4; g6++) {
                            var lockAt = 0.22 + g6 * 0.14;
                            ctx.save();
                            ctx.translate(slots[g6].x, slots[g6].y);
                            if (localP < lockAt) {
                              // Scrambling fragmented wireframe glyph
                              var randGlyph = GLYPHS[Math.floor(hash(tick * 7 + g6 * 13) * 4)];
                              var jx = (hash(tick * 19 + g6) - 0.5) * 8;
                              var jy = (hash(tick * 23 + g6) - 0.5) * 8;
                              ctx.translate(jx, jy);
                              for (var s6r = 0; s6r < randGlyph.segs.length; s6r++) {
                                if (hash(tick * 11 + s6r + g6) > 0.25) {
                                  drawPolyStyled(randGlyph.segs[s6r].pts, "wireframe", sw, 0, 0.65 * am);
                                }
                              }
                            } else {
                              // Locked into final solid/styled letter
                              for (var s6 = 0; s6 < GLYPHS[g6].segs.length; s6++) {
                                drawPolyStyled(GLYPHS[g6].segs[s6].pts, st, sw, (1 - fadeOutD) * am, (1 - fadeOutD) * am);
                              }
                            }
                            ctx.restore();
                          }
                        }
                
                        // 7. PHASE GLITCH (Sharp horizontal slices, displacement bursts & wireframe echo)
                        else if (animMode === "glitch") {
                          var inBurst = (localP < 0.18) || (localP > 0.54 && localP < 0.66) || (localP > 0.86 && localP < 0.95);
                          var gTick = Math.floor(localP * 54);
                
                          if (inBurst) {
                            var gBands = 5;
                            var gBandH = bh / gBands;
                            for (var gb = 0; gb < gBands; gb++) {
                              var shift = (hash(gTick * 13 + gb * 7) - 0.5) * 34;
                              var wireFlip = hash(gTick * 5 + gb) > 0.55;
                              ctx.save();
                              ctx.beginPath();
                              ctx.rect(-60, gb * gBandH, bw + 120, gBandH + 0.5);
                              ctx.clip();
                              ctx.translate(shift, 0);
                              for (var g7 = 0; g7 < 4; g7++) {
                                ctx.save();
                                ctx.translate(slots[g7].x, slots[g7].y);
                                for (var s7 = 0; s7 < GLYPHS[g7].segs.length; s7++) {
                                  drawPolyStyled(GLYPHS[g7].segs[s7].pts, wireFlip ? "wireframe" : st, sw, am, am);
                                }
                                ctx.restore();
                              }
                              ctx.restore();
                            }
                            // Crisp horizontal tear line
                            ctx.save();
                            ctx.globalAlpha = 0.75 * am;
                            ctx.fillRect(-16, hash(gTick * 29) * bh, bw + 32, sw);
                            ctx.restore();
                          } else {
                            for (var g7s = 0; g7s < 4; g7s++) {
                              ctx.save();
                              ctx.translate(slots[g7s].x, slots[g7s].y);
                              for (var s7s = 0; s7s < GLYPHS[g7s].segs.length; s7s++) {
                                drawPolyStyled(GLYPHS[g7s].segs[s7s].pts, st, sw, am, am);
                              }
                              ctx.restore();
                            }
                          }
                        }
                
                        // 8. RADAR SWEEP (Angled scan bar sweeps across; solid inside beam, 2px wireframe outside)
                        else if (animMode === "radar") {
                          var beamW = Math.max(70, bw * 0.28);
                          var beamX = -beamW + localP * (bw + beamW * 2.2);
                
                          // Outside beam: crisp 2px wireframe
                          for (var g8w = 0; g8w < 4; g8w++) {
                            ctx.save();
                            ctx.translate(slots[g8w].x, slots[g8w].y);
                            for (var s8w = 0; s8w < GLYPHS[g8w].segs.length; s8w++) {
                              drawPolyStyled(GLYPHS[g8w].segs[s8w].pts, "wireframe", sw, 0, 0.35 * am);
                            }
                            ctx.restore();
                          }
                
                          // Inside angled beam: bright solid/styled fill
                          ctx.save();
                          ctx.beginPath();
                          ctx.moveTo(beamX, -20);
                          ctx.lineTo(beamX + beamW, -20);
                          ctx.lineTo(beamX + beamW - bh * 0.45, bh + 20);
                          ctx.lineTo(beamX - bh * 0.45, bh + 20);
                          ctx.closePath();
                          ctx.clip();
                          for (var g8f = 0; g8f < 4; g8f++) {
                            ctx.save();
                            ctx.translate(slots[g8f].x, slots[g8f].y);
                            for (var s8f = 0; s8f < GLYPHS[g8f].segs.length; s8f++) {
                              drawPolyStyled(GLYPHS[g8f].segs[s8f].pts, st === "wireframe" ? "solid" : st, sw, am, am);
                            }
                            ctx.restore();
                          }
                          ctx.restore();
                
                          // Leading razor beam line
                          ctx.save();
                          ctx.globalAlpha = 0.85 * am;
                          ctx.lineWidth = sw;
                          ctx.beginPath();
                          ctx.moveTo(beamX + beamW, -16);
                          ctx.lineTo(beamX + beamW - bh * 0.45, bh + 16);
                          ctx.stroke();
                          ctx.restore();
                        }
                
                        // 9. ECHO PULSE (Concentric/offset wireframe ghosts expand & contract around solid core)
                        else if (animMode === "echo") {
                          var beat = Math.sin(localP * Math.PI * 2);
                          var pulse = easeOutExpo(Math.abs(beat));
                          var layers = 3;
                
                          for (var el = layers; el >= 1; el--) {
                            var sc = 1 + pulse * (0.045 * el);
                            var ea = (0.38 / el) * (0.4 + 0.6 * pulse) * am;
                            ctx.save();
                            ctx.translate(bw * 0.5, bh * 0.5);
                            ctx.scale(sc, sc);
                            ctx.translate(-bw * 0.5, -bh * 0.5);
                            for (var g9e = 0; g9e < 4; g9e++) {
                              ctx.save();
                              ctx.translate(slots[g9e].x, slots[g9e].y);
                              for (var s9e = 0; s9e < GLYPHS[g9e].segs.length; s9e++) {
                                drawPolyStyled(GLYPHS[g9e].segs[s9e].pts, "wireframe", sw, 0, ea);
                              }
                              ctx.restore();
                            }
                            ctx.restore();
                          }
                
                          // Solid/styled core wordmark
                          for (var g9 = 0; g9 < 4; g9++) {
                            ctx.save();
                            ctx.translate(slots[g9].x, slots[g9].y);
                            for (var s9 = 0; s9 < GLYPHS[g9].segs.length; s9++) {
                              drawPolyStyled(GLYPHS[g9].segs[s9].pts, st, sw, am, am);
                            }
                            ctx.restore();
                          }
                        }
                
                        // 10. OLED DRIFT (Burn-in-safe subtle wireframe/solid sweep; Lissajous drift applied at stage level)
                        else if (animMode === "oled") {
                          var sweep = (Math.sin(localP * Math.PI * 2 - Math.PI * 0.5) + 1) * 0.5;
                          var splitX = sweep * bw;
                
                          // Wireframe base
                          for (var g10w = 0; g10w < 4; g10w++) {
                            ctx.save();
                            ctx.translate(slots[g10w].x, slots[g10w].y);
                            for (var s10w = 0; s10w < GLYPHS[g10w].segs.length; s10w++) {
                              drawPolyStyled(GLYPHS[g10w].segs[s10w].pts, "wireframe", sw, 0, 0.5 * am);
                            }
                            ctx.restore();
                          }
                
                          // Solid reveal sweep
                          if (st !== "wireframe") {
                            ctx.save();
                            ctx.beginPath();
                            ctx.rect(-8, -8, splitX + 8, bh + 16);
                            ctx.clip();
                            for (var g10f = 0; g10f < 4; g10f++) {
                              ctx.save();
                              ctx.translate(slots[g10f].x, slots[g10f].y);
                              for (var s10f = 0; s10f < GLYPHS[g10f].segs.length; s10f++) {
                                drawPolyStyled(GLYPHS[g10f].segs[s10f].pts, st, sw, 0.92 * am, 0.92 * am);
                              }
                              ctx.restore();
                            }
                            ctx.restore();
                          }
                        }
                      }
                
                      // =======================================================================
                      // SCENE RENDERING PIPELINE
                      // =======================================================================
                      ctx.save();
                      ctx.fillStyle = bgColor;
                      ctx.fillRect(0, 0, w, h);
                
                      ctx.fillStyle = fgColor;
                      ctx.strokeStyle = fgColor;
                      ctx.lineJoin = "miter";
                      ctx.lineCap = "square";
                
                      // --- LAYOUT 5: KAYE MATRIX (Fullscreen Repeating K A Y E Grid) ---
                      if (layoutMode === "matrix") {
                        var mLay = computeLayout("wordmark", tracking);
                        var tileW = Math.max(150, w * 0.24) * logoScale;
                        var tileScale = (tileW * 0.78) / mLay.bw;
                        var tileH = Math.max(76, mLay.bh * tileScale * 2.15);
                        var cols = Math.ceil(w / tileW) + 1;
                        var rows = Math.ceil(h / tileH) + 1;
                        var ox = (w - cols * tileW) * 0.5;
                        var oy = (h - rows * tileH) * 0.5;
                        var mSw = 1.25 / Math.max(0.05, tileScale);
                
                        for (var r = 0; r < rows; r++) {
                          for (var c = 0; c < cols; c++) {
                            var cx = ox + (c + 0.5) * tileW;
                            var cy = oy + (r + 0.5) * tileH;
                            var phaseOffset = ((c * 0.14) + (r * 0.11)) % 1;
                            var cellP = (p + phaseOffset) % 1;
                            var waveAlpha = 0.25 + 0.72 * ((Math.sin(cellP * Math.PI * 2) + 1) * 0.5);
                
                            ctx.save();
                            ctx.translate(cx, cy);
                            ctx.scale(tileScale, tileScale);
                            ctx.translate(-mLay.bw * 0.5, -mLay.bh * 0.5);
                            drawAnimatedWordmark(mLay, cellP, mSw, renderStyle, waveAlpha);
                            ctx.restore();
                          }
                        }
                        ctx.restore();
                        return;
                      }
                
                      // --- LAYOUTS 1..4: WORDMARK, 2x2 MONOLITH, VERTICAL TOTEM, HUD FRAME ---
                      var lay = computeLayout(layoutMode, tracking);
                      var padFactor = layoutMode === "hud" ? 0.62 : (layoutMode === "totem" ? 0.72 : 0.76);
                      var baseScale = Math.min((w * padFactor) / lay.bw, (h * padFactor) / lay.bh) * logoScale;
                      var sw = 1.25 / Math.max(0.05, baseScale);
                
                      var centerX = w * 0.5;
                      var centerY = h * 0.5;
                
                      // Burn-in-safe Lissajous figure-8 drift for OLED DRIFT mode
                      if (animMode === "oled") {
                        var maxDx = Math.max(0, (w - lay.bw * baseScale) * 0.32);
                        var maxDy = Math.max(0, (h - lay.bh * baseScale) * 0.28);
                        centerX += Math.sin(p * Math.PI * 2) * maxDx;
                        centerY += Math.sin(p * Math.PI * 4) * maxDy * 0.5;
                      }
                
                      ctx.translate(centerX, centerY);
                      ctx.scale(baseScale, baseScale);
                      ctx.translate(-lay.bw * 0.5, -lay.bh * 0.5);
                
                      // Layout-specific architectural chrome
                      if (layoutMode === "monolith") {
                        // Razor-thin 1px hairline crosshair dividers between 2x2 cells
                        ctx.save();
                        ctx.globalAlpha = 0.28;
                        ctx.lineWidth = 1.0 / baseScale;
                        ctx.beginPath();
                        ctx.moveTo(lay.bw * 0.5, -14);
                        ctx.lineTo(lay.bw * 0.5, lay.bh + 14);
                        ctx.moveTo(-14, lay.bh * 0.5);
                        ctx.lineTo(lay.bw + 14, lay.bh * 0.5);
                        ctx.stroke();
                        ctx.restore();
                      } else if (layoutMode === "totem") {
                        // Subtle left/right index ticks for 01..04
                        ctx.save();
                        ctx.globalAlpha = 0.38;
                        ctx.lineWidth = 1.5 / baseScale;
                        for (var ti = 0; ti < 4; ti++) {
                          var ty = lay.slots[ti].y + lay.gh * 0.5;
                          ctx.beginPath();
                          ctx.moveTo(-22, ty);
                          ctx.lineTo(-10, ty);
                          ctx.moveTo(lay.bw + 10, ty);
                          ctx.lineTo(lay.bw + 22, ty);
                          ctx.stroke();
                          // Small square index pips (1..4)
                          for (var pip = 0; pip <= ti; pip++) {
                            ctx.fillRect(-26 - pip * 5, ty - 1.5, 3, 3);
                          }
                        }
                        ctx.restore();
                      } else if (layoutMode === "hud") {
                        // Sharp 2px technical HUD viewport frame + corner brackets + progress rail
                        var mx = 42;
                        var my = 34;
                        var x0 = -mx, y0 = -my;
                        var x1 = lay.bw + mx, y1 = lay.bh + my;
                        var br = 18;
                
                        ctx.save();
                        // Outer subtle 1px frame
                        ctx.globalAlpha = 0.22;
                        ctx.lineWidth = 1.0 / baseScale;
                        ctx.strokeRect(x0, y0, x1 - x0, y1 - y0);
                
                        // Crisp 2px corner brackets
                        ctx.globalAlpha = 0.9;
                        ctx.lineWidth = sw;
                        var brackets = [
                          [[x0, y0 + br], [x0, y0], [x0 + br, y0]],
                          [[x1 - br, y0], [x1, y0], [x1, y0 + br]],
                          [[x1, y1 - br], [x1, y1], [x1 - br, y1]],
                          [[x0 + br, y1], [x0, y1], [x0, y1 - br]]
                        ];
                        for (var bi = 0; bi < brackets.length; bi++) {
                          ctx.beginPath();
                          ctx.moveTo(brackets[bi][0][0], brackets[bi][0][1]);
                          ctx.lineTo(brackets[bi][1][0], brackets[bi][1][1]);
                          ctx.lineTo(brackets[bi][2][0], brackets[bi][2][1]);
                          ctx.stroke();
                        }
                
                        // Top telemetry tick marks
                        ctx.globalAlpha = 0.35;
                        ctx.lineWidth = 1.0 / baseScale;
                        var ticks = 12;
                        for (var tk = 1; tk < ticks; tk++) {
                          var tx = x0 + ((x1 - x0) / ticks) * tk;
                          ctx.beginPath();
                          ctx.moveTo(tx, y0);
                          ctx.lineTo(tx, y0 + (tk % 3 === 0 ? 7 : 4));
                          ctx.stroke();
                        }
                
                        // Bottom live progress rail
                        var railW = (x1 - x0) - 48;
                        ctx.globalAlpha = 0.22;
                        ctx.fillRect(x0 + 24, y1 - 8, railW, 2.0 / baseScale);
                        ctx.globalAlpha = 0.9;
                        ctx.fillRect(x0 + 24, y1 - 8, railW * p, 2.0 / baseScale);
                        ctx.restore();
                      }
                
                      // Draw the full 4-letter K A Y E wordmark
                      drawAnimatedWordmark(lay, p, sw, renderStyle, 1.0);
                
                      ctx.restore();
                    }
            }

            // Wake-on-key
            FocusScope {
                anchors.fill: parent
                focus: true
                Keys.onPressed: function(event) {
                    if (shellRoot.armed) Qt.quit()
                }
            }

            // Wake-on-mouse with 12px deadzone & hidden cursor
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.BlankCursor
                property real startX: -1
                property real startY: -1

                onPressed: {
                    if (shellRoot.armed) Qt.quit()
                }
                onPositionChanged: function(mouse) {
                    if (!shellRoot.armed) return
                    if (startX < 0) {
                        startX = mouse.x
                        startY = mouse.y
                        return
                    }
                    var dx = mouse.x - startX
                    var dy = mouse.y - startY
                    if (Math.sqrt(dx * dx + dy * dy) > 12) {
                        Qt.quit()
                    }
                }
            }
        }
    }
}

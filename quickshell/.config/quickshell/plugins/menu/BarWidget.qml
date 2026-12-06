import QtQuick
import QtQuick.Shapes
import qs.Commons
import qs.Ui

BarWidget {
  id: root
  moduleName: "desktop.menu"

  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    iconSize: Math.max(8, Math.round(Style.bar.iconSize * 0.76))
    iconComponent: Component {
      // Crisp kaye.svg K mark (glyph 20..108 normalized to 0..88) rendered via
      // QtQuick.Shapes PathSvg so it stays sharp at every scale and tracks
      // dark/light theme barForeground automatically.
      Item {
        id: kWrap
        width: Style.bar.iconSize
        height: Style.bar.iconSize

        Shape {
          anchors.fill: parent

          ShapePath {
            fillColor: button.active && button.useActiveColor ? button.activeColor : button.foreground
            strokeColor: "transparent"
            fillRule: ShapePath.OddEvenFill
            scale: Qt.size(kWrap.width / 88.0, kWrap.height / 88.0)

            PathSvg {
              path: "M0 0 H15 V88 H0 Z M68 0 H88 L44 44 L88 88 H68 L24 44 Z"
            }
          }
        }
      }
    }
    onPressed: function(btn) {
      if (!root.bar) return
      if (btn === Qt.RightButton) root.bar.run("hypr-launch-terminal")
      else if (!root.bar.shell || typeof root.bar.shell.toggle !== "function" || !root.bar.shell.toggle("desktop.menu", JSON.stringify({ menu: "root" })))
        root.bar.run("qs ipc call menu toggle root")
    }
  }
}

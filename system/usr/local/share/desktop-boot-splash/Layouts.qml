import QtQuick

// Configured keyboard layouts for the unlock prompt.
QtObject {
  property string layout
  property string variant
  property int index: 0

  readonly property var names: (layout || "us").split(",")
  readonly property var labels: {
    const variants = variant.split(",")
    return names.map((name, i) => {
      const shared = names.some((other, j) => j !== i && other === name)
      return (shared && variants[i] ? `${name} ${variants[i]}` : name).toUpperCase()
    })
  }
  readonly property int count: names.length
  readonly property string label: labels[index]

  function next() {
    index = (index + 1) % count
  }
}

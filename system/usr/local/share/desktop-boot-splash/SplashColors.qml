import QtQuick
import Quickshell
import Quickshell.Io

// Boot splash palette matching ShutdownCover.qml and arch-shutdown-splash
// (#eaeaea kaye logo on #000000, #7aa2f7 accent, #f7768e error), optionally
// overridden by key=#rrggbb lines in `path`.
Scope {
  id: root

  required property string path

  readonly property var colors: {
    const result = {
      background: "#000000",
      foreground: "#eaeaea",
      accent: "#7aa2f7",
      error: "#f7768e"
    }
    for (const line of file.text().split("\n")) {
      const match = /^(background|foreground|accent|error)=(#[0-9a-fA-F]{6})$/.exec(line.trim())
      if (match) result[match[1]] = match[2]
    }
    return result
  }

  FileView {
    id: file
    path: root.path
    blockLoading: true
    printErrors: false
  }
}

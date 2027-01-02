pragma Singleton

import QtQuick

// Every colour, size and duration of the windows. Close to black, and blue only for
// what matters most.
QtObject {
    readonly property QtObject color: QtObject {
        readonly property color canvas: "#090909"
        readonly property color panel: "#101012"
        readonly property color card: "#141416"
        readonly property color raised: "#191a1d"
        readonly property color elevated: "#202124"
        readonly property color hover: "#26272b"
        readonly property color pressed: "#1c1d20"
        readonly property color inset: "#0c0c0d"
        readonly property color input: "#1a1b1e"

        readonly property color borderQuiet: "#1e1f22"
        readonly property color border: "#2a2b2f"
        readonly property color borderStrong: "#3a3b40"
        readonly property color borderFocus: "#5c5d63"

        readonly property color text: "#f2f2f0"
        readonly property color secondary: "#9a9a9e"
        readonly property color muted: "#6b6b6f"
        readonly property color disabled: "#48484a"
        readonly property color accentText: "#ffffff"

        readonly property color accent: "#0a84ff"
        readonly property color accentHover: "#2b93ff"
        readonly property color accentPressed: "#0871dc"
        readonly property color selection: "#420a84ff"

        // For what goes on right now.
        readonly property color live: "#e9e9e7"
        readonly property color liveWash: "#1ae9e9e7"

        readonly property color online: "#30d158"
        readonly property color busy: "#ff9f0a"
        readonly property color offline: "#6b6b6f"
        readonly property color danger: "#ff453a"
        readonly property color dangerWash: "#1fff453a"
        readonly property color dangerBorder: "#38ff453a"

        // Above other things.
        readonly property color dim: "#59000000"
        readonly property color dimMore: "#8c000000"
        readonly property color floating: "#f0141416"
        readonly property color floatingQuiet: "#b8141416"
        readonly property color floatingBorder: "#14ffffff"
        readonly property color hint: "#f5202124"
        readonly property color scroller: "#55555a"
        readonly property color scrollerHover: "#6e6e73"
        readonly property color scrollerPressed: "#8a8a8e"
    }

    readonly property QtObject font: QtObject {
        readonly property string mono: Qt.platform.os === "osx" ? "Menlo" : "monospace"
        readonly property int tiny: 11
        readonly property int small: 12
        readonly property int body: 13
        readonly property int title: 14
        readonly property int heading: 16
        readonly property int code: 22
    }

    readonly property QtObject radius: QtObject {
        readonly property int small: 5
        readonly property int medium: 8
        readonly property int large: 12
        readonly property int huge: 16
    }

    readonly property QtObject size: QtObject {
        readonly property int control: 30
        readonly property int iconButton: 28
        readonly property int column: 176
        readonly property int formRow: 30
        readonly property int gutter: 12
        readonly property int dialog: 380
        readonly property int dialogPadding: 24
        readonly property int hint: 300 // Longer ones get another line.
    }

    readonly property QtObject time: QtObject {
        readonly property int fast: 120
        readonly property int medium: 200
        readonly property int beforeHint: 420
        readonly property int turn: 900
    }
}

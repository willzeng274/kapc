import QtQuick
import kapc.view

// For whoever sits at a device that another one uses.
SessionBar {
    id: bar

    required property Program program
    required property Device device
    required property int index

    readonly property var shortcuts: program.preferences.shortcuts
    readonly property bool isPaused: device.heldBack || device.pausedItself

    signal talkAsked

    place: FloatingWindow.Top
    row: index
    floating: true
    dotColor: device.watchesUs && !isPaused ? Theme.color.online : Theme.color.busy
    dotName: device.watchesUs && !isPaused ? qsTr("Sharing") : qsTr("Connected")
    text: device.pausedItself ? qsTr("%1 paused").arg(device.name) : device.name

    BarDivider {}
    IconButton {
        iconName: "chat"
        hint: qsTr("Messages and files")
        shortcut: bar.shortcuts[Preferences.Talk]
        onTriggered: bar.talkAsked()
    }
    IconButton {
        iconName: bar.device.heldBack ? "play" : "pause"
        hint: bar.device.heldBack ? qsTr("Resume sharing") : qsTr("Pause sharing")
        shortcut: bar.shortcuts[Preferences.Pause]
        onTriggered: bar.device.heldBack = !bar.device.heldBack
    }
    IconButton {
        visible: bar.device.controlsUs
        iconName: "keyboard"
        hint: qsTr("Take back keyboard and pointer")
        shortcut: bar.shortcuts[Preferences.Control]
        selected: true
        onTriggered: bar.device.takeBack()
    }
    IconButton {
        visible: bar.device.watchesUs
        iconName: "stop"
        hint: qsTr("Stop sharing")
        shortcut: bar.shortcuts[Preferences.Show]
        onTriggered: bar.device.stopShowing()
    }
    ActionButton {
        small: true
        kind: ActionButton.Danger
        text: qsTr("End")
        hint: qsTr("End this session")
        shortcut: bar.shortcuts[Preferences.End]
        onTriggered: bar.device.end()
    }
}

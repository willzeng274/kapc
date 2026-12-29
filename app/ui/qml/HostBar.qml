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
    dotColor: device.watchesUs && !isPaused && !device.yields ? Theme.color.online : Theme.color.busy
    dotName: device.yields ? qsTr("Waiting") : device.watchesUs && !isPaused ? qsTr("Sharing") : qsTr("Connected")
    text: device.yields ? qsTr("%1 waits for you").arg(device.name)
        : device.workingApp ? qsTr("%1 in %2").arg(device.name).arg(device.workingApp)
        : device.keepsInput ? qsTr("%1 can only watch").arg(device.name)
        : device.pausedItself ? qsTr("%1 paused").arg(device.name) : device.name

    BarDivider {}
    ActionButton {
        visible: bar.device.yields
        small: true
        kind: ActionButton.Primary
        text: qsTr("Give back")
        hint: qsTr("It goes on where it was")
        onTriggered: bar.device.yield(false)
    }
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
        visible: bar.device.mayUseMouse || bar.device.mayUseKeys
        iconName: "keyboard"
        hint: bar.device.keepsInput ? qsTr("Let %1 use the mouse and keyboard").arg(bar.device.name)
                                    : qsTr("Take back the mouse and keyboard")
        selected: !bar.device.keepsInput
        onTriggered: bar.device.keepsInput = !bar.device.keepsInput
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

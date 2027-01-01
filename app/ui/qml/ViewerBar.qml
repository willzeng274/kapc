import QtQuick
import kapc.view

// For whoever uses another device.
SessionBar {
    id: bar

    required property Program program
    required property bool isFullScreen
    required property bool showsTalk
    required property bool showsStream
    // macOS keeps the keyboard for a password field, whichever program that is in.
    required property bool isKeyboardKept

    readonly property Device device: program.used
    readonly property var shortcuts: program.preferences.shortcuts
    readonly property bool isShown: device?.state === Device.Shown || device?.state === Device.Starting
    readonly property bool isStopped: device?.state === Device.Stopped
    // It plays nothing here, has no clipboard for us, and nobody answers there.
    readonly property bool isPhone: device?.kind === Device.Phone

    place: FloatingWindow.Bottom
    floating: device !== null && device.state !== Device.Asking
    // Where the mouse and the keyboard of this computer work now.
    readonly property string whoHasInput: !isShown ? device?.name ?? ""
        : !device.isDriven ? qsTr("Using this computer")
        : !device.hasKeys ? qsTr("Controlling %1, only the mouse").arg(device.name)
        : !device.hasMouse ? qsTr("Controlling %1, only the keyboard").arg(device.name)
        : qsTr("Controlling %1").arg(device.name)
    readonly property string trouble: isShown ? device.trouble : ""

    dotColor: isShown && !trouble ? Theme.color.online : Theme.color.busy
    dotName: isShown ? qsTr("Connected") : qsTr("Not shown now")
    text: isKeyboardKept && device?.controls ? qsTr("Keyboard paused (secure input)")
        : device && !device.mayControl ? qsTr("%1 does not allow control yet").arg(device.name)
        : device?.whoWaits ? qsTr("%1, %2 waits for you").arg(device.name).arg(device.whoWorks)
        : device?.whoWorks ? qsTr("%1, %2").arg(device.name).arg(device.whoWorks)
        : whoHasInput + (trouble ? " · " + trouble : "")
    textColor: isKeyboardKept || trouble || (device && !device.mayControl) ? Theme.color.busy : Theme.color.secondary

    BarDivider {}
    IconButton {
        visible: bar.isPhone
        iconName: "home"
        hint: qsTr("Home screen")
        shortcut: "⌘H"
        whyNot: bar.isShown ? "" : qsTr("Not shown now")
        onTriggered: bar.device.goHome()
    }
    IconButton {
        visible: bar.isPhone
        iconName: "apps"
        hint: qsTr("Open apps")
        shortcut: "⌘⇥"
        whyNot: bar.isShown ? "" : qsTr("Not shown now")
        onTriggered: bar.device.showApps()
    }
    BarDivider {
        visible: bar.isPhone
    }
    ActionButton {
        visible: (bar.device?.whoWorks ?? "") !== ""
        small: true
        kind: bar.device?.whoWaits ? ActionButton.Primary : ActionButton.Quiet
        text: bar.device?.whoWaits ? qsTr("Give back") : qsTr("Take over")
        hint: bar.device?.whoWaits ? qsTr("It goes on where it was") : qsTr("It stops until you give it back")
        onTriggered: bar.device.takeOver(!bar.device.whoWaits)
    }
    IconButton {
        iconName: bar.device?.paused ? "play" : "pause"
        hint: bar.device?.paused ? qsTr("Resume") : qsTr("Pause")
        shortcut: bar.shortcuts[Preferences.Pause]
        onTriggered: bar.device.paused = !bar.device.paused
    }
    IconButton {
        visible: !bar.isPhone || bar.isStopped // Pause is enough there.
        iconName: bar.isStopped ? "play" : "stop"
        hint: bar.isStopped ? qsTr("Start sharing") : qsTr("Stop sharing")
        shortcut: bar.shortcuts[Preferences.Show]
        onTriggered: bar.isStopped ? bar.device.start() : bar.device.stop()
    }
    BarDivider {}
    IconButton {
        visible: (bar.device?.screens.length ?? 0) > 1
        iconName: "display"
        hint: bar.device ? qsTr("Next display, showing %1 (%2 of %3)").arg(bar.device.screens[bar.device.screen] ?? "")
                           .arg(bar.device.screen + 1).arg(bar.device.screens.length) : ""
        onTriggered: bar.device.nextScreen()
    }
    IconButton {
        iconName: "keyboard"
        hint: bar.device?.isDriven ? qsTr("Use this computer") : qsTr("Control %1").arg(bar.device?.name ?? "")
        shortcut: bar.shortcuts[Preferences.Control]
        selected: bar.device?.isDriven ?? false
        onTriggered: bar.device.drive(!bar.device.isDriven)
    }
    IconButton {
        visible: !bar.isPhone && (bar.device?.canHoldMouse ?? false)
        iconName: "mouse"
        hint: qsTr("Hold the mouse, for games")
        shortcut: bar.device?.holdsMouse ? bar.shortcuts[Preferences.Control] : ""
        selected: bar.device?.holdsMouse ?? false
        onTriggered: bar.device.holdsMouse = !bar.device.holdsMouse
    }
    IconButton {
        visible: !bar.isPhone
        iconName: "copy"
        hint: bar.device?.clipboard ? qsTr("Pause clipboard sync") : qsTr("Resume clipboard sync")
        shortcut: bar.shortcuts[Preferences.Clipboard]
        selected: bar.device?.clipboard ?? false
        onTriggered: bar.device.clipboard = !bar.device.clipboard
    }
    IconButton {
        visible: !bar.isPhone
        iconName: "sound"
        hint: bar.device?.listens ? qsTr("Mute the other device") : qsTr("Hear the other device")
        selected: bar.device?.listens ?? false
        onTriggered: bar.device.listens = !bar.device.listens
    }
    IconButton {
        visible: !bar.isPhone
        iconName: "microphone"
        hint: bar.device?.speaks ? qsTr("Turn your microphone off there") : qsTr("Use your microphone there")
        selected: bar.device?.speaks ?? false
        onTriggered: bar.device.speaks = !bar.device.speaks
    }
    BarDivider {}
    IconButton {
        visible: !bar.isPhone
        iconName: "phone"
        hint: bar.device?.inCall ? qsTr("In a call with %1").arg(bar.device?.name ?? "") : qsTr("Call")
        selected: bar.device?.inCall ?? false
        whyNot: bar.device?.isRung ? qsTr("Calling…") : ""
        onTriggered: {
            if (!bar.device.inCall)
                bar.program.call.ring(bar.device);
        }
    }
    IconButton {
        visible: !bar.isPhone
        iconName: "chat"
        hint: qsTr("Messages and files")
        shortcut: bar.shortcuts[Preferences.Talk]
        selected: bar.showsTalk
        onTriggered: bar.program.talkAsked()
    }
    IconButton {
        iconName: "gauge"
        hint: qsTr("Stream settings")
        shortcut: bar.shortcuts[Preferences.Stream]
        selected: bar.showsStream
        onTriggered: bar.program.streamAsked()
    }
    IconButton {
        iconName: bar.isFullScreen ? "collapse" : "expand"
        hint: bar.isFullScreen ? qsTr("Exit full screen") : qsTr("Full screen")
        shortcut: bar.shortcuts[Preferences.FullScreen]
        onTriggered: bar.program.fullScreenAsked()
    }
    BarDivider {}
    ActionButton {
        small: true
        kind: ActionButton.Danger
        text: qsTr("End")
        hint: qsTr("End this session")
        shortcut: bar.shortcuts[Preferences.End]
        onTriggered: bar.device.end()
    }
}

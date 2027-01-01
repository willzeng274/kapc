import QtQuick
import kapc.ui
import kapc.view

// The screen of the device that we use.
Item {
    id: page

    required property Program program
    property bool showsTalk: false
    property bool showsStream: false

    readonly property Device device: program.used
    readonly property int state_: device ? device.state : Device.Unused
    readonly property size pictureSize: screen.pictureSize
    // Nothing of ours lies on it.
    readonly property bool isShown: state_ === Device.Shown && screen.hasPicture
    readonly property real covered: talk.covers

    RemoteScreen {
        id: screen

        // As large as it fits.
        readonly property real factor: hasPicture
            ? Math.min(page.width / pictureSize.width, page.height / pictureSize.height) : 0

        anchors.centerIn: parent
        width: Math.round(pictureSize.width * factor)
        height: Math.round(pictureSize.height * factor)
        program: page.program

        PointerImage {
            id: pointer
            visible: screen.showsPointer
            device: page.device
            x: screen.pointerAt.x * screen.width - tip.x
            y: screen.pointerAt.y * screen.height - tip.y
        }
        Rectangle {
            visible: pointer.visible && name.text !== ""
            x: pointer.x + pointer.width
            y: pointer.y + pointer.height / 2
            width: name.implicitWidth + 12
            height: 20
            radius: Theme.radius.small
            color: Theme.color.floating
            border.color: Theme.color.borderQuiet
            Words {
                id: name
                anchors.centerIn: parent
                text: screen.pointerOf
                font.pixelSize: Theme.font.tiny
            }
        }
    }

    // Until there is something to see.
    Rectangle {
        readonly property string text: {
            switch (page.state_) {
            case Device.Connecting:
                return screen.hasPicture ? qsTr("Reconnecting…") : qsTr("Connecting…");
            case Device.Asking:
                return qsTr("Waiting for the other side…");
            case Device.Starting:
            case Device.Shown:
                if (page.device.whyDark)
                    return page.device.whyDark;
                return screen.hasPicture ? "" : page.device.trouble || qsTr("Starting screen…");
            }
            return "";
        }

        anchors.fill: parent
        visible: text !== ""
        color: screen.hasPicture ? Theme.color.dimMore : Theme.color.canvas

        Column {
            anchors.centerIn: parent
            spacing: 12
            Dot {
                anchors.horizontalCenter: parent.horizontalCenter
                implicitWidth: 7
                implicitHeight: 7
                name: qsTr("Connecting")
                color: Theme.color.busy
            }
            Words {
                anchors.horizontalCenter: parent.horizontalCenter
                text: page.device?.name ?? ""
                font.pixelSize: Theme.font.title
                font.weight: Font.Medium
            }
            Words {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, page.width - page.covered - 2 * Theme.size.dialogPadding)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: parent.parent.text
                color: Theme.color.muted
                font.pixelSize: Theme.font.small
            }
            ActionButton { // There is no bar yet.
                anchors.horizontalCenter: parent.horizontalCenter
                visible: page.state_ === Device.Asking
                text: qsTr("Cancel")
                hint: qsTr("Stop asking")
                shortcut: page.program.preferences.shortcuts[Preferences.End]
                onTriggered: page.device.end()
            }
        }
    }

    // While it does not go on.
    Rectangle {
        readonly property bool isPaused: page.state_ === Device.Paused
        readonly property bool isHeldBack: page.state_ === Device.HeldBack
        readonly property bool isStopped: page.state_ === Device.Stopped

        id: still
        anchors.fill: parent
        visible: isPaused || isHeldBack || isStopped
        color: Theme.color.dimMore

        Rectangle {
            // In the middle of what the conversation leaves free.
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: -talk.covers / 2
            width: card.implicitWidth + 56
            height: card.implicitHeight + 36
            radius: Theme.radius.huge
            color: Theme.color.floating
            border.color: Theme.color.floatingBorder

            Column {
                id: card
                anchors.centerIn: parent
                spacing: 10
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: still.isStopped ? "stop" : "pause"
                    color: Theme.color.secondary
                }
                Words {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: still.isStopped ? qsTr("Stopped")
                        : still.isPaused ? qsTr("Paused")
                        : qsTr("%1 paused sharing").arg(page.device?.name ?? "")
                    font.pixelSize: Theme.font.title
                    font.weight: Font.Medium
                }
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !still.isHeldBack
                    text: still.isPaused ? qsTr("Resume") : qsTr("Start sharing")
                    hint: text
                    shortcut: page.program.preferences.shortcuts[still.isPaused ? Preferences.Pause
                                                                                : Preferences.Show]
                    onTriggered: {
                        if (still.isPaused)
                            page.device.paused = false;
                        else
                            page.device.start();
                    }
                }
            }
        }
    }

    Loader {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 10
        height: Math.min(item?.implicitHeight ?? 0, parent.height - 2 * anchors.margins)
        active: page.showsStream && page.device !== null
        sourceComponent: StreamPanel {
            device: page.device
        }
    }

    Conversation {
        id: talk
        open: page.showsTalk
        device: page.device
        onCloseAsked: page.showsTalk = false
    }
}

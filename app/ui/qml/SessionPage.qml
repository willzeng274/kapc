import QtQuick
import QtQuick.Layouts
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

    // While there is nothing to see, or it does not go on.
    Rectangle {
        id: stage

        readonly property bool isPaused: page.state_ === Device.Paused
        readonly property bool isHeldBack: page.state_ === Device.HeldBack
        readonly property bool isStopped: page.state_ === Device.Stopped
        readonly property bool isStill: isPaused || isHeldBack || isStopped
        readonly property bool isDark: (page.device?.whyDark ?? "") !== ""
        readonly property string text: {
            switch (page.state_) {
            case Device.Connecting:
                return screen.hasPicture ? qsTr("Reconnecting…") : qsTr("Connecting…");
            case Device.Asking:
                return qsTr("Waiting for the other side…");
            case Device.Starting:
            case Device.Shown:
                if (isDark)
                    return page.device.whyDark;
                return screen.hasPicture ? "" : page.device.trouble || qsTr("Starting screen…");
            case Device.Paused:
                return qsTr("Paused");
            case Device.HeldBack:
                return qsTr("%1 paused sharing").arg(page.device?.name ?? "");
            case Device.Stopped:
                return qsTr("Stopped");
            }
            return "";
        }

        anchors.fill: parent
        visible: text !== ""
        color: screen.hasPicture ? Theme.color.dimMore : Theme.color.canvas

        StageCard {
            // In the middle of what the conversation leaves free.
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: -talk.covers / 2
            width: Math.min(implicitWidth, page.width - page.covered - 2 * Theme.size.gutter)
            iconName: page.device?.iconName ?? "laptop"
            title: page.device?.name ?? ""
            text: stage.text
            isBusy: !stage.isStill && !stage.isDark

            ActionButton {
                Layout.fillWidth: true
                visible: stage.isPaused || stage.isStopped
                kind: ActionButton.Primary
                text: stage.isPaused ? qsTr("Resume") : qsTr("Start sharing")
                hint: text
                shortcut: page.program.preferences.shortcuts[stage.isPaused ? Preferences.Pause
                                                                            : Preferences.Show]
                onTriggered: {
                    if (stage.isPaused)
                        page.device.paused = false;
                    else
                        page.device.start();
                }
            }
            ActionButton { // The bar may not be there yet, and can be overlooked.
                Layout.fillWidth: true
                text: stage.isStill ? qsTr("End") : qsTr("Cancel")
                hint: stage.isStill ? qsTr("End this session") : qsTr("Stop asking")
                shortcut: page.program.preferences.shortcuts[Preferences.End]
                onTriggered: page.device.end()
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

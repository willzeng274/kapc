import QtQuick
import QtQuick.Layouts
import kapc.view

// A paired device, and what can be done with it.
Item {
    id: row

    required property Device device
    required property bool last
    required property Call call
    property string whyNotUse

    signal talkAsked
    signal useAsked
    signal settingsAsked

    readonly property bool isUsed: device.state !== Device.Unused
    // After someone asked for it. It also tries by itself, which is nothing to look at.
    readonly property bool isChecking: patience.running && !device.online

    Timer {
        id: patience
        interval: 4000
    }

    implicitHeight: 54

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.color.borderQuiet
        visible: !row.last
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Open messages for %1").arg(row.device.name)
        Accessible.onPressAction: row.talkAsked()
        onClicked: row.talkAsked()
    }

    TextMetrics {
        id: widest
        font.pixelSize: Theme.font.small
        font.weight: Font.Medium
        text: qsTr("Control screen")
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 10
        spacing: 10

        Dot {
            implicitWidth: 7
            implicitHeight: 7
            name: row.device.online ? qsTr("Online") : row.isChecking ? qsTr("Checking") : qsTr("Offline")
            color: row.device.online ? Theme.color.online : row.isChecking ? Theme.color.busy : Theme.color.offline
        }
        Rectangle {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            radius: Theme.radius.small
            color: Theme.color.inset
            Icon {
                anchors.centerIn: parent
                width: 14
                height: 14
                name: "laptop"
                color: Theme.color.muted
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Words {
                Layout.fillWidth: true
                text: row.device.name
                color: row.device.online ? Theme.color.text : Theme.color.secondary
                font.weight: Font.Medium
            }
            Words {
                text: row.isChecking ? qsTr("Checking…") : row.device.connection
                color: Theme.color.muted
                font.pixelSize: Theme.font.tiny
            }
        }

        ActionButton {
            visible: row.device.online || row.isUsed
            small: true
            text: qsTr("Message")
            hint: qsTr("Messages and files")
            onTriggered: row.talkAsked()
        }
        ActionButton {
            visible: row.device.online || row.isUsed
            small: true
            text: qsTr("Call")
            hint: row.call.isIn ? qsTr("Ask %1 into your call").arg(row.device.name) : qsTr("Talk with %1").arg(row.device.name)
            whyNot: row.device.inCall ? qsTr("Already in the call") : row.device.isRung ? qsTr("Calling…") : ""
            onTriggered: row.call.ring(row.device)
        }
        ActionButton {
            visible: row.device.online || row.isUsed
            // As wide as it ever gets, so that nothing moves.
            Layout.preferredWidth: Math.ceil(widest.advanceWidth) + 22
            small: true
            kind: row.isUsed ? ActionButton.Live : ActionButton.Quiet
            text: !row.isUsed ? qsTr("Control screen")
                : row.device.state === Device.Asking ? qsTr("Requesting…") : qsTr("Controlling")
            hint: row.isUsed ? qsTr("Return to this session") : qsTr("View and control this device")
            whyNot: row.isUsed ? "" : row.whyNotUse
            onTriggered: row.useAsked()
        }
        IconButton {
            visible: !row.device.online && !row.isUsed && !row.isChecking
            iconName: "refresh"
            hint: qsTr("Look for this device now")
            onTriggered: {
                patience.restart();
                row.device.refresh();
            }
        }
        IconButton {
            iconName: "more"
            hint: qsTr("Device settings")
            onTriggered: row.settingsAsked()
        }
    }
}

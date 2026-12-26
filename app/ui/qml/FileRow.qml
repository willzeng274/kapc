import QtQuick
import QtQuick.Layouts
import kapc.view

Rectangle {
    id: row

    required property int file
    required property string name
    required property bool sending
    required property int status
    required property real part

    signal saveAsked
    signal stopAsked

    readonly property bool isOffered: status === Device.File.Offered && !sending

    function statusText() {
        switch (status) {
        case Device.File.Offered:
            return sending ? qsTr("Waiting") : qsTr("Incoming file");
        case Device.File.Moving:
            return Math.floor(part * 100) + "%";
        case Device.File.Waiting:
            return qsTr("%1%, goes on when the device is back").arg(Math.floor(part * 100));
        case Device.File.Done:
            return sending ? qsTr("Sent") : qsTr("Received");
        case Device.File.Declined:
            return qsTr("Declined");
        case Device.File.Cancelled:
            return qsTr("Cancelled");
        }
        return qsTr("Failed");
    }

    implicitHeight: 48
    radius: Theme.radius.medium
    color: Theme.color.inset
    border.color: Theme.color.borderQuiet

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 7
        spacing: 8

        Icon {
            Layout.preferredWidth: 13
            Layout.preferredHeight: 13
            name: row.sending ? "upload" : "download"
            color: Theme.color.muted
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Words {
                Layout.fillWidth: true
                text: row.name
                font.pixelSize: Theme.font.small
                font.weight: Font.Medium
                elide: Text.ElideMiddle
            }
            Words {
                text: row.statusText()
                color: row.status === Device.File.Failed ? Theme.color.busy : Theme.color.muted
                font.pixelSize: Theme.font.tiny
            }
        }
        ActionButton {
            visible: row.isOffered
            small: true
            text: qsTr("Decline")
            onTriggered: row.stopAsked()
        }
        ActionButton {
            visible: row.isOffered
            small: true
            kind: ActionButton.Primary
            text: qsTr("Save")
            hint: qsTr("Choose where to save this file")
            onTriggered: row.saveAsked()
        }
        IconButton {
            visible: row.status === Device.File.Moving || row.status === Device.File.Waiting
                     || (row.status === Device.File.Offered && row.sending)
            iconName: "close"
            hint: qsTr("Cancel this transfer")
            onTriggered: row.stopAsked()
        }
    }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import QtCore
import kapc.view

// Messages and files, to and from one device.
SidePanel {
    id: conversation

    required property Device device // Nothing while it is closed.

    title: device?.name ?? ""

    actions: IconButton {
        iconName: "trash"
        hint: qsTr("Clear this conversation")
        onTriggered: conversation.device.clearTalk()
    }

    function chooseFile() {
        openDialog.open();
    }

    ListView {
        id: messages

        property bool atNewest: true

        Layout.fillWidth: true
        Layout.fillHeight: true
        model: conversation.device?.talk ?? null
        spacing: 6
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: Scroller {}

        onMovementEnded: atNewest = atYEnd
        onContentHeightChanged: {
            if (atNewest)
                positionViewAtEnd();
        }

        delegate: Column {
            id: message

            required property string text
            required property bool byUs
            required property bool arrived

            readonly property int padding: 8

            width: ListView.view.width
            spacing: 2

            Rectangle {
                anchors.right: message.byUs ? parent.right : undefined
                width: Math.min(parent.width * 0.84, words.implicitWidth + 2 * message.padding)
                height: words.height + 2 * message.padding
                radius: Theme.radius.large
                color: message.byUs ? Theme.color.elevated : Theme.color.card

                TextEdit {
                    id: words
                    x: message.padding
                    y: message.padding
                    width: parent.width - 2 * message.padding
                    text: message.text
                    color: Theme.color.text
                    selectionColor: Theme.color.selection
                    font.pixelSize: Theme.font.body
                    wrapMode: Text.Wrap
                    readOnly: true
                    selectByMouse: true
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
            }
            Words {
                anchors.right: parent.right
                visible: !message.arrived
                text: conversation.device?.online ? qsTr("Sending…")
                                                  : qsTr("Will be sent when the device is back")
                color: Theme.color.muted
                font.pixelSize: Theme.font.tiny
            }
        }
    }

    ListView {
        id: files

        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, 160)
        visible: count > 0
        model: conversation.device?.files ?? null
        spacing: 5
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: Scroller {}

        delegate: FileRow {
            width: ListView.view.width
            onSaveAsked: {
                saveDialog.file = file;
                saveDialog.selectedFile = StandardPaths.writableLocation(StandardPaths.DownloadLocation)
                                          + "/" + encodeURIComponent(name);
                saveDialog.open();
            }
            onStopAsked: conversation.device.stopFile(file, sending)
        }
    }

    Composer {
        whyNotFile: conversation.device?.online ? "" : qsTr("The device is offline")
        onFileAsked: conversation.chooseFile()
        onSaid: text => {
            messages.atNewest = true;
            conversation.device.say(text);
        }
    }

    FileDialog {
        id: openDialog
        title: qsTr("Send a file")
        onAccepted: conversation.device.send(selectedFile)
    }
    FileDialog {
        id: saveDialog

        property int file

        title: qsTr("Save the file")
        fileMode: FileDialog.SaveFile
        onAccepted: conversation.device.save(file, selectedFile)
    }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.view

// Devices that are not paired yet.
SidePanel {
    id: add

    required property Program program

    readonly property string whyNot: program.inSession ? qsTr("End the current session first")
                                 : program.pairing ? qsTr("Another pairing is in progress") : ""

    title: qsTr("Add a device")

    readonly property bool searching: open && visible && Window.window.visible
    onSearchingChanged: program.look(searching)

    RowLayout {
        Layout.fillWidth: true
        SectionTitle {
            Layout.fillWidth: true
            text: qsTr("Nearby")
        }
        IconButton {
            iconName: "refresh"
            hint: qsTr("Look again")
            onTriggered: add.program.look()
        }
    }

    ListView {
        id: list

        Layout.fillWidth: true
        Layout.fillHeight: true
        model: add.program.nearby
        spacing: 5
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: Scroller {}

        Words {
            anchors.centerIn: parent
            visible: list.count === 0
            text: qsTr("Looking for devices…")
            color: Theme.color.muted
            font.pixelSize: Theme.font.small
        }

        delegate: Rectangle {
            id: found

            required property int index
            required property string name
            required property bool inTailnet

            width: ListView.view.width
            height: 48
            radius: Theme.radius.medium
            color: Theme.color.inset
            border.color: Theme.color.borderQuiet

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 8

                Icon {
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    name: found.inTailnet ? "route" : "laptop"
                    color: Theme.color.muted
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Words {
                        Layout.fillWidth: true
                        text: found.name
                        font.weight: Font.Medium
                    }
                    Words {
                        text: found.inTailnet ? qsTr("Tailscale") : qsTr("LAN")
                        color: Theme.color.muted
                        font.pixelSize: Theme.font.tiny
                    }
                }
                ActionButton {
                    small: true
                    text: qsTr("Pair")
                    hint: qsTr("Pair with %1").arg(found.name)
                    whyNot: add.whyNot
                    onTriggered: add.program.pairNearby(found.index)
                }
            }
        }
    }

    SectionTitle {
        text: qsTr("From anywhere")
    }
    ActionButton {
        Layout.fillWidth: true
        text: qsTr("Invite someone")
        hint: qsTr("Copies a text to send. They open kapc, press Add a device, and paste it")
        whyNot: add.whyNot
        onTriggered: add.program.invite()
    }

    SectionTitle {
        text: qsTr("Add manually")
    }
    Segments {
        id: route
        name: qsTr("Add manually")
        choices: [
            { text: qsTr("LAN"), value: Device.Local },
            { text: qsTr("Tailscale"), value: Device.Tailscale }
        ]
        chosen: Device.Local
        onAsked: value => {
            chosen = value;
            address.clear();
        }
    }
    TailnetChoice {
        Layout.fillWidth: true
        visible: route.chosen === Device.Tailscale
        program: add.program
        addresses: [address.text]
        onPicked: picked => address.text = picked
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Field {
            id: address
            Layout.fillWidth: true
            name: qsTr("Address or invitation")
            placeholderText: name
            onAccepted: pair.triggered()
        }
        ActionButton {
            id: pair
            text: qsTr("Pair")
            hint: qsTr("Pair with the device at this address, or the one that invited you")
            whyNot: address.text.trim() ? add.whyNot : qsTr("Enter an address or an invitation first")
            onTriggered: {
                add.program.pair(address.text);
                address.clear();
            }
        }
    }
}

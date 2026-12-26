import QtQuick
import QtQuick.Layouts
import kapc.view

ColumnLayout {
    id: settings

    required property Device device

    signal forgotten

    spacing: 14

    Card {
        Field {
            Layout.fillWidth: true
            name: qsTr("Device name")
            text: settings.device.name
            onEditingFinished: settings.device.name = text
        }
        Words {
            Layout.fillWidth: true
            text: qsTr("Key  %1").arg(settings.device.id.toUpperCase().replace(/(.{8})/g, "$1 "))
            color: Theme.color.muted
            font.family: Theme.font.mono
            font.pixelSize: Theme.font.tiny
            wrapMode: Text.Wrap
        }
    }

    SectionTitle {
        text: qsTr("Addresses")
    }
    Card {
        Words {
            Layout.fillWidth: true
            text: settings.device.addresses.length > 0
                  ? qsTr("All of these are tried at once, and the first that answers is used.")
                  : qsTr("Found by itself on the local network. To reach it from elsewhere, add an address, such as its Tailscale name.")
            color: Theme.color.muted
            font.pixelSize: Theme.font.small
            wrapMode: Text.Wrap
        }
        Repeater {
            model: settings.device.addresses
            RowLayout {
                id: address

                required property string modelData
                readonly property bool isUsed: settings.device.online && settings.device.address === modelData

                Layout.fillWidth: true
                spacing: 8
                Dot {
                    name: address.isUsed ? qsTr("Used now") : qsTr("Not used now")
                    color: address.isUsed ? Theme.color.online : Theme.color.offline
                }
                Words {
                    Layout.fillWidth: true
                    text: address.modelData
                    color: Theme.color.secondary
                    font.family: Theme.font.mono
                    font.pixelSize: Theme.font.tiny
                    elide: Text.ElideMiddle
                }
                Words {
                    visible: address.isUsed
                    text: settings.device.latency + " ms"
                    color: Theme.color.muted
                    font.family: Theme.font.mono
                    font.pixelSize: Theme.font.tiny
                }
                IconButton {
                    iconName: "close"
                    hint: qsTr("Remove this address")
                    onTriggered: settings.device.removeAddress(address.modelData)
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Field {
                id: newAddress
                Layout.fillWidth: true
                name: qsTr("Another name or address")
                placeholderText: name
                onAccepted: addAddress.triggered()
            }
            ActionButton {
                id: addAddress
                text: qsTr("Add")
                whyNot: newAddress.text.trim() ? "" : qsTr("Enter an address first")
                onTriggered: {
                    settings.device.addAddress(newAddress.text);
                    newAddress.clear();
                }
            }
        }
    }

    SectionTitle {
        text: qsTr("Video")
    }
    Card {
        QualityRows {
            Layout.fillWidth: true
            source: settings.device
            canInherit: true
        }
    }

    Card {
        FormRow {
            text: qsTr("Allow sessions without asking")
            Toggle {
                name: qsTr("Allow sessions without asking")
                hint: qsTr("Sessions from this device start without a prompt")
                on: settings.device.withoutAsking
                onAsked: on => settings.device.withoutAsking = on
            }
        }
        FormRow {
            text: qsTr("Keep awake")
            Toggle {
                name: qsTr("Keep awake")
                hint: settings.device.online ? qsTr("Stops that device from sleeping, so it can always be reached")
                                             : qsTr("The device is offline")
                on: settings.device.staysAwake
                enabled: settings.device.online
                onAsked: on => settings.device.staysAwake = on
            }
        }
    }

    ActionButton {
        property bool isSure: false

        kind: ActionButton.Danger
        text: isSure ? qsTr("Confirm removal") : qsTr("Remove device")
        hint: qsTr("Both devices forget each other")
        onActiveFocusChanged: isSure = isSure && activeFocus
        onTriggered: {
            if (isSure) {
                settings.device.forget();
                settings.forgotten();
            }
            isSure = !isSure;
        }
    }
}

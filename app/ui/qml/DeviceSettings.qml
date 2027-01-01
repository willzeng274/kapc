import QtQuick
import QtQuick.Layouts
import kapc.view

ColumnLayout {
    id: settings

    required property Program program
    required property Device device

    signal forgotten

    spacing: 14

    SectionTitle {
        text: qsTr("Identity")
    }
    Card {
        Field {
            Layout.fillWidth: true
            name: qsTr("Device name")
            text: settings.device.name
            onEditingFinished: settings.device.name = text
        }
    }

    SectionTitle {
        text: qsTr("Route")
    }
    Card {
        RowLayout {
            Layout.fillWidth: true
            Segments {
                Layout.fillWidth: true
                name: qsTr("Route")
                choices: [
                    { text: qsTr("Automatic"), value: Device.Automatic },
                    { text: qsTr("LAN"), value: Device.Local },
                    { text: qsTr("Tailscale"), value: Device.Tailscale }
                ]
                chosen: settings.device.route
                onAsked: value => settings.device.route = value
            }
            IconButton {
                iconName: "refresh"
                hint: qsTr("Connect again now")
                onTriggered: settings.device.refresh()
            }
        }
        TailnetChoice {
            Layout.fillWidth: true
            visible: settings.device.route === Device.Tailscale
            program: settings.program
            addresses: settings.device.tailnetAddresses
            onPicked: address => settings.device.addAddress(address)
        }
        RowLayout {
            Layout.fillWidth: true
            Field {
                id: address
                readonly property string known: settings.device.route === Device.Tailscale
                    ? settings.device.tailnetAddresses[0] ?? "" : settings.device.localAddress

                Layout.fillWidth: true
                name: qsTr("Name or IP address")
                placeholderText: settings.device.route === Device.Tailscale ? name : qsTr("Found automatically")
                text: known
                onKnownChanged: text = known
                onAccepted: apply.triggered()
            }
            ActionButton {
                id: apply
                text: qsTr("Apply")
                hint: qsTr("Reach the device at this address")
                whyNot: address.text.trim() ? "" : qsTr("Enter an address first")
                onTriggered: settings.device.addAddress(address.text)
            }
        }
    }

    SectionTitle {
        visible: !settings.device.onlyUses
        text: qsTr("Video")
    }
    Card {
        visible: !settings.device.onlyUses
        QualityRows {
            Layout.fillWidth: true
            source: settings.device
            canInherit: true
        }
    }

    SectionTitle {
        text: qsTr("What it may do here")
    }
    Card {
        FormRow {
            text: qsTr("See the screen")
            Toggle {
                name: qsTr("See the screen")
                hint: qsTr("Also hear what plays here")
                on: settings.device.maySeeScreen
                onAsked: on => settings.device.maySeeScreen = on
            }
        }
        FormRow {
            text: qsTr("Use the mouse")
            Toggle {
                name: qsTr("Use the mouse")
                on: settings.device.mayUseMouse
                onAsked: on => settings.device.mayUseMouse = on
            }
        }
        FormRow {
            text: qsTr("Use the keyboard")
            Toggle {
                name: qsTr("Use the keyboard")
                on: settings.device.mayUseKeys
                onAsked: on => settings.device.mayUseKeys = on
            }
        }
        FormRow {
            text: qsTr("Share the clipboard")
            Toggle {
                name: qsTr("Share the clipboard")
                on: settings.device.mayUseClipboard
                onAsked: on => settings.device.mayUseClipboard = on
            }
        }
        FormRow {
            text: qsTr("Run commands")
            Toggle {
                name: qsTr("Run commands")
                on: settings.device.mayRunCommands
                onAsked: on => settings.device.mayRunCommands = on
            }
        }
        Repeater {
            model: settings.device.ports
            FormRow {
                id: port

                required property int modelData

                text: settings.device.openPorts.includes(modelData) ? qsTr("Port %1 leads there, open now").arg(modelData) : qsTr("Port %1 may lead there").arg(modelData)
                ActionButton {
                    small: true
                    text: qsTr("Remove")
                    hint: qsTr("Close port %1 and ask again next time").arg(port.modelData)
                    onTriggered: settings.device.removePort(port.modelData)
                }
            }
        }
        FormRow {
            text: qsTr("Share this computer with others")
            Toggle {
                name: qsTr("Share this computer with others")
                on: settings.device.mayShare
                onAsked: on => settings.device.mayShare = on
            }
        }
        FormRow {
            text: qsTr("Allow sessions without asking")
            Toggle {
                name: qsTr("Allow sessions without asking")
                hint: qsTr("Sessions from this device start without a prompt")
                on: settings.device.withoutAsking
                onAsked: on => settings.device.withoutAsking = on
            }
        }
    }
    Card {
        visible: !settings.device.onlyUses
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

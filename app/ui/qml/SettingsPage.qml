import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.ui
import kapc.view

Flickable {
    id: page

    required property Program program
    required property Preferences preferences
    required property Updates updates

    contentHeight: column.implicitHeight + 44
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    ScrollBar.vertical: Scroller {}

    Permissions {
        id: permissions
    }

    component ToggleRow: FormRow {
        id: toggleRow

        property alias hint: toggle.hint
        property alias on: toggle.on

        signal asked(bool on)

        Toggle {
            id: toggle
            name: toggleRow.text
            onAsked: on => toggleRow.asked(on)
        }
    }

    ColumnLayout {
        id: column

        width: Math.min(page.width - 56, 640)
        anchors.horizontalCenter: parent.horizontalCenter
        y: 14
        spacing: Theme.size.gutter

        SectionTitle {
            text: qsTr("Defaults")
        }
        Card {
            QualityRows {
                Layout.fillWidth: true
                source: page.preferences
            }
            FormRow {
                text: qsTr("Stream preference")
                Segments {
                    name: qsTr("Stream preference")
                    choices: [
                        { text: qsTr("Auto"), value: Preferences.Either },
                        { text: qsTr("Quality"), value: Preferences.Sharp },
                        { text: qsTr("Latency"), value: Preferences.Fast }
                    ]
                    chosen: page.preferences.prefer
                    onAsked: value => page.preferences.prefer = value
                }
            }
            ToggleRow {
                text: qsTr("Clipboard sync")
                on: page.preferences.clipboard
                onAsked: on => page.preferences.clipboard = on
            }
            ToggleRow {
                text: qsTr("Sound")
                hint: qsTr("Plays the sound of the other device here")
                on: page.preferences.sound
                onAsked: on => page.preferences.sound = on
            }
            ToggleRow {
                text: qsTr("Receive while closed")
                hint: qsTr("Other devices can reach this one while the window is closed")
                on: page.preferences.background
                onAsked: on => page.preferences.background = on
            }
            ToggleRow {
                text: qsTr("Reachable from anywhere")
                hint: qsTr("Paired devices find this one on any network, through the relay if nothing else works")
                on: page.preferences.fromAnywhere
                onAsked: on => page.preferences.fromAnywhere = on
            }
            ToggleRow {
                text: qsTr("Start at login")
                on: permissions.startsAtLogin
                onAsked: on => permissions.startsAtLogin = on
            }
            ToggleRow {
                visible: Qt.platform.os === "osx"
                text: qsTr("Virtual display without a monitor")
                hint: qsTr("Gives this Mac a screen while no monitor is connected, so it can still be controlled")
                on: page.preferences.virtualScreen
                onAsked: on => page.preferences.virtualScreen = on
            }
            ToggleRow {
                visible: Qt.platform.os !== "windows"
                text: qsTr("Share connected phones")
                hint: qsTr("Each phone or tablet that trusts this computer becomes a device of its own, for everyone who may use this computer without asking")
                on: page.preferences.phones
                onAsked: on => page.preferences.phones = on
            }
            ToggleRow {
                visible: page.updates.canBeAutomatic
                text: qsTr("Download updates automatically")
                hint: qsTr("A new version only starts when you restart kapc")
                on: page.updates.automatic
                onAsked: on => page.updates.automatic = on
            }
            ToggleRow {
                text: qsTr("Detailed log")
                hint: qsTr("Writes down how fast everything was, and never what you type, copy or see. It stays on this device")
                on: page.preferences.detailedJournal
                onAsked: on => page.preferences.detailedJournal = on
            }
            FormRow {
                text: qsTr("Problems")
                ActionButton {
                    text: qsTr("Save the log")
                    hint: qsTr("One file in your downloads, for whoever helps you. Nothing is sent by itself")
                    onTriggered: page.program.saveLog()
                }
            }
            FormRow {
                text: qsTr("Version %1").arg(Qt.application.version)
                ActionButton {
                    visible: page.updates.works
                    text: page.updates.ready ? qsTr("Restart to update") : qsTr("Look for updates")
                    kind: page.updates.ready ? ActionButton.Primary : ActionButton.Quiet
                    whyNot: page.updates.ready && (page.program.inSession || page.program.call.isIn) ? qsTr("End the session or call first") : ""
                    onTriggered: page.updates.ready ? page.updates.restart() : page.updates.look()
                }
            }
            FormRow {
                text: qsTr("Name of this device")
                Field {
                    implicitWidth: Theme.size.column
                    name: qsTr("Name of this device")
                    text: page.preferences.name
                    onEditingFinished: page.preferences.name = text
                }
            }
            FormRow {
                text: qsTr("Relay for invitations")
                Field {
                    implicitWidth: Theme.size.column
                    name: qsTr("Relay for invitations")
                    placeholderText: "relay.awz.run"
                    text: page.preferences.relay
                    onEditingFinished: page.preferences.relay = text
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            SectionTitle {
                Layout.fillWidth: true
                text: qsTr("Shortcuts")
            }
            ActionButton {
                text: qsTr("Reset")
                hint: qsTr("Restore the default shortcuts")
                onTriggered: page.preferences.resetShortcuts()
            }
        }
        Card {
            padding: 0
            spacing: 0
            Repeater {
                id: shortcutList
                // In the order of Preferences.Action.
                model: [qsTr("Take or yield control"), qsTr("Pause or resume"), qsTr("Full screen"),
                    qsTr("Messages and files"), qsTr("Stream settings"), qsTr("Stop or start sharing"),
                    qsTr("End session"), qsTr("Clipboard sync")]
                ShortcutRow {
                    required property string modelData
                    required property int index

                    text: modelData
                    last: index === shortcutList.count - 1
                    action: index
                    preferences: page.preferences
                }
            }
        }

        SectionTitle {
            visible: permissionList.count > 0
            text: qsTr("Permissions")
        }
        Card {
            visible: permissionList.count > 0
            padding: 0
            spacing: 0
            Repeater {
                id: permissionList
                model: permissions.list

                ListRow {
                    id: permission

                    required property int index
                    required property string name
                    required property string why
                    required property bool allowed

                    text: name
                    last: index === permissionList.count - 1
                    Row {
                        spacing: Theme.size.gutter
                        Dot {
                            anchors.verticalCenter: parent.verticalCenter
                            name: permission.allowed ? qsTr("Allowed") : qsTr("Not allowed")
                            color: permission.allowed ? Theme.color.online : Theme.color.busy
                        }
                        ActionButton {
                            width: 84
                            text: permission.allowed ? qsTr("Settings") : qsTr("Allow")
                            hint: permission.why
                            onTriggered: permissions.ask(permission.index)
                        }
                    }
                }
            }
        }
    }
}

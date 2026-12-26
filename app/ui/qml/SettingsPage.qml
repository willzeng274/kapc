import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.ui
import kapc.view

Flickable {
    id: page

    required property Preferences preferences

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
            text: qsTr("Sessions")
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
            Words {
                Layout.fillWidth: true
                text: page.preferences.prefer === Preferences.Sharp
                      ? qsTr("Keeps the picture sharp on a slow network, so motion can lag.")
                      : page.preferences.prefer === Preferences.Fast
                      ? qsTr("Keeps up with motion on a slow network, so the picture softens.")
                      : qsTr("Keeps up with motion while you control the other device, and stays sharp while you only watch.")
                color: Theme.color.muted
                font.pixelSize: Theme.font.small
                wrapMode: Text.Wrap
            }
            ToggleRow {
                text: qsTr("Clipboard sync")
                on: page.preferences.clipboard
                onAsked: on => page.preferences.clipboard = on
            }
            ToggleRow {
                text: qsTr("Sound of the other device")
                on: page.preferences.sound
                onAsked: on => page.preferences.sound = on
            }
        }

        SectionTitle {
            text: qsTr("This device")
        }
        Card {
            FormRow {
                text: qsTr("Name")
                Field {
                    implicitWidth: 220
                    name: qsTr("Name of this device")
                    text: page.preferences.name
                    onEditingFinished: page.preferences.name = text
                }
            }
            ToggleRow {
                text: qsTr("Receive while closed")
                hint: qsTr("Other devices can reach this one while the window is closed")
                on: page.preferences.background
                onAsked: on => page.preferences.background = on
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
            Repeater {
                // In the order of Preferences.Action.
                model: [qsTr("Take or yield control"), qsTr("Pause or resume"), qsTr("Full screen"),
                    qsTr("Messages and files"), qsTr("Stream settings"), qsTr("Stop or start sharing"),
                    qsTr("End session"), qsTr("Clipboard sync")]
                ShortcutRow {
                    required property string modelData
                    required property int index

                    text: modelData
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
            Repeater {
                id: permissionList
                model: permissions.list

                RowLayout {
                    id: permission

                    required property int index
                    required property string name
                    required property string why
                    required property bool allowed

                    Layout.fillWidth: true
                    spacing: Theme.size.gutter

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Words {
                            text: permission.name
                        }
                        Words {
                            text: permission.why
                            color: Theme.color.muted
                            font.pixelSize: Theme.font.small
                        }
                    }
                    Dot {
                        name: permission.allowed ? qsTr("Allowed") : qsTr("Not allowed")
                        color: permission.allowed ? Theme.color.online : Theme.color.busy
                    }
                    ActionButton {
                        visible: !permission.allowed
                        text: qsTr("Allow")
                        onTriggered: permissions.ask(permission.index)
                    }
                }
            }
        }
    }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.view

// How the picture comes, and what can be done about it.
Rectangle {
    id: panel

    required property Device device

    readonly property var numbers: device.statistics
    readonly property var rows: [
        [qsTr("Resolution"), numbers.width ? numbers.width + " × " + numbers.height : "—"],
        [qsTr("Frame target"), qsTr("%1 fps").arg(device.shownPerSecond)],
        [qsTr("Changed frames (1 s)"), numbers.pictures],
        [qsTr("Bitrate"), qsTr("%1 Mbps").arg(numbers.megabits.toFixed(1))],
        [qsTr("Round trip"), qsTr("%1 ms").arg(numbers.roundTrip.toFixed(1))],
        [qsTr("Screen to screen"), qsTr("%1 ms").arg(numbers.delay.toFixed(1))],
        [qsTr("Decoding"), qsTr("%1 ms").arg(numbers.decoding.toFixed(1))],
        [qsTr("Decoder"), numbers.inHardware ? qsTr("Hardware") : qsTr("Software")]
    ]

    readonly property int padding: 14

    implicitWidth: 336
    implicitHeight: column.implicitHeight + 2 * padding
    radius: Theme.radius.large
    color: Theme.color.floating
    border.color: Theme.color.floatingBorder

    MouseArea { // Not for the screen below.
        anchors.fill: parent
        hoverEnabled: true
    }

    Flickable {
        id: area
        anchors.fill: parent
        anchors.margins: panel.padding
        contentHeight: column.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: Scroller {}

        ColumnLayout {
            id: column
            width: area.width
            spacing: 10

            Words {
                text: qsTr("Stream")
                font.weight: Font.DemiBold
            }
            Choice {
                Layout.fillWidth: true
                visible: panel.device.screens.length > 1
                name: qsTr("Display")
                model: panel.device.screens
                chosen: panel.device.screen
                onAsked: index => panel.device.screen = index
            }
            QualityRows {
                Layout.fillWidth: true
                source: panel.device
                canInherit: true
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.color.borderQuiet
            }
            Repeater {
                model: panel.rows
                RowLayout {
                    id: row

                    required property var modelData

                    Layout.fillWidth: true
                    Words {
                        Layout.fillWidth: true
                        text: row.modelData[0]
                        color: Theme.color.muted
                        font.pixelSize: Theme.font.tiny
                    }
                    Words {
                        text: row.modelData[1]
                        color: Theme.color.secondary
                        font.pixelSize: Theme.font.tiny
                        font.features: ({ "tnum": 1 }) // So that nothing moves while they change.
                    }
                }
            }
        }
    }
}

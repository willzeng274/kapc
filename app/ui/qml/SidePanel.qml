import QtQuick
import QtQuick.Layouts

// Comes in from the right, over the page.
Rectangle {
    id: panel

    required property string title
    property bool open: false
    property alias actions: actions.data
    default property alias content: column.data

    signal closeAsked

    readonly property int widest: 380
    readonly property real covers: parent.width - x // Of the page.

    width: Math.min(widest, parent.width)
    height: parent.height
    x: open ? parent.width - width : parent.width
    visible: x < parent.width
    enabled: open
    color: Theme.color.panel
    border.color: Theme.color.borderQuiet

    Behavior on x {
        NumberAnimation { duration: Theme.time.medium; easing.type: Easing.OutCubic }
    }

    // What is below must not get the clicks.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 14
        spacing: Theme.size.gutter

        RowLayout {
            Layout.fillWidth: true
            Words {
                Layout.fillWidth: true
                text: panel.title
                font.pixelSize: Theme.font.title
                font.weight: Font.DemiBold
            }
            Row {
                id: actions
            }
            IconButton {
                iconName: "close"
                hint: qsTr("Close")
                shortcut: qsTr("Esc")
                onTriggered: panel.closeAsked()
            }
        }
    }
}

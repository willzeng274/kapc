import QtQuick
import QtQuick.Layouts

// Rows of something that belongs together.
Rectangle {
    default property alias content: column.data
    property alias spacing: column.spacing
    property int padding: Theme.size.gutter

    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 2 * padding
    radius: Theme.radius.large
    color: Theme.color.card
    border.color: Theme.color.borderQuiet

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: parent.padding
        spacing: Theme.radius.medium
    }
}

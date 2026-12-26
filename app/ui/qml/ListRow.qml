import QtQuick
import QtQuick.Layouts

// One of several that fill a card, with a line below it unless it is the last.
Item {
    default property alias control: row.control
    property alias text: row.text
    property bool last: false

    Layout.fillWidth: true
    implicitHeight: 44

    FormRow {
        id: row
        anchors.fill: parent
        anchors.leftMargin: Theme.size.gutter
        anchors.rightMargin: Theme.size.gutter
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.color.borderQuiet
        visible: !parent.last
    }
}

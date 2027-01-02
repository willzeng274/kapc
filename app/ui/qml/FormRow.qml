import QtQuick
import QtQuick.Layouts

// A name on the left and something to choose on the right.
RowLayout {
    default property alias control: place.data
    property alias text: label.text

    Layout.fillWidth: true
    Layout.minimumHeight: Theme.size.formRow

    Words {
        id: label
        Layout.fillWidth: true
        wrapMode: Text.Wrap
    }
    Item {
        id: place
        implicitWidth: childrenRect.width
        implicitHeight: childrenRect.height
    }
}

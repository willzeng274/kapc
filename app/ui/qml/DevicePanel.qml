import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kapc.view

// What is set for one device.
SidePanel {
    id: panel

    required property Device device // Nothing while it is closed.

    title: qsTr("Device settings")

    Flickable {
        id: area

        Layout.fillWidth: true
        Layout.fillHeight: true
        contentHeight: column.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: Scroller {}

        Loader {
            id: column
            width: area.width
            active: panel.device !== null
            sourceComponent: DeviceSettings {
                device: panel.device
                onForgotten: panel.closeAsked()
            }
        }
    }
}

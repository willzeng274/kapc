import QtQuick

// What kind of device something is about.
Rectangle {
    id: tile

    required property string iconName

    implicitWidth: 40
    implicitHeight: 40
    radius: Theme.radius.large
    color: Theme.color.elevated

    Icon {
        anchors.centerIn: parent
        width: Math.round(tile.width * 0.5)
        height: width
        name: tile.iconName
        color: Theme.color.text
    }
}

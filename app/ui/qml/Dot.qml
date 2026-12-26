import QtQuick

// Says something with a colour, and with its name to those who cannot see it.
Rectangle {
    property string name

    implicitWidth: 6
    implicitHeight: 6
    radius: width / 2
    Accessible.role: Accessible.StaticText
    Accessible.name: name
}

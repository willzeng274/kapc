import QtQuick

Text {
    color: Theme.color.text
    font.pixelSize: Theme.font.body
    elide: Text.ElideRight
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}

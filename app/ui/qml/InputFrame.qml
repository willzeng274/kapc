import QtQuick

// What everything that takes input is drawn on, so that all of it looks alike.
Rectangle {
    property bool focused: false
    property bool hovered: false
    property bool wrong: false

    radius: Theme.radius.medium
    color: Theme.color.input
    border.color: wrong ? Theme.color.danger
                : focused ? Theme.color.borderFocus
                : hovered ? Theme.color.borderStrong : Theme.color.border
}

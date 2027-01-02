import QtQuick
import kapc.ui

// What a button of a bar is for. A bar has no room for that, so this is a window beside
// it. The mouse goes through it, or nobody could press what it is about.
FloatingWindow {
    id: hint

    // One of the buttons, or nothing.
    required property Item over
    required property FloatingWindow bar

    place: FloatingWindow.Beside
    floating: false
    width: label.width + 18
    height: label.implicitHeight + 10

    onOverChanged: {
        floating = false;
        over ? delay.restart() : delay.stop();
    }
    Timer {
        id: delay
        interval: Theme.time.beforeHint
        onTriggered: {
            hint.beside = hint.bar.placeOf(hint.over);
            hint.floating = true;
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius.small
        color: Theme.color.hint
        border.color: Theme.color.border
    }
    Words {
        id: label
        anchors.centerIn: parent
        width: Math.ceil(Math.min(implicitWidth, Theme.size.hint))
        wrapMode: Text.Wrap
        text: hint.over?.fullHint ?? ""
        font.pixelSize: Theme.font.small
    }
}

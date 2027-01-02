import QtQuick
import QtQuick.Controls.Basic

// What something is for, after the mouse has been over it for a moment. Above it, or
// below where there is no room.
ToolTip {
    id: hint

    required property Item over

    readonly property int gap: 6

    // It was pressed, or is not there any more. Then the mouse does not have to leave it first.
    property bool isDone: false
    readonly property bool isWanted: over.visible && (over.hovered || over.visualFocus)

    onIsWantedChanged: isDone = false
    Connections {
        target: hint.over
        function onPressed() {
            hint.isDone = true;
        }
    }

    parent: Overlay.overlay
    delay: Theme.time.beforeHint
    closePolicy: Popup.NoAutoClose
    horizontalPadding: 9
    verticalPadding: 5

    onAboutToShow: {
        const top = over.mapToItem(parent, 0, 0);
        const left = top.x + (over.width - implicitWidth) / 2;
        x = Math.round(Math.max(gap, Math.min(left, parent.width - implicitWidth - gap)));
        const above = top.y - implicitHeight - gap;
        y = Math.round(above >= gap ? above : top.y + over.height + gap);
    }

    contentWidth: Math.ceil(Math.min(label.implicitWidth, Theme.size.hint))
    contentItem: Words {
        id: label
        text: hint.text
        font.pixelSize: Theme.font.small
        wrapMode: Text.Wrap
    }
    background: Rectangle {
        radius: Theme.radius.small
        color: Theme.color.hint
        border.color: Theme.color.border
    }
}

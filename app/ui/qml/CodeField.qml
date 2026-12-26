import QtQuick
import QtQuick.Controls.Basic

// Where the pairing code of the other computer is typed or pasted.
TextField {
    id: field

    required property string name
    readonly property int digits: cells.digits
    readonly property bool isComplete: text.length === digits

    implicitHeight: cells.implicitHeight
    padding: 0
    inputMethodHints: Qt.ImhDigitsOnly
    // The cells show the text.
    color: "transparent"
    selectedTextColor: "transparent"
    selectionColor: "transparent"
    cursorDelegate: Item {}
    Accessible.name: name

    // Copied codes can come with spaces.
    onTextChanged: {
        const clean = text.replace(/[^0-9]/g, "").slice(0, digits);
        if (clean !== text)
            text = clean;
    }
    // There is only one place to type, so a click must not go between digits.
    onCursorPositionChanged: cursorPosition = length

    background: Item {
        CodeCells {
            id: cells
            width: parent.width
            code: field.text
            typing: field.activeFocus
        }
    }
}

import QtQuick

// A pairing code, one digit in each cell. Both computers show it like this, so that the
// two are easy to compare.
Row {
    id: cells

    required property string code
    property int digits: 6
    property bool typing: false // Then the next empty cell waits for a digit.

    // A gap in the middle, because three and three are easier to read than six.
    readonly property int gap: 10
    readonly property real cellWidth: (width - gap - (digits - 1) * spacing) / digits

    spacing: 6

    Repeater {
        model: cells.digits

        Item {
            id: cell

            required property int index
            readonly property bool isNext: cells.typing
                                           && index === Math.min(cells.code.length, cells.digits - 1)
            readonly property int gap: index === cells.digits / 2 ? cells.gap : 0

            width: cells.cellWidth + gap
            height: 48

            InputFrame {
                anchors.fill: parent
                anchors.leftMargin: cell.gap
                focused: cell.isNext

                Words {
                    anchors.centerIn: parent
                    text: cells.code.charAt(cell.index)
                    font.pixelSize: Theme.font.code
                    font.weight: Font.Medium
                    Accessible.ignored: true // The code is read as a whole.
                }
                Rectangle {
                    anchors.centerIn: parent
                    visible: cell.isNext && cells.code.length <= cell.index
                    width: 1
                    height: 20
                    color: Theme.color.text
                    SequentialAnimation on opacity {
                        running: cell.isNext
                        loops: Animation.Infinite
                        PropertyAction { value: 1 }
                        PauseAnimation { duration: 530 }
                        PropertyAction { value: 0 }
                        PauseAnimation { duration: 530 }
                    }
                }
            }
        }
    }
}

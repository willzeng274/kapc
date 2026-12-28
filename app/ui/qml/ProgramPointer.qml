import QtQuick
import QtQuick.Shapes
import kapc.ui
import kapc.view

// Shows what a program does in a window here. It has no mouse of its own, so this is drawn right
// above that window.
FloatingWindow {
    id: pointer

    required property Device device

    // The tip is in the corner of the window.
    readonly property point at: device.workingAt

    place: FloatingWindow.At
    beside: Qt.rect(at.x, at.y, 1, 1)
    above: device.workingWindow
    floating: device.isWorking && device.workingWindow !== 0 && !device.yields
    width: 14 + label.width
    height: 38

    Shape {
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: Theme.color.accent
            strokeColor: Theme.color.accentText
            strokeWidth: 1.2
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: "M1 1V15L5 11.4L7.6 17.4L10.2 16.3L7.6 10.3H13Z"
            }
        }
    }
    Rectangle {
        id: label
        x: 13
        y: 16
        width: words.implicitWidth + 12
        height: 20
        radius: Theme.radius.small
        color: Theme.color.floating
        border.color: Theme.color.borderQuiet
        Words {
            id: words
            anchors.centerIn: parent
            text: pointer.device.name
            font.pixelSize: Theme.font.tiny
        }
    }
}

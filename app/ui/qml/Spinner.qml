import QtQuick
import QtQuick.Shapes

// Something goes on, and nobody knows for how long.
Shape {
    id: spinner

    property color color: Theme.color.secondary

    implicitWidth: 14
    implicitHeight: 14
    preferredRendererType: Shape.CurveRenderer

    RotationAnimator on rotation {
        running: spinner.visible
        from: 0
        to: 360
        duration: Theme.time.turn
        loops: Animation.Infinite
    }
    ShapePath {
        strokeColor: spinner.color
        strokeWidth: 1.6
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        PathSvg {
            path: "M7 1A6 6 0 1 1 1.36 4.95" // Two thirds of a circle, in a square of 14.
        }
    }
}

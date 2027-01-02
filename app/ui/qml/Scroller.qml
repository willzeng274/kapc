import QtQuick
import QtQuick.Controls.Basic

ScrollBar {
    id: scroller

    padding: 2
    minimumSize: 0.08

    contentItem: Rectangle {
        implicitWidth: 5
        implicitHeight: 5
        radius: width / 2
        color: scroller.pressed ? Theme.color.scrollerPressed
             : scroller.hovered ? Theme.color.scrollerHover : Theme.color.scroller
        opacity: (scroller.active || scroller.policy === ScrollBar.AlwaysOn) && scroller.size < 1 ? 0.9 : 0
        Behavior on opacity {
            NumberAnimation { duration: Theme.time.medium }
        }
    }
}

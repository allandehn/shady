import QtQuick
import QtQuick.Templates as T

// Thin overlay scroll bar for the code pane (Omarchy: no track, a slim muted
// thumb). Hidden at rest; wake() shows it, and it fades out after 1 s idle
// unless the pointer is on it or it is being dragged. Reduced motion
// (theme.animations off): it appears and disappears without the fade.
// Attach it with ScrollBar.vertical/horizontal and give it a parent and
// anchors outside the Flickable, so the gutter and corners stay clear.
T.ScrollBar {
    id: bar
    readonly property bool shown: awake || hovered || pressed
    property bool awake: false
    function wake() { if (size < 1) { awake = true; rest.restart() } }
    Timer { id: rest; interval: 1000; onTriggered: bar.awake = false }

    hoverEnabled: true
    padding: 3
    minimumSize: 0.06
    visible: size < 1
    implicitWidth: vertical ? 10 : 0
    implicitHeight: vertical ? 0 : 10
    HoverHandler { cursorShape: Qt.ArrowCursor } // not the code's I-beam

    contentItem: Rectangle {
        objectName: "scrollThumb"
        // 4 px at rest, 6 px under the pointer; hit area is the whole 10 px bar.
        implicitWidth: bar.vertical ? (bar.hovered || bar.pressed ? 6 : 4) : 0
        implicitHeight: bar.vertical ? 0 : (bar.hovered || bar.pressed ? 6 : 4)
        radius: Math.min(3, theme.rounding)
        color: bar.pressed ? ui.fg : ui.muted
        opacity: bar.shown ? (bar.hovered || bar.pressed ? 0.85 : 0.55) : 0
        Behavior on opacity { enabled: theme.animations; NumberAnimation { duration: bar.shown ? 120 : 400; easing.type: Easing.OutCubic } }
    }
}

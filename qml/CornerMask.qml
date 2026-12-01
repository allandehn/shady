import QtQuick

// Paints `fill` outside a rounded rectangle's four corners, so square content
// under it (gutter, line tints, selection) never shows past the curve. Same
// trick as the cards: four tiny canvases instead of a MultiEffect mask, so no
// offscreen layer and nothing extra per frame. Put it above the content and
// draw the outline (if any) above it.
Item {
    id: m
    property int radius: 0
    property color fill: ui.bg
    visible: radius > 0
    Repeater {
        model: 4
        Canvas {
            required property int index
            readonly property bool atRight: index === 1 || index === 2
            readonly property bool atBottom: index >= 2
            readonly property int r: m.radius
            x: atRight ? m.width - r : 0; y: atBottom ? m.height - r : 0
            width: r; height: r
            // One shape (top-left), mirrored into the other corners.
            transform: Scale { origin.x: r / 2; origin.y: r / 2; xScale: atRight ? -1 : 1; yScale: atBottom ? -1 : 1 }
            onRChanged: requestPaint()
            // A paint requested while hidden (the editor is hidden when Hyprland's
            // rounding changes) is dropped, so paint again when shown.
            onVisibleChanged: if (visible) requestPaint()
            property color fill: m.fill
            onFillChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.fillStyle = fill
                c.beginPath(); c.moveTo(0, 0); c.lineTo(r, 0)
                c.arc(r, r, r, 1.5 * Math.PI, Math.PI, true)
                c.closePath(); c.fill()
            }
        }
    }
}

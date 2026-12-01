import QtQuick

// One card: preview on top, name and "by author" below. Neutral, no colored
// border; the highlighted card (last hovered or key-selected) gets a 1 px accent outline and swaps the author line
// for the shader's saved settings. Only the current card plays live.
// The last card in the All view is the quieter "+ New shader" card.
Item {
    id: card
    objectName: "card"
    required property int index
    required property string slug
    required property string name
    required property var author
    required property int quality
    required property int fps
    required property bool starred
    required property bool hidden
    required property bool trashed
    required property bool isNew
    required property string removed
    required property string shaderState
    required property int errorLine
    required property url shaderUrl
    required property url stillUrl
    required property var channels
    required property int lively
    property bool selected: false
    property bool selecting: false
    signal toggled()
    property bool current: false
    property bool live: false
    property bool lift: false  // grid try-out: focused card rises a touch (scale + baked shadow)
    property bool glide: false // the grid draws the accent outline itself (it glides)
    scale: lift ? 1.03 : 1
    z: lift ? 2 : 1
    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
    BorderImage {
        objectName: "liftShadow"
        z: -2
        anchors.fill: parent; anchors.margins: -16
        source: "qrc:/img/card-shadow.png"
        border { left: 32; right: 32; top: 32; bottom: 32 }
        opacity: card.lift ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
    }
    property var store  // the list; session playback times and leave-frame stills per slug
    // The still the card shows: a session grab of the last hovered frame, else the original thumbnail.
    readonly property bool hasSessionStill: !!(store && store.stills && store.stills[slug])
    readonly property url previewSource: {
        const r = store && store.stills && store.stills[slug]
        return (r && r.url) ? r.url : stillUrl
    }
    signal activated()
    signal picked()
    signal menuRequested(real x, real y)
    signal trashRequested()
    signal starRequested()
    signal editRequested()

    // One highlight, owned by the grid's current index: hovering moves it here
    // (see mouseMoved), keys move it away. So never two hot cards.
    readonly property bool hot: current
    signal mouseMoved(point scenePos)
    HoverHandler { id: hover; onPointChanged: if (hovered) card.mouseMoved(point.scenePosition) }
    opacity: (hidden || trashed) && !isNew ? 0.55 : 1
    layer.enabled: opacity < 1 // fade as one, so the corner masks still cover the preview

    Rectangle {
        id: frame
        anchors.fill: parent
        anchors.margins: 4
        color: card.isNew ? "transparent" : ui.bg2
        radius: theme.rounding
        clip: true

        // "+ New shader" card
        Column {
            visible: card.isNew
            anchors.centerIn: parent
            spacing: 8
            Label { anchors.horizontalCenter: parent.horizontalCenter; text: "+"; font.pixelSize: 22; dim: true }
            Label { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("New shader"); dim: true; font.pixelSize: 12 }
        }
        Rectangle {
            visible: card.isNew
            anchors { top: parent.top; right: parent.right; margins: 8 }
            width: 18; height: 18; color: "transparent"; radius: Math.min(theme.rounding, 4)
            border.width: 1; border.color: Qt.rgba(ui.muted.r, ui.muted.g, ui.muted.b, 0.5)
            Label { anchors.centerIn: parent; text: "n"; dim: true; font.pixelSize: 10 }
        }

        Item {
            id: preview
            visible: !card.isNew
            x: 1; y: 1
            width: parent.width - 2
            height: width // square

            Rectangle { anchors.fill: parent; color: ui.bg2 }
            // Two stills so the session grab never gets a sourceSize (Qt warns and
            // ignores it on grabToImage URLs). Both sit under the live view, so
            // the new frame is already there when the live view hides.
            Image {
                id: fileStill
                objectName: "cardStill"
                anchors.fill: parent
                source: card.hasSessionStill ? "" : card.stillUrl
                visible: !card.hasSessionStill
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true // the URL carries the still's mtime, so a new still is a new key
                retainWhileLoading: true // keep the last thumbnail until the new one is decoded
                sourceSize: Qt.size(256, 256)
            }
            Image {
                id: sessionStill
                objectName: "cardSessionStill"
                anchors.fill: parent
                source: card.hasSessionStill ? card.previewSource : ""
                visible: card.hasSessionStill
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true
                retainWhileLoading: true
            }
            ShaderView {
                id: view
                objectName: "cardView"
                anchors.fill: parent
                // Keep the live view up after leave until the grab is ready, so the
                // still doesn't flash the old thumbnail or a blank frame.
                visible: showLive
                running: showLive && card.live
                source: showLive ? card.shaderUrl : ""
                channels: card.channels
                quality: ui.crisp ? 1.0 : 0.35
                fps: Math.min(30, card.fps)
                property bool showLive: false
                property int grabGen: 0
                property bool dying: false
                property string playingSlug: ""

                function syncLive() {
                    const want = card.live && card.shaderState === "ready" && !card.trashed
                    if (want) {
                        cancelGrab()
                        const was = showLive
                        showLive = true
                        playingSlug = card.slug
                        if (!was) time = (card.store ? card.store.resumeAt(card.slug) : 0) || 2.0
                    } else if (showLive && !card.live) {
                        beginLeaveGrab()
                    } else if (!want) {
                        cancelGrab()
                        showLive = false
                        playingSlug = ""
                    }
                }

                function beginLeaveGrab() {
                    if (card.store && playingSlug) card.store.saveResume(playingSlug, time)
                    if (width < 1 || height < 1) {
                        showLive = false
                        playingSlug = ""
                        return
                    }
                    const gen = ++grabGen
                    const slug = playingSlug || card.slug
                    const w = Math.max(1, Math.min(256, Math.round(width * dpr)))
                    const h = Math.max(1, Math.min(256, Math.round(height * dpr)))
                    grabWatch.restart()
                    // Next frame (~16 ms): running is already false, so this is the last painted frame.
                    // A Timer, not Qt.callLater: callLater is not cancelled when the card
                    // is destroyed (tab switch, GridView recycle, close), and then fires
                    // grabToImage with no QML engine (11 warnings on a full grid).
                    grabLater.gen = gen
                    grabLater.slug = slug
                    grabLater.w = w
                    grabLater.h = h
                    grabLater.restart()
                }

                function cancelGrab() {
                    grabLater.stop()
                    grabWatch.stop()
                    grabGen++
                }

                function finishLeaveGrab() {
                    const gen = grabLater.gen
                    const slug = grabLater.slug
                    const w = grabLater.w
                    const h = grabLater.h
                    if (view.dying || gen !== view.grabGen) return
                    // Destroyed or already off the window: don't start a grab.
                    const ok = view.grabToImage(function (res) {
                        if (gen !== view.grabGen) return
                        grabWatch.stop()
                        if (res && card.store) card.store.saveStill(slug, res)
                        if (gen === view.grabGen && !card.live) {
                            view.showLive = false
                            view.playingSlug = ""
                        }
                    }, Qt.size(w, h))
                    if (!ok) {
                        grabWatch.stop()
                        if (gen === view.grabGen) {
                            view.showLive = false
                            view.playingSlug = ""
                        }
                    }
                }

                // Recycle (same delegate, new slug): save the old time; no grab.
                Connections {
                    target: card
                    function onLiveChanged() { view.syncLive() }
                    function onShaderStateChanged() { view.syncLive() }
                    function onTrashedChanged() { view.syncLive() }
                    function onSlugChanged() {
                        if (view.showLive && card.store && view.playingSlug)
                            card.store.saveResume(view.playingSlug, view.time)
                        view.cancelGrab()
                        view.showLive = false
                        view.playingSlug = ""
                        view.syncLive()
                    }
                }
                Timer {
                    id: grabLater
                    interval: 16
                    repeat: false
                    property int gen: 0
                    property string slug: ""
                    property int w: 1
                    property int h: 1
                    onTriggered: view.finishLeaveGrab()
                }
                Timer {
                    id: grabWatch
                    interval: 3000
                    onTriggered: {
                        if (!card.live && view.showLive) {
                            view.grabGen++
                            view.showLive = false
                            view.playingSlug = ""
                        }
                    }
                }
                Component.onCompleted: view.syncLive()
                Component.onDestruction: {
                    view.dying = true
                    view.cancelGrab()
                    if ((showLive || visible) && card.store && (playingSlug || card.slug))
                        card.store.saveResume(playingSlug || card.slug, time)
                }
            }
            Label {
                anchors.centerIn: parent
                visible: (card.shaderState === "compiling" || card.shaderState === "ready") && card.previewSource == "" && !view.visible
                text: qsTr("Preparing…")
                dim: true
                font.pixelSize: 11
            }
            Hatch {
                anchors.fill: parent
                visible: card.shaderState === "error" || card.shaderState === "unreadable"
                label: card.shaderState === "error" ? qsTr("Not compiling") : qsTr("Can't read this shader")
            }
            // Checkbox: accent check when selected; an empty box on every card in
            // selection mode, otherwise only on the hovered or focused card.
            Rectangle {
                visible: !card.isNew && (card.selected || card.selecting || card.hot)
                anchors { top: parent.top; left: parent.left; margins: 6 }
                width: 18; height: 18
                radius: Math.min(theme.rounding, 4)
                color: card.selected ? ui.accent : ui.bg
                border.width: card.selected ? 0 : 1
                border.color: ui.muted
                Icon { anchors.centerIn: parent; visible: card.selected; glyph: "\u{F012C}"; fallback: "✓"; color: ui.bg; size: 12; font.bold: !nerd }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: card.toggled() }
            }
            // Star and × sit on small background chips, in the foreground color, with
            // a hover tooltip naming what a click does.
            Row {
                anchors { top: parent.top; right: parent.right; margins: 6 }
                spacing: 4
                layoutDirection: Qt.RightToLeft
                Rectangle {
                    id: xChip
                    objectName: "trashChip"
                    readonly property string tipText: card.trashed ? qsTr("Remove") : qsTr("Trash")
                    // Keeps its slot when hidden, so the star doesn't jump on hover.
                    visible: !card.isNew
                    opacity: hover.hovered ? 1 : 0
                    enabled: hover.hovered
                    width: 18; height: 18; color: ui.bg; radius: Math.min(theme.rounding, 4)
                    Icon { anchors.centerIn: parent; glyph: "\u{F0156}"; fallback: "×"; size: 13 }
                    MouseArea { id: xMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.trashRequested() }
                    Tip { anchors { top: parent.bottom; right: parent.right; topMargin: 4 } text: xChip.tipText; hovered: xMouse.containsMouse }
                }
                Rectangle {
                    id: starChip
                    objectName: "starChip"
                    readonly property string tipText: card.starred ? qsTr("Unstar") : qsTr("Star")
                    // Starred: filled star, always. Unstarred: an outlined star on hover.
                    visible: !card.trashed && (card.starred || hover.hovered)
                    width: 18; height: 18; color: ui.bg; radius: Math.min(theme.rounding, 4)
                    Icon { anchors.centerIn: parent; glyph: card.starred ? "\u{F04CE}" : "\u{F04D2}"; fallback: card.starred ? "★" : "☆"; size: 12
                            color: starMouse.containsMouse ? ui.accent : ui.fg }
                    MouseArea { id: starMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.starRequested() }
                    Tip { anchors { top: parent.bottom; right: parent.right; topMargin: 4 } text: starChip.tipText; hovered: starMouse.containsMouse }
                }
            }
        }

        Column {
            id: info
            visible: !card.isNew
            anchors { left: parent.left; right: parent.right; top: preview.bottom; margins: 10; topMargin: 8 }
            spacing: 3
            Label { width: parent.width; text: card.name; font.bold: true }
            Label {
                id: byLine
                width: parent.width - (pencil.visible ? pencil.width + 6 : 0)
                elide: Text.ElideRight
                dim: true
                font.pixelSize: 11
                text: card.trashed ? card.removed
                    : card.shaderState === "unreadable" ? card.slug
                    : card.shaderState === "error" ? qsTr("Draft · line %1").arg(card.errorLine)
                    : card.hidden && !card.hot ? qsTr("Hidden")
                    : card.hot ? qsTr("%1% · %2 fps").arg(card.quality).arg(card.fps) + (card.lively >= 0 ? " · " + qsTr("lively") + ":" + card.lively + "%" : "")
                    : [card.author ? qsTr("by %1").arg(card.author) : "",
                       card.lively >= 0 ? qsTr("lively") + ":" + card.lively + "%" : ""].filter(Boolean).join(" · ")
            }
        }
    }

    // Edit pencil: bottom-right of the info strip, its box's bottom on the "by …"
    // baseline, nudged up 1 px, 12 px from the right. Highlighted or hovered card only.
    Item {
        id: pencil
        objectName: "editPencil"
        readonly property bool hot: pencilMouse.containsMouse
        visible: !card.isNew && !card.trashed && (card.hot || hover.hovered)
        width: 16; height: 16
        x: frame.x + frame.width - 12 - width
        y: frame.y + info.y + byLine.y + byLine.baselineOffset - height - 1
        Icon {
            id: pencilGlyph
            anchors.centerIn: parent
            visible: nerd
            glyph: "\u{F0CB6}" // mdi pencil-outline
            size: 14
            color: pencil.hot ? ui.accent : ui.muted
        }
        Canvas {   // fallback without a Nerd Font; joins follow rIcon (0 = miter)
            anchors.fill: parent
            visible: !pencilGlyph.nerd
            property color ink: pencil.hot ? ui.accent : ui.muted
            readonly property int rIcon: theme.rIcon
            onInkChanged: requestPaint()
            onRIconChanged: requestPaint()
            onPaint: {
                // Outlined pencil, ~14 px on the diagonal, 1.5 px stroke, tip bottom-left.
                const c = getContext("2d")
                c.reset()
                c.strokeStyle = ink; c.lineWidth = 1.5; c.lineJoin = rIcon > 0 ? "round" : "miter"; c.lineCap = rIcon > 0 ? "round" : "square"
                c.translate(8, 8); c.rotate(-Math.PI / 4)
                c.beginPath()
                c.moveTo(-8, 0); c.lineTo(-4.5, -2); c.lineTo(7, -2); c.lineTo(7, 2); c.lineTo(-4.5, 2); c.closePath()
                c.moveTo(4.5, -2); c.lineTo(4.5, 2)   // eraser band
                c.moveTo(-4.5, -2); c.lineTo(-4.5, 2) // where the wood starts
                c.stroke()
            }
        }
        MouseArea {
            id: pencilMouse
            anchors.fill: parent; anchors.margins: -3 // a slightly bigger target than the 16 px glyph
            hoverEnabled: true; cursorShape: Qt.PointingHandCursor
            onClicked: { card.picked(); card.editRequested() }
        }
        Tip { anchors { top: parent.bottom; right: parent.right; topMargin: 4 } text: qsTr("Edit"); hovered: pencilMouse.containsMouse }
    }

    // Rounded corners: the preview (still or live shader) runs to the card's
    // top edge (1 px inset for the outline, which covers that pixel), so it is
    // clipped to R, the card's own radius, and the two share their corners.
    // An inset preview would use theme.rInner(padding). R = 0: no clipping.
    // Two tiny painted corner masks instead of a MultiEffect mask: no extra
    // offscreen layer per card, which keeps weak GPUs fast.
    Repeater {
        model: card.isNew ? 0 : 2
        Canvas {
            required property int index
            readonly property int r: theme.rounding
            visible: r > 0
            onRChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint() // a paint requested while hidden is dropped
            x: index === 0 ? frame.x : frame.x + frame.width - r; y: frame.y
            width: r; height: r
            transform: Scale { origin.x: width / 2; xScale: index === 0 ? 1 : -1 }
            property color fill: ui.bg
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
    Rectangle {
        // Focus keeps the accent outline; selection is a muted one, so the two never look the same.
        anchors.fill: frame
        color: "transparent"
        radius: theme.rounding
        border.width: (card.hot && !card.glide) || card.isNew || card.selected ? 1 : 0
        border.color: card.hot && !card.glide ? ui.accent : card.selected ? ui.muted : Qt.rgba(ui.muted.r, ui.muted.g, ui.muted.b, 0.35)
    }

    MouseArea {
        id: mouse
        z: -1
        anchors.fill: parent
        hoverEnabled: true; cursorShape: Qt.PointingHandCursor; 
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: (m) => {
            card.picked()
            if (m.button === Qt.RightButton && !card.isNew) card.menuRequested(m.x, m.y)
            else if (card.selecting && !card.isNew) card.toggled()
            else if (!card.trashed) card.activated() // one click runs it (Trash: just focus)
        }
    }
}

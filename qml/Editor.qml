import QtQuick
import QtQuick.Controls as QQC

// 2. Editor: Name, Author, License (optional), Description, the code with
// line numbers, and a preview of the last successful compile. Compiling is
// explicit (Ctrl+Enter); Save compiles first and saves a broken shader as a
// draft. Esc asks before throwing away unsaved changes.
FocusScope {
    id: ed
    property string slug: ""
    property var saved: ({})
    property url previewUrl: ""
    property string compiledCode: ""
    property string previewCode: ""      // source of the preview (last good compile)
    // Burn-in heatmap (ctrl+h): red over the preview where pixels never change
    // in ~90 s; the preview goes 16:9 (screen shape) so the map lines up.
    property bool heatmap: false
    property QtObject livelyMaker: null
    property int livelyTick: 0
    Connections { target: library; function onLivelyChanged() { ed.livelyTick++ } }
    readonly property int previewLively: livelyTick >= 0 && previewCode ? library.livelyOf(previewCode) : -1
    function toggleHeatmap() { heatmap = !heatmap; askLively() }
    function askLively() { if (heatmap && previewCode && livelyMaker) livelyMaker.request(previewCode, previewUrl, previewChannels) }
    property bool compiling: false
    property bool lastOk: false
    property int errorLine: 0
    property string errorText: ""
    property var errors: []          // last compile: {line, text, severity}; errors first, then warnings
    property bool errorsOpen: true   // the errors pane; starts collapsed when there's one item
    function isError(x) { return !x.severity || x.severity === "error" }
    function isWarning(x) { return x.severity === "warning" }
    readonly property var errorItems: errors.filter(isError)
    readonly property var warningItems: errors.filter(isWarning)
    readonly property string errorSummary: {
        const errs = errorItems, warns = warningItems
        const ne = errs.length, nw = warns.length
        if (ne && nw)
            return ne === 1
                ? (nw === 1 ? qsTr("1 error · 1 warning") : qsTr("1 error · %1 warnings").arg(nw))
                : (nw === 1 ? qsTr("%1 errors · 1 warning").arg(ne) : qsTr("%1 errors · %2 warnings").arg(ne).arg(nw))
        if (nw) {
            const l = warns[0].line
            if (nw === 1) return l > 0 ? qsTr("1 warning · line %1").arg(l) : qsTr("1 warning")
            return l > 0 ? qsTr("%1 warnings · first at line %2").arg(nw).arg(l) : qsTr("%1 warnings").arg(nw)
        }
        const n = ne, l = n ? errs[0].line : 0
        const g = n && l === 0 && errs[0].likely && errs[0].likely.length ? errs[0].likely[0] : 0
        if (n === 1) return l > 0 ? qsTr("1 error · line %1").arg(l) : g > 0 ? qsTr("1 error · likely line %1").arg(g) : qsTr("1 error")
        return l > 0 ? qsTr("%1 errors · first at line %2").arg(n).arg(l) : qsTr("%1 errors").arg(n)
    }
    function sourceLine(n) {
        const l = code.text.split("\n")[n - 1]
        return l === undefined ? "" : l.trim()
    }
    readonly property int focusedLine: errList.activeFocus && errors[errList.currentIndex] && upToDate
                                       ? errors[errList.currentIndex].line : 0
    // Scroll the code to the focused item's line; the cursor only moves on ↵.
    onFocusedLineChanged: if (focusedLine > 0) scrollToLine(focusedLine)
    readonly property string focusedError: errList.activeFocus && errors[errList.currentIndex] ? errors[errList.currentIndex].text : ""
    readonly property var errorLines: errorItems.map(x => x.line)
    readonly property var warningLines: warningItems.map(x => x.line)
    // Current-line band: while the code has focus and nothing is selected.
    readonly property bool cursorLineShown: code.activeFocus && code.selectionStart === code.selectionEnd
    readonly property int cursorLine: code.lineH > 0 ? Math.round(code.cursorRectangle.y / code.lineH) : 0 // 0-based
    readonly property color currentLineColor: Qt.rgba(ui.fg.r, ui.fg.g, ui.fg.b, 0.05)
    // No line from the compiler (bake errors): the lines Compiler::locateUnknown guessed.
    readonly property var likelyLines: errorItems.reduce((a, x) => x.line > 0 || !x.likely ? a : a.concat(x.likely), [])
    // Show the list for errors and for warnings (warnings still compile successfully).
    readonly property bool hasIssues: upToDate && errors.length > 0

    function lineOf(e) { return e.line > 0 ? e.line : e.likely && e.likely.length ? e.likely[0] : 0 }
    function gotoLine(n) {
        if (n <= 0) return
        let pos = 0
        for (let i = 1; i < n; ++i) { const k = code.text.indexOf("\n", pos); if (k < 0) break; pos = k + 1 }
        code.forceActiveFocus()
        code.cursorPosition = pos
        flick.ensureVisible(code.cursorRectangle)
    }
    property bool pendingSave: false
    property bool licenseTouched: false
    // Header metadata ("// @name ..."): a field follows the source while it is
    // empty or still equals what the header last said; once you type your own
    // value it stays yours. Editing a field never rewrites the source.
    property var parsedHeader: ({})
    // Field -> source: typing in a field rewrites that header line's value, but
    // only when the line is already there (never inserts one). textEdited fires
    // for your typing only, so the header -> field direction can't loop back.
    function syncTag(key, value) { library.setHeaderValue(code.textDocument, key, value) }
    property bool loading: false
    function applyHeader() {
        if (loading) return
        const h = library.parseHeader(code.text)
        const f = { name: name, author: author, description: description, license: license }
        for (const k in f) {
            const v = h[k] || ""
            if (v !== "" && (f[k].text === "" || f[k].text === (parsedHeader[k] || "")
                              || (k === "license" && !licenseTouched))) {
                f[k].text = v
            }
        }
        parsedHeader = h
    }
    property var channels: [{}, {}, {}, {}]   // {source, filter, wrap}
    property string savedChannels: ""
    function chJson(c) { return JSON.stringify(c.map(x => [x.source || "", x.filter || "linear", x.wrap || "repeat"])) }
    function chInfo(i) {
        const c = channels[i] || {}
        const m = library.channelInfo(c.source || "", slug)
        m.filter = c.filter || "linear"; m.wrap = c.wrap || "repeat"
        return m
    }
    readonly property var previewChannels: [chInfo(0), chInfo(1), chInfo(2), chInfo(3)]
    signal closed(string slug)

    readonly property bool dirty: name.text !== saved.name || author.text !== saved.author
        || license.text !== saved.license || description.text !== saved.description || code.text !== saved.code
        || chJson(channels) !== savedChannels
    property string compiledKey: ""
    readonly property bool upToDate: compiledKey === code.text + typesOf(channels) && compiledCode !== ""
    function typesOf(c) { return c.map(x => x.source === "grey3d" ? "3" : "2").join("") }
    readonly property bool broken: upToDate && !lastOk

    readonly property string template: "void mainImage(out vec4 fragColor, in vec2 fragCoord)\n{\n"
        + "    vec2 uv = fragCoord / iResolution.xy;\n"
        + "    vec3 col = 0.5 + 0.5 * cos(iTime + uv.xyx + vec3(0, 2, 4));\n"
        + "    fragColor = vec4(col, 1.0);\n}\n"

    function openShader(s) {
        const m = s ? library.get(library.rowOf(s)) : ({})
        slug = s || ""
        saved = { name: m.name || "", author: m.author || "", license: m.license || "",
                  description: m.description || "", code: s ? library.codeOf(s) : template }
        licenseTouched = true // no pre-fill while loading
        loading = true
        const ch = s ? library.channelsOf(s) : []
        channels = [0, 1, 2, 3].map(i => ch[i] ? { source: ch[i].source, filter: ch[i].filter, wrap: ch[i].wrap }
                                                : { source: "", filter: "linear", wrap: "repeat" })
        savedChannels = chJson(channels)
        name.text = saved.name; author.text = saved.author; license.text = saved.license
        description.text = saved.description; code.text = saved.code
        licenseTouched = saved.license !== ""
        parsedHeader = library.parseHeader(saved.code)
        loading = false
        previewUrl = ""; previewCode = ""; compiledCode = ""; errorLine = 0; errorText = ""; errors = []; lastOk = false; pendingSave = false
        compile()
        name.forceActiveFocus()
    }
    function compile() { compiling = true; pendingCode = code.text; pendingKey = code.text + typesOf(channels); library.compileDraft(code.text, channels) }
    property string pendingKey: ""
    property string pendingCode: ""
    function save() { pendingSave = true; compile() }
    function cancel() { if (dirty) discard.open(); else closed(slug) }

    Connections {
        target: library
        function onDraftCompiled(ok, url, line, text, src, types, errs) {
            if (!ed.visible || src + types !== ed.pendingKey) return // a stale result
            ed.compiling = false
            ed.compiledCode = src
            ed.compiledKey = ed.pendingKey
            ed.lastOk = ok
            ed.errorLine = ok ? 0 : line
            ed.errorText = ok ? "" : text
            ed.errors = (errs && errs.length) ? errs : (ok ? [] : [{ line: line, text: text }])
            ed.errorsOpen = ed.errors.length > 1
            if (ok) { ed.previewUrl = url; ed.previewCode = src; ed.askLively() } // a broken edit never blanks the preview
            ed.scrollToFirstIssue()
            if (ed.pendingSave) {
                ed.pendingSave = false
                const s = library.saveShader(ed.slug, { name: name.text, author: author.text, license: license.text,
                                                        description: description.text, channels: ed.channels }, code.text)
                if (s !== "") { ed.slug = s; ed.saved = { name: name.text, author: author.text, license: license.text,
                                                          description: description.text, code: code.text }
                                ed.savedChannels = ed.chJson(ed.channels); ed.closed(s) }
            }
        }
    }

    Rectangle { anchors.fill: parent; color: ui.bg }

    Row {
        id: head
        x: 20; y: 16; spacing: 10
        Label { text: name.text || (ed.slug ? (ed.saved.name || "") : qsTr("New shader")); font.bold: true; font.pixelSize: 17
                width: Math.min(implicitWidth, ed.width - 80) }
        Rectangle { visible: ed.dirty; width: 7; height: 7; radius: 3.5; color: ui.accent; anchors.verticalCenter: parent.verticalCenter }
    }
    Rectangle { x: 20; y: 50; width: parent.width - 40; height: 1; color: Qt.rgba(ui.muted.r, ui.muted.g, ui.muted.b, 0.25) }

    Column {
        id: fields
        x: 20; y: 62; width: parent.width - 40
        spacing: 10
        Row {
            width: parent.width; spacing: 10
            readonly property real w: (width - 20) / 3
            Field { id: name; objectName: "nameField"; width: parent.w; label: qsTr("Name"); KeyNavigation.tab: author
                    input.onTextEdited: ed.syncTag("name", text) }
            Field { id: author; objectName: "authorField"; width: parent.w; label: qsTr("Author"); KeyNavigation.tab: license; KeyNavigation.backtab: name
                    input.onTextEdited: ed.syncTag("author", text) }
            Field { id: license; objectName: "licenseField"; width: parent.w; label: qsTr("License (optional)"); KeyNavigation.tab: description; KeyNavigation.backtab: author
                    input.onTextEdited: { ed.licenseTouched = true; ed.syncTag("license", text) } }
        }
        Field { id: description; objectName: "descriptionField"; width: parent.width; label: qsTr("Description"); KeyNavigation.tab: code; KeyNavigation.backtab: license
                input.onTextEdited: ed.syncTag("description", text) }
    }

    Item {
        id: body
        anchors { left: parent.left; right: parent.right; top: fields.bottom; bottom: footer.top; margins: 20; topMargin: 14 }
        readonly property real previewW: Math.round(width * 0.36)

        Label { id: codeLabel; text: qsTr("Fragment shader"); smallCaps: true; dim: true }
        Rectangle {
            id: codeBox
            anchors { left: parent.left; top: codeLabel.bottom; topMargin: 6; bottom: results.top; bottomMargin: 10 }
            width: parent.width - body.previewW - 14
            color: ui.bg2; radius: theme.rounding; clip: true
            // The outline is drawn on top (codeOutline below): children paint over a
            // Rectangle's own border, and the square gutter covered its rounded corners.
            // Pointer over the pane: show the scroll bars for a moment.
            HoverHandler { id: paneHover; onHoveredChanged: if (hovered) { vbar.wake(); hbar.wake() } }
            Flickable {
                id: flick
                objectName: "codeFlick"
                anchors.fill: parent; anchors.margins: 1
                // Long lines: content grows with the text; the gutter overlay stays fixed in x.
                contentWidth: Math.max(width, code.x + Math.max(code.contentWidth, width - 50) + 16)
                contentHeight: code.contentHeight + 16 + 44 // room to scroll clear of the Compile button
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.HorizontalAndVerticalFlick
                QQC.ScrollBar.vertical: vbar
                QQC.ScrollBar.horizontal: hbar
                onContentYChanged: vbar.wake()
                onContentXChanged: hbar.wake()
                function ensureVisible(r) {
                    const pad = 8
                    const y = r.y, h = r.height
                    const maxY = Math.max(0, contentHeight - height)
                    if (y < contentY) contentY = Math.max(0, y)
                    else if (y + h + 60 > contentY + height) contentY = Math.min(maxY, y + h + 60 - height)
                    // The fixed gutter covers the left edge of the pane, so the text's
                    // visible area starts at its right edge, not at contentX.
                    const left = gutterLayer.width + pad
                    const x = code.x + r.x, w = Math.max(1, r.width)
                    const maxX = Math.max(0, contentWidth - width)
                    if (x < contentX + left) contentX = Math.max(0, x - left)
                    else if (x + w + 16 > contentX + width) contentX = Math.min(maxX, x + w + 16 - width)
                }
                // I-beam over the whole code pane (also below the last line); the gutter keeps the arrow.
                HoverHandler { objectName: "codeIBeam"; cursorShape: Qt.IBeamCursor }
                // A click below the last line puts the cursor there, like any code editor.
                TapHandler {
                    onTapped: (pt) => {
                        code.forceActiveFocus()
                        const p = code.mapFromItem(null, pt.scenePosition.x, pt.scenePosition.y)
                        code.cursorPosition = code.positionAt(p.x, p.y)
                    }
                }
                WheelHandler {
                    acceptedModifiers: Qt.ShiftModifier
                    onWheel: (ev) => {
                        const maxX = Math.max(0, flick.contentWidth - flick.width)
                        flick.contentX = Math.max(0, Math.min(maxX, flick.contentX - ev.angleDelta.y / 8))
                        ev.accepted = true
                    }
                }
                // Current line: a faint full-width band behind the cursor's line (also under
                // the gutter, see gutterLayer). Hidden while text is selected: the selection
                // already marks where you are.
                Rectangle {
                    objectName: "currentLineBand"
                    visible: ed.cursorLineShown
                    y: code.y + code.cursorRectangle.y
                    width: flick.contentWidth; height: code.lineH
                    color: ed.currentLineColor
                }
                // The focused item's line (errors list has focus): faint accent tint, behind the text.
                Rectangle {
                    objectName: "focusLineTint"
                    visible: ed.focusedLine > 0
                    y: code.y + (ed.focusedLine > 0 ? ed.lineY(ed.focusedLine) : 0)
                    width: flick.contentWidth; height: code.lineH
                    color: Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, 0.09)
                }
                // Error line: a faint red tint (the 2 px bar lives on the fixed gutter overlay).
                Repeater {
                    model: ed.upToDate ? ed.errorItems.filter(x => x.line > 0) : []
                    Rectangle {
                        required property var modelData
                        objectName: "errorLineTint"
                        y: code.y + ed.lineY(modelData.line); width: flick.contentWidth; height: code.lineH
                        color: Qt.rgba(theme.error.r, theme.error.g, theme.error.b, 0.08)
                    }
                }
                // Warning line: faint yellow tint; skipped when an error already owns the line.
                Repeater {
                    model: ed.upToDate ? ed.warningItems.filter(x => x.line > 0 && ed.errorLines.indexOf(x.line) < 0) : []
                    Rectangle {
                        required property var modelData
                        objectName: "warningLineTint"
                        y: code.y + ed.lineY(modelData.line); width: flick.contentWidth; height: code.lineH
                        color: Qt.rgba(theme.warning.r, theme.warning.g, theme.warning.b, 0.10)
                    }
                }
                // Likely line (no line from the compiler): a fainter tint; bar and label are in the overlay.
                Repeater {
                    model: ed.upToDate ? ed.likelyLines : []
                    Rectangle {
                        required property var modelData
                        objectName: "likelyLineTint"
                        y: code.y + ed.lineY(modelData); width: flick.contentWidth; height: code.lineH
                        color: Qt.rgba(theme.error.r, theme.error.g, theme.error.b, 0.05)
                    }
                }
                TextEdit {
                    id: code
                    objectName: "code"
                    x: 42; y: 8; width: Math.max(flick.width - 50, contentWidth)
                    readonly property real lineH: lineCount > 0 ? contentHeight / lineCount : 16
                    color: ui.fg; selectionColor: Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, 0.35)
                    font.family: theme.mono; font.pixelSize: 12
                    wrapMode: TextEdit.NoWrap
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    KeyNavigation.tab: compileBtn; KeyNavigation.backtab: description
                    onCursorRectangleChanged: flick.ensureVisible(cursorRectangle)
                    Keys.onPressed: (e) => {
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) {
                            ed.compile(); e.accepted = true
                        } else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                            // Tab stays focus-traversal (next field / Compile). Enter keeps
                            // the line's indent, and adds a level after '{'.
                            const pos = library.insertIndentedNewline(code.textDocument, code.selectionStart, code.selectionEnd)
                            if (pos >= 0) { code.cursorPosition = pos; e.accepted = true }
                        } else if (e.text === "}" && !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
                            const pos = library.insertCloseBrace(code.textDocument, code.cursorPosition)
                            if (pos >= 0) { code.cursorPosition = pos; e.accepted = true }
                        } else if (e.key === Qt.Key_H && (e.modifiers & Qt.ControlModifier)) {
                            ed.toggleHeatmap(); e.accepted = true
                        }
                    }
                    GlslHighlighter { objectName: "highlighter"; document: code.textDocument; colors: theme }
                    onTextChanged: { ed.applyHeader(); if (!ed.licenseTouched && !ed.parsedHeader.license) { const h = library.licenseHint(text); if (h) license.text = h } }
                }
            }
            // Gutter, 2 px bars and "likely here" stay fixed in x; they track vertical scroll.
            Item {
                id: gutterLayer
                objectName: "gutter"
                anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 1 }
                width: 34
                clip: true
                HoverHandler { objectName: "gutterArrow"; cursorShape: Qt.ArrowCursor } // on top of the code's I-beam
                Rectangle { anchors.fill: parent; color: ui.bg2 }
                Rectangle {
                    objectName: "currentLineGutter"
                    visible: ed.cursorLineShown
                    y: code.y + code.cursorRectangle.y - flick.contentY
                    width: parent.width; height: code.lineH
                    color: ed.currentLineColor
                }
                Column {
                    id: gutter
                    x: 0; y: code.y - flick.contentY; width: 34
                    Repeater {
                        model: code.lineCount
                        Label { required property int index; width: gutter.width - 8; height: code.lineH
                                horizontalAlignment: Text.AlignRight; text: index + 1; font.pixelSize: 11
                                color: ed.cursorLineShown && index === ed.cursorLine && !(ed.upToDate && (ed.errorLines.indexOf(index + 1) >= 0 || ed.warningLines.indexOf(index + 1) >= 0)) ? ui.fg
                                     : !ed.upToDate ? ui.muted
                                     : (ed.errorLines.indexOf(index + 1) >= 0 || ed.likelyLines.indexOf(index + 1) >= 0) ? theme.error
                                     : ed.warningLines.indexOf(index + 1) >= 0 ? theme.warning
                                     : ui.muted }
                    }
                }
                Repeater {
                    model: ed.upToDate ? ed.errorItems.filter(x => x.line > 0) : []
                    Rectangle {
                        required property var modelData
                        objectName: "errorLineBar"
                        x: 0; y: code.y + ed.lineY(modelData.line) - flick.contentY
                        width: 2; height: code.lineH; color: theme.error
                    }
                }
                Repeater {
                    model: ed.upToDate ? ed.warningItems.filter(x => x.line > 0 && ed.errorLines.indexOf(x.line) < 0) : []
                    Rectangle {
                        required property var modelData
                        objectName: "warningLineBar"
                        x: 0; y: code.y + ed.lineY(modelData.line) - flick.contentY
                        width: 2; height: code.lineH; color: theme.warning
                    }
                }
                Repeater {
                    model: ed.upToDate ? ed.likelyLines : []
                    Item {
                        required property var modelData
                        objectName: "likelyLineBar"
                        x: 0; y: code.y + ed.lineY(modelData) - flick.contentY
                        width: gutterLayer.width; height: code.lineH
                        Rectangle { width: 2; height: parent.height; color: theme.error; opacity: 0.5 }
                    }
                }
            }
            // "likely here" sits at the right of the visible pane so sideways scroll doesn't hide it.
            Repeater {
                model: ed.upToDate ? ed.likelyLines : []
                Label {
                    required property var modelData
                    objectName: "likelyHereLabel"
                    parent: codeBox
                    z: 1
                    anchors.right: parent.right; anchors.rightMargin: 12
                    y: 1 + code.y + ed.lineY(modelData) - flick.contentY
                    text: qsTr("likely here"); color: theme.error; opacity: 0.8; font.pixelSize: 10
                }
            }
            // Thin fading scroll bars: right edge, and bottom edge right of the gutter.
            CodeScrollBar {
                id: vbar
                objectName: "codeVBar"
                parent: codeBox
                z: 3
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 1 }
                anchors.topMargin: Math.max(1, theme.rounding - 2); anchors.bottomMargin: Math.max(1, theme.rounding - 2) // clear of the corners
            }
            CodeScrollBar {
                id: hbar
                objectName: "codeHBar"
                parent: codeBox
                z: 3
                anchors { left: gutterLayer.right; right: parent.right; bottom: parent.bottom; margins: 1; rightMargin: vbar.visible ? vbar.width + 1 : 1 }
            }
            // Clean rounded corners: mask whatever square content reaches them, then the outline.
            CornerMask { objectName: "codeCorners"; anchors.fill: parent; z: 4; radius: theme.rounding; fill: ui.bg }
            Rectangle {
                objectName: "codeOutline"
                anchors.fill: parent; z: 4
                color: "transparent"; radius: theme.rounding
                border.width: 1; border.color: code.activeFocus ? ui.accent : "transparent"
            }
                // Floats over the code, bottom-right. Secondary (Save is the only accent
        // button). Sized to its content; right-anchored and floating, so the longer
        // "Compiling…" grows it leftwards without shifting anything. Fades when
        // the text cursor sits on a line it covers.
        Rectangle {
            id: compileBtn
            objectName: "compileButton"
            readonly property bool enabled_: !ed.compiling
            anchors { right: parent.right; bottom: parent.bottom; margins: 10 }
            z: 2
            readonly property real cursorY: flick.y + code.y + code.cursorRectangle.y - flick.contentY
            readonly property bool covers: code.activeFocus && cursorY + code.cursorRectangle.height > y && cursorY < y + height
            width: 12 + cbLabel.implicitWidth + 8 + cbHint.implicitWidth + 12
            height: 28; radius: theme.rButton // a button: min(R, 4)
            color: theme.raisedBackground
            border.width: 1
            border.color: activeFocus || cbMouse.containsMouse ? ui.accent : Qt.rgba(ui.muted.r, ui.muted.g, ui.muted.b, 0.35)
            opacity: (enabled_ ? 1 : 0.6) * (covers && !activeFocus ? 0.6 : 1)
            activeFocusOnTab: false
            KeyNavigation.tab: ed.hasIssues ? errHead : slots.itemAt(0)
            KeyNavigation.backtab: code
            Keys.onReturnPressed: if (enabled_) ed.compile()
            Keys.onEnterPressed: if (enabled_) ed.compile()
            Keys.onSpacePressed: if (enabled_) ed.compile()
            TextMetrics { id: tmA; font: cbLabel.font; text: qsTr("Compile") }
            TextMetrics { id: tmB; font: cbLabel.font; text: qsTr("Compiling…") }
            Label { id: cbLabel; x: 12; anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: 12; color: ui.fg
                    text: ed.compiling ? qsTr("Compiling…") : qsTr("Compile") }
            Label { id: cbHint; anchors { left: cbLabel.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
                    text: "ctrl+↵"; font.pixelSize: 11; dim: true }
            MouseArea { id: cbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: compileBtn.enabled_ ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: if (compileBtn.enabled_) ed.compile() }
        }
        }
        // Compile result: full width under everything, flat on the background.
        // OK / compiling / not compiled is one quiet line. With errors: a summary
        // header ("3 errors · first at line 12", ▾ to collapse), a 1 px divider and
        // fixed 25 px rows (gutter-style number + one elided message). The focused
        // row's full message shows in the hint row. Up to 25% of the page, then scrolls.
        Item {
            id: results
            objectName: "results"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            readonly property real rowH: 25
            readonly property real maxH: Math.max(headH + 1 + rowH * 2, Math.round(body.height * 0.25))
            readonly property real headH: 32
            height: !ed.hasIssues || !ed.errorsOpen ? headH + 1
                  : Math.min(maxH, headH + 1 + errList.contentHeight)
            // Header row: status on the left (aligned with the code pane), the
            // Compile action on the right (aligned with the channels column).
            Label {
                id: quiet
                objectName: "compileStatus"
                visible: !ed.hasIssues
                width: parent.width; height: results.headH; verticalAlignment: Text.AlignVCenter
                font.pixelSize: 12; dim: true
                text: ed.compiling ? qsTr("Compiling…") : ed.upToDate ? qsTr("Compiled · 0 errors") : qsTr("Not compiled")
            }
            FocusScope {
                id: errHead
                objectName: "errorsHeader"
                visible: ed.hasIssues
                width: parent.width; height: results.headH
                activeFocusOnTab: false
                KeyNavigation.tab: ed.errorsOpen ? errList : slots.itemAt(0); KeyNavigation.backtab: compileBtn
                Keys.onReturnPressed: ed.errorsOpen = !ed.errorsOpen
                Keys.onEnterPressed: ed.errorsOpen = !ed.errorsOpen
                Keys.onSpacePressed: ed.errorsOpen = !ed.errorsOpen
                Rectangle { anchors.fill: parent; anchors.leftMargin: -6; color: "transparent"; radius: theme.rButton
                            border.width: errHead.activeFocus ? 1 : 0; border.color: ui.accent }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Label {
                        id: summary
                        width: Math.min(implicitWidth, errHead.width - toggle.width - 8)
                        font.pixelSize: 12
                        text: ed.errorSummary
                    }
                    Label { id: toggle; text: ed.errorsOpen ? "▾" : "▸"; dim: true; font.pixelSize: 12 }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ed.errorsOpen = !ed.errorsOpen }
            }
            Rectangle { visible: ed.hasIssues; y: results.headH; width: parent.width; height: 1
                        color: Qt.rgba(ui.muted.r, ui.muted.g, ui.muted.b, 0.25) }
            ListView {
                id: errList
                objectName: "errorList"
                visible: ed.hasIssues && ed.errorsOpen
                anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: results.headH + 1; bottom: parent.bottom }
                clip: true
                spacing: 0
                boundsBehavior: Flickable.StopAtBounds
                model: ed.hasIssues ? ed.errors : []
                currentIndex: 0
                activeFocusOnTab: false
                KeyNavigation.tab: slots.itemAt(0); KeyNavigation.backtab: errHead
                Keys.onReturnPressed: if (ed.errors[currentIndex]) ed.gotoLine(ed.lineOf(ed.errors[currentIndex]))
                Keys.onEnterPressed: if (ed.errors[currentIndex]) ed.gotoLine(ed.lineOf(ed.errors[currentIndex]))
                // The focused row (and only it) expands in place: full message, wrapped
                // (max 4 lines, tooltip for the rest), and the source line under it.
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                Keys.onEscapePressed: code.forceActiveFocus()
                Keys.onPressed: (e) => { if (e.key === Qt.Key_Question) { edKeys.open("editor"); e.accepted = true } }
                delegate: Item {
                    id: errRow
                    required property var modelData
                    required property int index
                    readonly property bool focused: errList.activeFocus && ListView.isCurrentItem
                    readonly property string source: modelData.line > 0 ? ed.sourceLine(modelData.line) : ""
                    width: errList.width
                    height: focused ? Math.max(results.rowH, 4 + msg.height + (src.visible ? 6 + src.height + 8 : 3)) : results.rowH
                    clip: true
                    Behavior on height { enabled: theme.animations; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                    onHeightChanged: if (focused) errList.positionViewAtIndex(index, ListView.Contain)
                    Rectangle { anchors.fill: parent; visible: errRow.focused
                                color: Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, 0.12) }
                    Rectangle { visible: errRow.focused; width: 2; height: parent.height; color: ui.accent }
                    // Same column as the code gutter: right-aligned 11 px mono, top-aligned.
                    Label {
                        id: num
                        width: 26; y: 4; height: 18; verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignRight
                        text: errRow.modelData.line > 0 ? errRow.modelData.line : "–"
                        color: ed.isWarning(errRow.modelData) ? theme.warning : theme.error; font.pixelSize: 11
                    }
                    Label {
                        id: msg
                        objectName: "errorMessage"
                        x: 56; y: 4; width: parent.width - 56 - 12
                        text: errRow.modelData.text
                        font.pixelSize: 12
                        lineHeightMode: Text.FixedHeight; lineHeight: 18
                        wrapMode: errRow.focused ? Text.WrapAtWordBoundaryOrAnywhere : Text.NoWrap
                        maximumLineCount: errRow.focused ? 4 : 1
                        color: errRow.focused ? ui.fg : ui.muted
                        QQC.ToolTip.visible: errRow.focused && truncated
                        QQC.ToolTip.text: errRow.modelData.text
                        QQC.ToolTip.delay: 400
                    }
                    Label {
                        id: src
                        objectName: "errorSource"
                        // No line: the guess (or "no line is known") and a short hint.
                        visible: errRow.focused && (errRow.modelData.line > 0 || !!errRow.modelData.note)
                        x: 56; y: msg.y + msg.height + 6; width: parent.width - 56 - 12
                        wrapMode: Text.WordWrap
                        text: errRow.modelData.line > 0 ? errRow.modelData.line + " │ " + errRow.source
                            : (errRow.modelData.note || "") + (errRow.modelData.hint ? "\n" + errRow.modelData.hint : "")
                        font.pixelSize: 11; dim: true
                    }
                    MouseArea { anchors.fill: parent; cursorShape: ed.lineOf(errRow.modelData) > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: { errList.currentIndex = errRow.index; ed.gotoLine(ed.lineOf(errRow.modelData)) } }
                }
            }
        }

        Label { id: prevLabel; x: codeBox.width + 14; text: qsTr("Preview · last good compile"); smallCaps: true; dim: true
                width: body.previewW }
        Rectangle {
            id: previewBox
            x: codeBox.width + 14
            anchors { top: prevLabel.bottom; topMargin: 6 }
            width: body.previewW
            // Shrinks so the four channel slots always fit above the results pane.
            height: Math.max(40, Math.min(Math.round(width * 0.9), results.y - 14 - y - 14 - chBlock.height))
            color: ui.bg2; radius: theme.rounding; clip: true
            ShaderView {
                id: preview
                anchors.centerIn: parent
                // With the heatmap on, the preview keeps the heatmap's 16:9 so the
                // overlay lines up at any window size.
                width: ed.heatmap ? Math.min(parent.width, Math.round(parent.height * 16 / 9)) : parent.width
                height: ed.heatmap ? Math.min(parent.height, Math.round(parent.width * 9 / 16)) : parent.height
                source: ed.visible ? ed.previewUrl : ""
                channels: ed.previewChannels
                quality: 0.6
                fps: 30
                running: ed.visible
            }
            Image {
                objectName: "heatmap"
                id: heat
                anchors.fill: preview
                visible: ed.heatmap && ed.previewUrl != ""
                source: visible && ed.previewLively >= 0 ? library.heatmapOf(ed.previewCode) : ""
                smooth: false; cache: false
                retainWhileLoading: true // no blank frame while it re-renders
                // Re-rendered at the overlay's size after a resize settles (debounced),
                // so it never stays at a stale size. generation counts renders (tests).
                property size renderSize: Qt.size(0, 0)
                property int generation: 0
                sourceSize: renderSize
                onStatusChanged: if (status === Image.Ready) generation++
                onWidthChanged: heatResize.restart()
                onHeightChanged: heatResize.restart()
                onVisibleChanged: if (visible) heatResize.restart()
                Timer {
                    id: heatResize
                    interval: 120
                    onTriggered: if (heat.width > 0 && heat.height > 0) heat.renderSize = Qt.size(Math.round(heat.width), Math.round(heat.height))
                }
            }
            Label {
                objectName: "heatmapLabel"
                visible: ed.heatmap && ed.previewUrl != ""
                anchors { left: parent.left; bottom: parent.bottom; margins: 6 }
                text: ed.previewLively >= 0 ? qsTr("lively") + ":" + ed.previewLively + "% · " + qsTr("red = static")
                                            : qsTr("measuring…")
                font.pixelSize: 11
                style: Text.Outline; styleColor: Qt.rgba(0, 0, 0, 0.6)
            }
            Label { anchors.centerIn: parent; visible: ed.previewUrl == ""; text: ed.compiling ? qsTr("Preparing…") : qsTr("Not compiled")
                    dim: true; font.pixelSize: 11 }
        }
    }

    // CHANNELS: four slots stacked under the preview (one per row, so labels fit).
    Item {
        id: chBlock
        parent: body
        x: codeBox.width + 14
        y: previewBox.y + previewBox.height + 14
        width: body.previewW
        height: chLabel.height + 6 + 4 * 40 + 3 * 6
        Label { id: chLabel; text: qsTr("Channels"); smallCaps: true; dim: true }
        Grid {
            y: chLabel.height + 6
            columns: 1; spacing: 6
            Repeater {
                id: slots
                model: 4
                Rectangle {
                    required property int index
                    readonly property var info: ed.previewChannels[index]
                    width: chBlock.width; height: 40
                    color: ui.bg2; radius: theme.rounding
                    border.width: activeFocus || (picker.visible && picker.slot === index) ? 1 : 0; border.color: ui.accent
                    activeFocusOnTab: false
                    KeyNavigation.tab: index < 3 ? slots.itemAt(index + 1) : saveBtn
                    KeyNavigation.backtab: index > 0 ? slots.itemAt(index - 1) : compileBtn
                    Keys.onReturnPressed: ed.openPicker(index, this)
                    Keys.onEnterPressed: ed.openPicker(index, this)
                    Keys.onSpacePressed: ed.openPicker(index, this)
                    Rectangle {
                        id: thumb
                        x: 6; anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30; color: ui.bg; radius: Math.min(theme.rounding, 4); clip: true
                        border.width: info.source ? 0 : 1; border.color: Qt.rgba(ui.muted.r, ui.muted.g, ui.muted.b, 0.4)
                        Image { anchors.fill: parent; visible: !!info.source; source: info.source ? info.url : ""
                                fillMode: Image.PreserveAspectCrop; sourceSize: Qt.size(80, 80); smooth: info.filter !== "nearest" }
                        Label { anchors.centerIn: parent; visible: !info.source; text: "+"; dim: true }
                    }
                    Column {
                        anchors { left: thumb.right; leftMargin: 8; right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Label { width: parent.width; text: "iChannel" + index; smallCaps: true; dim: true; font.pixelSize: 9 }
                        Label { width: parent.width; text: info.label || ""; font.pixelSize: 11; dim: !info.source }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { parent.forceActiveFocus(); ed.openPicker(index, parent) } }
                }
            }
        }
    }
    function openPicker(i, item) {
        const p = item.mapToItem(ed, 0, item.height + 4)
        picker.open(i, channels[i], p.x - 60, p.y)
    }
    function pickerFor(i) { slots.itemAt(i).forceActiveFocus(); openPicker(i, slots.itemAt(i)) }
    ChannelPicker {
        id: picker
        objectName: "picker"
        z: 10
        onPicked: (i, v) => {
            const c = ed.channels.slice()
            c[i] = { source: v.source, filter: v.filter, wrap: v.wrap }
            ed.channels = c
            // Sampler type changes need a recompile; filter/wrap don't.
            ed.compile()
        }
        onVisibleChanged: if (!visible && slot >= 0 && slots.itemAt(slot)) slots.itemAt(slot).forceActiveFocus()
    }

    Rectangle {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 54
        color: ui.bg
        Rectangle { width: parent.width; height: 1; color: ui.bg2 }
        // Hint row: keys only, one line.
        Hint {
            id: footLeft
            x: 20; anchors.verticalCenter: parent.verticalCenter
            width: footRight.x - 20 - 16
            singleLine: true
            keys: ed.hasIssues && ed.errorsOpen
                  ? [["↵", qsTr("jump to line")], ["↑↓", ed.errorItems.length ? qsTr("next error") : qsTr("next warning")], ["tab", qsTr("leave")], ["?", qsTr("keys")]]
                  : [["esc", qsTr("cancel")], ["ctrl+h", ed.heatmap ? qsTr("hide heatmap") : qsTr("heatmap")]]
        }
        Row {
            id: footRight
            anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 16
            Label { visible: ed.broken && ed.width >= 560; text: qsTr("Saves as draft"); dim: true; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
            Button { id: saveBtn; objectName: "saveButton"; primary: true; text: qsTr("Save"); onClicked: ed.save()
                     KeyNavigation.tab: name; KeyNavigation.backtab: slots.itemAt(3) }
        }
    }

    function lineY(n) {
        // y of line n (1-based) inside the TextEdit
        let pos = 0
        for (let i = 1; i < n; ++i) { const k = code.text.indexOf("\n", pos); if (k < 0) break; pos = k + 1 }
        return code.positionToRectangle(pos).y
    }


    function lineVisible(n) {
        if (n <= 0 || !code.lineH) return false
        const y = code.y + lineY(n)
        return y >= flick.contentY && y + code.lineH <= flick.contentY + flick.height
    }
    // After compile: bring the first error (else warning / likely line) into view,
    // comfortably inset, without moving the cursor or taking focus. Skip if already visible.
    function scrollToLine(n) {
        if (n <= 0) return
        if (lineVisible(n)) return
        const pad = Math.round(Math.max(code.lineH * 2, 24))
        const y = code.y + lineY(n)
        const maxY = Math.max(0, flick.contentHeight - flick.height)
        if (y < flick.contentY + pad)
            flick.contentY = Math.max(0, y - pad)
        else
            flick.contentY = Math.min(maxY, y + code.lineH + pad - flick.height)
    }
    function scrollToFirstIssue() {
        const firstErr = errorItems.find(x => x.line > 0)
        const firstWarn = warningItems.find(x => x.line > 0)
        const n = firstErr ? firstErr.line : (firstWarn ? firstWarn.line : (likelyLines.length ? likelyLines[0] : 0))
        scrollToLine(n)
    }

    KeySheet { id: edKeys; objectName: "editorKeys"; z: 20; fallback: errList }

    Confirm {
        id: discard
        title: qsTr("Discard changes?")
        line: qsTr("Your edits aren't saved.")
        detail: ""
        actionText: qsTr("Discard")
        cancelText: qsTr("Keep editing")
        hintAction: qsTr("discard")
        destructive: true // edits are lost
        onAccepted: ed.closed(ed.slug)
        onCanceled: code.forceActiveFocus()
    }

    Keys.onPressed: (e) => {
        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.ControlModifier)) ed.compile()
        else if (e.key === Qt.Key_S && (e.modifiers & Qt.ControlModifier)) ed.save()
        else if (e.key === Qt.Key_H && (e.modifiers & Qt.ControlModifier)) ed.toggleHeatmap()
        else if (e.key === Qt.Key_Escape) ed.cancel()
        else return
        e.accepted = true
    }
}

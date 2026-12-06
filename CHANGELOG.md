# Changelog

## Unreleased

## 0.3.1

- Grid: live previews pause while the window is minimised or hidden. Corner rounding follows Hyprland's `configreloaded` events on socket2 instead of a `hyprctl` every second (a slower poll remains if the socket isn't there).
- Grid: hover previews resume where they left off in the same session. The resume time is kept on the list, not in a per-card copy, and is also saved when a playing card is recycled.
- Grid: when a hover preview stops, the card freezes on that last frame for the rest of the session. The still is a card-sized grab, kept on the list next to the resume time (LRU of 64, not written to disk). The live view stays up until the grab is ready, so the old thumbnail never flashes; a recycled card shows the same still when it comes back.
- Sixteen new examples ported from Gökay Aydoğan's [GLSL Studies](https://github.com/gokayfem/glsl-studies) (MIT): water, wings, scales, gems and optics, twenty-two examples in all. Their licence and third-party notices are installed with the package. Examples you deleted or put in the Trash stay there.
- README: a short pitch at the top (what you can do, what you need, how it renders) and a fresh start-page screenshot.
- Editor: after a compile, the first error (or warning) line is scrolled into view, with a little room around it, without moving the cursor. Warnings from glslang are listed after the errors, with a yellow (`color3`) 2 px bar, gutter and faint tint; a line with both keeps the red error mark. Long lines can be scrolled sideways; the gutter and the bars stay put.
- Build: Shady no longer uses Qt's private Gui headers, so a Qt minor-version bump on Arch won't crash an already-installed binary. The startup line still names your GPU (OpenGL renderer string, or the Vulkan device name when built with Vulkan headers, looked up through the public QVulkanInstance::getInstanceProcAddr rather than QVulkanFunctions, which is private-versioned in Qt 6.12). QML is precompiled to bytecode only, so no Qt private API is linked at all and the binary is about 1.6 MB smaller.
- Editor: opening a short shader after scrolling a long one (over 10 000 characters) no longer leaves its top lines blank. Qt 6.12 draws only the visible lines of a long text and lost the ones above when the text was replaced; the editor now always draws the whole shader.
- Editor: Home and ← from the end of a long line scroll all the way back to the left, with the cursor clear of the line numbers.
- Editor: the text (I-beam) pointer over the whole code pane and over every field including its padding; the line numbers keep the arrow. Clicking below the last line puts the cursor there.
- Testing: scripts/isolated-session.sh runs a command on a private D-Bus that can't start desktop services, so a test run no longer leaves "Process crashed: xdg-desktop-portal-hyprland" or AT-SPI warnings behind (same script as OmaEar's).
- Editor: the code pane's rounded corners stay clean; the line numbers and line tints no longer poke out of them, also after a rounding change.
- Editor: the text (I-beam) and pointing-hand pointers work again; a window-wide mouse-back-button catcher was hiding them.
- Editor: a subtle band marks the current line (full width, also when scrolled sideways; hidden while text is selected), and its line number is brighter.
- Editor: thin scroll bars, vertical and sideways, appear on scroll or hover and fade after about a second (no fade with reduced motion).
- Editor: typing in Name, Author, License or Description updates an existing `// @name`-style line in the leading comment. A missing line is never added; one undo step per typed run.
- Viewer: CRT finish per shader. PgUp/PgDn change it live in 10% steps with a centred badge, and it's saved in that shader's `shader.toml`; shaders you haven't changed follow the Settings default. The bottom hint row shows `pg↑↓ crt` when it fits beside the name (wider windows and fullscreen).
- Editor: long shaders (over 10 000 characters, e.g. Beetle Wing Cases) no longer leave lines blank further down when the first frame beat our whole-document switch; every line is drawn on every open, without selecting first.
- Grid: leaving a live card no longer prints `grabToImage: item has no QML engine` when the card goes away before the freeze-frame grab runs (tab switch, scrolling the grid, closing the window). The last-frame still still freezes on a normal leave.
- Viewer: the bottom caption now includes the shader's CRT finish (`crt:50%`, or `crt:off`), and it follows PgUp/PgDn live.
- Editor: Enter keeps the line's indent (tabs, 2 spaces or 4 spaces, detected from the file; 4 spaces if unclear) and adds a level after `{`. Enter inside `{|}` opens a body line; `}` on a blank indented line steps back one level. Tab still moves to the next field.

## 0.3.0

- CRT finish: a 0–100% slider in Settings (`,` → CRT finish, ←/→ to adjust) instead of on/off. Scanlines, a pixel-snapped aperture grille and glow, viewer only, no extra cost at 0%; 100% is loud on purpose. An old `crt = true` becomes 50%; `SHADY_CRT=0–100` overrides it for one run.
- Theme shapes: corners follow Hyprland's live rounding (card previews too), theme colours are re-read every second, and confirm dialogs follow Omarchy's style (Cancel first, a short red or accent verb, Enter/arrows/Esc).
- Theme tints are now worked out in OKLCH from your live colours, so lighter and darker surfaces keep their hue (blues stay blue, yellows don't glow).
- Grid motion: the keyboard highlight glides between cards and the focused card lifts with a soft shadow.
- Empty state: the sunglasses get rounded when Hyprland corners are rounded.
- Dialogs and status lines put shader names in curly quotes; the Trash dialog mirrors Delete.
- Builds cleanly on newer Qt (no more -Wunused-result warnings); a failed write in the compiler now says "Could not write <path>".
- New example: Pixel Arcade, a bouncing pixel-art invader over a banded sunset; looks good with the CRT finish.
- dev-install.sh builds incrementally (kept build tree plus ccache when installed); `--clean` forces a full rebuild.
- Live view: the caption now fades in quickly (180 ms) and fades out slowly (1.8 s, ease-out).
- Key sheet: the section you opened it from (browse, viewer, editor, organize, trash) gets a short accent highlight that holds 0.6 s and eases out over 1.6 s; the viewer caption hides while the sheet is open.

- Burn-in protection for screensaver use. New `--screensaver` launch flag (fullscreen viewer).
  In screensaver mode and whenever the viewer is fullscreen the whole output slowly orbits
  a few pixels (2–5 px, one turn per 5 min, overscanned so edges never show) with a gentle
  brightness (3–6 %) and hue wobble; stronger for shaders with a low liveliness score.
  Updated once a second, so it costs nothing on slow machines. Settings (`,`) → Burn-in protection turns it off.
- Liveliness score: each shader is rendered off-screen in the background (90 s of shader time at
  1 fps, 160×90, faster than realtime) and the share of pixels that ever change is shown as
  `lively:87%` on cards and in the viewer caption. Cached by source, so it runs once per version.
- Editor: `ctrl+h` shows a burn-in heatmap over the preview (red = pixels that never change).
- Editor: GLSL syntax colours from your theme (keywords, types, numbers, built-ins and Shadertoy uniforms, preprocessor lines, comments), following theme changes live. The line a compile error points to gets a faint red tint.
- Examples stay current: on startup, examples you haven't edited are updated to the version Shady ships (including libraries from 0.1.x and 0.2.0, so the new Crouwel colours arrive), and examples added in a release appear for existing users. Edited examples and fields you changed are left alone; examples you deleted or put in the Trash stay there.

## 0.2.0

- Shader metadata header: `// @name`, `@author`, `@description`, `@license` (also `Name:` etc.) fill in the editor's fields when you paste or edit.
- New example: Crouwel's New Alphabet, glyphs after Wim Crouwel drawn on a grid in colours from the whole spectrum.
- Click a card to run it; hover shows the star and trash buttons with tooltips.
- Viewer: a centred badge shows name, author, description and keys when a shader starts, and the setting you changed (quality, fps, auto-adapt). No bottom bar.
- Key hints on every screen, lower case and written as `key:action`; `?` lists every key and mouse action.
- The mouse back button works like `esc`.
- I-beam pointer over text fields.

## 0.1.1

- Packaging: the QML module is compiled into the binary; the package ships the .desktop file, icon and license. One-line installer.

## 0.1.0

First release.

- Shader list with star, hide, multi-select, Trash and undo; four example shaders on first run.
- Viewer with per-shader quality and fps, auto-adapt and a too-heavy pause.
- Editor with live preview, iChannels (built-in textures or your own images), and every compile error listed and linked to its line.
- First-run benchmark sets sensible defaults; software rendering starts at the minimum.
- Follows the Omarchy theme live. English and Danish.

#pragma once
// Editor auto-indent: detect a shader's indent unit and insert a newline
// (or a closing brace) the way a regular code editor would.
#include <QString>

class QTextDocument;

namespace Indent
{
// Tabs, 2 spaces or 4 spaces, from the file's already-indented lines.
// No indented lines, or a mix of tabs and spaces: 4 spaces.
QString unitOf(const QString &text);

// Replace [from, to) with a newline plus the current line's leading whitespace,
// plus one extra indent unit if the trimmed text before the cursor ends with '{'.
// If the character after the cursor is '}', a middle line is opened for the
// body and '}' stays at the outer indent. One undo step. Returns the new cursor
// position, or -1 if doc is null.
int insertNewline(QTextDocument *doc, int from, int to);

// If the cursor's line is only whitespace of at least one indent unit, dedent
// by one unit and insert '}'. One undo step. Returns the new cursor position,
// or -1 if the line shouldn't change (the editor should type '}' itself).
int insertCloseBrace(QTextDocument *doc, int pos);
}

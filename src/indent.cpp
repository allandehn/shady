#include "indent.h"
#include <QTextCursor>
#include <QTextDocument>

namespace Indent
{
QString unitOf(const QString &text)
{
    int tabs = 0, two = 0, four = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        int i = 0;
        while (i < line.size() && (line[i] == u' ' || line[i] == u'\t')) ++i;
        if (i == 0 || i == line.size()) continue; // unindented, or whitespace only
        const QString lead = line.left(i);
        if (lead.contains(u' ') && lead.contains(u'\t')) continue; // messy line
        if (lead.contains(u'\t')) {
            ++tabs;
            continue;
        }
        if (i % 4 == 0) ++four;
        if (i % 2 == 0 && i % 4 != 0) ++two;
    }
    if (tabs && (two || four)) return QString(4, u' '); // mixed, ambiguous
    if (tabs) return QString(1, u'\t');
    if (two) return QString(2, u' ');
    if (four) return QString(4, u' ');
    return QString(4, u' ');
}

static int lineStart(const QString &t, int pos)
{
    const int i = t.lastIndexOf(QLatin1Char('\n'), pos - 1);
    return i < 0 ? 0 : i + 1;
}

int insertNewline(QTextDocument *doc, int from, int to)
{
    if (!doc) return -1;
    const QString t0 = doc->toPlainText();
    from = qBound(0, from, t0.size());
    to = qBound(0, to, t0.size());
    if (from > to) std::swap(from, to);
    QTextCursor c(doc);
    c.setPosition(from);
    if (to != from) c.setPosition(to, QTextCursor::KeepAnchor);
    c.beginEditBlock();
    if (to != from) c.removeSelectedText();
    const int pos = c.position();
    const QString t = doc->toPlainText();
    const int start = lineStart(t, pos);
    int leadEnd = start;
    while (leadEnd < pos && (t[leadEnd] == u' ' || t[leadEnd] == u'\t')) ++leadEnd;
    const QString lead = t.mid(start, leadEnd - start);
    const QString before = t.mid(leadEnd, pos - leadEnd);
    const bool extra = before.trimmed().endsWith(u'{');
    const QChar next = pos < t.size() ? t[pos] : QChar();
    const QString unit = extra ? unitOf(t) : QString();
    QString insert = QLatin1Char('\n') + lead + unit;
    int cursor = pos + insert.size();
    if (extra && next == u'}')
        insert += QLatin1Char('\n') + lead; // '}' stays after this, at the outer indent
    c.insertText(insert);
    c.endEditBlock();
    return cursor;
}

int insertCloseBrace(QTextDocument *doc, int pos)
{
    if (!doc) return -1;
    const QString t = doc->toPlainText();
    pos = qBound(0, pos, t.size());
    const int start = lineStart(t, pos);
    int eol = t.indexOf(QLatin1Char('\n'), start);
    if (eol < 0) eol = t.size();
    const QString line = t.mid(start, eol - start);
    if (!line.trimmed().isEmpty()) return -1;
    const QString unit = unitOf(t);
    if (unit.isEmpty() || line.size() < unit.size() || !line.endsWith(unit)) return -1;
    QTextCursor c(doc);
    c.setPosition(start);
    c.setPosition(eol, QTextCursor::KeepAnchor);
    c.beginEditBlock();
    c.insertText(line.left(line.size() - unit.size()) + QLatin1Char('}'));
    c.endEditBlock();
    return c.position();
}
}

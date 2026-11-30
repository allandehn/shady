#include <QSet>
#include "compiler.h"
#include <functional>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

static const char kWrapperVersion[] = "shady-wrap-2";

// Uniform layout must match ShaderView.qml's ShaderEffect properties.
static const char kPrefix[] =
    "#version 440\n"
    "layout(location = 0) in vec2 qt_TexCoord0;\n"
    "layout(location = 0) out vec4 qt_FragColor;\n"
    "layout(std140, binding = 0) uniform buf {\n"
    "    mat4 qt_Matrix;\n"
    "    float qt_Opacity;\n"
    "    float iTime;\n"
    "    float iTimeDelta;\n"
    "    int iFrame;\n"
    "    vec3 iResolution;\n"
    "    vec4 iMouse;\n"
    "    vec4 iDate;\n"
    "    vec3 shady_chres0;\n"
    "    vec3 shady_chres1;\n"
    "    vec3 shady_chres2;\n"
    "    vec3 shady_chres3;\n"
    "};\n"
    "layout(binding = 1) uniform sampler2D iChannel0;\n"
    "layout(binding = 2) uniform sampler2D iChannel1;\n"
    "layout(binding = 3) uniform sampler2D iChannel2;\n"
    "layout(binding = 4) uniform sampler2D iChannel3;\n"
    "#define iChannelResolution vec3[4](shady_chres0, shady_chres1, shady_chres2, shady_chres3)\n"
    // 3D channels: a 32^3 volume stored as an 8x4 atlas of 32x32 slices.
    "vec4 shadySlice(sampler2D s, vec2 xy, float z) {\n"
    "    z = mod(z, 32.0);\n"
    "    vec2 cell = vec2(mod(z, 8.0), floor(z / 8.0));\n"
    "    vec2 t = clamp(xy * 32.0, 0.5, 31.5);\n"
    "    return textureLod(s, (cell * 32.0 + t) / vec2(256.0, 128.0), 0.0);\n"
    "}\n"
    "vec4 shadyTex3D(sampler2D s, vec3 p) {\n"
    "    vec3 q = p * 32.0 - 0.5;\n"
    "    float z0 = floor(q.z);\n"
    "    vec2 xy = fract(p.xy);\n"
    "    return mix(shadySlice(s, xy, z0), shadySlice(s, xy, z0 + 1.0), q.z - z0);\n"
    "}\n"
    "vec4 shadyTex3DLod(sampler2D s, vec3 p, float l) { return shadyTex3D(s, p); }\n"
    "#define texture2D texture\n"
    "#define textureCube texture\n"
    "#define texture2DLod textureLod\n";

static const char kSuffix[] =
    "\nvoid main()\n"
    "{\n"
    "    vec2 fragCoord = vec2(qt_TexCoord0.x, 1.0 - qt_TexCoord0.y) * iResolution.xy;\n"
    "    vec4 c = vec4(0.0, 0.0, 0.0, 1.0);\n"
    "    mainImage(c, fragCoord);\n"
    "    qt_FragColor = vec4(c.rgb, 1.0) * qt_Opacity;\n"
    "}\n";

Compiler::Compiler(const QString &cacheDir, QObject *parent) : QObject(parent), m_dir(cacheDir)
{
    QDir().mkpath(m_dir);
}

Compiler::~Compiler()
{
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(1000);
    }
}

QString Compiler::wrap(const QString &user, int *prefixLines, const QString &types)
{
    QString code = user;
    for (int c = 0; c < 4 && c < types.size(); ++c) {
        if (types[c] != u'3') continue;
        // Mechanical: texture(iChannelN, vec3) -> shadyTex3D(iChannelN, vec3)
        code.replace(QRegularExpression(QStringLiteral("\\btextureLod\\s*\\(\\s*iChannel%1\\b").arg(c)),
                     QStringLiteral("shadyTex3DLod(iChannel%1").arg(c));
        code.replace(QRegularExpression(QStringLiteral("\\btexture\\s*\\(\\s*iChannel%1\\b").arg(c)),
                     QStringLiteral("shadyTex3D(iChannel%1").arg(c));
    }
    // WebGL-isms that desktop GLSL 440 rejects: precision qualifiers.
    static const QRegularExpression precision(QStringLiteral("^\\s*precision\\s+\\w+\\s+\\w+\\s*;"),
                                              QRegularExpression::MultilineOption);
    code.replace(precision, QString());
    // Names GLSL 4.x reserves but WebGL allows: rename mechanically.
    static const QRegularExpression reserved(
        QStringLiteral("\\b(sample|input|output|filter|active|common|partition|resource)\\b"));
    code.replace(reserved, QStringLiteral("\\1_"));
    const QString prefix = QString::fromLatin1(kPrefix);
    if (prefixLines) *prefixLines = prefix.count(u'\n') + 1; // + the #line directive
    // #line makes glslang report the user's own line numbers.
    return prefix + QStringLiteral("#line 1\n") + code + QString::fromLatin1(kSuffix);
}

QString Compiler::hashOf(const QString &user, const QString &types)
{
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(kWrapperVersion);
    h.addData(types.toLatin1());
    h.addData(user.toUtf8());
    return QString::fromLatin1(h.result().toHex().left(20));
}

QString Compiler::qsbTool()
{
    const QString env = qEnvironmentVariable("SHADY_QSB");
    if (!env.isEmpty()) return env;
    for (auto loc : {QLibraryInfo::BinariesPath, QLibraryInfo::LibraryExecutablesPath}) {
        const QString p = QLibraryInfo::path(loc) + QStringLiteral("/qsb");
        if (QFileInfo(p).isExecutable()) return p;
    }
    const QString p = QStandardPaths::findExecutable(QStringLiteral("qsb6"));
    return p.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("qsb")) : p;
}

QString Compiler::pathFor(const QString &user, const QString &types) const
{
    return m_dir + u'/' + hashOf(user, types) + QStringLiteral(".qsb");
}

QString Compiler::cachedPath(const QString &user, const QString &types) const
{
    const QString p = pathFor(user, types);
    return QFileInfo::exists(p) ? p : QString();
}

CompileResult Compiler::parseErrors(const QString &log, int prefixLines)
{
    CompileResult r;
    // glslang/qsb: "ERROR: <file>:LINE: ..." or "WARNING: <file>:LINE: ...";
    // qsb may prefix a line ("Shader baking failed: WARNING: :1: ...").
    static const QRegularExpression re(QStringLiteral("(ERROR|WARNING):\\s*[^:\\n]*:(\\d+):\\s*([^\\n]*)"));
    static const QRegularExpression empty(QStringLiteral("^''\\s*:\\s*"));
    QSet<QString> seen;
    QVariantList errors, warnings;
    for (auto it = re.globalMatch(log); it.hasNext();) {
        const auto m = it.next();
        const bool warn = m.captured(1) == QLatin1String("WARNING");
        int line = m.captured(2).toInt();
        // With #line 1 the number is already the user's; guard against
        // errors inside the hidden wrapper.
        if (line > 100000) line -= prefixLines;
        line = std::max(line, 0);
        // "'' :  syntax error, ..." -> "syntax error, ..."; "'foo' : undeclared" keeps the name.
        QString msg = m.captured(3).trimmed();
        msg.remove(empty);
        msg = msg.simplified();
        if (msg == QLatin1String("compilation terminated")) continue;
        const QString key = QString::number(line) + (warn ? QLatin1Char('W') : QLatin1Char('E')) + msg;
        if (msg.isEmpty() || seen.contains(key)) continue;
        seen.insert(key);
        const QVariantMap item{{QStringLiteral("line"), line},
                               {QStringLiteral("text"), msg},
                               {QStringLiteral("severity"), warn ? QStringLiteral("warning") : QStringLiteral("error")}};
        (warn ? warnings : errors) << item;
    }
    r.errors = errors;
    r.errors.append(warnings);
    if (r.errors.isEmpty()) {
        // A clean glslang log is just the filename — not a failure. Only invent
        // a line-0 error when the log actually says something went wrong.
        const bool failed = log.contains(QLatin1String("ERROR"))
                         || log.contains(QLatin1String("Shader baking failed"), Qt::CaseInsensitive)
                         || log.contains(QLatin1String("compilation errors"));
        if (!failed) return r;
        QString msg = log.trimmed().section(u'\n', 0, 0);
        if (msg.isEmpty()) msg = QStringLiteral("Couldn't compile");
        r.errors << QVariantMap{{QStringLiteral("line"), 0},
                                {QStringLiteral("text"), msg},
                                {QStringLiteral("severity"), QStringLiteral("error")}};
    }
    if (!errors.isEmpty()) {
        r.errorLine = errors.first().toMap().value(QStringLiteral("line")).toInt();
        r.errorText = errors.first().toMap().value(QStringLiteral("text")).toString();
    }
    return r;
}


// Lines (1-based) whose code, comments stripped, matches `re`.
static QVariantList linesMatching(const QStringList &lines, const QRegularExpression &re,
                                  const std::function<bool(const QRegularExpressionMatch &)> &keep = {})
{
    QVariantList out;
    for (int i = 0; i < lines.size(); ++i) {
        const QString code = lines[i].section(QStringLiteral("//"), 0, 0);
        for (auto it = re.globalMatch(code); it.hasNext();) {
            if (!keep || keep(it.next())) { out << i + 1; break; }
        }
    }
    return out;
}

void Compiler::locateUnknown(CompileResult &r, const QString &user)
{
    const QStringList lines = user.split(u'\n');
    for (QVariant &v : r.errors) {
        QVariantMap e = v.toMap();
        if (e.value(QStringLiteral("line")).toInt() > 0) continue;
        const QString t = e.value(QStringLiteral("text")).toString();
        QVariantList likely;
        QString hint;
        if (t.contains(QLatin1String("uint literal"), Qt::CaseInsensitive)
            || (t.contains(QLatin1String("literal"), Qt::CaseInsensitive) && t.contains(QLatin1String("negative"), Qt::CaseInsensitive))) {
            // Hex or decimal literals with the top bit set (>= 0x80000000).
            static const QRegularExpression lit(QStringLiteral("(?<![.\\w])(0[xX][0-9a-fA-F]+|\\d+)[uU]?(?![\\w.])")); // not floats like 4294967295.0
            likely = linesMatching(lines, lit, [](const QRegularExpressionMatch &m) {
                bool ok = false;
                const qulonglong n = m.captured(1).toULongLong(&ok, 0);
                return ok && n >= 0x80000000ull;
            });
            hint = tr("big uint literals: try a float hash");
        } else {
            // A quoted literal or symbol in the message: 'foo' or "foo".
            static const QRegularExpression quoted(QStringLiteral("['\"`]([A-Za-z_0-9.]+)['\"`]"));
            for (auto it = quoted.globalMatch(t); it.hasNext() && likely.isEmpty();) {
                const QString name = it.next().captured(1);
                likely = linesMatching(lines, QRegularExpression(QStringLiteral("(?<![A-Za-z_0-9.])")
                                       + QRegularExpression::escape(name) + QStringLiteral("(?![A-Za-z_0-9])")));
            }
            if (t.contains(QLatin1String("recurs"), Qt::CaseInsensitive)) hint = tr("GLSL has no recursion: use a loop");
            else if (t.contains(QLatin1String("double"), Qt::CaseInsensitive)) hint = tr("doubles aren't portable: use float");
        }
        while (likely.size() > 8) likely.removeLast();
        e[QStringLiteral("likely")] = likely;
        e[QStringLiteral("note")] = likely.isEmpty()
            ? tr("failed while converting the compiled shader, so no line is known")
            : tr("no line from the compiler · likely here: line %1").arg(
                  [&] { QStringList s; for (const auto &l : likely) s << l.toString(); return s.join(QStringLiteral(", ")); }());
        e[QStringLiteral("hint")] = hint;
        v = e;
    }
}

// Qt's built-in glslang stops at the first error. When glslangValidator is installed
// (Arch: glslang, a required dependency), re-run it with cascading errors to list every error.
// Fallback if it is somehow missing at runtime: qsb's single error.
static QString glslangTool()
{
    static const QString tool = [] {
        for (const char *n : {"glslangValidator", "glslang"}) {
            const QString p = QStandardPaths::findExecutable(QLatin1String(n));
            if (!p.isEmpty()) return p;
        }
        return QString();
    }();
    return tool;
}

static CompileResult glslangResult(const QString &in, int prefixLines)
{
    CompileResult r;
    const QString tool = glslangTool();
    if (tool.isEmpty() || qEnvironmentVariableIsSet("SHADY_NO_GLSLANG")) return r;
    QProcess g;
    g.setProcessChannelMode(QProcess::MergedChannels);
    g.start(tool, {QStringLiteral("-C"), QStringLiteral("-V"), QStringLiteral("-S"), QStringLiteral("frag"),
                   QStringLiteral("-o"), QStringLiteral("/dev/null"), in});
    if (!g.waitForFinished(5000)) { g.kill(); g.waitForFinished(500); return r; }
    return Compiler::parseErrors(QString::fromUtf8(g.readAll()), prefixLines);
}

static void splitSeverity(const QVariantList &all, QVariantList *errors, QVariantList *warnings)
{
    for (const QVariant &v : all) {
        if (v.toMap().value(QStringLiteral("severity")).toString() == QLatin1String("warning"))
            *warnings << v;
        else
            *errors << v;
    }
}

// One glslang pass (cheap next to qsb): on failure, list every error (qsb stops
// at the first) plus warnings; on success, attach warnings without a second qsb.
static void applyGlslang(CompileResult &r, const QString &in, int prefixLines)
{
    if (glslangTool().isEmpty() || qEnvironmentVariableIsSet("SHADY_NO_GLSLANG")) return;
    const CompileResult all = glslangResult(in, prefixLines);
    QVariantList gErr, gWarn;
    splitSeverity(all.errors, &gErr, &gWarn);
    if (r.ok) {
        r.errors = gWarn;
        r.errorLine = 0;
        r.errorText.clear();
        return;
    }
    QVariantList qErr, qWarn;
    splitSeverity(r.errors, &qErr, &qWarn);
    const QVariantList errs = gErr.size() > qErr.size() ? gErr : qErr;
    const QVariantList warns = !gWarn.isEmpty() ? gWarn : qWarn;
    r.errors = errs;
    r.errors.append(warns);
    if (!errs.isEmpty()) {
        r.errorLine = errs.first().toMap().value(QStringLiteral("line")).toInt();
        r.errorText = errs.first().toMap().value(QStringLiteral("text")).toString();
    }
}

static QString diagPathFor(const QString &qsb)
{
    return qsb + QStringLiteral(".diag");
}

static void writeDiag(const QString &qsb, const QVariantList &items)
{
    QJsonArray a;
    for (const QVariant &v : items) {
        const QVariantMap m = v.toMap();
        a.append(QJsonObject{
            {QStringLiteral("line"), m.value(QStringLiteral("line")).toInt()},
            {QStringLiteral("text"), m.value(QStringLiteral("text")).toString()},
            {QStringLiteral("severity"), m.value(QStringLiteral("severity")).toString()},
        });
    }
    QSaveFile f(diagPathFor(qsb));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

static QVariantList readDiag(const QString &qsb)
{
    QFile f(diagPathFor(qsb));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    QVariantList out;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        out << QVariantMap{{QStringLiteral("line"), o.value(QStringLiteral("line")).toInt()},
                           {QStringLiteral("text"), o.value(QStringLiteral("text")).toString()},
                           {QStringLiteral("severity"), o.value(QStringLiteral("severity")).toString()}};
    }
    return out;
}

static QStringList qsbArgs(const QString &in, const QString &out)
{
    // SPIR-V (Vulkan) is always produced; GLSL variants cover OpenGL and GLES.
    return {QStringLiteral("--glsl"), QStringLiteral("100 es,120,150"), QStringLiteral("-o"), out, in};
}

static bool writeSource(const QString &path, const QString &src)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(src.toUtf8()) >= 0 && f.commit();
}

static CompileResult writeFailed(const QString &path)
{
    CompileResult r;
    r.errorText = QStringLiteral("Could not write %1").arg(path);
    r.errors = {QVariantMap{{QStringLiteral("line"), 0}, {QStringLiteral("text"), r.errorText}}};
    return r;
}

CompileResult Compiler::compileSync(const QString &user, const QString &types)
{
    int prefix = 0;
    const QString src = wrap(user, &prefix, types);
    const QString out = pathFor(user, types);
    const QString in = out + QStringLiteral(".frag");
    if (!writeSource(in, src)) {
        CompileResult r = writeFailed(in);
        r.user = user;
        r.types = types;
        return r;
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(qsbTool(), qsbArgs(in, out + QStringLiteral(".tmp")));
    CompileResult r;
    if (!p.waitForFinished(30000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        r = parseErrors(QString::fromUtf8(p.readAll()), prefix);
        applyGlslang(r, in, prefix);
        locateUnknown(r, user);
        QFile::remove(out + QStringLiteral(".tmp"));
    } else {
        QFile::remove(out);
        QFile::rename(out + QStringLiteral(".tmp"), out);
        r.ok = true;
        r.qsbPath = out;
        applyGlslang(r, in, prefix);
        writeDiag(out, r.errors);
    }
    QFile::remove(in);
    return r;
}

void Compiler::enqueue(const QString &id, const QString &user, const QString &types)
{
    for (Job &j : m_queue)
        if (j.id == id) { j.user = user; j.types = types; return; }
    m_queue.enqueue({id, user, types});
    if (!m_proc) next();
}

void Compiler::next()
{
    if (m_queue.isEmpty()) return;
    m_current = m_queue.dequeue();
    int prefix = 0;
    const QString src = wrap(m_current.user, &prefix, m_current.types);
    const QString out = pathFor(m_current.user, m_current.types);
    const QString in = out + QStringLiteral(".frag");
    if (!writeSource(in, src)) {
        CompileResult r = writeFailed(in);
        r.user = m_current.user;
        r.types = m_current.types;
        emit finished(m_current.id, r);
        next();
        return;
    }
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    auto done = [this, in, out, prefix](bool ok) {
        CompileResult r;
        if (ok) {
            QFile::remove(out);
            QFile::rename(out + QStringLiteral(".tmp"), out);
            r.ok = true;
            r.qsbPath = out;
            applyGlslang(r, in, prefix);
            writeDiag(out, r.errors);
        } else {
            r = parseErrors(QString::fromUtf8(m_proc->readAll()), prefix);
            applyGlslang(r, in, prefix);
            locateUnknown(r, m_current.user);
            QFile::remove(out + QStringLiteral(".tmp"));
        }
        QFile::remove(in);
        m_proc->deleteLater();
        m_proc = nullptr;
        r.user = m_current.user;
        r.types = m_current.types;
        const QString id = m_current.id;
        emit finished(id, r);
        if (!m_proc) next(); // a slot may already have started the next job

    };
    connect(m_proc, &QProcess::finished, this, [this, done](int code, QProcess::ExitStatus st) {
        done(st == QProcess::NormalExit && code == 0);
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this, done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) done(false);
    });
    m_proc->start(qsbTool(), qsbArgs(in, out + QStringLiteral(".tmp")));
}

bool Compiler::loadCached(const QString &user, const QString &types, CompileResult &r)
{
    const QString qsb = cachedPath(user, types);
    if (qsb.isEmpty()) return false;
    r = {};
    r.ok = true;
    r.qsbPath = qsb;
    r.user = user;
    r.types = types;
    const QString diag = diagPathFor(qsb);
    if (QFileInfo::exists(diag)) {
        r.errors = readDiag(qsb);
        return true;
    }
    // Older cache: one glslang pass, then write the sidecar so the next hit is free.
    int prefix = 0;
    const QString src = wrap(user, &prefix, types);
    const QString in = qsb + QStringLiteral(".frag");
    if (!writeSource(in, src)) return true;
    applyGlslang(r, in, prefix);
    writeDiag(qsb, r.errors);
    QFile::remove(in);
    return true;
}

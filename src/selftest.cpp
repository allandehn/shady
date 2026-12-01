#include <QPointer>
#include <QProcess>
#include <QCursor>
#include <QCryptographicHash>
#include <QRegularExpression>
#include "selftest.h"
#include "updates.h"
#include "compiler.h"
#include "library.h"
#include "toml.h"
#include "theme.h"
#include "glslhighlighter.h"
#include "indent.h"
#include <QTextDocument>
#include <QQmlContext>
#include <QQmlEngine>
#include "textures.h"
#include <QTranslator>
#include <QLocale>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <functional>
#include <memory>
#include <QStringList>

static int g_fails = 0;
static int g_grabEngineWarnings = 0;
static QtMessageHandler g_prevHandler = nullptr;
static void grabMsgHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    if (msg.contains(QLatin1String("grabToImage: item has no QML engine")))
        ++g_grabEngineWarnings;
    if (g_prevHandler)
        g_prevHandler(type, ctx, msg);
    else
        std::fprintf(stderr, "%s\n", qPrintable(qFormatLogMessage(type, ctx, msg)));
}

static void check(bool ok, const QString &what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", qPrintable(what));
    std::fflush(stdout);
    if (!ok) ++g_fails;
}

static QVariantMap readToml(const QString &path)
{
    QFile f(path);
    check(f.open(QIODevice::ReadOnly), "test can open " + f.fileName());
    return Toml::parse(QString::fromUtf8(f.readAll()));
}

static void waitFor(const std::function<bool()> &cond, int ms)
{
    QElapsedTimer t; t.start();
    while (!cond() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

int runSelfTest()
{
    {   // update check: fake version, no network, version compare
        qputenv("SHADY_FAKE_LATEST", "v99.0.0");
        Updates u(true);
        check(u.latest() == "99.0.0" && u.state() == "available", "SHADY_FAKE_LATEST injects the newest release");
        qunsetenv("SHADY_FAKE_LATEST");
        check(Updates::compare("v0.10.0", "0.9.1") > 0 && Updates::compare("0.2.0", "v0.2.0") == 0, "version compare");
    }
    // TOML
    QVariantMap m{{"name", "Nord \"lys\""}, {"quality", 70}, {"starred", true}, {"channel0.wrap", "repeat"}};
    const QVariantMap back = Toml::parse(Toml::serialize(m));
    check(back.value("name") == m.value("name") && back.value("quality").toInt() == 70
          && back.value("starred").toBool() && back.value("channel0.wrap") == "repeat", "toml round trip");
    QString err;
    Toml::parse("name = \"open", &err);
    check(!err.isEmpty(), "toml reports an unterminated string");

    // Slugs and fps steps
    check(Library::slugify("Northern Veil") == "northern-veil", "slug from name");
    check(Library::slugify("  Ærø  Ø!") == "aero-o", "slug folds Danish letters");
    check(Library::fpsStepsFor(60) == QVector<int>({10, 15, 24, 30, 60}), "fps steps at 60 Hz");
    check(Library::fpsStepsFor(144) == QVector<int>({10, 15, 24, 30, 60, 120, 144}), "fps steps at 144 Hz");
    check(Library::fpsStepsFor(75) == QVector<int>({10, 15, 24, 30, 60, 75}), "fps steps at 75 Hz");

    QTemporaryDir tmp;
    Library lib(tmp.path() + "/data", tmp.path() + "/cache", 144);
    check(lib.stepFps(30, 1) == 60 && lib.stepFps(30, -1) == 24, "fps steps up and down");
    check(lib.stepFps(144, 1) == 144 && lib.stepFps(10, -1) == 10, "fps stops at the limits");
    check(lib.stepFps(50, 1) == 60 && lib.stepFps(50, -1) == 30, "odd fps snaps to the next step");

    // Compiler
    check(!Compiler::qsbTool().isEmpty(), "qsb found: " + Compiler::qsbTool());
    Compiler c(tmp.path() + "/qsb");
    const QString good = "precision highp float;\nvoid mainImage(out vec4 o, in vec2 p) {\n"
                         "  float sample = 0.5;\n  o = texture2D(iChannelX, p) * 0.0 + vec4(p / iResolution.xy, sample, 1.0);\n}\n";
    const QString goodNoTex = "precision highp float;\nvoid mainImage(out vec4 o, in vec2 p) {\n"
                              "  float sample = 0.5 + 0.5 * sin(iTime);\n  o = vec4(p / iResolution.xy, sample, 1.0);\n}\n";
    CompileResult r = c.compileSync(goodNoTex);
    check(r.ok && QFile::exists(r.qsbPath), "user shader compiles via qsb (precision dropped, 'sample' renamed)");
    check(c.cachedPath(goodNoTex) == r.qsbPath, "compiled shader is cached by source hash");
    if (r.ok) {
        // qsb --dump is public CLI (qt6-shadertools); avoid QShader / GuiPrivate.
        QProcess dump;
        dump.start(Compiler::qsbTool(), {QStringLiteral("--dump"), r.qsbPath});
        const bool ran = dump.waitForFinished(30000) && dump.exitStatus() == QProcess::NormalExit
                      && dump.exitCode() == 0;
        check(ran, "qsb --dump ran");
        const QString out = QString::fromUtf8(dump.readAllStandardOutput() + dump.readAllStandardError());
        const int reflAt = out.indexOf(QLatin1String("Reflection info:"));
        const int shader0 = out.indexOf(QLatin1String("\nShader 0:"), reflAt);
        const QString refl = reflAt >= 0
            ? out.mid(reflAt, (shader0 > reflAt ? shader0 : out.size()) - reflAt)
            : QString();
        check(out.contains(QLatin1String("Stage: Fragment")), "qsb is a fragment shader");
        check(out.contains(QLatin1String("SPIR-V")) && out.contains(QLatin1String("GLSL")),
              "qsb has SPIR-V (Vulkan) and GLSL (OpenGL)");
        check(refl.contains(QLatin1String("\"iTime\"")) && refl.contains(QLatin1String("\"iResolution\"")),
              "uniform block has iTime and iResolution");
    }
    const QString broken = "void mainImage(out vec4 o, in vec2 p)\n{\n  o = vec4(1.0);\n  float x = undefinedThing;\n}\n";
    r = c.compileSync(broken);
    check(!r.ok && r.errorLine == 4, QString("error maps to the user's line (got %1: %2)").arg(r.errorLine).arg(r.errorText));
    check(!QFile::exists(c.pathFor(broken)), "a broken shader leaves no .qsb");
    {
        const QString multi = "void mainImage(out vec4 o, in vec2 p)\n{\n  float a = nope;\n  vec3 b = vec2(1.0);\n  o = vec4(b, a);\n}\n";
        const bool haveGlslang = !QStandardPaths::findExecutable("glslangValidator").isEmpty()
                              || !QStandardPaths::findExecutable("glslang").isEmpty();
        const CompileResult all = c.compileSync(multi);
        check(!haveGlslang || all.errors.size() >= 2, QString("glslang lists every error (%1)").arg(all.errors.size()));
        qputenv("SHADY_NO_GLSLANG", "1");
        const CompileResult one = c.compileSync(multi + " ");
        qunsetenv("SHADY_NO_GLSLANG");
        check(!one.ok && one.errors.size() == 1 && one.errorLine == 3, "without glslangValidator: falls back to the first error");
    }
    {
        const auto sev = [](const QVariant &v) { return v.toMap().value("severity").toString(); };
        const auto lineOf = [](const QVariant &v) { return v.toMap().value("line").toInt(); };
        const CompileResult onlyWarn = Compiler::parseErrors(
            "WARNING: foo.glsl:1: '#extension' : extension not supported: GL_KHR_made_up\n", 40);
        check(onlyWarn.errorLine == 0 && onlyWarn.errors.size() == 1 && sev(onlyWarn.errors[0]) == "warning"
              && lineOf(onlyWarn.errors[0]) == 1, "parseErrors: a warning-only log is a warning, not a line-0 error");
        const CompileResult mixedLog = Compiler::parseErrors(
            "Shader baking failed: WARNING: :1: '#extension' : extension not supported: GL_KHR_made_up\n"
            "ERROR: :3: 'undefinedThing' : undeclared identifier \n"
            "ERROR: :3: '' : compilation terminated \n", 40);
        check(mixedLog.errorLine == 3 && mixedLog.errors.size() == 2 && sev(mixedLog.errors[0]) == "error"
              && sev(mixedLog.errors[1]) == "warning" && lineOf(mixedLog.errors[1]) == 1,
              QString("parseErrors: errors first, then warnings (n=%1 line=%2)").arg(mixedLog.errors.size()).arg(mixedLog.errorLine));
        const QString warnSrc = "#extension GL_KHR_made_up : enable\nvoid mainImage(out vec4 o, in vec2 p) { o = vec4(1.0); }\n";
        const QString mixedSrc = "#extension GL_KHR_made_up : enable\nvoid mainImage(out vec4 o, in vec2 p) {\n    o = vec4(undefinedThing);\n}\n";
        const bool haveGlslang = !QStandardPaths::findExecutable("glslangValidator").isEmpty()
                              || !QStandardPaths::findExecutable("glslang").isEmpty();
        const CompileResult wr = c.compileSync(warnSrc);
        check(!haveGlslang || (wr.ok && wr.errors.size() == 1 && sev(wr.errors[0]) == "warning" && lineOf(wr.errors[0]) == 1),
              QString("compileSync: warning-only still succeeds and lists the warning (ok=%1 n=%2)").arg(wr.ok).arg(wr.errors.size()));
        CompileResult cached;
        check(!haveGlslang || (c.loadCached(warnSrc, "2222", cached) && cached.ok && cached.errors.size() == 1
              && sev(cached.errors[0]) == "warning"), "a cached compile keeps the warning without running qsb again");
        const CompileResult mx = c.compileSync(mixedSrc);
        check(!haveGlslang || (!mx.ok && mx.errorLine == 3 && mx.errors.size() >= 2 && sev(mx.errors.first()) == "error"
              && sev(mx.errors.last()) == "warning"),
              QString("compileSync: error + warning, error first (ok=%1 n=%2 line=%3)").arg(mx.ok).arg(mx.errors.size()).arg(mx.errorLine));
    }
    {
        // No-line bake errors get a guessed line, a note and a hint.
        const QString hash = "float h(uint x)\n{\n  x ^= 0x846ca68bu; // 0xffffffffu in a comment\n  x *= 3u;\n  return float(x);\n}\n"
                             "void mainImage(out vec4 o, in vec2 p) { o = vec4(h(uint(p.x))); }\n";
        CompileResult fake;
        fake.errors << QVariantMap{{"line", 0}, {"text", "Shader baking failed: Tried to convert uint literal into int, but this made the literal negative."}};
        Compiler::locateUnknown(fake, hash);
        const QVariantMap e = fake.errors.first().toMap();
        check(e.value("likely").toList() == QVariantList{3}, QString("uint-literal bake error points at the big literal (got %1)")
              .arg(e.value("likely").toList().size()));
        check(e.value("hint").toString().contains("float hash"), "uint-literal bake error has a float-hash hint");
        CompileResult named;
        named.errors << QVariantMap{{"line", 0}, {"text", "Shader baking failed: can't map 'h'"}};
        Compiler::locateUnknown(named, hash);
        check(named.errors.first().toMap().value("likely").toList().value(0).toInt() == 1, "a named symbol marks its first line");
        CompileResult none;
        none.errors << QVariantMap{{"line", 0}, {"text", "Shader baking failed: something odd"}};
        Compiler::locateUnknown(none, hash);
        check(none.errors.first().toMap().value("likely").toList().isEmpty()
              && none.errors.first().toMap().value("note").toString().contains("no line is known"), "otherwise: says no line is known");
        const CompileResult real = c.compileSync(hash);
        if (!real.ok && real.errorLine == 0)
            check(real.errors.first().toMap().value("likely").toList() == QVariantList{3}, "a real bake failure is located too");
    }
    Q_UNUSED(good);

    // Library storage
    const QString a = lib.createShader("Northern Veil", "mira", goodNoTex);
    const QString b = lib.createShader("Northern Veil", "mira", goodNoTex);
    const QString z = lib.createShader("Aaa Broken", "x", broken);
    check(a == "northern-veil" && b == "northern-veil-2", "taken slug gets a -2 suffix");
    const QString dir = lib.shadersDir() + "/" + a;
    check(QFile::exists(dir + "/shader.glsl") && QFile::exists(dir + "/shader.toml"), "shader folder has shader.glsl and shader.toml");
    QFile g(dir + "/shader.glsl"); check(g.open(QIODevice::ReadOnly), "test can open " + g.fileName());
    check(QString::fromUtf8(g.readAll()) == goodNoTex, "shader.glsl holds the code exactly as written");
    QVariantMap t = readToml(dir + "/shader.toml");
    check(t.value("quality").toInt() == 50 && t.value("fps").toInt() == 30, "new shaders default to 50% and 30 fps");
    check(t.value("channel0.filter") == "linear" && t.value("channel3.wrap") == "repeat", "channel setup stored");

    const int row = lib.rowOf(a);
    lib.setQuality(row, 70);
    lib.setFps(row, 120);
    check(readToml(dir + "/shader.toml").value("quality").toInt() == 50, "settings writes are batched");
    waitFor([&] { return readToml(dir + "/shader.toml").value("quality").toInt() == 70; }, 2000);
    t = readToml(dir + "/shader.toml");
    check(t.value("quality").toInt() == 70 && t.value("fps").toInt() == 120, "quality and fps saved for this shader only");
    check(readToml(lib.shadersDir() + "/" + b + "/shader.toml").value("quality").toInt() == 50, "other shader unchanged");
    lib.setQuality(row, 500);
    lib.flush();
    check(readToml(dir + "/shader.toml").value("quality").toInt() == 100, "quality clamps to 100");
    check(QDir(dir).entryList(QDir::Files).size() == 2, "atomic writes leave no temp files");

    {
        const int rb = lib.rowOf(b);
        check(lib.toggleStar(rb) == rb && lib.rowOf(b) == rb, "starring keeps the card where it is");
        lib.setFilter(Library::Hidden); lib.setFilter(Library::All);
        check(lib.rowOf(b) == rb, "starred shaders keep their alphabetical place after a refresh");
        bool alpha = true;
        for (int i = 1; i < lib.count(); ++i)
            if (QString::localeAwareCompare(lib.get(i - 1).value("name").toString(), lib.get(i).value("name").toString()) > 0) alpha = false;
        check(alpha, "All view is plain alphabetical");
    }
    lib.toggleHidden(lib.rowOf(a));
    check(lib.rowOf(a) == -1 && lib.count() == 2, "hidden shader leaves the list and the count");
    lib.setFilter(Library::Hidden);
    check(lib.count() == 1 && lib.rowOf(a) == 0, "hidden view shows it");
    lib.setFilter(Library::Starred);
    check(lib.count() == 1 && lib.rowOf(b) == 0, "starred view");
    lib.setFilter(Library::All);

    QDir().mkpath(lib.shadersDir() + "/zz-unreadable");
    Library again(tmp.path() + "/data", tmp.path() + "/cache", 144);
    again.load();
    waitFor([&] { return again.get(again.rowOf(z)).value("shaderState") != "compiling"; }, 30000);
    check(again.get(again.rowOf(b)).value("starred").toBool(), "star survives a reload");
    check(again.rowOf(a) == -1, "hidden survives a reload");
    const QVariantMap zb = again.get(again.rowOf(z));
    check(zb.value("shaderState") == "error" && zb.value("errorLine").toInt() == 4, "broken shader shows its line after reload");
    check(again.get(again.rowOf("zz-unreadable")).value("shaderState") == "unreadable", "unreadable folder is reported, not fatal");
    check(again.get(again.rowOf(b)).value("shaderState") == "ready", "cached shader is ready at once");

    // Trash, restore, undo, delete forever
    {
        QTemporaryDir t2;
        Library L(t2.path() + "/data", t2.path() + "/cache", 60);
        const QString s1 = L.createShader("One", "a", goodNoTex);
        const QString s2 = L.createShader("Two", "a", goodNoTex);
        const QString s3 = L.createShader("Three", "a", goodNoTex);
        check(L.rowCount() == L.count() + 1 && L.data(L.index(L.count()), Library::IsNewRole).toBool(),
              "All view ends with the New shader card");
        QString note;
        QObject::connect(&L, &Library::noted, [&](const QString &n) { note = n; });
        const int r2 = L.rowOf(s2);
        const int focus = L.moveToTrash(r2);
        check(!QFileInfo::exists(L.shadersDir() + "/" + s2) && QFileInfo::exists(L.trashDir() + "/" + s2 + "/shader.toml"),
              "Del moves the folder to trash/");
        check(focus == std::max(0, r2 - 1), "focus moves to the previous card");
        check(note == "Moved to Trash · ctrl+z undo", "status note: " + note);
        check(!readToml(L.trashDir() + "/" + s2 + "/shader.toml").value("trashed").toString().isEmpty(), "removal time recorded in shader.toml");
        check(L.count() == 2 && L.trashCount() == 1, "trashed shader leaves the list");
        check(L.undo() == s2 && QFileInfo::exists(L.shadersDir() + "/" + s2) && L.trashCount() == 0, "Ctrl+Z brings it back");
        L.moveToTrash(L.rowOf(s1));
        L.moveToTrash(L.rowOf(s3));
        L.setFilter(Library::Trash);
        check(L.rowCount() == 2 && L.rowOf(s3) == 0, QString("Trash view, newest removal first, no New card (%1 rows, s3 at %2)").arg(L.rowCount()).arg(L.rowOf(s3)));
        check(L.get(0).value("removed") == "Removed today", "Removed today");
        L.restore(L.rowOf(s1));
        check(note == "Restored “One” · ctrl+z undo", "restore note: " + note);
        check(L.undo() == s1 && L.trashCount() == 2, "Ctrl+Z undoes a restore");
        // A slug taken while in the Trash gets a suffix on restore.
        L.setFilter(Library::All);
        const QString again1 = L.createShader("One", "b", goodNoTex);
        check(again1 == "one-2", "new shader can't reuse a trashed slug");
        L.toggleHidden(L.rowOf(s2));
        check(L.rowOf(s2) == -1, "hide");
        check(L.undo() == s2 && L.rowOf(s2) >= 0, "Ctrl+Z undoes hide");
        L.setFilter(Library::Trash);
        check(L.deleteForever(L.rowOf(s1)) && !QFileInfo::exists(L.trashDir() + "/" + s1), "delete forever removes the folder");
        check(L.emptyTrash() == 1 && L.trashCount() == 0 && QDir(L.trashDir()).isEmpty(), "Empty Trash");
        L.setFilter(Library::All);
        Library L2(t2.path() + "/data", t2.path() + "/cache", 60);
        L2.load();
        check(L2.count() == 2 && L2.trashCount() == 0, "trash state survives a reload");

        // Editor save
        const QString ns = L.saveShader("", {{"name", "Glass Rain"}, {"author", "ana"}, {"license", "CC BY 4.0"},
                                             {"description", "Rain"}}, broken);
        const QVariantMap gt = readToml(L.shadersDir() + "/" + ns + "/shader.toml");
        check(ns == "glass-rain" && gt.value("license") == "CC BY 4.0" && gt.value("author") == "ana", "editor saves a new shader");
        const QString renamed = L.saveShader(ns, {{"name", "Glass Rain II"}}, goodNoTex);
        check(renamed == ns && QFileInfo::exists(L.shadersDir() + "/glass-rain"), "rename keeps the folder");
        check(L.codeOf(ns) == goodNoTex, "edited code saved");

        // Cache and settings
        waitFor([&] { return L.preparing() == 0 || L.cacheBytes() > 0; }, 10000);
        check(L.cacheBytes() > 0, "cache size is reported");
        L.clearCache();
        check(QDir(t2.path() + "/cache/qsb").entryList(QDir::Files).isEmpty(), "Clear cache empties it");
        waitFor([&] { return L.get(L.rowOf(ns)).value("shaderState") == "ready"; }, 20000);
        check(L.get(L.rowOf(ns)).value("shaderState") == "ready", "shaders rebuild after Clear cache");
        L.setScreensaverOn("primary");
        Library L3(t2.path() + "/data", t2.path() + "/cache", 60);
        check(L3.screensaverOn() == "primary", "Screensaver on setting saved");
    }

    // Built-in textures
    {
        const QImage n = Textures::make("rgba256");
        bool shift = n.size() == QSize(256, 256);
        for (int y = 0; y < 256 && shift; y += 7)
            for (int x = 0; x < 256 && shift; x += 5) {
                const QRgb p = n.pixel(x, y), q = n.pixel((x - 37 + 256) % 256, (y - 239 + 256) % 256);
                shift = qGreen(p) == qRed(q) && qAlpha(p) == qBlue(q);
            }
        check(shift, "RGBA noise 256: G is R and A is B, shifted by (37, 239)");
        check(Textures::make("rgba64").size() == QSize(64, 64), "RGBA noise 64");
        check(Textures::make("grey3d").size() == QSize(256, 128) && Textures::is3d("grey3d"), "3D noise is a 32^3 atlas");
        check(Textures::make("rgba256") == n, "textures are the same every run");
        check(Textures::make("organic").pixel(10, 10) != Textures::make("organic").pixel(200, 120), "organic texture varies");
    }
    // Channels in the wrapper
    {
        const QString uses = "void mainImage(out vec4 o, in vec2 p)\n{\n"
            "  vec2 uv = p / iResolution.xy;\n"
            "  vec4 a = texture(iChannel0, uv) + textureLod(iChannel1, uv, 0.0);\n"
            "  float v = texture(iChannel2, vec3(uv, iTime)).x + textureLod(iChannel2, vec3(uv, 0.5), 0.0).x;\n"
            "  o = vec4(a.rgb * v, 1.0) + vec4(iChannelResolution[0].xy, 0, 0) * 0.0;\n}\n";
        CompileResult cr = c.compileSync(uses, "2232");
        check(cr.ok, "3D channel and iChannelResolution compile (" + cr.errorText + ")");
        check(Compiler::hashOf(uses, "2232") != Compiler::hashOf(uses, "2222"), "cache key includes channel types");
        check(!c.compileSync(uses, "2222").ok, "the same code fails when iChannel2 is 2D (types matter)");
    }
    // Channels in storage, multi-select, benchmark defaults, crash marker
    {
        QTemporaryDir t3;
        Library L(t3.path() + "/data", t3.path() + "/cache", 60);
        const QString s1 = L.createShader("Ch", "a", goodNoTex);
        QImage img(4, 2, QImage::Format_RGBA8888); img.fill(Qt::red);
        const QString pic = t3.path() + "/pic.png"; img.save(pic);
        L.saveShader(s1, {{"channels", QVariantList{
            QVariantMap{{"source", "rgba256"}, {"filter", "nearest"}, {"wrap", "clamp"}},
            QVariantMap{{"source", pic}}, QVariantMap{{"source", "grey3d"}}, QVariantMap{}}}}, goodNoTex);
        const QString d = L.shadersDir() + "/" + s1;
        const QVariantMap t = readToml(d + "/shader.toml");
        check(t.value("channel0.source") == "rgba256" && t.value("channel0.filter") == "nearest" && t.value("channel0.wrap") == "clamp",
              "channel setup saved with the shader");
        check(t.value("channel1.source") == "channel1.png" && QFile::exists(d + "/channel1.png"), "picked image copied into the folder");
        QFile::remove(pic);
        const QVariantList ch = L.channelsOf(s1);
        check(ch.size() == 4 && ch[1].toMap().value("resolution").toList().value(0).toInt() == 4
              && !ch[1].toMap().value("missing").toBool(), "copied image still works after the original moves");
        check(ch[2].toMap().value("is3d").toBool() && ch[2].toMap().value("url") == "image://shady/grey3d", "3D channel info");
        check(L.builtinChannels().size() == 5, "five built-in textures");

        const QString m1 = L.createShader("M1", "a", goodNoTex), m2 = L.createShader("M2", "a", goodNoTex),
                      m3 = L.createShader("M3", "a", goodNoTex);
        check(L.hideMany({m1, m2}, true) == 2 && L.rowOf(m1) < 0 && L.rowOf(m2) < 0, "hide a selection");
        check(L.undo() == m1 && L.rowOf(m1) >= 0 && L.rowOf(m2) >= 0, "one Ctrl+Z unhides the whole selection");
        check(L.trashMany({m1, m2, m3}) == 3 && L.trashCount() == 3, "trash a selection");
        L.undo();
        check(L.trashCount() == 0, "one Ctrl+Z restores the whole selection");
        L.trashMany({m1, m2});
        QString note;
        QObject::connect(&L, &Library::noted, [&](const QString &n) { note = n; });
        L.restoreMany({m1, m2});
        check(note == "Restored 2 shaders · ctrl+z undo", "restore note with the count: " + note);
        L.trashMany({m1, m2});
        check(L.deleteMany({m1, m2}) == 2 && L.trashCount() == 0, "delete a selection forever");

        // Benchmark defaults
        L.setBenchmark(2.0, false);
        check(L.defaultQuality() == 50 && L.defaultFps() == 30, "fast machine: modest defaults (50%, 30 fps)");
        L.setBenchmark(80.0, false);
        check(L.defaultQuality() == 10 && L.defaultFps() == 10, "slow machine: minimum defaults");
        const QString after = L.createShader("After", "a", goodNoTex);
        check(L.get(L.rowOf(after)).value("quality").toInt() == 10, "new shaders use the benchmark defaults");
        L.setBenchmark(20.0, true);
        check(L.defaultQuality() == 10, "software renderer: minimum");
        Library L2(t3.path() + "/data", t3.path() + "/cache", 60);
        check(L2.benchmarked() && L2.defaultQuality() == 10, "benchmark runs once (saved)");

        // Crash marker
        L.viewerOpened(s1);
        Library L3(t3.path() + "/data", t3.path() + "/cache", 60);
        check(L3.crashedLastTime(s1) && !L3.crashedLastTime(s1), "shader open during a crash opens at minimum, once");
        L.viewerClosed();
        Library L4(t3.path() + "/data", t3.path() + "/cache", 60);
        check(!L4.crashedLastTime(s1), "a normal close isn't a crash");
        check(!L4.autoAdapt() == false, "auto-adapt is on by default");
        L4.setAutoAdapt(false);
        check(!Library(t3.path() + "/data", t3.path() + "/cache", 60).autoAdapt(), "auto-adapt off is saved");
    }
    // Seeded examples follow the benchmark
    {
        QTemporaryDir t4;
        Library L(t4.path() + "/data", t4.path() + "/cache", 60);
        L.seedIfEmpty();
        L.setQuality(L.rowOf("plasma-drift"), 70);
        L.flush();
        L.setBenchmark(80.0, false);
        check(L.get(L.rowOf("cell-garden")).value("quality").toInt() == 10, "untouched examples follow the benchmark");
        check(L.rowOf("crouwels-new-alphabet") >= 0 && L.get(L.rowOf("crouwels-new-alphabet")).value("name") == "Crouwel's New Alphabet",
              "Crouwel's New Alphabet example is seeded");
        check(L.get(L.rowOf("plasma-drift")).value("quality").toInt() == 70, "examples you changed keep your setting");
    }
    // Example updates for existing libraries
    {
        auto readF = [](const QString &p) { QFile f(p); check(f.open(QIODevice::ReadOnly), "test can open " + f.fileName()); return QString::fromUtf8(f.readAll()); };
        auto writeF = [](const QString &p, const QString &s) { QFile f(p); check(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "test can open " + f.fileName()); f.write(s.toUtf8()); };
        const QString bundled = readF(":/examples/crouwel-new-alphabet.glsl");
        const QString oldCrouwel = readF(":/selftest/crouwel-0.2.0.glsl");
        check(!oldCrouwel.isEmpty() && oldCrouwel != bundled, "0.2.0 Crouwel source is bundled for the test");
        QTemporaryDir t5;
        const QString data = t5.path() + "/data", sh = data + "/shaders/";
        { Library L(data, t5.path() + "/cache", 60); L.syncExamples(); }
        // Pretend the library was seeded with older sources: one untouched, one edited, one deleted.
        const QString ver1 = "// @name Cell Garden\n// old shipped\nvoid main(){}\n";
        auto setSeed = [&](const QString &slug, const QString &code) {
            writeF(sh + slug + "/shader.glsl", code);
            QString toml = readF(sh + slug + "/shader.toml");
            const QString h = QCryptographicHash::hash(code.toUtf8(), QCryptographicHash::Sha1).toHex();
            toml.replace(QRegularExpression("example_sha1 = \"[0-9a-f]+\""), "example_sha1 = \"" + h + "\"");
            writeF(sh + slug + "/shader.toml", toml);
        };
        setSeed("cell-garden", ver1);                                  // unedited old version
        setSeed("plasma-drift", "// mine\nvoid main(){}\n");
        writeF(sh + "plasma-drift/shader.glsl", "// mine, edited\nvoid main(){}\n"); // edited after seeding
        QDir(sh + "warp-tunnel").removeRecursively();                 // deleted for good
        {
            Library L(data, t5.path() + "/cache", 60);
            L.load();
            L.trashMany({"northern-veil"});                            // in the Trash
            L.flush();
        }
        Library L2(data, t5.path() + "/cache", 60);
        L2.syncExamples();
        L2.load();
        check(readF(sh + "cell-garden/shader.glsl") == readF(":/examples/cell-garden.glsl"), "unedited example is updated");
        check(readF(sh + "plasma-drift/shader.glsl").startsWith("// mine, edited"), "edited example is kept");
        check(L2.rowOf("warp-tunnel") < 0 && !QFileInfo::exists(sh + "warp-tunnel"), "deleted example isn't resurrected");
        check(!QFileInfo::exists(sh + "northern-veil"), "trashed example stays in the Trash");
        // A new example shipped later reaches existing users.
        QDir(sh + "crouwels-new-alphabet").removeRecursively();
        QString list = readF(data + "/examples.list");
        writeF(data + "/examples.list", list.replace("crouwel-new-alphabet\n", ""));
        { Library L3(data, t5.path() + "/cache", 60); L3.syncExamples(); }
        check(readF(sh + "crouwels-new-alphabet/shader.glsl") == bundled, "new example is added for existing users");
    }
    // Legacy 0.2.0 library (no ids or hashes stored) gets the new Crouwel
    {
        auto readF = [](const QString &p) { QFile f(p); check(f.open(QIODevice::ReadOnly), "test can open " + f.fileName()); return QString::fromUtf8(f.readAll()); };
        auto writeF = [](const QString &p, const QString &s) { QFile f(p); check(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "test can open " + f.fileName()); f.write(s.toUtf8()); };
        QTemporaryDir t6;
        const QString data = t6.path() + "/data", sh = data + "/shaders/";
        { Library L(data, t6.path() + "/cache", 60); L.syncExamples(); }
        QFile::remove(data + "/examples.list");
        for (const QString &slug : QDir(sh).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QString toml = readF(sh + slug + "/shader.toml");
            toml.remove(QRegularExpression("example(_sha1)? = \"[^\"]*\"\n"));
            writeF(sh + slug + "/shader.toml", toml);
        }
        writeF(sh + "crouwels-new-alphabet/shader.glsl", readF(":/selftest/crouwel-0.2.0.glsl"));
        QDir(sh + "warp-tunnel").removeRecursively(); // deleted under 0.2.0
        Library L(data, t6.path() + "/cache", 60);
        L.syncExamples();
        L.load();
        check(readF(sh + "crouwels-new-alphabet/shader.glsl") == readF(":/examples/crouwel-new-alphabet.glsl"),
              "legacy library: 0.2.0 Crouwel is upgraded");
        check(readF(sh + "crouwels-new-alphabet/shader.toml").contains("example_sha1"), "legacy library: hash is stored");
        check(L.rowOf("warp-tunnel") < 0, "legacy library: deleted example isn't resurrected");
    }
    // Danish
    {
        QTranslator da;
        check(da.load(QLocale(QLocale::Danish), "shady", "_", ":/i18n"), "Danish translation is bundled");
        check(da.translate("Library", "Moved to Trash · ctrl+z undo") == "Flyttet til papirkurven · ctrl+z fortryd", "Danish: status note");
        check(da.translate("ShaderList", "Empty Trash") == "Tøm papirkurv", "Danish: Tøm papirkurv");
        check(da.translate("Viewer", "This shader is too heavy here. Try lower quality?")
              == "Denne shader er for tung her. Prøv lavere kvalitet?", "Danish: too heavy");
        check(da.translate("ShaderList", "%n shaders", nullptr, 1) == "%n shader"
              && da.translate("ShaderList", "%n shaders", nullptr, 3) == "%n shaders", "Danish plurals");
    }

    // License hint
    check(Library::licenseHint("// Created by inigo quilez - iq/2013\n// Copyright Inigo Quilez, 2013\nvoid m(){}")
          == "© Inigo Quilez 2013 · see source", "license hint: " + Library::licenseHint("// Copyright Inigo Quilez, 2013\n"));
    check(Library::licenseHint("/* License: CC BY-NC-SA 3.0 */") == "CC BY-NC-SA 3.0 · see source", "license hint from a license line");
    check(Library::licenseHint("void mainImage(){} // Copyright x").isEmpty(), "no hint without a leading comment");
    {
        const QVariantMap h = Library::parseHeader("// @name New Grid\n//   @AUTHOR  Shady \n// @description Glyphs on a grid\n// @license MIT\nvoid m(){}\n// @name Late");
        check(h.value("name") == "New Grid" && h.value("author") == "Shady" && h.value("description") == "Glyphs on a grid"
              && h.value("license") == "MIT", "header: @key lines");
        const QVariantMap v = Library::parseHeader("/*\n * Title: Glass Rain\n * By: Ana\n * Licence: CC BY 3.0\n */\nvoid m(){}");
        check(v.value("name") == "Glass Rain" && v.value("author") == "Ana" && v.value("license") == "CC BY 3.0", "header: Key: variants in a block comment");
        check(Library::parseHeader("void m(){}\n// @name X").isEmpty(), "header: only the leading comment counts");
        check(!Library::parseHeader("// named after nothing\n").contains("name"), "header: plain words need a colon or @");
    }
    {
        check(Indent::unitOf("void f(){\n    int x;\n}\n") == "    ", "indent unit: 4-space shader");
        check(Indent::unitOf("void f(){\n  int x;\n  if (y)\n    z;\n}\n") == "  ", "indent unit: 2-space shader");
        check(Indent::unitOf("void f(){\n\tint x;\n\tif (y)\n\t\tz;\n}\n") == "\t", "indent unit: tab-indented shader");
        check(Indent::unitOf("void f(){\n}\n") == "    ", "indent unit: no indented lines, 4 spaces");
        check(Indent::unitOf("void f(){\n    int a;\n\tint b;\n}\n") == "    ", "indent unit: mixed tabs and spaces, 4 spaces");
        auto applied = [](const QString &src, int from) {
            QTextDocument d; d.setPlainText(src);
            const int p = Indent::insertNewline(&d, from, from);
            return qMakePair(d.toPlainText(), p);
        };
        {
            const QString src = "void f(){\n    int x;";
            const auto [t, pos] = applied(src, src.size());
            check(t == "void f(){\n    int x;\n    " && pos == t.size(), "Enter carries the current line's 4-space indent");
        }
        {
            const QString src = "void f(){\n\tint x;";
            const auto [t, pos] = applied(src, src.size());
            check(t == "void f(){\n\tint x;\n\t" && pos == t.size(), "Enter carries a tab indent");
        }
        {
            const QString src = "void f(){\n  int x;";
            const auto [t, pos] = applied(src, src.size());
            check(t == "void f(){\n  int x;\n  " && pos == t.size(), "Enter carries a 2-space indent");
        }
        {
            const QString src = "void f(){";
            const auto [t, pos] = applied(src, src.size());
            check(t == "void f(){\n    " && pos == t.size(), "Enter after { adds one indent level");
        }
        {
            const QString src = "    void f(){}";
            const int at = src.indexOf(QLatin1Char('}'));
            const auto [t, pos] = applied(src, at);
            check(t == "    void f(){\n        \n    }" && t.left(pos) == "    void f(){\n        " && t.mid(pos) == "\n    }",
                  "Enter inside {|} opens an indented body, cursor on the middle line");
        }
        {
            QTextDocument d; d.setPlainText(QStringLiteral("void f(){\n    "));
            const int pos = Indent::insertCloseBrace(&d, d.toPlainText().size());
            check(d.toPlainText() == QStringLiteral("void f(){\n}") && pos == d.toPlainText().size(), "} dedents a blank 4-space line");
        }
        {
            QTextDocument d; d.setPlainText(QStringLiteral("    int x;"));
            check(Indent::insertCloseBrace(&d, d.toPlainText().size()) < 0 && d.toPlainText() == QStringLiteral("    int x;"),
                  "} on a code line is left alone");
        }
        {
            QTextDocument d; d.setPlainText(QStringLiteral("void f(){"));
            Indent::insertNewline(&d, 9, 9);
            check(d.toPlainText() == QStringLiteral("void f(){\n    "), "newline plus indent is one edit");
            d.undo();
            check(d.toPlainText() == QStringLiteral("void f(){"), "one undo step restores the line");
        }
    }

    // Theme: Omarchy 4 palette at ~/.local/state/omarchy/current/theme/colors.toml
    {
        QTemporaryDir home;
        const QByteArray oldHome = qgetenv("HOME");
        qputenv("HOME", home.path().toUtf8());
        const QString dir = home.path() + "/.local/state/omarchy/current/theme";
        QDir().mkpath(dir);
        auto write = [](const QString &p, const QByteArray &d) { QFile f(p); check(f.open(QIODevice::WriteOnly), "test can open " + f.fileName()); f.write(d); };
        write(dir + "/colors.toml", "background = \"#101010\"\nforeground = \"#eeeeee\"\naccent = \"#ff8800\"\n");
        write(home.path() + "/.local/state/omarchy/current/theme.name", "ember\n");
        Theme th;
        check(th.background() == QColor("#101010") && th.accent() == QColor("#ff8800"), "theme read from ~/.local/state/omarchy");
        check(th.property("name").toString() == "ember", "theme name from theme.name");
        int changes = 0;
        QObject::connect(&th, &Theme::changed, [&] { ++changes; });
        // omarchy-theme-set copies the new theme into the folder
        QFile::remove(dir + "/colors.toml");
        write(dir + "/colors.toml", "background = \"#202020\"\nforeground = \"#dddddd\"\naccent = \"#00aaff\"\n");
        write(home.path() + "/.local/state/omarchy/current/theme.name", "frost\n");
        waitFor([&] { return th.accent() == QColor("#00aaff") && th.property("name") == "frost"; }, 3000);
        check(th.accent() == QColor("#00aaff") && th.property("name") == "frost" && changes > 0, "theme change followed live");
        {   // The 1 s poll re-reads colors.toml (even without the watcher) and only signals a real change.
            const int before = changes;
            th.poll();
            check(changes == before, "poll: unchanged colors.toml emits nothing");
            write(dir + "/colors.toml", "background = \"#202020\"\nforeground = \"#dddddd\"\naccent = \"#11cc66\"\ncolor1 = \"#ee2244\"\n");
            th.poll();
            check(th.accent() == QColor("#11cc66") && th.property("urgent").value<QColor>() == QColor("#ee2244") && changes > before,
                  "poll: colours reload from colors.toml (accent, urgent)");
        }
        // Radius scale (design-system/theme-shapes.md): cards R, buttons min(R,4), icons min(round(R/4),2), inset max(R-p,0).
        check(Theme::buttonRadius(0) == 0 && Theme::buttonRadius(3) == 3 && Theme::buttonRadius(6) == 4 && Theme::buttonRadius(10) == 4,
              "radius: buttons are min(R, 4)");
        check(Theme::iconRadius(0) == 0 && Theme::iconRadius(1) == 0 && Theme::iconRadius(2) == 1 && Theme::iconRadius(6) == 2
              && Theme::iconRadius(10) == 2, "radius: icon details are min(round(R/4), 2)");
        check(Theme::innerRadius(10, 4) == 6 && Theme::innerRadius(3, 4) == 0 && Theme::innerRadius(0, 1) == 0,
              "radius: inset art is max(R - padding, 0)");
        check(Theme::parseRounding("{\"option\":\"decoration:rounding\",\"int\":6,\"set\":true}") == 6
              && Theme::parseRounding("garbage") == -1 && Theme::parseRounding("{\"int\":-3}") == -1
              && Theme::parseRounding("{\"str\":\"6\"}") == -1, "hyprctl rounding parse (bad output is rejected)");
        {   // Live rounding through a fake hyprctl on PATH: startup, poll, keep the last good value.
            QTemporaryDir bin;
            const QString out = bin.path() + "/out.json";
            write(bin.path() + "/hyprctl", ("#!/bin/sh\ncat '" + out + "'\n").toUtf8());
            QFile::setPermissions(bin.path() + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            const QByteArray oldPath = qgetenv("PATH");
            const bool hadSig = qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE");
            const bool noHypr = qEnvironmentVariableIsSet("SHADY_NO_HYPRCTL");
            qunsetenv("SHADY_NO_HYPRCTL");
            qputenv("PATH", bin.path().toUtf8() + ":" + oldPath);
            qputenv("HYPRLAND_INSTANCE_SIGNATURE", "shady-selftest");
            write(out, "{\"int\": 10}");
            Theme t2;
            check(t2.rounding() == 10 && t2.rButton() == 4 && t2.rIcon() == 2, "rounding read at startup (R=10)");
            int rc = 0;
            QObject::connect(&t2, &Theme::roundingChanged, [&] { ++rc; });
            write(out, "{\"int\": 0}");
            waitFor([&] { return t2.rounding() == 0; }, 2500); // the 1 s timer
            check(t2.rounding() == 0 && rc == 1, "rounding followed by the 1 s poll (R=0)");
            write(out, "{\"int\": 6}");
            t2.refresh(); // what the window does on focus
            waitFor([&] { return t2.rounding() == 6; }, 1000);
            check(t2.rounding() == 6 && t2.rButton() == 4 && t2.rIcon() == 2 && t2.rInner(4) == 2, "refresh (focus) re-reads rounding (R=6)");
            write(out, "not json");
            t2.poll();
            waitFor([] { return false; }, 400);
            QFile::remove(bin.path() + "/hyprctl");
            t2.poll();
            waitFor([] { return false; }, 400);
            check(t2.rounding() == 6, "a failed or garbled hyprctl keeps the last good value");
            qputenv("PATH", oldPath);
            if (!hadSig) qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
            if (noHypr) qputenv("SHADY_NO_HYPRCTL", "1");
        }
        {   // Without Hyprland it starts square.
            Theme t3;
            check(t3.rounding() == 0 || qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE"), "rounding starts at 0 without hyprctl");
        }
        // GLSL highlighting: theme colours per token kind
        {
            write(dir + "/colors.toml", "background = \"#202020\"\nforeground = \"#dddddd\"\naccent = \"#00aaff\"\n"
                  "color1 = \"#ff0000\"\ncolor3 = \"#ffff00\"\ncolor4 = \"#0000ff\"\ncolor5 = \"#ff00ff\"\ncolor6 = \"#00ffff\"\n");
            th.refresh();
            QTextDocument doc;
            doc.documentLayout(); // like the TextEdit's document; without one setPlainText isn't re-highlighted
            doc.setPlainText("// @name Test\n#define N 3\nuniform vec3 c; mat3x2 m;\nfloat x = mix(1.5e-3, 0x1F, 2u) + iTime;\n"
                             "/* a\n   b */ if (x > .5) discard;\nvoid mainImage(out vec4 fragColor) { foo = 1; }\n");
            GlslHighlighter hl;
            hl.setTheme(&th);
            hl.setTextDocument(&doc);
            const QColor kw("#ff00ff"), ty("#ffff00"), nu = th.orange(), bi("#0000ff"), pp("#00ffff"), mu = th.muted();
            auto at = [&](int l, int c) { return hl.colorAt(l, c); };
            check(nu.red() == 255 && nu.green() > 100 && nu.green() < 150 && nu.blue() == 0, "orange is between the theme red and yellow");
            check(at(0, 0) == mu && at(0, 5) == mu, "highlight: // @name header is muted");
            check(at(1, 0) == pp && at(1, 9) == pp, "highlight: preprocessor line is cyan");
            check(at(2, 0) == kw && at(2, 8) == ty && at(2, 16) == ty && !at(2, 13).isValid(), "highlight: keywords magenta, vec3/mat3x2 yellow, names plain");
            check(at(3, 0) == ty && at(3, 10) == bi && at(3, 14) == nu && at(3, 22) == nu && at(3, 28) == nu && at(3, 35) == bi,
                  QString("highlight: float, mix, 1.5e-3, 0x1F, 2u, iTime (%1 %2 %3)").arg(at(3, 14).name(), at(3, 22).name(), at(3, 28).name()));
            check(at(4, 0) == mu && at(5, 3) == mu && at(5, 6) == mu, "highlight: /* */ spans lines (block state)");
            check(at(5, 8) == kw && at(5, 16) == nu && at(5, 20) == kw, "highlight: code after */ is coloured");
            check(at(6, 0) == ty && at(6, 5) == bi && at(6, 15) == kw && at(6, 24) == bi && !at(6, 37).isValid(), "highlight: mainImage/fragColor blue, foo plain");
            doc.setPlainText("/* open\nfloat a;\n"); QCoreApplication::processEvents();
            check(at(1, 0) == mu, "highlight: unclosed comment keeps the next line muted");
            doc.setPlainText("float a; /* x */ int b;\n"); QCoreApplication::processEvents();
            check(at(0, 17) == ty, "highlight: inline comment ends on the same line");
            // Theme switch recolours live; a theme without a key falls back.
            write(dir + "/colors.toml", "background = \"#ffffff\"\nforeground = \"#111111\"\ncolor5 = \"#aa0055\"\ncolor12 = \"#3355cc\"\n");
            th.refresh();
            doc.setPlainText("if (x) y = sin(1.0);\nvec2 v;\n"); QCoreApplication::processEvents();
            th.refresh();
            check(at(0, 0) == QColor("#aa0055"), "highlight: theme switch recolours (keywords)");
            check(at(0, 11) == QColor("#3355cc"), "highlight: missing color4 falls back to bright color12");
            check(at(1, 0) == QColor("#e0af68") && at(0, 15) == QColor("#ff9e64"), "highlight: missing yellow/orange fall back to defaults");
        }
        qputenv("HOME", oldHome);
    }

    // Burn-in: liveliness from frames, and the drift's bounds.
    {
        Library bl(tmp.path() + "/bdata", tmp.path() + "/bcache", 60);
        auto frame = [](int t, bool anim) {
            QImage im(160, 90, QImage::Format_RGB32);
            for (int y = 0; y < 90; ++y)
                for (int x = 0; x < 160; ++x) {
                    // left quarter is a static logo even in the animated one
                    const int v = anim && x >= 40 ? int(127 + 120 * std::sin(t * 0.7 + x * 0.1)) : (x * 255) / 160;
                    im.setPixel(x, y, qRgb(v, v, v));
                }
            return im;
        };
        bl.livelyBegin();
        for (int t = 0; t < 90; ++t) bl.livelyAdd(QVariant::fromValue(frame(t, false)));
        const int still = bl.livelyFinish("static");
        bl.livelyBegin();
        for (int t = 0; t < 90; ++t) bl.livelyAdd(QVariant::fromValue(frame(t, true)));
        const int anim = bl.livelyFinish("animated");
        check(still == 0, QString("lively: a static image scores 0% (%1)").arg(still));
        check(anim >= 70 && anim <= 80, QString("lively: 3/4 animated scores ~75% (%1)").arg(anim));
        check(bl.livelyOf("static") == 0 && bl.livelyOf("animated") == anim && bl.livelyOf("other") == -1, "lively: cached by source");
        check(!bl.heatmapOf("static").isEmpty() && QImage(bl.heatmapOf("static").toLocalFile()).size() == QSize(160, 90), "lively: heatmap saved");
        {
            const QImage h(bl.heatmapOf("animated").toLocalFile());
            check(qAlpha(h.pixel(10, 45)) > 150 && qAlpha(h.pixel(100, 45)) == 0, "heatmap: red on the static part only");
        }
        Library bl2(tmp.path() + "/bdata", tmp.path() + "/bcache", 60);
        check(bl2.livelyOf("animated") == anim, "lively: scores persist across restarts");
        check(bl.antiBurnIn(), "anti-burn-in is on by default");
        bl.setAntiBurnIn(false);
        Library bl3(tmp.path() + "/bdata", tmp.path() + "/bcache", 60);
        check(!bl3.antiBurnIn(), "anti-burn-in setting is saved");
        // Drift: moves over time, stays within its radius and the overscan.
        bool inBounds = true, moved = false;
        double maxR = 0;
        const QVariantMap d0 = Library::drift(0, 90);
        for (int t = 0; t < 3600; t += 7) {
            const QVariantMap d = Library::drift(t, 90);
            const double r = std::hypot(d["x"].toDouble(), d["y"].toDouble());
            maxR = std::max(maxR, r);
            inBounds = inBounds && r <= d["radius"].toDouble() + 1e-9 && d["radius"].toDouble() <= d["pad"].toDouble()
                       && d["dim"].toDouble() >= 0 && d["dim"].toDouble() <= 0.06 && d["tint"].toDouble() < 0.05;
            moved = moved || std::abs(d["x"].toDouble() - d0["x"].toDouble()) > 1;
        }
        check(inBounds && moved && maxR >= 1.5, QString("drift: moves and stays within bounds (max %1 px)").arg(maxR, 0, 'f', 2));
        const double rLow = Library::drift(0, 5)["radius"].toDouble(), rHigh = Library::drift(0, 95)["radius"].toDouble();
        check(rLow > rHigh && rLow <= 5 && rHigh >= 2, QString("drift: stronger for low liveliness (%1 vs %2 px)").arg(rLow).arg(rHigh));
        const QVariantMap a = Library::drift(100, 50), b = Library::drift(101, 50);
        check(std::hypot(a["x"].toDouble() - b["x"].toDouble(), a["y"].toDouble() - b["y"].toDouble()) < 0.2, "drift: sub-pixel per second (invisible)");
    }

    std::printf(g_fails ? "SELF-TEST FAILED (%d)\n" : "ALL PASS\n", g_fails);
    return g_fails ? 1 : 0;
}

// ---- UI test: drives our own (offscreen) window only, never the desktop.
static void key(QQuickWindow *w, int k, const QString &text = {}, Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    QKeyEvent press(QEvent::KeyPress, k, mods, text);
    QKeyEvent release(QEvent::KeyRelease, k, mods, text);
    QGuiApplication::sendEvent(w, &press);
    QGuiApplication::sendEvent(w, &release);
    QCoreApplication::processEvents();
}


static void mouse(QQuickWindow *w, QPointF p, QEvent::Type t, Qt::MouseButton b = Qt::NoButton)
{
    // Keep the (private, test-only) pointer in step, so the platform doesn't send a
    // stale position that undoes our hover. Only ever our own Xvfb/offscreen window.
    if (t == QEvent::MouseMove) QCursor::setPos(w->mapToGlobal(p.toPoint()));
    const Qt::MouseButtons held = t == QEvent::MouseButtonPress ? Qt::MouseButtons(b) : Qt::MouseButtons();
    QMouseEvent e(t, p, w->mapToGlobal(p), b, held, Qt::NoModifier);
    QGuiApplication::sendEvent(w, &e);
    QCoreApplication::processEvents();
}
static QList<QQuickItem *> allItems(QQuickItem *root)
{
    QList<QQuickItem *> out{root};
    for (int i = 0; i < out.size(); ++i) out += out[i]->childItems();
    return out;
}
static void click(QQuickWindow *w, QPointF p, Qt::MouseButton b = Qt::LeftButton)
{
    mouse(w, p, QEvent::MouseMove);
    mouse(w, p, QEvent::MouseButtonPress, b);
    mouse(w, p, QEvent::MouseButtonRelease, b);
}

// Text overflow check: every visible Text must fit inside the nearest ancestor that draws
// a background (Rectangle with colour or border), clips, or the window itself.
static void fits(QQuickWindow *w, const QString &where)
{
    // Every visible Text must (1) fit inside the nearest ancestor that draws a background
    // (Rectangle with colour or border), clips, or the window, and (2) not overlap another
    // Text inside that same box. Scrolled Flickable content is skipped (it scrolls).
    struct T { QQuickItem *item; QRectF r; QQuickItem *box; QString txt; };
    QList<T> texts;
    QStringList bad;
    const QRectF winRect(0, 0, w->width(), w->height());
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) {
        if (!it->isVisible() || it->opacity() <= 0.01) return;
        if (it->inherits("QQuickText")) {
            const QString txt = it->property("text").toString();
            const qreal cw = it->property("contentWidth").toReal(), ch = it->property("contentHeight").toReal();
            if (!txt.trimmed().isEmpty() && cw > 0) {
                const int ha = it->property("horizontalAlignment").toInt();
                qreal x0 = 0;
                if (ha & Qt::AlignRight) x0 = it->width() - cw;
                else if (ha & Qt::AlignHCenter) x0 = (it->width() - cw) / 2;
                const QRectF r = it->mapRectToScene(QRectF(x0, 0, cw, std::max<qreal>(1, std::min(ch, it->height() > 0 ? it->height() : ch))));
                QRectF box = winRect; QString boxName = "window"; QQuickItem *boxItem = nullptr; bool scrolled = false;
                for (QQuickItem *a = it->parentItem(); a && a != w->contentItem(); a = a->parentItem()) {
                    if (a->inherits("QQuickFlickable")) { scrolled = true; boxItem = a; break; }
                    const QColor c = a->property("color").value<QColor>();
                    const bool bg = a->inherits("QQuickRectangle")
                        && (c.alpha() > 0 || [a] { auto *b = qvariant_cast<QObject *>(a->property("border"));
                                                   return b && b->property("width").toReal() > 0; }());
                    if (bg || a->clip()) { box = a->mapRectToScene(QRectF(0, 0, a->width(), a->height())); boxItem = a;
                                           boxName = a->objectName().isEmpty() ? a->metaObject()->className() : a->objectName(); break; }
                }
                if (!scrolled && (r.left() < box.left() - 1 || r.right() > box.right() + 1))
                    bad << QString("\"%1\" (%2..%3 px, %4 is %5..%6)").arg(txt.left(40)).arg(int(r.left())).arg(int(r.right()))
                               .arg(boxName).arg(int(box.left())).arg(int(box.right()));
                texts << T{it, r, boxItem, txt};
            }
        }
        for (QQuickItem *c : it->childItems()) walk(c);
    };
    walk(w->contentItem());
    for (int i = 0; i < texts.size(); ++i)
        for (int j = i + 1; j < texts.size(); ++j) {
            if (texts[i].box != texts[j].box) continue;
            const QRectF x = texts[i].r.intersected(texts[j].r);
            if (x.width() > 1.5 && x.height() > 1.5)
                bad << QString("\"%1\" overlaps \"%2\"").arg(texts[i].txt.left(30), texts[j].txt.left(30));
        }
    check(bad.isEmpty(), QString("no text overflow: %1%2").arg(where, bad.isEmpty() ? "" : "\n     " + bad.join("\n     ")));
}

static bool saveVaried(const QImage &img, const QString &path)
{
    if (img.isNull() || !img.save(path)) return false;
    const QRgb c0 = img.pixel(0, 0);
    for (int y = 0; y < img.height(); y += 11)
        for (int x = 0; x < img.width(); x += 11)
            if (img.pixel(x, y) != c0) return true;
    return false;
}

void runUiTest(QQuickWindow *win, Library *lib, const QString &shot)
{
    g_grabEngineWarnings = 0;
    if (!g_prevHandler)
        g_prevHandler = qInstallMessageHandler(grabMsgHandler);
    auto *list = win->findChild<QQuickItem *>("list");
    auto *viewer = win->findChild<QQuickItem *>("viewer");
    check(list && viewer, "list and viewer exist");
    if (!list || !viewer) { QCoreApplication::exit(1); return; }

    // The liveliness meter normally waits 1.5 s of idle between shaders; nothing
    // here checks that pacing, so let it run back to back (the scores are the same).
    if (auto *lm = win->findChild<QObject *>("livelyMaker")) lm->setProperty("idleMs", 50);
    waitFor([&] { return lib->preparing() == 0; }, 60000);
    check(lib->preparing() == 0 && lib->count() >= 4, QString("%1 shaders compiled with still frames").arg(lib->count()));
    waitFor([] { return false; }, 400);

    key(win, Qt::Key_Right);
    check(list->property("currentRow").toInt() == 1, "arrow moves to the next card");
    waitFor([] { return false; }, 600);
    fits(win, "list");
    if (!shot.isEmpty()) check(saveVaried(win->grabWindow(), shot), "list screenshot " + shot);

    const QString slug = lib->get(1).value("slug").toString();
    const QString toml = lib->shadersDir() + "/" + slug + "/shader.toml";
    key(win, Qt::Key_S, "s");
    check(readToml(toml).value("starred").toBool() && lib->rowOf(slug) == 1, "S stars and the card stays put");
    check(list->property("currentRow").toInt() == 1, "focus stays on the starred card");

    key(win, Qt::Key_Return);
    check(viewer->isVisible() && !list->isVisible(), "Enter opens the viewer");
    const int q0 = viewer->property("quality").toInt(), f0 = viewer->property("fps").toInt();
    key(win, Qt::Key_Up);
    key(win, Qt::Key_Right);
    const int q1 = viewer->property("quality").toInt(), f1 = viewer->property("fps").toInt();
    check(q1 == std::min(100, q0 + 10), QString("Up raises quality %1 -> %2").arg(q0).arg(q1));
    check(f1 == lib->stepFps(f0, 1), QString("Right steps fps %1 -> %2").arg(f0).arg(f1));
    check(lib->learnedViewerKeys(), "using the viewer keys once sets learnedViewerKeys");
    waitFor([] { return false; }, 1200);
    fits(win, "viewer");
    if (!shot.isEmpty()) {
        QString vshot = shot; vshot.replace(".png", "-viewer.png");
        check(saveVaried(win->grabWindow(), vshot), "viewer screenshot " + vshot);
    }
    for (int i = 0; i < 12; ++i) key(win, Qt::Key_Down);
    check(viewer->property("quality").toInt() == 10, "quality stops at 10%");
    {   // CRT per shader: PgUp/PgDn in 10% steps with the centred badge, saved with this shader only.
        const int row = viewer->property("row").toInt();
        const int c0 = viewer->property("crtAmount").toInt();
        check(lib->get(row).value("crt").toInt() == -1 && c0 == lib->crtAmount(), QString("CRT follows the Settings default until set (%1)").arg(c0));
        auto *meta = viewer->findChild<QQuickItem *>("captionMeta");
        const QString m0 = meta ? meta->property("text").toString() : QString();
        const QString crt0 = c0 == 0 ? QStringLiteral("crt:off") : QString("crt:%1%").arg(c0);
        check(m0.contains(crt0), QString("HUD shows the current CRT state (%1, meta %2)").arg(crt0, m0));
        key(win, Qt::Key_PageUp);
        auto *bl = viewer->findChild<QQuickItem *>("badgeLabel");
        auto *bv = viewer->findChild<QQuickItem *>("badgeValue");
        const int c1 = viewer->property("crtAmount").toInt();
        check(c1 == std::min(100, c0 + 10) && lib->get(row).value("crt").toInt() == c1
              && bl && bl->property("text").toString() == "CRT FINISH" && bv && bv->property("text").toString() == QString("%1%").arg(c1),
              QString("PgUp raises this shader's CRT with a badge (%1 -> %2, %3 %4)").arg(c0).arg(c1)
                  .arg(bl ? bl->property("text").toString() : "?", bv ? bv->property("text").toString() : "?"));
        auto *vv = viewer->findChild<QQuickItem *>("viewerView");
        check(vv && vv->property("crt").toBool() && vv->property("crtAmount").toInt() == c1, "the CRT pass runs at the shader's strength");
        const QString m1 = meta ? meta->property("text").toString() : QString();
        check(m1.contains(QString("crt:%1%").arg(c1)), QString("HUD updates live when PgUp changes CRT (%1, meta %2)").arg(c1).arg(m1));
        if (const QString sd = qEnvironmentVariable("SHADY_SHOTS"); !sd.isEmpty()) {
            for (int i = 0; i < 4; ++i) key(win, Qt::Key_PageUp); // 50%, so the scanlines show in the shot
            waitFor([] { return false; }, 250);
            win->grabWindow().save(sd + "/ui-crt-badge.png");
        }
        for (int i = 0; i < 12; ++i) key(win, Qt::Key_PageDown);
        check(viewer->property("crtAmount").toInt() == 0 && bv && bv->property("text").toString() == "Off" && vv && !vv->property("crt").toBool(),
              "PgDn stops at Off, and Off means no CRT pass");
        const QString mOff = meta ? meta->property("text").toString() : QString();
        check(mOff.contains(QStringLiteral("crt:off")), "HUD shows crt:off when CRT is Off: " + mOff);
        const int other = row == 0 ? 2 : 0;
        check(lib->get(other).value("crt").toInt() == -1, "other shaders keep the default CRT");
        lib->flush();
        check(readToml(toml).value("crt").toInt() == 0 && readToml(toml).contains("crt"), "the shader's CRT is saved in its shader.toml");
        lib->setShaderCrt(row, -1);
        check(lib->get(row).value("crt").toInt() == -1, "-1 puts it back on the Settings default");
    }
    key(win, Qt::Key_Escape);
    check(list->isVisible() && !viewer->isVisible(), "Esc returns to the list");

    {
        const QVariantMap t = readToml(toml);
        check(t.value("quality").toInt() == 10 && t.value("fps").toInt() == f1, "viewer settings saved to shader.toml");
    }
    const int before = lib->count();
    key(win, Qt::Key_H, "h");
    check(lib->count() == before - 1 && readToml(toml).value("hidden").toBool(), "H hides the shader");
    key(win, Qt::Key_Tab);
    key(win, Qt::Key_Tab);
    check(lib->filter() == Library::Hidden && lib->count() == 1, "Tab cycles to the Hidden view");
    key(win, Qt::Key_H, "h");
    check(lib->count() == 0, "H unhides from the Hidden view");
    key(win, Qt::Key_Tab);
    check(lib->filter() == Library::Trash, "Tab to the Trash view");
    key(win, Qt::Key_Tab);
    check(lib->filter() == Library::All && lib->count() == before, "back to All");

    // Trash, undo, Trash view, delete forever
    auto shotAs = [&](const QString &suffix) {
        // Settle: a couple of frames plus the longest unconditional UI animation
        // (editor pane height, 120 ms). Longer fades are waited on explicitly.
        waitFor([] { return false; }, 150);
        fits(win, suffix);
        if (shot.isEmpty()) return;
        QString p = shot; p.replace(".png", "-" + suffix + ".png");
        check(saveVaried(win->grabWindow(), p), "screenshot " + p);
    };
    auto *confirm = win->findChild<QQuickItem *>("confirm");
    auto *editor = win->findChild<QQuickItem *>("editor");
    auto *keysSheet = win->findChild<QQuickItem *>("keys");
    auto *settings = win->findChild<QQuickItem *>("settings");
    check(confirm && editor && keysSheet && settings, "dialogs and editor exist");
    if (!confirm || !editor || !keysSheet || !settings) { QCoreApplication::exit(1); return; }

    {   // Main page: title, one-row hints, Up/Down, hover tooltips, star chip, click to run, back button.
        bool title = false;
        for (QQuickItem *t : allItems(win->contentItem()))
            if (t->inherits("QQuickText") && t->isVisible() && t->property("text") == "Shady") title = true;
        check(title, "title reads Shady");
        auto *hints = list->findChild<QObject *>("hints");
        auto hintText = [&] { QStringList o; for (const QVariant &k : hints->property("keys").toList()) o << k.toList().value(1).toString(); return o.join(","); };
        check(hints && hintText() == "run,edit,navigate,switch tabs", "grid hints: run, edit, navigate, switch tabs (" + hintText() + ")");
        shotAs("grid-hints");

        {   // Edit pencil: only on the highlighted (or hovered) card, never on New; click edits.
            QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
            mouse(win, QPointF(2, 2), QEvent::MouseMove);
            waitFor([] { return false; }, 100);
            QList<QQuickItem *> pens;
            for (QQuickItem *i : allItems(win->contentItem()))
                if (i->objectName() == "editPencil" && i->isVisible()) pens << i;
            check(pens.size() == 1 && pens[0]->parentItem()->property("index").toInt() == 0,
                  QString("one pencil, on the highlighted card (%1)").arg(pens.size()));
            shotAs("grid-pencil");
            if (!pens.isEmpty()) {
                const QPointF pc = pens[0]->mapToScene(QPointF(8, 8));
                mouse(win, pc, QEvent::MouseMove); mouse(win, pc + QPointF(1, 0), QEvent::MouseMove);
                check(pens[0]->property("hot").toBool(), "the pencil turns accent under the pointer");
                waitFor([] { return false; }, 450);
                shotAs("grid-pencil-hover");
                click(win, pc + QPointF(1, 0));
                waitFor([&] { return editor->isVisible(); }, 3000);
                check(editor->isVisible(), "clicking the pencil opens the editor");
                {   // First editor open of the session, a long shader (> 10000 chars), scrolled:
                    // every line that scrolls into view must be painted (Allan's PR #12 report:
                    // lines 63-88 of Beetle Wing Cases blank until selected).
                    auto *code = editor->findChild<QQuickItem *>("code");
                    auto *flick = editor->findChild<QQuickItem *>("codeFlick");
                    const QString slug = editor->property("slug").toString();
                    const QStringList src = lib->codeOf(slug).split('\n');
                    check(lib->get(lib->rowOf(slug)).value("name") == "Beetle Wing Cases" && lib->codeOf(slug).size() > 10000,
                          QString("the first card is the long Beetle Wing Cases (%1, %2 chars)").arg(slug).arg(lib->codeOf(slug).size()));
                    waitFor([] { return false; }, 300);
                    // Painted lines among the non-empty source lines fully inside the code view.
                    auto paintedInView = [&](const QString &tag, int &firstLine, int &lastLine) {
                        const QImage img = win->grabWindow();
                        const qreal k = img.width() / qreal(win->width());
                        const QRectF view = flick->mapRectToScene(QRectF(0, 0, flick->width(), flick->height()));
                        const QPointF o = code->mapToScene(QPointF(0, 0));
                        const qreal lh = code->property("lineH").toReal();
                        const qreal top = code->property("topPadding").toReal();
                        const QColor bg = img.pixelColor(int((view.right() - 30) * k), int((view.bottom() - 4) * k));
                        int painted = 0, withText = 0; firstLine = -1; lastLine = -1;
                        QStringList blank;
                        for (int l = 0; l < src.size(); ++l) {
                            const qreal y0 = o.y() + top + l * lh, y1 = y0 + lh;
                            if (y0 < view.top() || y1 > view.bottom() - 12) continue; // whole line in view, above the sideways bar
                            if (firstLine < 0) firstLine = l + 1;
                            lastLine = l + 1;
                            if (src[l].trimmed().isEmpty()) continue;
                            ++withText;
                            int lit = 0;
                            for (int y = int((y0 + 2) * k); y < int((y1 - 2) * k); ++y)
                                for (int x = int((view.left() + 40) * k); x < int((view.right() - 14) * k); ++x) {
                                    const QColor c = img.pixelColor(x, y);
                                    if (qAbs(c.red() - bg.red()) + qAbs(c.green() - bg.green()) + qAbs(c.blue() - bg.blue()) > 90) ++lit;
                                }
                            if (lit > 3) ++painted; else blank << QString::number(l + 1);
                        }
                        if (const QString sd = qEnvironmentVariable("SHADY_SHOTS"); !sd.isEmpty()) img.save(sd + "/editor-first-open-" + tag + ".png");
                        return std::make_tuple(painted, withText, blank.join(","));
                    };
                    const qreal lh = code->property("lineH").toReal();
                    int f = 0, l = 0;
                    for (const auto &[tag, cy] : QList<std::pair<QString, qreal>>{{"top", 0}, {"line27", 26 * lh}, {"line63", 62 * lh}, {"bottom", 1e9}}) {
                        const qreal maxY = qMax<qreal>(0, flick->property("contentHeight").toReal() - flick->height());
                        flick->setProperty("contentY", qMin(cy, maxY));
                        waitFor([] { return false; }, 200);
                        const auto [painted, withText, blank] = paintedInView(tag, f, l);
                        check(withText > 5 && painted == withText,
                              QString("first open, scrolled to %1: every line in view is painted (%2/%3, lines %4-%5%6)")
                                  .arg(tag).arg(painted).arg(withText).arg(f).arg(l).arg(blank.isEmpty() ? QString() : ", blank: " + blank));
                    }
                    flick->setProperty("contentY", 0);
                    // The order Allan's desktop hit: a frame is drawn while Qt still renders only
                    // the visible blocks (> 10000 chars), and only then is that mode dropped. The
                    // blocks that were never drawn must still show up when scrolled to.
                    auto *hl = code->findChild<QObject *>("highlighter");
                    QMetaObject::invokeMethod(editor, "openShader", Q_ARG(QVariant, QString()));
                    waitFor([] { return false; }, 150);
                    QMetaObject::invokeMethod(editor, "openShader", Q_ARG(QVariant, slug));
                    code->setFlag(QQuickItem::ItemObservesViewport, true);
                    code->update();
                    win->grabWindow(); // a frame drawn in visible-blocks-only mode
                    check(hl && QMetaObject::invokeMethod(hl, "renderWhole"), "the highlighter's renderWhole can be called");
                    waitFor([] { return false; }, 200);
                    for (const auto &[tag, cy] : QList<std::pair<QString, qreal>>{{"late-line63", 62 * lh}, {"late-bottom", 1e9}}) {
                        const qreal maxY = qMax<qreal>(0, flick->property("contentHeight").toReal() - flick->height());
                        flick->setProperty("contentY", qMin(cy, maxY));
                        waitFor([] { return false; }, 200);
                        const auto [painted, withText, blank] = paintedInView(tag, f, l);
                        check(withText > 5 && painted == withText,
                              QString("drawn once in visible-only mode, then scrolled to %1: every line is painted (%2/%3, lines %4-%5%6)")
                                  .arg(tag).arg(painted).arg(withText).arg(f).arg(l).arg(blank.isEmpty() ? QString() : ", blank: " + blank));
                    }
                    flick->setProperty("contentY", 0);
                }
                key(win, Qt::Key_Escape);
                waitFor([&] { return !editor->isVisible(); }, 3000);
                const int r0 = list->property("currentRow").toInt();
                key(win, Qt::Key_Right);
                check(list->property("currentRow").toInt() == r0 + 1, "the grid has the keys back after the editor");
                mouse(win, QPointF(2, 2), QEvent::MouseMove);
            }
            QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        }

        const int cols = list->property("columns").toInt();
        const int total = lib->count() + 1; // + New shader card
        bool navOk = true; QString why;
        for (int r = 0; r < total; ++r) for (int d : {1, -1}) {
            QVariant got;
            QMetaObject::invokeMethod(list, "vertical", Q_RETURN_ARG(QVariant, got), Q_ARG(QVariant, r), Q_ARG(QVariant, d));
            const int row = r / cols, last = (total - 1) / cols, to = row + d;
            const int want = (to < 0 || to > last) ? r : std::min(total - 1, to * cols + r % cols);
            if (got.toInt() != want) { navOk = false; why += QString(" %1%2->%3(want %4)").arg(r).arg(d > 0 ? "v" : "^").arg(got.toInt()).arg(want); }
        }
        check(navOk, QString("Up/Down land on the card above/below, or the shorter row's last card (%1 cards, %2 cols)%3").arg(total).arg(cols).arg(why));
        if (total % cols != 0 && total > cols) {
            const int lastRowStart = ((total - 1) / cols) * cols, from = lastRowStart - 1; // last card of the row above
            QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, from));
            key(win, Qt::Key_Down);
            check(list->property("currentRow").toInt() == total - 1, QString("Down from %1 goes to the shorter row's last card (%2)").arg(from).arg(list->property("currentRow").toInt()));
            key(win, Qt::Key_Up);
            check(list->property("currentRow").toInt() == total - 1 - cols, "Up goes straight back up");
        }
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));

        {   // One highlight, following the last input (mouse or keys); only it plays.
            auto cards = [&] { QList<QQuickItem *> o; for (QQuickItem *c : allItems(win->contentItem()))
                if (c->property("isNew").isValid() && c->property("hot").isValid() && c->isVisible()) o << c; return o; };
            auto cardAt = [&](int i) -> QQuickItem * { for (QQuickItem *c : cards()) if (c->property("index").toInt() == i) return c; return nullptr; };
            auto hotRows = [&] { QList<int> o; for (QQuickItem *c : cards()) if (c->property("hot").toBool()) o << c->property("index").toInt(); return o; };
            auto playing = [&] { int n = 0; for (QQuickItem *c : cards()) if (c->property("live").toBool()) ++n; return n; };
            const bool canPlay = !lib->slowMachine();
            auto center = [&](int i) { QQuickItem *c = cardAt(i); return c ? c->mapToScene(QPointF(c->width() / 2, c->height() / 3)) : QPointF(); };
            const QPointF still = center(2) + QPointF(2, 2); // the cursor spot; fixed, since the focused card lifts and moves
            mouse(win, center(2), QEvent::MouseMove); mouse(win, still, QEvent::MouseMove);
            check(hotRows() == QList<int>{2} && list->property("currentRow").toInt() == 2, QString("hover takes the highlight (hot %1)").arg(hotRows().size()));
            if (canPlay) check(playing() <= 1, "only the hovered card plays");
            key(win, Qt::Key_Right);
            waitFor([&] { return hotRows() == QList<int>{3}; }, 500);
            check(hotRows() == QList<int>{3}, QString("keys move it off the hovered card (hot %1: %2)").arg(hotRows().size()).arg(QString::number(hotRows().value(0, -1))));
            if (canPlay) check(playing() <= 1, "only the key-selected card plays");
            // A synthetic hover at the same spot (as when cards scroll under a still cursor) must not steal it.
            mouse(win, still, QEvent::MouseMove);
            check(hotRows() == QList<int>{3}, "a still cursor doesn't take the highlight back");
            mouse(win, center(1), QEvent::MouseMove);
            check(hotRows() == QList<int>{1} && list->property("currentRow").toInt() == 1, "moving the mouse takes it back");
            const QString s1 = lib->get(1).value("slug").toString();
            QMetaObject::invokeMethod(list, "act", Q_ARG(QVariant, "star"), Q_ARG(QVariant, 1));
            check(lib->rowOf(s1) == 1 && list->property("currentRow").toInt() == 1, "starring from the grid doesn't move the card");
            QMetaObject::invokeMethod(list, "act", Q_ARG(QVariant, "star"), Q_ARG(QVariant, 1));
            check(lib->rowOf(s1) == 1, "unstarring doesn't move it either");
            mouse(win, QPointF(2, 2), QEvent::MouseMove);
        }

        {   // Leave-frame still: after hover, the card freezes on the last frame (this session only).
            auto *th = qobject_cast<Theme *>(qvariant_cast<QObject *>(qmlContext(list)->contextProperty("theme")));
            const bool software0 = th && th->software();
            const bool slow0 = lib->slowMachine();
            // Live previews are off on a software renderer; turn that off just for this check.
            // software has no WRITE, so setProperty() would be a no-op.
            if (th) th->setSoftware(false);
            lib->setSlowMachine(false);
            QCoreApplication::processEvents();
            check(th && !th->software() && !lib->slowMachine(), "leave-frame still: live previews enabled for the check");
            auto cardAt = [&](int i) -> QQuickItem * {
                for (QQuickItem *c : allItems(win->contentItem()))
                    if (c->objectName() == "card" && c->isVisible() && !c->property("isNew").toBool()
                        && c->property("index").toInt() == i) return c;
                return nullptr;
            };
            QQuickItem *c0 = cardAt(0);
            check(c0, "first card is on screen for the leave-frame still check");
            if (c0) {
                const QUrl still0 = c0->property("stillUrl").toUrl();
                const QString slug = c0->property("slug").toString();
                const QPointF mid = c0->mapToScene(QPointF(c0->width() / 2, c0->height() / 3));
                const QString shotDir = qEnvironmentVariable("SHADY_SHOTS", QStringLiteral("/tmp/shady-shots"));
                QDir().mkpath(shotDir);
                saveVaried(win->grabWindow(), shotDir + "/leave-still-before.png");
                mouse(win, mid, QEvent::MouseMove);
                waitFor([&] { QQuickItem *c = cardAt(0); return c && c->property("live").toBool(); }, 3000);
                check(cardAt(0) && cardAt(0)->property("live").toBool(), "hover starts the live preview for the leave-frame still");
                waitFor([] { return false; }, 1200); // play long enough that the leave time is past the default 2 s
                // The highlighted card keeps playing even if the pointer is on empty
                // chrome, so leave by moving onto another card.
                QQuickItem *c1 = cardAt(1);
                check(c1, "second card is on screen to leave the first");
                if (c1) {
                    const QPointF mid1 = c1->mapToScene(QPointF(c1->width() / 2, c1->height() / 3));
                    mouse(win, mid1, QEvent::MouseMove);
                }
                waitFor([&] {
                    QQuickItem *c = cardAt(0);
                    return c && !c->property("live").toBool() && c->property("hasSessionStill").toBool();
                }, 10000);
                c0 = cardAt(0);
                const bool gotStill = c0 && c0->property("hasSessionStill").toBool();
                const QUrl preview = c0 ? c0->property("previewSource").toUrl() : QUrl();
                QVariant t;
                QMetaObject::invokeMethod(list, "resumeAt", Q_RETURN_ARG(QVariant, t), Q_ARG(QVariant, slug));
                QVariant nStills;
                QMetaObject::invokeMethod(list, "stillCount", Q_RETURN_ARG(QVariant, nStills));
                check(gotStill && preview != still0,
                      QString("leaving a hovered card freezes its still on the last frame (session still %1, store %2, preview %3, orig %4)")
                          .arg(gotStill ? "yes" : "no")
                          .arg(nStills.toInt())
                          .arg(preview.toString().left(80), still0.toString().left(80)));
                check(t.toDouble() > 2.0, QString("leave also keeps the resume time (%1)").arg(t.toDouble(), 0, 'f', 2));
                saveVaried(win->grabWindow(), shotDir + "/leave-still-after.png");
            }
            check(g_grabEngineWarnings == 0,
                  QString("hover-leave freeze does not call grabToImage without a QML engine (%1)").arg(g_grabEngineWarnings));

            // Teardown race: a leave-grab is queued (or already in flight) and the
            // cards go away before it finishes (tab switch, GridView recycle, close).
            auto viewsOn = [&] {
                QList<QQuickItem *> o;
                for (QQuickItem *c : allItems(win->contentItem()))
                    if (c->metaObject()->indexOfMethod("beginLeaveGrab()") >= 0 && c->width() >= 1)
                        o << c;
                return o;
            };
            auto startGrabs = [&] {
                const auto views = viewsOn();
                int n = 0;
                for (QQuickItem *v : views)
                    if (QMetaObject::invokeMethod(v, "beginLeaveGrab")) ++n;
                return n;
            };
            auto flushDeadThenSpin = [&](int ms) {
                // Destroy delegates first (model reset uses deleteLater), then let
                // the already-queued Qt.callLater run on the now-dead items.
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                waitFor([] { return false; }, ms);
            };

            // Pending callLater: start grabs, change tab, flush deletions, then spin.
            const int nPending = startGrabs();
            lib->setFilter(Library::Starred);
            flushDeadThenSpin(400);
            check(nPending >= 8 && g_grabEngineWarnings == 0,
                  QString("switching tabs with a pending leave-grab does not warn (%1 warnings, %2 views)").arg(g_grabEngineWarnings).arg(nPending));
            lib->setFilter(Library::All);
            waitFor([] { return false; }, 200);

            // In-flight: let the grabs start, then destroy the delegates.
            const int nFlight = startGrabs();
            waitFor([] { return false; }, 50);
            const int beforeFlight = g_grabEngineWarnings;
            lib->setFilter(Library::Starred);
            flushDeadThenSpin(400);
            check(nFlight >= 8 && g_grabEngineWarnings == beforeFlight,
                  QString("switching tabs with an in-flight leave-grab does not warn (%1 new warnings, %2 views)")
                      .arg(g_grabEngineWarnings - beforeFlight).arg(nFlight));
            lib->setFilter(Library::All);
            waitFor([] { return false; }, 200);

            if (th) th->setSoftware(software0);
            lib->setSlowMachine(slow0);
            QCoreApplication::processEvents();
            mouse(win, QPointF(2, 2), QEvent::MouseMove);
        }

        {   // Grid motion try-out: gliding outline that retargets, and a lift skipped on auto-repeat.
            // Pause the background liveliness meter: with many examples it can hitch
            // llvmpipe and make the 30–40 ms glide samples miss the motion.
            QObject *lively = win->findChild<QObject *>("livelyMaker");
            const bool livelyPaused = lively && lively->property("paused").toBool();
            if (lively) lively->setProperty("paused", true);
            QQuickItem *hl = nullptr;
            for (QQuickItem *i : allItems(win->contentItem())) if (i->objectName() == "cardHighlight") hl = i;
            auto cardAt = [&](int i) -> QQuickItem * { for (QQuickItem *c : allItems(win->contentItem()))
                if (c->property("lift").isValid() && c->isVisible() && c->property("index").toInt() == i) return c; return nullptr; };
            auto pause = [](int ms) { waitFor([] { return false; }, ms); };
            const bool motion0 = lib->gridMotion(), lift0 = lib->gridLift();
            lib->setGridMotion(true); lib->setGridLift(true);
            QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
            pause(300);
            check(hl && hl->isVisible(), "grid motion: one shared highlight outline");
            if (hl && lib->count() >= 3) {
                const double x0 = hl->x(), y0 = hl->y();
                key(win, Qt::Key_Right);
                pause(40);
                QQuickItem *c2 = cardAt(2);
                const double midX = hl->x(), midY = hl->y();
                check(midX != x0 || midY != y0, "the highlight is already moving right after the key press");
                check(hl->property("gliding").toBool() && !hl->property("retarget").toBool(), "a glide from rest eases both ends (InOutCubic)");
                key(win, Qt::Key_Right); // course change mid-glide
                check(hl->property("retarget").toBool(), "a course change mid-glide continues with OutCubic");
                const double atTurn = hl->x();
                pause(30);
                check(qAbs(hl->x() - atTurn) > 4, QString("no stall after the course change (moved %1 px in 30 ms)").arg(qAbs(hl->x() - atTurn)));
                pause(140);              // one ~120 ms glide, not two queued ones
                c2 = cardAt(2);
                check(c2 && qAbs(hl->x() - (c2->x() + 4)) < 1 && qAbs(hl->y() - (c2->y() + 4)) < 1,
                      QString("a second key mid-glide retargets instead of queueing (hl %1,%2 card %3,%4)")
                          .arg(hl->x()).arg(hl->y()).arg(c2 ? c2->x() + 4 : -1).arg(c2 ? c2->y() + 4 : -1));
                check(c2 && c2->property("lift").toBool(), "the focused card lifts");
                waitFor([&] { return c2 && qAbs(c2->scale() - 1.03) < 0.001; }, 500);
                check(c2 && qAbs(c2->scale() - 1.03) < 0.001, "the lift settles at 1.03");
                // Held key: auto-repeat presses skip the lift until the key comes up.
                QKeyEvent rep(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier, {}, true);
                QGuiApplication::sendEvent(win, &rep); QCoreApplication::processEvents();
                QQuickItem *c1 = cardAt(1);
                check(list->property("keyRepeating").toBool() && c1 && !c1->property("lift").toBool(), "no lift while a key auto-repeats");
                QKeyEvent up(QEvent::KeyRelease, Qt::Key_Left, Qt::NoModifier);
                QGuiApplication::sendEvent(win, &up); QCoreApplication::processEvents();
                check(c1 && c1->property("lift").toBool(), "the lift settles once repeating stops");
                // Toggles off: old per-card outline, no lift, no shared highlight.
                lib->setGridMotion(false); lib->setGridLift(false);
                QCoreApplication::processEvents();
                waitFor([&] { return c1 && c1->scale() == 1.0; }, 500);
                check(!hl->isVisible() && c1 && !c1->property("lift").toBool() && c1->scale() == 1.0 && c1->property("hot").toBool(),
                      "grid_motion/grid_lift off restore the old highlight");
            }
            lib->setGridMotion(motion0); lib->setGridLift(lift0);
            QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
            if (lively) lively->setProperty("paused", livelyPaused);
        }
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));

        // Hover the first card's star chip: outlined star + "Star" tooltip after ~400 ms.
        QQuickItem *chip = nullptr, *xchip = nullptr;
        // An unstarred card, so the hover shows the outlined star.
        QString target = lib->get(0).value("slug").toString();
        for (int i = 0; i < lib->count(); ++i) if (!lib->get(i).value("starred").toBool()) { target = lib->get(i).value("slug").toString(); break; }
        auto firstOf = [&](const char *name) -> QQuickItem * {
            // The chip on the card for row 0 (by slug, not position: the grid may be scrolled).
            const QString want = target;
            for (QQuickItem *c : allItems(win->contentItem())) {
                if (c->objectName() != QLatin1String(name)) continue;
                for (QQuickItem *a = c; a; a = a->parentItem())
                    if (a->property("slug").isValid() && a->property("isNew").isValid()) { if (a->property("slug") == want) return c; break; }
            }
            return nullptr;
        };
        chip = firstOf("starChip"); xchip = firstOf("trashChip");
        const QString slug0 = target;
        const bool origStar = lib->get(lib->rowOf(target)).value("starred").toBool();
        if (origStar) { lib->toggleStar(lib->rowOf(target)); waitFor([&] { return !lib->get(lib->rowOf(target)).value("starred").toBool(); }, 2000); chip = firstOf("starChip"); xchip = firstOf("trashChip"); }
        const bool was = false; // the card starts unstarred
        check(!lib->get(lib->rowOf(target)).value("starred").toBool(), "tooltip card starts unstarred");
        if (chip && xchip) {
            mouse(win, xchip->mapToScene(QPointF(-40, 60)), QEvent::MouseMove); // hover the card first: the star shows
            waitFor([&] { return chip->isVisible(); }, 3000);
            const QPointF c = chip->mapToScene(QPointF(9, 9));
            mouse(win, c, QEvent::MouseMove);
            QQuickItem *tip = nullptr; for (QQuickItem *t : allItems(chip)) if (t->objectName() == "tip") tip = t;
            check(tip && !tip->isVisible(), "tooltip waits before showing");
            waitFor([&] { return chip->isVisible() && xchip->opacity() > 0.5; }, 3000);
            check(chip->isVisible() && xchip->opacity() > 0.5, "hovering the star keeps both the star and × chips");
            waitFor([&] { if (tip && !tip->isVisible()) mouse(win, chip->mapToScene(QPointF(9, 9)), QEvent::MouseMove); return tip && tip->isVisible(); }, 5000); // slow machines: keep hovering, poll up to 5 s
            check(tip && tip->isVisible() && tip->property("text") == (was ? "Unstar" : "Star"), "star tooltip names the action: " + (tip ? tip->property("text").toString() : QString()));
            check(xchip->property("tipText") == "Trash", "× tooltip says Trash");
            fits(win, "tooltip-star");
            if (!shot.isEmpty()) {
                QString p = shot; p.replace(".png", "-tooltip-star.png");
                const QImage img = win->grabWindow();
                check(tip->isVisible() && saveVaried(img, p), QString("screenshot %1 (tooltip %2)").arg(p).arg(tip->isVisible() ? "shown" : "hidden"));
            }
            const QPointF c2 = chip->mapToScene(QPointF(9, 9)); // the chips reflow once × shows
            click(win, c2);
            check(lib->rowOf(slug0) >= 0, "the star click doesn't trash the card");
            check(lib->get(lib->rowOf(slug0)).value("starred").toBool() == !was, "clicking the star chip toggles the star");
            chip = firstOf("starChip");
            check(chip && chip->property("tipText") == (was ? "Star" : "Unstar"), "tooltip text follows the star state");
            const int r0 = lib->rowOf(slug0);
            lib->toggleStar(r0); // put it back
            waitFor([&] { return lib->get(lib->rowOf(slug0)).value("starred").toBool() == was; }, 2000);
            if (origStar) lib->toggleStar(lib->rowOf(slug0)); // the original star state
            check(lib->get(lib->rowOf(slug0)).value("starred").toBool() == was, QString("star restored (was %1, now %2, row %3)").arg(was).arg(lib->get(lib->rowOf(slug0)).value("starred").toBool()).arg(r0) + QString(" filter %1 count %2").arg(int(lib->filter())).arg(lib->count()));
            mouse(win, QPointF(2, 2), QEvent::MouseMove);
        } else check(false, "star and × chips exist");

        // Left-click a card runs it; the mouse back button acts like Esc.
        // Caption layout is then measured on Northern Veil, a short built-in name,
        // so the 620 px "hints share the name's row" checks don't depend on
        // whichever example now sorts first alphabetically.
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        lib->setLearnedViewerKeys(false); // the caption test starts as a fresh user
        const QString clickSlug = lib->get(0).value("slug").toString();
        auto chipOn = [&](const QString &slug) -> QQuickItem * {
            for (QQuickItem *c : allItems(win->contentItem())) {
                if (c->objectName() != QLatin1String("starChip")) continue;
                for (QQuickItem *a = c; a; a = a->parentItem())
                    if (a->property("slug").isValid() && a->property("isNew").isValid()) {
                        if (a->property("slug") == slug) return c;
                        break;
                    }
            }
            return nullptr;
        };
        waitFor([&] { return chipOn(clickSlug); }, 3000);
        if (auto *c0 = chipOn(clickSlug)) {
            const QPointF mid = c0->mapToScene(QPointF(-60, 60));
            click(win, mid);
            check(viewer->isVisible() && !list->isVisible(), "a left click on a card runs it");
            key(win, Qt::Key_Escape);
            waitFor([&] { return list->isVisible() && !viewer->isVisible(); }, 3000);
            QMetaObject::invokeMethod(list, "focusSlug", Q_ARG(QVariant, QStringLiteral("northern-veil")));
            lib->setLearnedViewerKeys(false);
            key(win, Qt::Key_Return);
            waitFor([&] { return viewer->isVisible() && !list->isVisible(); }, 3000);
            check(viewer->isVisible() && !list->isVisible(), "Enter opens Northern Veil for the caption layout");
            auto *caption = viewer->findChild<QQuickItem *>("caption");
            auto *badgeItem = viewer->findChild<QQuickItem *>("badge");
            auto vis = [&](const char *name) { int n = 0; for (QQuickItem *i : allItems(viewer)) if (i->objectName() == QLatin1String(name) && i->isVisible()) ++n; return n; };
            check(caption && badgeItem, "caption and badge exist");
            if (!caption || !badgeItem) { QCoreApplication::exit(1); return; }
            check(!lib->learnedViewerKeys(), "fresh user hasn't learned the viewer keys");
            waitFor([&] { return caption->opacity() >= 0.999; }, 2000); // fade-in done
            check(vis("captionName") == 1 && vis("captionMeta") == 1 && !badgeItem->isVisible(), "start: caption with name and meta, no badge");
            check(vis("captionHint") == 4, QString("fresh user, 620 px: four hints, PgUp/PgDn left out as it doesn't fit (%1)").arg(vis("captionHint")));
            if (auto *m = viewer->findChild<QQuickItem *>("captionMeta")) {
                const QString t = m->property("text").toString();
                check(t == t.toLower() && t.contains("quality:") && t.contains("fps") && t.contains("crt:"),
                      "meta line is lower case with quality, fps and crt: " + t);
                check(t.contains("crt:off") || t.contains("crt:fra") || QRegularExpression("crt:\\d+%").match(t).hasMatch(),
                      "HUD names the CRT state (off or a percentage): " + t);
            }
            if (const QString sd = qEnvironmentVariable("SHADY_SHOTS"); !sd.isEmpty())
                win->grabWindow().save(sd + "/viewer-hud.png");
            auto *capOverlay = caption;
            auto layout = [&](const QString &what, bool wantWrapped) {
                waitFor([] { return false; }, 300);
                auto *n = viewer->findChild<QQuickItem *>("captionName"), *h = viewer->findChild<QQuickItem *>("captionHints");
                if (!n || !h) { check(false, "caption name and hints exist"); return; }
                const QRectF nr = n->mapRectToScene(QRectF(0, 0, n->implicitWidth(), n->height()));
                const QRectF hr = h->mapRectToScene(QRectF(0, 0, h->width(), h->height()));
                const double m = std::round(win->width() * 0.03);
                const bool wrapped = capOverlay->property("wrapped").toBool();
                check(wrapped == wantWrapped, QString("%1: hints %2 (window %3 px)").arg(what, wantWrapped ? "wrap" : "share the name's row").arg(win->width()));
                check(std::abs(nr.left() - m) < 2 && nr.bottom() > win->height() * 0.8, what + ": name sits bottom-left");
                if (!wrapped) {
                    check(std::abs(hr.right() - (win->width() - m)) < 2, what + ": hints sit bottom-right");
                    check(hr.left() - nr.right() >= 24, QString("%1: at least 24 px between name and hints (%2)").arg(what).arg(hr.left() - nr.right()));
                    const double nb = nr.top() + n->baselineOffset(), hb = hr.top() + h->baselineOffset();
                    check(std::abs(nb - hb) < 2, QString("%1: hints on the name's baseline (%2 vs %3)").arg(what).arg(hb).arg(nb));
                } else {
                    check(std::abs(hr.left() - m) < 2, what + ": wrapped hints left-aligned with the name");
                    check(hr.top() >= nr.bottom() - 4 && hr.bottom() <= win->height(), what + ": wrapped hints sit under the name, on screen");
                }
            };
            const QSize orig = win->size();
            layout("default window", false);
            win->resize(1280, 720);
            mouse(win, QPointF(200, 200), QEvent::MouseMove);
            layout("wide window", false);
            {
                bool crtShown = false;
                for (QQuickItem *i : allItems(viewer))
                    if (i->objectName() == QLatin1String("captionHint") && i->isVisible() && i->property("modelData").toList().value(0) == "pg↑↓") crtShown = true;
                check(vis("captionHint") == 5 && crtShown, QString("wide window: the PgUp/PgDn hint shows too (%1 hints)").arg(vis("captionHint")));
            }
            shotAs("live-fresh-wide");
            win->resize(400, 700);
            mouse(win, QPointF(200, 200), QEvent::MouseMove);
            layout("narrow window", true);
            check(vis("captionHint") == 4, QString("narrow window: the PgUp/PgDn hint is left out (%1 hints)").arg(vis("captionHint")));
            shotAs("live-fresh");
            win->resize(orig);
            mouse(win, QPointF(200, 210), QEvent::MouseMove);
            layout("default window again", false);
            key(win, Qt::Key_Up);
            check(lib->learnedViewerKeys(), "changing quality sets learnedViewerKeys");
            auto *bv = viewer->findChild<QQuickItem *>("badgeValue");
            auto *bl = viewer->findChild<QQuickItem *>("badgeLabel");
            waitFor([&] { return badgeItem->opacity() >= 0.999 && caption->opacity() <= 0.001; }, 2000);
            check(bv && bv->isVisible() && !bv->property("text").toString().isEmpty(), "changed value shows big in the centred badge");
            check(bl && bl->isVisible() && bl->property("text") == "QUALITY", "badge names the changed setting: " + (bl ? bl->property("text").toString() : QString()));
            check(!caption->isVisible(), "the caption steps aside for the badge");
            if (auto *b = viewer->findChild<QQuickItem *>("badgeBox")) {
                const QRectF r = b->mapRectToScene(QRectF(0, 0, b->width(), b->height()));
                check(std::abs(r.center().x() - win->width() / 2.0) < 2 && std::abs(r.center().y() - win->height() / 2.0) < 2, "badge sits dead centre");
                check(b->property("radius").toReal() == 0, "badge has square corners");
            }
            shotAs("live-badge");
            waitFor([&] { return !badgeItem->isVisible(); }, 3000);
            check(!badgeItem->isVisible(), "badge fades after 1.2 s");
            mouse(win, QPointF(win->width() / 2.0, win->height() / 3.0), QEvent::MouseMove);
            waitFor([&] { return caption->opacity() >= 0.999; }, 2000);
            check(caption->isVisible() && vis("captionHint") == 2, QString("learned user: two hints (%1)").arg(vis("captionHint")));
            shotAs("live-learned");
            key(win, Qt::Key_Question);
            auto *vk = viewer->findChild<QQuickItem *>("viewerKeys");
            check(vk && vk->isVisible(), "? opens the key sheet in the viewer");
            check(vk && vk->property("from").toString() == "viewer" && vk->property("glow").toReal() == 0, "viewer key sheet: no context highlight");
            check(vk->property("title") == "Viewer keys" && vk->property("shownGroups").toStringList() == QStringList{"Viewer", "General"},
                  "viewer sheet shows only viewer keys: " + vk->property("shownGroups").toStringList().join(","));
            shotAs("keys-ctx-viewer");
            waitFor([&] { return !caption->isVisible(); }, 2500);
            check(!caption->isVisible(), "caption hides while the key sheet is open");
            {   // the gated highlight still works when switched back on
                key(win, Qt::Key_Escape);
                vk->setProperty("contextHighlight", true);
                key(win, Qt::Key_Question);
                check(vk->property("glow").toReal() > 0.9, "contextHighlight: true brings the VIEWER highlight back");
                waitFor([&] { return vk->property("glow").toReal() == 0; }, 3500);
                check(vk->property("glow").toReal() == 0, "highlight eases out by ~2.4 s");
                vk->setProperty("contextHighlight", false);
            }
            key(win, Qt::Key_Escape);
            check(vk && !vk->isVisible() && viewer->isVisible(), "esc closes the key sheet, not the viewer");
            {   // Keys must still reach the viewer after the sheet (Esc and click close).
                const int q = viewer->property("quality").toInt();
                key(win, Qt::Key_Down);
                check(viewer->property("quality").toInt() == std::max(10, q - 10), QString("viewer keys work after the key sheet (Esc) %1 -> %2").arg(q).arg(viewer->property("quality").toInt()));
                key(win, Qt::Key_Up);
                key(win, Qt::Key_Question);
                click(win, QPointF(6, win->height() - 6)); // the scrim, outside the panel
                check(!vk->isVisible() && viewer->isVisible(), "click closes the viewer key sheet");
                key(win, Qt::Key_Down);
                check(viewer->property("quality").toInt() == std::max(10, q - 10), "viewer keys work after the key sheet (click)");
                key(win, Qt::Key_Up);
            }
            lib->setLearnedViewerKeys(false);
            key(win, Qt::Key_Down); // undo the quality change
            click(win, QPointF(win->width() / 2.0, 30), Qt::BackButton);
            check(list->isVisible() && !viewer->isVisible(), "mouse back button closes the viewer like Esc");
            click(win, QPointF(win->width() / 2.0, 30), Qt::BackButton);
            check(list->isVisible(), "back button on the list doesn't quit");
        }
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));

        key(win, Qt::Key_Space, " ");
        check(hintText().contains("extend") && hintText().contains("star") && !hintText().contains("run"), "selection hints replace the grid's: " + hintText());
        shotAs("grid-selection-hints");
        key(win, Qt::Key_Escape);
        check(hintText() == "run,edit,navigate,switch tabs", "hints return after clearing the selection");

        if (auto *up = Updates::instance()) up->setLatest(up->current()); // " · latest" in the shot
        key(win, Qt::Key_Question, "?");
        check(keysSheet->isVisible(), "? opens the key list");
        check(keysSheet->property("from").toString() == "browse" && keysSheet->property("glow").toReal() == 0, "grid key sheet: no context highlight");
        check(keysSheet->property("title") == "Browse keys" && keysSheet->property("shownGroups").toStringList() == QStringList{"Browse", "General", "Organize"},
              "grid sheet: Browse keys with Browse, General, Organize: " + keysSheet->property("shownGroups").toStringList().join(","));
        auto *toggle = keysSheet->findChild<QObject *>("footerToggle");
        check(toggle && toggle->property("text") == "? all keys", "context footer offers ? all keys");
        shotAs("keys-ctx-grid");
        key(win, Qt::Key_Question, "?");
        check(keysSheet->isVisible() && keysSheet->property("title") == "All keys" && keysSheet->property("shownGroups").toStringList().contains("Mouse")
              && toggle && toggle->property("text") == "? back", "? again shows all keys, with ? back");
        shotAs("keys-ctx-all");
        key(win, Qt::Key_Question, "?");
        check(keysSheet->isVisible() && keysSheet->property("title") == "Browse keys" && !keysSheet->property("shownGroups").toStringList().contains("Mouse"),
              "? once more goes back to the context keys");
        if (auto *up = Updates::instance()) up->setLatest("");
        shotAs("keys-overlay");
        click(win, QPointF(win->width() / 2.0, 30), Qt::BackButton);
        check(!keysSheet->isVisible(), "back button closes the key list");
        {
            const int r0 = list->property("currentRow").toInt();
            key(win, Qt::Key_Right);
            check(list->property("currentRow").toInt() == r0 + 1, "grid keys work after the key list (back button)");
            key(win, Qt::Key_Question, "?"); key(win, Qt::Key_Question, "?"); key(win, Qt::Key_Escape);
            check(!keysSheet->isVisible(), "esc closes the key list from all keys");
            key(win, Qt::Key_Left);
            check(list->property("currentRow").toInt() == r0, "grid keys work after the key list (?)");
        }
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    }

    {   // No blink: starring, unstarring in Starred, and a tab round trip keep the
        // surviving cards' delegates (no model reset, so nothing is re-created).
        auto cards = [&] { QList<QPointer<QQuickItem>> o;
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *it) { for (auto *c : it->childItems()) {
                if (c->objectName() == "card" && !c->property("isNew").toBool() && c->isVisible()) o << c; walk(c); } };
            walk(win->contentItem()); return o; };
        auto alive = [](const QList<QPointer<QQuickItem>> &l) { int n = 0; for (auto &p : l) n += !p.isNull(); return n; };
        auto settle = [] { waitFor([] { return false; }, 80); };
        lib->setFilter(Library::All); settle();
        const auto a0 = cards();
        int created = 0;
        QObject::connect(lib, &QAbstractItemModel::rowsInserted, win, [&](const QModelIndex &, int f, int l) { created += l - f + 1; });
        QObject::connect(lib, &QAbstractItemModel::modelReset, win, [&] { created += 1000; });
        lib->toggleStar(0); settle(); lib->toggleStar(0); settle();
        check(a0.size() > 1 && alive(a0) == a0.size() && created == 0, QString("star toggle re-creates no card (%1/%2 alive, %3 created)").arg(alive(a0)).arg(a0.size()).arg(created));
        const QString s0 = lib->get(0).value("slug").toString(), s1 = lib->get(1).value("slug").toString();
        const bool o0 = lib->get(0).value("starred").toBool(), o1 = lib->get(1).value("starred").toBool();
        if (!o0) lib->toggleStar(0);
        if (!o1) lib->toggleStar(1);
        lib->setFilter(Library::Starred); settle();
        const auto st = cards();
        created = 0;
        lib->toggleStar(lib->rowOf(s0)); settle();
        check(st.size() >= 2 && alive(st) == st.size() - 1 && created == 0, QString("unstarring in Starred removes only that card (%1/%2 alive)").arg(alive(st)).arg(st.size()));
        lib->setFilter(Library::All); settle();
        if (o0) lib->toggleStar(lib->rowOf(s0));
        if (!o1) lib->toggleStar(lib->rowOf(s1));
        settle();
        const auto a1 = cards();
        created = 0;
        lib->setFilter(Library::Starred); settle(); lib->setFilter(Library::All); settle();
        check(created < 1000, "tab switch is incremental, not a model reset");
        QObject::disconnect(lib, &QAbstractItemModel::rowsInserted, win, nullptr);
        QObject::disconnect(lib, &QAbstractItemModel::modelReset, win, nullptr);
        Q_UNUSED(a1);
    }

    {   // Empty Starred / Hidden / Trash tabs, the header count per tab, and the key sheet's about line.
        auto *hc = win->findChild<QQuickItem *>("headerCount");
        auto *es = win->findChild<QQuickItem *>("emptyState");
        auto *about = keysSheet->findChild<QQuickItem *>("about");
        auto *ast = keysSheet->findChild<QQuickItem *>("aboutState");
        Updates *up = Updates::instance();
        check(hc && es && about && ast && up, "empty state, header count and about line exist");
        if (!hc || !es || !about || !ast || !up) { QCoreApplication::exit(1); return; }
        auto settle = [] { waitFor([] { return false; }, 60); };
        auto hcText = [&] { return hc->isVisible() ? hc->property("text").toString() : QString(); };
        check(hcText() == QString("%1 shaders").arg(lib->count()), "All shows the shader count: " + hcText());
        auto drain = [&](Library::Filter f, auto flip) { QStringList o; lib->setFilter(f);
            while (lib->count() > 0) { o << lib->get(0).value("slug").toString(); flip(0); } settle(); return o; };
        const QStringList starred = drain(Library::Starred, [&](int r) { lib->toggleStar(r); });
        check(!hc->isVisible(), "no header count on an empty Starred tab");
        check(es->isVisible() && es->property("title") == "nothing starred yet"
              && es->property("keyHint").toStringList() == QStringList{"s", "star a shader"}, "Starred empty state with the s hint");
        shotAs("empty-starred");
        const QStringList hidden = drain(Library::Hidden, [&](int r) { lib->toggleHidden(r); });
        check(!hc->isVisible() && es->isVisible() && es->property("title") == "nothing hidden"
              && es->property("keyHint").toStringList() == QStringList{"h", "hide a shader"}, "Hidden empty state with the h hint");
        shotAs("empty-hidden");
        lib->setFilter(Library::Trash);
        const QStringList trashed = lib->allSlugs();
        lib->restoreMany(trashed); settle();
        check(lib->count() == 0 && !hc->isVisible() && es->isVisible() && es->property("title") == "trash is empty"
              && es->property("line") == "just chillin'", "Trash empty state: just chillin'");
        shotAs("empty-trash");
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        up->setLatest(up->current());
        key(win, Qt::Key_Question, "?");
        check(keysSheet->isVisible() && keysSheet->property("title") == "Trash keys"
              && keysSheet->property("shownGroups").toStringList() == QStringList{"Trash", "General"}, "Trash sheet: Trash and General only");
        shotAs("keys-ctx-trash");
        key(win, Qt::Key_Escape);
        check(!keysSheet->isVisible(), "esc closes the Trash sheet");
        lib->setFilter(Library::All);
        const QString one = lib->get(0).value("slug").toString();
        lib->toggleStar(0); lib->setFilter(Library::Starred); settle();
        check(hcText() == "1 starred" && !es->isVisible(), "Starred shows its own count: " + hcText());
        shotAs("header-count");
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        key(win, Qt::Key_Question, "?");
        check(keysSheet->property("title") == "Starred keys", "Starred tab: Starred keys");
        shotAs("keys-ctx-starred");
        key(win, Qt::Key_Escape);
        lib->toggleStar(0);
        lib->setFilter(Library::All);  // put everything back
        for (const QString &sl : starred) lib->toggleStar(lib->rowOf(sl));
        for (const QString &sl : hidden) lib->toggleHidden(lib->rowOf(sl));
        lib->trashMany(trashed);
        lib->setFilter(Library::Trash); settle();
        check(hcText() == QString("%1 in trash").arg(trashed.size()) || trashed.isEmpty(), "Trash shows its own count: " + hcText());
        lib->setFilter(Library::Hidden); settle();
        check(hcText() == (hidden.isEmpty() ? QString() : QString("%1 hidden").arg(hidden.size())), "Hidden count follows the tab: " + hcText());
        lib->setFilter(Library::All); settle();
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));

        const QString base = "shady v" + QCoreApplication::applicationVersion();
        check(QCoreApplication::applicationVersion() == SHADY_VERSION, "about version comes from the app");
        key(win, Qt::Key_Question, "?");
        up->setLatest(""); settle();
        check(about->property("text") == base && !ast->isVisible(), "about line, unknown update state: " + about->property("text").toString());
        up->setLatest("v" + up->current()); settle();
        check(about->property("text") == base + " · latest" && ast->property("color").value<QColor>() != win->findChild<QObject *>("ui")->property("accent").value<QColor>(),
              "about line says latest, dim: " + about->property("text").toString());
        waitFor([&] { return keysSheet->property("glow").toReal() <= 0; }, 3000);
        shotAs("keys-about-latest");
        up->setLatest("99.1.0"); settle();
        check(about->property("text") == base + " · v99.1.0 available" && ast->property("color").value<QColor>() == win->findChild<QObject *>("ui")->property("accent").value<QColor>(),
              "about line names the newer release in accent: " + about->property("text").toString());
        shotAs("keys-about-available");
        up->setLatest("0.0.1"); settle();
        check(up->state() == "latest", "an older release still reads latest");
        up->setLatest("");
        key(win, Qt::Key_Escape);
        check(!keysSheet->isVisible(), "key sheet closes");
    }

    list->setProperty("currentRow", 1);
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 1));
    const QString victim = lib->get(1).value("slug").toString();
    key(win, Qt::Key_Delete);
    check(confirm->isVisible() && lib->trashCount() == 0, "Del asks before moving to Trash");
    shotAs("delete-confirm");
    key(win, Qt::Key_Escape);
    check(!confirm->isVisible() && lib->trashCount() == 0 && lib->rowOf(victim) == 1, "Esc keeps it");
    key(win, Qt::Key_Right);
    check(list->property("currentRow").toInt() == 2, "keys work after cancelling");
    key(win, Qt::Key_Left);
    key(win, Qt::Key_Delete);
    key(win, Qt::Key_Return);
    check(lib->trashCount() == 1 && lib->rowOf(victim) == -1, "Enter moves to Trash");
    check(list->property("currentRow").toInt() == 0, "focus moves to the previous card");
    check(list->property("note").toString() == "Moved to Trash · ctrl+z undo", "Moved to Trash note");
    key(win, Qt::Key_Z, "", Qt::ControlModifier);
    check(lib->trashCount() == 0 && lib->rowOf(victim) >= 0, "Ctrl+Z undoes it");
    key(win, Qt::Key_Delete); key(win, Qt::Key_Return);
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    {   // The card's × chip and the menu's "Move to Trash" ask too.
        const QString s0 = lib->get(0).value("slug").toString();
        QMetaObject::invokeMethod(list, "act", Q_ARG(QVariant, "trash"), Q_ARG(QVariant, 0));
        check(confirm->isVisible() && lib->rowOf(s0) == 0, "× chip / menu trash asks first");
        key(win, Qt::Key_Escape);
        check(!confirm->isVisible() && lib->rowOf(s0) == 0, "Esc keeps it (× chip)");
    }
    key(win, Qt::Key_Delete); key(win, Qt::Key_Return);
    check(lib->trashCount() == 2, "two in the Trash");
    key(win, Qt::Key_Backtab);
    check(lib->filter() == Library::Trash && lib->count() == 2, "Shift+Tab to the Trash view");
    key(win, Qt::Key_Delete);
    check(confirm->isVisible(), "Del in Trash asks first");
    shotAs("trash-confirm");
    key(win, Qt::Key_Escape);
    check(!confirm->isVisible() && lib->trashCount() == 2, "Esc cancels");
    key(win, Qt::Key_Return);
    check(lib->trashCount() == 1 && list->property("note").toString().startsWith("Restored “"), "Enter restores");
    key(win, Qt::Key_Delete);
    key(win, Qt::Key_Return);
    check(!confirm->isVisible() && lib->trashCount() == 0, "Enter deletes forever (focus on Delete forever)");
    key(win, Qt::Key_Tab);
    check(lib->filter() == Library::All, "Tab from an empty Trash goes to All");

    {   // Theme shapes: live rounding (fake hyprctl on PATH), confirm buttons, tip, editor.
        QObject *th = qvariant_cast<QObject *>(qmlContext(list)->contextProperty("theme"));
        QTemporaryDir bin;
        const QString out = bin.path() + "/out.json";
        auto put = [](const QString &p, const QByteArray &d) { QFile f(p); if (!f.open(QIODevice::WriteOnly)) qWarning("selftest: could not open a test file"); f.write(d); };
        put(bin.path() + "/hyprctl", ("#!/bin/sh\ncat '" + out + "'\n").toUtf8());
        QFile::setPermissions(bin.path() + "/hyprctl", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", bin.path().toUtf8() + ":" + oldPath);
        qputenv("HYPRLAND_INSTANCE_SIGNATURE", "shady-ui-test");
        const QString shotDir = qEnvironmentVariable("SHADY_THEME_SHOTS");
        auto themeShot = [&](const QString &name) {
            waitFor([] { return false; }, 200);
            if (!shotDir.isEmpty()) check(saveVaried(win->grabWindow(), shotDir + "/screenshot-theme-" + name + ".png"), "theme screenshot " + name);
        };
        auto setR = [&](int r) {
            put(out, QByteArray("{\"int\": ") + QByteArray::number(r) + "}");
            QMetaObject::invokeMethod(th, "refresh");
            waitFor([&] { return th->property("rounding").toInt() == r; }, 2500);
            return th->property("rounding").toInt() == r;
        };
        check(setR(10), "UI follows hyprctl rounding (R=10)");
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        std::printf("icon font: %s\n", qPrintable(th->property("iconFont").toString()));
        // Show the standard glyphs: a starred card, a selected (checked) card, the hot card's pencil.
        lib->toggleStar(1);
        key(win, Qt::Key_Space);
        themeShot("grid-r10");
        key(win, Qt::Key_Space);
        lib->toggleStar(1);
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));

        // Non-destructive (Move to Trash): accent action, focus on it, arrows switch, scrim click cancels.
        const int inTrash = lib->trashCount();
        key(win, Qt::Key_Delete);
        auto *act = confirm->findChild<QQuickItem *>("confirmAction");
        auto *can = confirm->findChild<QQuickItem *>("confirmCancel");
        check(act && can && confirm->isVisible(), "confirm has Cancel and the action");
        if (act && can) {
            check(act->property("tone").toString() == "accent" && act->hasActiveFocus(), "Move to Trash: accent action, focused first");
            check(can->mapToScene({0, 0}).x() < act->mapToScene({0, 0}).x()
                  && qAbs(can->mapToScene({0, 0}).y() - act->mapToScene({0, 0}).y()) < 1, "Cancel first, action last, one row");
            check(act->property("radius").toInt() == 4, "dialog buttons use min(R, 4)");
            const QString n0 = lib->get(0).value("name").toString();
            check(confirm->property("title").toString() == "Move to Trash?"
                  && confirm->property("line").toString() == "“" + n0 + "” will be moved to the Trash."
                  && confirm->property("detail").toString() == "You can restore it from there.", "Trash dialog copy, name in curly quotes");
            themeShot("confirm-nondestructive");
            key(win, Qt::Key_Left);  check(can->hasActiveFocus(), "Left moves to Cancel");
            key(win, Qt::Key_Right); check(act->hasActiveFocus(), "Right moves to the action");
            key(win, Qt::Key_Tab);   check(can->hasActiveFocus(), "Tab switches");
            key(win, Qt::Key_Backtab); check(act->hasActiveFocus(), "Shift+Tab switches back");
            click(win, QPointF(4, 4));
            check(!confirm->isVisible() && lib->trashCount() == inTrash, "a click outside cancels");
            // Destructive: red (urgent) action.
            QMetaObject::invokeMethod(list, "askForever", Q_ARG(QVariant, QStringLiteral("Permanently delete “Northern Veil”?")), Q_ARG(QVariant, QVariant()));
            check(confirm->isVisible() && act->property("tone").toString() == "urgent" && act->hasActiveFocus(), "Delete forever: urgent (red) action");
            themeShot("confirm-destructive");
            key(win, Qt::Key_Escape);
            check(!confirm->isVisible(), "Esc cancels the destructive confirm");
        }
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        // Tip: chip corners.
        QQuickItem *tip = nullptr; // the visible card pencil's "Edit" tip
        for (QQuickItem *t : allItems(win->contentItem()))
            if (t->objectName() == "tip" && t->parentItem() && t->parentItem()->objectName() == "editPencil" && t->parentItem()->isVisible()) { tip = t; break; }
        if (tip) {
            tip->setProperty("shown", true);
            check(tip->property("radius").toInt() == 4, "tip uses min(R, 4)");
            themeShot("tip");
            tip->setProperty("shown", false);
        } else check(false, "edit pencil tip found");
        // Editor: compile button corners.
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        waitFor([&] { return editor->isVisible(); }, 2000);
        waitFor([] { return false; }, 300);
        auto *cb = editor->findChild<QQuickItem *>("compileButton");
        check(editor->isVisible() && cb && cb->property("radius").toInt() == 4, "editor compile button uses min(R, 4)");
        themeShot("editor");
        {   // A long shader (> 10000 chars: Qt renders only the visible blocks), scrolled,
            // then a short one: its top lines must be painted (PR #11 blank-lines bug).
            auto *code = editor->findChild<QQuickItem *>("code");
            auto *flick = editor->findChild<QQuickItem *>("codeFlick");
            QString big, small;
            for (int i = 0; i < lib->count() && (big.isEmpty() || small.isEmpty()); ++i) {
                const QString s = lib->get(i).value("slug").toString();
                const int n = lib->codeOf(s).size();
                if (big.isEmpty() && n > 10500) big = s;
                if (small.isEmpty() && n > 2000 && n < 6000) small = s;
            }
            check(code && flick && !big.isEmpty() && !small.isEmpty(), QString("long and short examples (%1, %2)").arg(big, small));
            if (code && flick && !big.isEmpty() && !small.isEmpty()) {
                const QString was = editor->property("slug").toString();
                QMetaObject::invokeMethod(editor, "openShader", Q_ARG(QVariant, big));
                waitFor([] { return false; }, 150);
                flick->setProperty("contentY", 600);
                waitFor([] { return false; }, 150);
                QMetaObject::invokeMethod(editor, "openShader", Q_ARG(QVariant, small));
                waitFor([] { return false; }, 150);
                const qreal cy = flick->property("contentY").toReal();
                const QImage img = win->grabWindow();
                const qreal k = img.width() / qreal(win->width());
                // Lines 1-20 of the code, past the gutter: count text-coloured pixels per line.
                const QPointF o = code->mapToScene(QPointF(0, 0));
                const qreal lh = code->property("lineH").toReal();
                const QColor bg = img.pixelColor(int((o.x() + flick->width() - 60) * k), int((o.y() + 3 * lh) * k));
                int painted = 0, withText = 0;
                const QStringList lines = lib->codeOf(small).split('\n');
                for (int l = 0; l < 20 && l < lines.size(); ++l) {
                    if (lines[l].trimmed().isEmpty()) continue;
                    ++withText;
                    int lit = 0;
                    for (int y = int((o.y() + l * lh + 2) * k); y < int((o.y() + (l + 1) * lh - 2) * k); ++y)
                        for (int x = int(o.x() * k); x < int((o.x() + 200) * k) && x < img.width(); ++x) {
                            const QColor c = img.pixelColor(x, y);
                            if (qAbs(c.red() - bg.red()) + qAbs(c.green() - bg.green()) + qAbs(c.blue() - bg.blue()) > 90) ++lit;
                        }
                    if (lit > 3) ++painted;
                }
                if (const QString sd = qEnvironmentVariable("SHADY_SHOTS"); !sd.isEmpty()) img.save(sd + "/editor-reopen-short.png");
                check(cy == 0 && withText > 5 && painted == withText,
                      QString("a short shader opened after a scrolled long one paints its top lines (%1/%2, contentY %3)")
                          .arg(painted).arg(withText).arg(cy));
                // Round 2: rounded corners stay clean with content under them, the current-line
                // band, and the fading scroll bars. A long shader, scrolled, cursor mid-file.
                QMetaObject::invokeMethod(editor, "openShader", Q_ARG(QVariant, big));
                waitFor([] { return false; }, 150);
                QMetaObject::invokeMethod(code, "forceActiveFocus");
                const QString bt = lib->codeOf(big);
                int p40 = 0; for (int i = 0; i < 39; ++i) p40 = bt.indexOf('\n', p40) + 1;
                code->setProperty("cursorPosition", p40 + 4);
                waitFor([] { return false; }, 100);
                auto *vbar = editor->findChild<QQuickItem *>("codeVBar");
                auto *thumb = vbar ? vbar->property("contentItem").value<QQuickItem *>() : nullptr;
                // Let the bar fall asleep first (the cursor move above may have scrolled
                // and woken it), so the timing below starts from this one scroll.
                waitFor([&] { return thumb && thumb->opacity() == 0; }, 4000);
                QElapsedTimer fade; // from the scroll, so a slow grab below can't eat the idle second
                flick->setProperty("contentY", qMax<qreal>(0, code->property("cursorRectangle").toRectF().y() - 60));
                fade.start();
                waitFor([] { return false; }, 250);
                const qreal shownOpacity = thumb ? thumb->opacity() : -1;
                auto *band = editor->findChild<QQuickItem *>("currentLineBand");
                auto *gband = editor->findChild<QQuickItem *>("currentLineGutter");
                const QRectF cr = code->property("cursorRectangle").toRectF();
                check(band && band->isVisible() && gband && gband->isVisible() && qAbs(band->y() - (code->y() + cr.y())) < 0.5
                      && band->width() == flick->property("contentWidth").toReal() && qAbs(band->height() - lh) < 0.5,
                      QString("current line: a full-width band behind the cursor's line, gutter too (y %1 vs %2)")
                          .arg(band ? band->y() : -1).arg(code->y() + cr.y()));
                {
                    QObject *uiObj = win->findChild<QObject *>("ui");
                    const QColor pageBg = uiObj ? uiObj->property("bg").value<QColor>() : QColor();
                    auto *box = flick->parentItem();
                    const QImage im = win->grabWindow();
                    const qreal kk = im.width() / qreal(win->width());
                    const QPointF tl = box->mapToScene(QPointF(0, 0));
                    auto near = [&](const QColor &a, const QColor &b) {
                        return qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue()) < 24; };
                    const QColor ctl = im.pixelColor(int(tl.x() * kk) + 1, int(tl.y() * kk) + 1);
                    const QColor cbl = im.pixelColor(int(tl.x() * kk) + 1, int((tl.y() + box->height()) * kk) - 2);
                    const QColor ctr = im.pixelColor(int((tl.x() + box->width()) * kk) - 2, int(tl.y() * kk) + 1);
                    check(near(ctl, pageBg) && near(cbl, pageBg) && near(ctr, pageBg),
                          QString("code pane corners show the page outside the curve (tl %1, bl %2, tr %3, page %4, R %5, scale %6)")
                              .arg(ctl.name(), cbl.name(), ctr.name(), pageBg.name()).arg(th->property("rounding").toInt()).arg(kk));
                    if (const QString sd = qEnvironmentVariable("SHADY_SHOTS"); !sd.isEmpty()) im.save(sd + "/editor-corners-scrolled.png");
                }
                waitFor([&] { return thumb && thumb->opacity() == 0; }, 4000);
                const qint64 gone = fade.elapsed();
                check(vbar && vbar->isVisible() && shownOpacity > 0.3 && thumb->opacity() == 0 && gone >= 900,
                      QString("scroll bar shows on scroll (opacity %1) and fades after ~1 s idle (gone %2 ms after the scroll)").arg(shownOpacity).arg(gone));
                if (auto *hbar = editor->findChild<QQuickItem *>("codeHBar"); hbar)
                    if (auto *gl = editor->findChild<QQuickItem *>("gutter"))
                        check(hbar->mapToScene(QPointF(0, 0)).x() >= gl->mapToScene(QPointF(gl->width(), 0)).x(),
                              "the sideways scroll bar starts right of the line numbers");
                code->setProperty("cursorPosition", p40);
                QMetaObject::invokeMethod(code, "select", Q_ARG(int, p40), Q_ARG(int, p40 + 8));
                waitFor([] { return false; }, 50);
                check(band && !band->isVisible(), "the current-line band hides while text is selected");
                QMetaObject::invokeMethod(code, "deselect");
                QMetaObject::invokeMethod(editor, "openShader", Q_ARG(QVariant, was));
            }
        }
        key(win, Qt::Key_Escape);
        waitFor([&] { return !editor->isVisible(); }, 2000);
        check(!editor->isVisible(), "editor closes");

        check(setR(0), "UI follows hyprctl rounding (R=0)");
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        check(tip && tip->property("radius").toInt() == 0, "R=0: square tip");
        themeShot("grid-r0");
        {   // Empty-state sunglasses follow R live: square at 0, rounded above.
            auto *es = win->findChild<QQuickItem *>("emptyState");
            QQuickItem *sq = nullptr, *rd = nullptr;
            if (es) for (QQuickItem *i : allItems(es)) { if (i->objectName() == "shadesSquare") sq = i; if (i->objectName() == "shadesRounded") rd = i; }
            const int f0 = lib->filter();
            lib->setFilter(Library::Starred);
            const QStringList st = [&] { QStringList o; while (lib->count() > 0) { o << lib->get(0).value("slug").toString(); lib->toggleStar(0); } return o; }();
            waitFor([&] { return es && es->isVisible(); }, 1000);
            check(sq && rd && sq->isVisible() && !rd->isVisible(), "R=0: square empty-state shades");
            if (!shotDir.isEmpty()) win->grabWindow().save(shotDir + "/screenshot-empty-r0.png");
            check(setR(8) && rd && rd->isVisible() && !sq->isVisible(), "R=8: rounded shades, switched live");
            if (!shotDir.isEmpty()) { waitFor([] { return false; }, 200); win->grabWindow().save(shotDir + "/screenshot-empty-r8.png"); }
            check(setR(0) && sq->isVisible() && !rd->isVisible(), "back to R=0: square shades again");
            lib->setFilter(Library::All);
            for (const QString &slug : st) lib->toggleStar(lib->rowOf(slug));
            lib->setFilter(Library::Filter(f0));
        }
        qputenv("PATH", oldPath);
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    }

    // Right-click menu via Shift+F10: Down to Edit, Enter
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    key(win, Qt::Key_F10, "", Qt::ShiftModifier);
    shotAs("menu");
    key(win, Qt::Key_Down);
    key(win, Qt::Key_Return);
    check(editor->isVisible(), "menu Edit opens the editor");
    if (auto *ek = editor->findChild<QQuickItem *>("editorKeys")) {
        QQuickItem *before = win->activeFocusItem();
        QMetaObject::invokeMethod(ek, "open", Q_ARG(QVariant, "editor"));
        check(ek->isVisible() && ek->property("title") == "Editor keys" && ek->property("shownGroups").toStringList() == QStringList{"Editor", "General"},
              "editor key sheet opens: Editor keys");
        shotAs("keys-ctx-editor");
        key(win, Qt::Key_Escape);
        check(!ek->isVisible() && editor->isVisible(), "Esc closes the editor key sheet, not the editor");
        check(win->activeFocusItem() == before, "focus returns to where it was in the editor");
    } else check(false, "editor key sheet exists");
    key(win, Qt::Key_Escape);
    check(!editor->isVisible() && list->isVisible(), "Esc without changes closes the editor");

    // Key sheet and Settings
    key(win, Qt::Key_Question, "?");
    check(keysSheet->isVisible(), "? opens the key sheet");
    shotAs("keys");
    key(win, Qt::Key_Escape);
    key(win, Qt::Key_Comma, ",");
    check(settings->isVisible(), ", opens Settings");
    key(win, Qt::Key_Down);
    key(win, Qt::Key_Space, " ");
    check(lib->screensaverOn() == "primary" && QFile::exists(lib->configFile()), "Screensaver on: Primary only, saved");
    shotAs("settings");
    key(win, Qt::Key_Escape);
    check(!settings->isVisible(), "Esc closes Settings");

    // New shader: N, broken code, compile, error line, save as draft
    const int before2 = lib->count();
    key(win, Qt::Key_N, "n");
    check(editor->isVisible(), "N opens the editor");
    waitFor([&] { return editor->property("upToDate").toBool() && !editor->property("compiling").toBool(); }, 20000);
    shotAs("editor-ok");
    auto *code = editor->findChild<QObject *>("code");
    auto *nameF = editor->findChild<QObject *>("nameField");
    {   // Paste a shader with a header: empty fields fill; a field you typed stays yours.
        auto *authF = editor->findChild<QObject *>("authorField");
        auto *descF = editor->findChild<QObject *>("descriptionField");
        auto *licF = editor->findChild<QObject *>("licenseField");
        for (QObject *f : {nameF, authF, descF, licF}) {   // I-beam over every text field
            bool ibeam = false;
            for (QObject *o : f->findChildren<QObject *>())
                if (QByteArray(o->metaObject()->className()).startsWith("QQuickHoverHandler"))
                    ibeam |= o->property("cursorShape").toInt() == Qt::IBeamCursor;
            check(ibeam, "I-beam cursor over " + f->objectName());
        }
        code->setProperty("text", "// @name Pasted\n// @author Ana\n// @description Hi\n// @license MIT\nvoid mainImage(out vec4 o, in vec2 p) { o = vec4(1.0); }\n");
        check(nameF->property("text") == "Pasted" && authF->property("text") == "Ana" && descF->property("text") == "Hi"
              && licF->property("text") == "MIT", "paste fills metadata from the header");
        nameF->setProperty("text", "Mine");
        code->setProperty("text", "// @name Changed\n// @author Bo\nvoid mainImage(out vec4 o, in vec2 p) { o = vec4(1.0); }\n");
        check(nameF->property("text") == "Mine", "a field you edited isn't overwritten by the header");
        check(authF->property("text") == "Bo", "an untouched field follows header edits");
        {   // Field -> source: typing in a field rewrites an existing tag line, in place.
            auto *authIn = authF->property("input").value<QQuickItem *>();
            auto *descIn = descF->property("input").value<QQuickItem *>();
            const QString c0 = code->property("text").toString();
            const int at = c0.indexOf("void");
            code->setProperty("cursorPosition", at);
            QMetaObject::invokeMethod(authIn, "forceActiveFocus");
            authIn->setProperty("cursorPosition", authIn->property("text").toString().size());
            key(win, Qt::Key_X, "x");
            key(win, Qt::Key_Y, "y");
            const QString c1 = code->property("text").toString();
            const int pos1 = code->property("cursorPosition").toInt();
            check(c1.contains("// @author Boxy\n") && c1.indexOf("void") == at + 2 && pos1 == at + 2
                  && authF->property("text") == "Boxy" && nameF->property("text") == "Mine",
                  QString("typing in Author rewrites its @author line; the code cursor stays on its spot (%1 -> %2)").arg(at).arg(pos1));
            QMetaObject::invokeMethod(descIn, "forceActiveFocus");
            const QString d0 = descF->property("text").toString();
            key(win, Qt::Key_Z, "z");
            check(code->property("text").toString() == c1 && descF->property("text").toString().size() == d0.size() + 1,
                  "no @description line: the field changes, the source doesn't (nothing is inserted)");
            descF->setProperty("text", "");
            QMetaObject::invokeMethod(code, "forceActiveFocus");
            key(win, Qt::Key_Z, "", Qt::ControlModifier);
            check(code->property("text").toString() == c0 && authF->property("text") == "Bo",
                  QString("one Ctrl+Z in the code undoes the field's typing, and the field follows (%1)").arg(authF->property("text").toString()));
        }
        for (QObject *f : {authF, descF, licF}) f->setProperty("text", "");
    }
    {   // Auto-indent: Enter keeps the line's indent; Tab still moves focus (not tested here).
        QMetaObject::invokeMethod(code, "forceActiveFocus");
        auto typeAt = [&](const QString &src, int pos) {
            code->setProperty("text", src);
            code->setProperty("cursorPosition", pos);
            QMetaObject::invokeMethod(code, "forceActiveFocus");
        };
        typeAt(QStringLiteral("void f(){\n    int x;"), QStringLiteral("void f(){\n    int x;").size());
        key(win, Qt::Key_Return);
        check(code->property("text").toString() == QStringLiteral("void f(){\n    int x;\n    ")
              && code->property("cursorPosition").toInt() == code->property("text").toString().size(),
              "editor Enter carries the 4-space indent");
        key(win, Qt::Key_Z, "", Qt::ControlModifier);
        check(code->property("text").toString() == QStringLiteral("void f(){\n    int x;"), "editor: one Ctrl+Z undoes the indented newline");

        typeAt(QStringLiteral("void f(){"), 9);
        key(win, Qt::Key_Return);
        check(code->property("text").toString() == QStringLiteral("void f(){\n    "), "editor Enter after { adds one indent level");

        const QString braces = QStringLiteral("    void f(){}");
        typeAt(braces, braces.indexOf(QLatin1Char('}')));
        key(win, Qt::Key_Return);
        check(code->property("text").toString() == QStringLiteral("    void f(){\n        \n    }"),
              "editor Enter inside {|} opens an indented body");

        typeAt(QStringLiteral("void f(){\n    "), QStringLiteral("void f(){\n    ").size());
        key(win, Qt::Key_BraceRight, "}");
        check(code->property("text").toString() == QStringLiteral("void f(){\n}"), "editor } dedents a blank indented line");

        const QString okSrc = QStringLiteral("void mainImage(out vec4 o, in vec2 p) { o = vec4(1.0); }\n");
        typeAt(okSrc, okSrc.size());
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        check(code->property("text").toString() == okSrc, "Ctrl+Enter compiles and does not insert a newline");
        waitFor([&] { return editor->property("upToDate").toBool() && !editor->property("compiling").toBool(); }, 20000);
        check(editor->property("errorLine").toInt() == 0, "Ctrl+Enter compiled the shader");
    }
    nameF->setProperty("text", "Glass Rain");
    code->setProperty("text", "// Copyright Ana Example, 2024\nvoid mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(1.0)\n}\n");
    check(editor->property("dirty").toBool(), "unsaved dot on edits");
    QMetaObject::invokeMethod(code, "forceActiveFocus");
    key(win, Qt::Key_Return, "", Qt::ControlModifier);
    waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
    check(editor->property("errorLine").toInt() == 5, QString("error on the user's line (%1: %2)")
          .arg(editor->property("errorLine").toInt()).arg(editor->property("errorText").toString()));
    check(!editor->property("errorsOpen").toBool(), "one error: the pane starts collapsed to its summary");
    shotAs("editor");

    // Several errors: all listed in the full-width pane; Enter on one jumps to its line.
    const QString single = code->property("text").toString();
    code->setProperty("text", "// Copyright Ana Example, 2024\nvoid mainImage(out vec4 o, in vec2 p)\n{\n"
        "    float a = undefinedThing * 2.0;\n    vec3 b = vec2(1.0);\n"
        "    float c = someOtherMissingFunctionWithAVeryLongNameThatShouldWrapInThePane(p.x, p.y, a);\n"
        "    o = vec4(b, c);\n}\n");
    QMetaObject::invokeMethod(code, "forceActiveFocus");
    key(win, Qt::Key_Return, "", Qt::ControlModifier);
    waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
    const QVariantList errs = editor->property("errors").toList();
    QStringList el; for (const auto &e : errs) el << e.toMap().value("line").toString();
    check(errs.size() >= 3, QString("every error is listed (%1 on lines %2)").arg(errs.size()).arg(el.join(", ")));
    auto *errList = editor->findChild<QQuickItem *>("errorList");
    auto *results = editor->findChild<QQuickItem *>("results");
    check(errList && results && results->width() >= editor->width() - 41, "error pane spans the editor's full width");
    check(editor->property("errorsOpen").toBool(), "several errors: the pane starts open");
    shotAs("editor-errors");
    if (auto *head = editor->findChild<QQuickItem *>("errorsHeader")) {
        QMetaObject::invokeMethod(head, "forceActiveFocus");
        key(win, Qt::Key_Space, " ");
        check(!editor->property("errorsOpen").toBool(), "Space on the summary collapses the pane");
        shotAs("editor-errors-collapsed");
        key(win, Qt::Key_Return);
        check(editor->property("errorsOpen").toBool(), "Enter expands it again");
    }
    if (errList && errs.size() >= 2) {
        QMetaObject::invokeMethod(errList, "forceActiveFocus");
        key(win, Qt::Key_Down);
        waitFor([] { return false; }, 300); // 120 ms expansion
        QQuickItem *openRow = nullptr; int openCount = 0;
        auto *content = qvariant_cast<QQuickItem *>(errList->property("contentItem"));
        for (QQuickItem *r : content ? content->childItems() : QList<QQuickItem *>()) {
            auto *src = r->findChild<QQuickItem *>("errorSource", Qt::FindDirectChildrenOnly);
            if (src && src->isVisible()) { openRow = r; ++openCount; }
        }
        const QString want1 = errs[1].toMap().value("text").toString();
        auto *m = openRow ? openRow->findChild<QQuickItem *>("errorMessage", Qt::FindDirectChildrenOnly) : nullptr;
        check(openCount == 1 && m && m->property("text").toString() == want1 && m->property("lineCount").toInt() >= 2,
              QString("↓ moves focus and only that row expands, wrapped (%1 open, %2 lines)").arg(openCount)
                  .arg(m ? m->property("lineCount").toInt() : 0));
        if (auto *src = openRow ? openRow->findChild<QQuickItem *>("errorSource", Qt::FindDirectChildrenOnly) : nullptr)
            check(src->property("text").toString().startsWith(errs[1].toMap().value("line").toString() + " │ vec3 b"),
                  "the source line shows under the message: " + src->property("text").toString());
        {
            auto *tint = editor->findChild<QQuickItem *>("focusLineTint");
            const int pos0 = code->property("cursorPosition").toInt();
            const int l1 = errs[1].toMap().value("line").toInt();
            check(tint && tint->isVisible() && editor->property("focusedLine").toInt() == l1,
                  QString("the focused error's code line %1 gets the accent tint").arg(l1));
            QMetaObject::invokeMethod(errList, "forceActiveFocus");
            check(code->property("cursorPosition").toInt() == pos0, "focusing an error doesn't move the cursor");
        }
        shotAs("editor-errors-focused-long");
        key(win, Qt::Key_Up);
        waitFor([] { return false; }, 300);
        shotAs("editor-errors-focused-short");
        key(win, Qt::Key_Down);
        waitFor([] { return false; }, 300);
        key(win, Qt::Key_Return);
        const int want = errs[1].toMap().value("line").toInt();
        const QString t = code->property("text").toString();
        const int pos = code->property("cursorPosition").toInt();
        const int line = t.left(pos).count(u'\n') + 1;
        check(line == want && code->property("activeFocus").toBool(), QString("Enter on an error jumps to line %1 (got %2)").arg(want).arg(line));
        auto *tint = editor->findChild<QQuickItem *>("focusLineTint");
        check(tint && !tint->isVisible(), "the tint clears when the list loses focus");
    }
    {   // A bake error with no line: the guessed line is marked "likely here", with a hint.
        const QString before = code->property("text").toString();
        code->setProperty("text", "// @name Hashy\nfloat h(uint x)\n{\n    x ^= 0x846ca68bu;\n    x *= 0x9e3779b9u;\n    return float(x) / 4294967295.0;\n}\n"
                                  "void mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(vec3(h(uint(p.x) + uint(p.y) * 4096u)), 1.0);\n}\n");
        QMetaObject::invokeMethod(code, "forceActiveFocus");
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
        const QVariantList errs = editor->property("errors").toList();
        if (!errs.isEmpty() && errs[0].toMap().value("line").toInt() == 0) {
            const QVariantList likely = editor->property("likelyLines").toList();
            check(likely.size() == 2 && likely[0].toInt() == 4 && likely[1].toInt() == 5, QString("bake error: likely lines 4, 5 (got %1)").arg(likely.size()));
            int tints = 0;
            for (QQuickItem *i : allItems(editor)) if (i->objectName() == "likelyLineTint" && i->isVisible()) ++tints;
            check(tints == 2, "both likely lines are tinted");
            check(editor->property("errorSummary").toString() == "1 error · likely line 4", editor->property("errorSummary").toString());
            editor->setProperty("errorsOpen", true);
            auto *errList = editor->findChild<QQuickItem *>("errorList");
            if (errList) QMetaObject::invokeMethod(errList, "forceActiveFocus");
            waitFor([] { return false; }, 300);
            shotAs("editor-bake-likely");
        }
        code->setProperty("text", before);
        QMetaObject::invokeMethod(code, "forceActiveFocus");
    }
    // GLSL highlighting in the editor: Crouwel, an injected error, a second theme.
    {
        auto *hl = editor->findChild<QObject *>("highlighter");
        QObject *th = qvariant_cast<QObject *>(qmlContext(editor)->contextProperty("theme"));
        QFile cf(":/examples/crouwel-new-alphabet.glsl");
        check(cf.open(QIODevice::ReadOnly), "test can open " + cf.fileName());
        const QString crouwel = QString::fromUtf8(cf.readAll());
        auto compileNow = [&] {
            QMetaObject::invokeMethod(code, "forceActiveFocus");
            key(win, Qt::Key_Return, "", Qt::ControlModifier);
            waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
        };
        code->setProperty("text", crouwel);
        compileNow();
        auto colorAt = [&](int l, int c) { QColor r; QMetaObject::invokeMethod(hl, "colorAt", Q_RETURN_ARG(QColor, r), Q_ARG(int, l), Q_ARG(int, c)); return r; };
        const QStringList lines = crouwel.split(u'\n');
        int vl = -1; for (int i = 0; i < lines.size(); ++i) if (lines[i].startsWith("void mainImage")) { vl = i; break; }
        check(hl && colorAt(0, 1) == th->property("muted").value<QColor>(), QString("editor: the @name header is muted (%1 vs %2)").arg(colorAt(0, 1).name(), th->property("muted").value<QColor>().name()));
        check(vl >= 0 && colorAt(vl, 0) == th->property("yellow").value<QColor>() && colorAt(vl, 6) == th->property("blue").value<QColor>(),
              "editor: void is yellow, mainImage blue");
        waitFor([] { return false; }, 300);
        shotAs("hl-editor");
        // Error: drop the first semicolon after the header; its line gets a faint red tint.
        QString broken = crouwel;
        const int semi = broken.indexOf(u';', broken.indexOf("\n", broken.indexOf("@license")));
        broken.remove(semi, 1);
        code->setProperty("text", broken);
        compileNow();
        const int el = editor->property("errorLine").toInt();
        QQuickItem *tint = nullptr;
        std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
            if (i->objectName() == "errorLineTint" && i->isVisible()) tint = i;
            for (QQuickItem *c : i->childItems()) find(c);
        };
        find(editor);
        const QColor tc = tint ? tint->property("color").value<QColor>() : QColor();
        const QColor red = th->property("error").value<QColor>();
        check(el > 0 && tint && tc.alphaF() > 0.03 && tc.alphaF() < 0.2 && tc.red() == red.red() && tc.blue() == red.blue(),
              QString("error line %1 has a faint red tint (%2 a=%3, %4)").arg(el).arg(tc.name()).arg(tc.alphaF()).arg(red.name()));
        waitFor([] { return false; }, 300);
        shotAs("hl-error");
        // Another theme, followed live.
        code->setProperty("text", crouwel);
        compileNow();
        const QString tdir = QDir::homePath() + "/.local/state/omarchy/current/theme";
        QDir().mkpath(tdir);
        auto writeTheme = [&](const QByteArray &d) { QFile f(tdir + "/colors.toml"); check(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "test can open " + f.fileName()); f.write(d); };
        writeTheme("background = \"#fbf1c7\"\nforeground = \"#3c3836\"\naccent = \"#076678\"\ncolor1 = \"#cc241d\"\ncolor3 = \"#b57614\"\n"
                   "color4 = \"#076678\"\ncolor5 = \"#8f3f71\"\ncolor6 = \"#427b58\"\n");
        QMetaObject::invokeMethod(th, "refresh");
        check(colorAt(vl, 0) == QColor("#b57614") && colorAt(vl, 6) == QColor("#076678"), QString("editor: a theme switch recolours the code (%1 %2, theme %3)").arg(colorAt(vl, 0).name(), colorAt(vl, 6).name(), th->property("yellow").value<QColor>().name()));
        waitFor([] { return false; }, 300);
        shotAs("hl-theme2");
        QFile::remove(tdir + "/colors.toml");
        writeTheme("background = \"#1a1b26\"\nforeground = \"#c0caf5\"\naccent = \"#7aa2f7\"\ncolor1 = \"#f7768e\"\n");
        QMetaObject::invokeMethod(th, "refresh");
    }
    {   // Warnings, first-error scroll, and sideways scroll for long lines.
        QObject *th = qvariant_cast<QObject *>(qmlContext(editor)->contextProperty("theme"));
        auto compileNow = [&] {
            QMetaObject::invokeMethod(code, "forceActiveFocus");
            key(win, Qt::Key_Return, "", Qt::ControlModifier);
            waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
            waitFor([] { return false; }, 150);
        };
        auto visCount = [&](const char *name) {
            int n = 0;
            for (QQuickItem *i : allItems(editor))
                if (i->objectName() == QLatin1String(name) && i->isVisible()) ++n;
            return n;
        };
        const QString warnSrc = "#extension GL_KHR_made_up : enable\nvoid mainImage(out vec4 o, in vec2 p) { o = vec4(1.0); }\n";
        code->setProperty("text", warnSrc);
        compileNow();
        const QVariantList werr = editor->property("errors").toList();
        check(editor->property("lastOk").toBool() && editor->property("hasIssues").toBool()
              && werr.size() == 1 && werr[0].toMap().value("severity") == "warning"
              && editor->property("errorSummary").toString() == "1 warning · line 1"
              && visCount("warningLineTint") == 1 && visCount("errorLineTint") == 0,
              QString("warning-only: listed and yellow-marked, still compiles (ok=%1 n=%2 sum=%3 wt=%4 et=%5)")
                  .arg(editor->property("lastOk").toBool()).arg(werr.size())
                  .arg(editor->property("errorSummary").toString()).arg(visCount("warningLineTint")).arg(visCount("errorLineTint")));
        {
            QQuickItem *wt = nullptr;
            for (QQuickItem *i : allItems(editor))
                if (i->objectName() == "warningLineTint" && i->isVisible()) wt = i;
            const QColor yc = th ? th->property("warning").value<QColor>() : QColor();
            const QColor tc = wt ? wt->property("color").value<QColor>() : QColor();
            check(wt && tc.alphaF() > 0.03 && tc.red() == yc.red() && tc.blue() == yc.blue(),
                  QString("warning tint uses the theme warning colour (%1 vs %2)").arg(tc.name(), yc.name()));
        }
        shotAs("warning-only");
        const QString mixedSrc = "#extension GL_KHR_made_up : enable\nvoid mainImage(out vec4 o, in vec2 p) {\n    o = vec4(undefinedThing);\n}\n";
        code->setProperty("text", mixedSrc);
        compileNow();
        const QVariantList merr = editor->property("errors").toList();
        check(!editor->property("lastOk").toBool() && merr.size() >= 2
              && merr[0].toMap().value("severity") == "error" && merr.last().toMap().value("severity") == "warning"
              && editor->property("errorSummary").toString() == "1 error · 1 warning"
              && visCount("errorLineTint") == 1 && visCount("warningLineTint") == 1,
              QString("error+warning: error first, both marked, error wins on the summary (%1 n=%2 et=%3 wt=%4)")
                  .arg(editor->property("errorSummary").toString()).arg(merr.size())
                  .arg(visCount("errorLineTint")).arg(visCount("warningLineTint")));
        shotAs("error-and-warning");
        const int posBeforeEdit = code->property("cursorPosition").toInt();
        Q_UNUSED(posBeforeEdit);
        code->setProperty("text", "void mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(1.0);\n}\n");
        waitFor([] { return false; }, 80);
        check(!editor->property("upToDate").toBool() && visCount("errorLineTint") == 0 && visCount("warningLineTint") == 0,
              "markers clear as soon as you edit, like errors");
        compileNow();
        check(editor->property("lastOk").toBool() && !editor->property("hasIssues").toBool(), "a clean compile clears warnings too");

        // Already-visible error: do not jump the viewport.
        auto *flick = editor->findChild<QQuickItem *>("codeFlick");
        code->setProperty("text", "void mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(1.0)\n}\n");
        if (flick) flick->setProperty("contentY", 0);
        compileNow();
        const qreal y0 = flick ? flick->property("contentY").toReal() : -1;
        check(editor->property("errorLine").toInt() == 4 && visCount("errorLineTint") == 1
              && y0 == 0, QString("already-visible error does not scroll (contentY=%1)").arg(y0));

        // Error below the fold: scroll it into view, leave cursor and focus alone.
        QString deep = "void mainImage(out vec4 o, in vec2 p)\n{\n";
        for (int i = 0; i < 40; ++i) deep += QString("    // padding line %1 so the error sits below the fold\n").arg(i);
        deep += "    float a = thisIdentifierIsUndefinedAndTheLineIsAlsoVeryLongSoItWillClipWithoutHorizontalScroll();\n    o = vec4(a);\n}\n";
        code->setProperty("text", deep);
        QMetaObject::invokeMethod(code, "forceActiveFocus");
        const int pos0 = code->property("cursorPosition").toInt();
        if (flick) flick->setProperty("contentY", 0);
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
        waitFor([] { return false; }, 150);
        const int el = editor->property("errorLine").toInt();
        QQuickItem *et = nullptr;
        for (QQuickItem *i : allItems(editor))
            if (i->objectName() == "errorLineTint" && i->isVisible()) et = i;
        bool inView = false;
        if (et && flick) {
            const qreal y = et->y(), h = et->height(), cy = flick->property("contentY").toReal(), fh = flick->height();
            inView = y >= cy && y + h <= cy + fh;
        }
        check(el > 20 && inView && code->property("cursorPosition").toInt() == pos0 && code->property("activeFocus").toBool(),
              QString("first error (line %1) is scrolled into view without moving the cursor or focus (inView=%2 pos %3->%4)")
                  .arg(el).arg(inView).arg(pos0).arg(code->property("cursorPosition").toInt()));
        shotAs("first-error-scrolled");

        // Sideways scroll: content is wider than the pane; the gutter stays put.
        check(flick && flick->property("contentWidth").toReal() > flick->width() + 40,
              QString("long line makes the editor scroll sideways (content %1 pane %2)")
                  .arg(flick ? flick->property("contentWidth").toReal() : 0).arg(flick ? flick->width() : 0));
        auto *gutter = editor->findChild<QQuickItem *>("gutter");
        const qreal gx0 = gutter ? gutter->mapToScene(QPointF(0, 0)).x() : 0;
        const qreal x0 = flick ? flick->property("contentX").toReal() : 0;
        if (flick) flick->setProperty("contentX", 80);
        waitFor([] { return false; }, 50);
        const qreal gx1 = gutter ? gutter->mapToScene(QPointF(0, 0)).x() : -1;
        check(flick && flick->property("contentX").toReal() >= 79 && qAbs(gx1 - gx0) < 1,
              QString("gutter stays fixed while the text scrolls sideways (gutter %1->%2, contentX %3->%4)")
                  .arg(gx0).arg(gx1).arg(x0).arg(flick ? flick->property("contentX").toReal() : -1));
        shotAs("long-line-hscroll");
        if (flick) flick->setProperty("contentX", 0);

        // Back to column 0 from the end of a long line (Home): the cursor must land right of
        // the fixed gutter, not under it (PR #11: the view stopped one gutter short of the left).
        if (flick && gutter) {
            const int eol = deep.indexOf("\n", deep.indexOf("thisIdentifierIsUndefined"));
            QMetaObject::invokeMethod(code, "forceActiveFocus");
            code->setProperty("cursorPosition", eol);
            waitFor([] { return false; }, 30);
            const qreal xEnd = flick->property("contentX").toReal();
            key(win, Qt::Key_Home);
            waitFor([] { return false; }, 30);
            const QRectF cr = code->property("cursorRectangle").toRectF();
            const qreal cx = code->property("x").toReal() + cr.x() - flick->property("contentX").toReal();
            check(xEnd > 40 && flick->property("contentX").toReal() == 0 && cx >= gutter->width(),
                  QString("Home from the end of a long line scrolls all the way left, cursor clear of the gutter "
                          "(contentX %1->%2, cursor at %3, gutter %4)")
                      .arg(xEnd).arg(flick->property("contentX").toReal()).arg(cx).arg(gutter->width()));
            shotAs("long-line-home");
            // Left arrow past the left edge, from a scrolled view: same rule.
            code->setProperty("cursorPosition", eol);
            waitFor([] { return false; }, 30);
            const int lineStart = deep.lastIndexOf("\n", eol - 1) + 1;
            code->setProperty("cursorPosition", lineStart + 3);
            waitFor([] { return false; }, 30);
            key(win, Qt::Key_Left);
            waitFor([] { return false; }, 30);
            const QRectF cr2 = code->property("cursorRectangle").toRectF();
            const qreal cx2 = code->property("x").toReal() + cr2.x() - flick->property("contentX").toReal();
            check(cx2 >= gutter->width() && cx2 < flick->width(),
                  QString("cursor near column 0 stays visible right of the gutter (at %1, gutter %2)").arg(cx2).arg(gutter->width()));
        }

        // Pointer shapes, read from the window: I-beam over the code (also below the text) and
        // over a field (its text and its padding), arrow on the gutter, pointing hand on Save.
        // (Round 2: a window-wide MouseArea on top used to hide all of these.)
        if (flick && gutter) {
            auto shapeAt = [&](QQuickItem *it, QPointF local) {
                mouse(win, it->mapToScene(local), QEvent::MouseMove);
                waitFor([] { return false; }, 30);
                return int(win->cursor().shape());
            };
            auto *nameIn = nameF ? nameF->property("input").value<QQuickItem *>() : nullptr;
            auto *save = editor->findChild<QQuickItem *>("saveButton");
            const int onCode = shapeAt(flick, QPointF(flick->width() / 2, 20));
            const int below = shapeAt(flick, QPointF(flick->width() / 2, flick->height() - 16)); // above the scroll bar
            const int onGutter = shapeAt(gutter, QPointF(gutter->width() / 2, 20));
            const int onText = nameIn ? shapeAt(nameIn, QPointF(nameIn->width() / 2, nameIn->height() / 2)) : -1;
            const int onPad = nameIn ? shapeAt(nameIn->parentItem(), QPointF(3, 10)) : -1;
            const int onSave = save ? shapeAt(save, QPointF(save->width() / 2, save->height() / 2)) : -1;
            check(onCode == Qt::IBeamCursor && below == Qt::IBeamCursor && onGutter == Qt::ArrowCursor
                  && onText == Qt::IBeamCursor && onPad == Qt::IBeamCursor && onSave == Qt::PointingHandCursor,
                  QString("pointer: code %1, below the text %2, gutter %3, field text %4, field padding %5, Save %6 (I-beam 4, arrow 0, hand 13)")
                      .arg(onCode).arg(below).arg(onGutter).arg(onText).arg(onPad).arg(onSave));
            mouse(win, QPointF(1, 1), QEvent::MouseMove); // park the pointer out of the way
        }
    }
    // Burn-in heatmap (ctrl+h) and liveliness of real shaders in the editor preview.
    {
        auto *heat = editor->findChild<QQuickItem *>("heatmap");
        auto measure = [&](const QString &src, const QString &what) {
            code->setProperty("text", src);
            QMetaObject::invokeMethod(code, "forceActiveFocus");
            key(win, Qt::Key_Return, "", Qt::ControlModifier);
            waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
            QMetaObject::invokeMethod(editor, "askLively");
            waitFor([&] { return editor->property("previewLively").toInt() >= 0; }, 180000);
            const int v = editor->property("previewLively").toInt();
            std::printf("lively %s: %d%%\n", qPrintable(what), v);
            return v;
        };
        QMetaObject::invokeMethod(code, "forceActiveFocus");
        key(win, Qt::Key_H, "", Qt::ControlModifier);
        check(editor->property("heatmap").toBool() && heat && heat->isVisible(), "ctrl+h shows the burn-in heatmap");
        const int still = measure("void mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(p.x / iResolution.x, 0.3, 0.5, 1.0);\n}\n", "static test shader");
        check(still >= 0 && still <= 1, QString("a static shader scores ~0% (%1)").arg(still));
        const int anim = measure("void mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(vec3(0.5 + 0.5 * sin(iTime * 0.9 + p.x * 0.07)), 1.0);\n}\n", "animated test shader");
        check(anim >= 90, QString("an animated shader scores high (%1)").arg(anim));
        QFile cf(":/examples/crouwel-new-alphabet.glsl");
        check(cf.open(QIODevice::ReadOnly), "test can open " + cf.fileName());
        const int cr = measure(QString::fromUtf8(cf.readAll()), "crouwel-new-alphabet (editor)");
        waitFor([&] { return heat->property("status").toInt() == 1; }, 3000); // Image.Ready
        check(cr >= 0 && heat->property("status").toInt() == 1, "heatmap image shown over the preview");
        {   // Resizing the window re-renders the heatmap at its new size.
            const QSize ws = win->size();
            waitFor([&] { return heat->property("renderSize").toSizeF().toSize() == QSize(qRound(heat->width()), qRound(heat->height())); }, 1500);
            const int g0 = heat->property("generation").toInt();
            const QSizeF h0(heat->width(), heat->height());
            win->resize(ws.width() + 260, ws.height() + 120);
            auto fits = [&] { return heat->property("renderSize").toSizeF().toSize() == QSize(qRound(heat->width()), qRound(heat->height())); };
            waitFor([&] { return fits() && heat->property("generation").toInt() > g0 && heat->property("status").toInt() == 1; }, 3000);
            check(QSizeF(heat->width(), heat->height()) != h0 && fits() && heat->property("generation").toInt() > g0,
                  QString("heatmap re-rendered at the new size %1x%2 (gen %3 -> %4)").arg(heat->width()).arg(heat->height()).arg(g0).arg(heat->property("generation").toInt()));
            auto *pv = heat->parentItem();
            check(pv && qAbs(heat->width() * 9 / 16 - heat->height()) <= 2, "heatmap keeps 16:9 over the preview");
            win->resize(ws);
            waitFor(fits, 2000);
        }
        key(win, Qt::Key_H, "", Qt::ControlModifier);
        check(!editor->property("heatmap").toBool() && !heat->isVisible(), "ctrl+h hides the heatmap again");
    }
    code->setProperty("text", single);
    QMetaObject::invokeMethod(code, "forceActiveFocus");
    key(win, Qt::Key_Return, "", Qt::ControlModifier);
    waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
    key(win, Qt::Key_S, "", Qt::ControlModifier);
    waitFor([&] { return !editor->isVisible(); }, 20000);
    const int nr = lib->rowOf("glass-rain");
    check(!editor->isVisible() && nr >= 0 && lib->count() == before2 + 1, "Ctrl+S saves a broken shader as a draft");
    waitFor([&] { return lib->get(nr).value("shaderState") != "compiling"; }, 20000);
    check(lib->get(lib->rowOf("glass-rain")).value("shaderState") == "error", "draft is marked not compiling");
    check(lib->get(lib->rowOf("glass-rain")).value("license") == "© Ana Example 2024 · see source", "license pre-filled from the comment");
    // Fix it in the editor; Esc with changes asks first
    key(win, Qt::Key_Return, "", Qt::ControlModifier);
    check(editor->isVisible(), "Ctrl+Enter opens the focused shader in the editor");
    code->setProperty("text", "void mainImage(out vec4 o, in vec2 p)\n{\n    o = vec4(p / iResolution.xy, 0.5, 1.0);\n}\n");
    QMetaObject::invokeMethod(code, "forceActiveFocus");
    key(win, Qt::Key_Escape);
    auto *discard = editor->findChildren<QQuickItem *>().isEmpty() ? nullptr : editor;
    Q_UNUSED(discard);
    check(editor->isVisible() && editor->property("dirty").toBool(), "Esc with unsaved changes asks before closing");
    key(win, Qt::Key_Escape); // Keep editing
    key(win, Qt::Key_S, "", Qt::ControlModifier);
    waitFor([&] { return !editor->isVisible(); }, 20000);
    waitFor([&] { return lib->get(lib->rowOf("glass-rain")).value("shaderState") == "ready"; }, 20000);
    check(lib->get(lib->rowOf("glass-rain")).value("shaderState") == "ready", "fixed shader compiles after save");

    // Multi-select
    {
        waitFor([&] { return lib->preparing() == 0; }, 20000);
        lib->setFilter(Library::All);
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        const int total = lib->count();
        key(win, Qt::Key_Space, " ");
        key(win, Qt::Key_Right, "", Qt::ShiftModifier);
        check(list->property("selCount").toInt() == 2, "Space selects, Shift+→ extends from the anchor");
        const int cols = list->property("columns").toInt();
        key(win, Qt::Key_Down, "", Qt::ShiftModifier);
        check(list->property("selCount").toInt() == std::min(total, 2 + cols), QString("Shift+↓ extends by a row (%1 columns) in reading order").arg(cols));
        const int down = list->property("currentRow").toInt();
        key(win, Qt::Key_Up, "", Qt::ShiftModifier);
        const int upSel = std::max(0, down - cols) + 1;
        check(list->property("selCount").toInt() == upSel, QString("Shift+↑ shrinks back by a row (%1 selected)").arg(upSel));
        shotAs("select");
        key(win, Qt::Key_H, "h");
        check(lib->count() == total - upSel && list->property("selCount").toInt() == 0, "H hides the whole selection");
        key(win, Qt::Key_Z, "", Qt::ControlModifier);
        check(lib->count() == total, "Ctrl+Z unhides them all");
        key(win, Qt::Key_A, "", Qt::ControlModifier);
        check(list->property("selCount").toInt() == total, "Ctrl+A selects all");
        key(win, Qt::Key_Escape);
        check(list->property("selCount").toInt() == 0 && list->isVisible(), "Esc clears the selection (and doesn't close)");
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        key(win, Qt::Key_Space, " ");
        key(win, Qt::Key_Right);
        key(win, Qt::Key_Space, " ");
        key(win, Qt::Key_Delete);
        check(confirm->isVisible() && lib->trashCount() == 0, "Del on a selection asks first");
        key(win, Qt::Key_Return);
        check(lib->trashCount() == 2 && lib->count() == total - 2, "Enter trashes the selection");
        key(win, Qt::Key_Backtab);
        key(win, Qt::Key_A, "", Qt::ControlModifier);
        key(win, Qt::Key_Delete);
        check(confirm->isVisible(), "Del on a Trash selection asks once");
        key(win, Qt::Key_Escape);
        key(win, Qt::Key_Return);
        check(lib->trashCount() == 0 && list->property("note").toString() == "Restored 2 shaders · ctrl+z undo",
              "Enter restores the whole selection");
    }

    // Channel picker in the editor
    {
        lib->setFilter(Library::All);
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        key(win, Qt::Key_E, "", Qt::ControlModifier);
        auto *picker = editor->findChild<QQuickItem *>("picker");
        check(editor->isVisible() && picker, "editor with channel picker");
        if (picker) {
            QMetaObject::invokeMethod(editor, "pickerFor", Q_ARG(QVariant, 0));
            check(picker->isVisible(), "Enter on iChannel0 opens the picker");
            key(win, Qt::Key_Down);                      // RGBA noise 256
            shotAs("channels");
            key(win, Qt::Key_Return);
            const QVariantList ch = editor->property("channels").toList();
            check(!picker->isVisible() && ch.value(0).toMap().value("source") == "rgba256", "picked RGBA noise 256 for iChannel0");
            key(win, Qt::Key_S, "", Qt::ControlModifier);
            waitFor([&] { return !editor->isVisible(); }, 20000);
            check(lib->channelsOf(lib->get(list->property("currentRow").toInt()).value("slug").toString())
                      .value(0).toMap().value("source") == "rgba256", "channel saved with the shader");
        }
    }
    waitFor([&] { return lib->preparing() == 0; }, 20000);
    // Liveliness of every shader, shown on the cards.
    {
        auto allScored = [&] { for (int r = 0; r < lib->count(); ++r) { const QVariantMap m = lib->get(r);
                                   if (!m.value("isNew").toBool() && m.value("shaderState") == "ready" && m.value("lively").toInt() < 0) return false; }
                               return true; };
        waitFor(allScored, 600000);
        check(allScored(), "every shader gets a liveliness score");
        for (int r = 0; r < lib->count(); ++r) {
            const QVariantMap m = lib->get(r);
            if (!m.value("isNew").toBool()) std::printf("lively %s: %d%%\n", qPrintable(m.value("slug").toString()), m.value("lively").toInt());
        }
        bool shown = false;
        for (QQuickItem *i : allItems(list))
            if (i->property("text").toString().contains(QRegularExpression("lively:\\d+%"))) shown = true;
        check(shown, "cards show lively:NN%");
        QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
        waitFor([] { return false; }, 500);
        shotAs("burn-score");
        // The Crouwel example in its own editor, heatmap on.
        int cr = -1;
        for (int r = 0; r < lib->count(); ++r) if (lib->get(r).value("name").toString().startsWith("Crouwel")) cr = r;
        if (cr >= 0) {
            QMetaObject::invokeMethod(list, "edit", Q_ARG(QString, lib->get(cr).value("slug").toString()));
            waitFor([&] { return editor->isVisible() && !editor->property("compiling").toBool() && !editor->property("previewUrl").toString().isEmpty(); }, 20000);
            QMetaObject::invokeMethod(code, "forceActiveFocus");
            key(win, Qt::Key_H, "", Qt::ControlModifier);
            auto *heat = editor->findChild<QQuickItem *>("heatmap");
            waitFor([&] { return heat->property("status").toInt() == 1; }, 30000);
            check(heat->isVisible() && heat->property("status").toInt() == 1, "Crouwel's heatmap from the cached score");
            waitFor([] { return false; }, 600);
            shotAs("burn-heatmap");
            key(win, Qt::Key_H, "", Qt::ControlModifier);
            key(win, Qt::Key_Escape);
            waitFor([&] { return list->isVisible(); }, 3000);
        }
    }
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    shotAs("final");

    check(g_grabEngineWarnings == 0,
          QString("no grabToImage without a QML engine during the whole UI test (%1)").arg(g_grabEngineWarnings));
    std::printf(g_fails ? "UI TEST FAILED (%d)\n" : "ALL PASS\n", g_fails);
    QCoreApplication::exit(g_fails ? 1 : 0);
}

// ---- Potato test: benchmark, iChannels on screen, auto-adapt, too-heavy pause.
// Run with SHADY_SOFTWARE=0 so the viewer uses saved settings even on llvmpipe.
static QString heavy(int iters)
{
    return QString("void mainImage(out vec4 o, in vec2 p)\n{\n"
                   "    float c = 0.0;\n"
                   "    for (int i = 0; i < %1; i++) c += sin(c * 1.1 + p.x * 0.013 + p.y * 0.007 + float(i) * 0.1 + iTime);\n"
                   "    o = vec4(0.5 + 0.5 * sin(c), 0.5 + 0.5 * cos(c * 0.7), 0.6, 1.0);\n}\n").arg(iters);
}

void runPotatoTest(QQuickWindow *win, Library *lib, const QString &shot)
{
    auto *list = win->findChild<QQuickItem *>("list");
    auto *viewer = win->findChild<QQuickItem *>("viewer");
    auto shotAs = [&](const QString &suffix) {
        waitFor([] { return false; }, 100);
        fits(win, suffix);
        if (shot.isEmpty()) return;
        QString p = shot; p.replace(".png", "-" + suffix + ".png");
        check(saveVaried(win->grabWindow(), p), "screenshot " + p);
    };
    auto open = [&](const QString &slug) {
        waitFor([&] { return lib->get(lib->rowOf(slug)).value("shaderState") != "compiling"; }, 30000);
        QMetaObject::invokeMethod(list, "focusSlug", Q_ARG(QVariant, slug));
        key(win, Qt::Key_Return);
    };
    auto pixel = [&](const QImage &img, double fx, double fy) { return img.pixelColor(int(img.width() * fx), int(img.height() * fy)); };

    waitFor([&] { return lib->benchmarked(); }, 30000);
    QFile sf(lib->configFile()); check(sf.open(QIODevice::ReadOnly), "test can open " + sf.fileName());
    const QVariantMap st = Toml::parse(QString::fromUtf8(sf.readAll()));
    check(lib->benchmarked() && st.contains("benchmark_ms"),
          QString("first-run benchmark ran silently: %1 ms/frame -> new shaders %2% · %3 fps")
              .arg(st.value("benchmark_ms").toDouble()).arg(lib->defaultQuality()).arg(lib->defaultFps()));
    waitFor([&] { return lib->preparing() == 0; }, 30000);
    check(lib->get(lib->rowOf("cell-garden")).value("quality").toInt() == lib->defaultQuality(), "examples follow the benchmark defaults");

    // iChannels on screen: the (37, 239) noise relation and image orientation.
    QImage img(2, 2, QImage::Format_RGBA8888);
    img.setPixelColor(0, 0, Qt::red); img.setPixelColor(1, 0, Qt::red);
    img.setPixelColor(0, 1, Qt::blue); img.setPixelColor(1, 1, Qt::blue);
    QTemporaryDir tmp;
    img.save(tmp.path() + "/updown.png");
    const QString chk = lib->saveShader("", {{"name", "Channel check"}, {"channels", QVariantList{
        QVariantMap{{"source", "rgba256"}, {"filter", "nearest"}}, QVariantMap{{"source", tmp.path() + "/updown.png"}, {"filter", "nearest"}, {"wrap", "clamp"}},
        QVariantMap{{"source", "grey3d"}}, QVariantMap{}}}},
        "void mainImage(out vec4 o, in vec2 p)\n{\n"
        "    if (p.x < iResolution.x * 0.5) {\n"
        "        vec2 uv = (floor(p / 3.0) + 0.5) / 256.0;\n"
        "        vec2 s = vec2(37.0, 17.0) / 256.0;\n"
        "        float d = abs(texture(iChannel0, uv + s).y - texture(iChannel0, uv).x)\n"
        "                + abs(texture(iChannel0, uv + s).w - texture(iChannel0, uv).z);\n"
        "        o = vec4(vec3(d * 4.0), 1.0);\n"
        "        if (p.y < iResolution.y * 0.25) o = vec4(texture(iChannel2, vec3(p / iResolution.y, 0.3)).xxx, 1.0);\n"
        "    } else {\n"
        "        o = texture(iChannel1, vec2(0.5, 0.75));\n"
        "    }\n}\n");
    open(chk);
    for (int i = 0; i < 10; ++i) key(win, Qt::Key_Up);
    waitFor([] { return false; }, 2500);
    if (auto *b = win->findChild<QQuickItem *>("badge")) waitFor([b] { return !b->isVisible(); }, 6000); // centred badge fades out
    const QImage frame = win->grabWindow();
    const QColor noise = pixel(frame, 0.25, 0.55), up = pixel(frame, 0.75, 0.55);
    check(noise.red() < 16 && noise.green() < 16, QString("RGBA noise 256: G/A match R/B at uv +(37, 17) on screen, as Shadertoy noise tricks expect (got %1)").arg(noise.name()));
    check(up.red() > 200 && up.blue() < 60, QString("images read with uv (0,0) at the bottom left, as on Shadertoy (got %1)").arg(up.name()));
    const QColor v1 = pixel(frame, 0.1, 0.85), v2 = pixel(frame, 0.3, 0.9);
    check(v1 != v2, "3D noise renders");
    shotAs("channel-check");
    key(win, Qt::Key_Escape);

    // Auto-adapt: a shader that can't hold its fps gets a lower session resolution.
    const QString med = lib->saveShader("", {{"name", "Medium load"}}, heavy(qEnvironmentVariableIntValue("SHADY_ADAPT_ITERS") ?: 300));
    lib->setQuality(lib->rowOf(med), 100);
    lib->setFps(lib->rowOf(med), lib->stepFps(1000, 1));
    lib->flush();
    open(med);
    waitFor([&] { return viewer->property("adapted").toInt() > 0 || viewer->property("paused").toBool(); }, 20000);
    const int adapted = viewer->property("adapted").toInt();
    const QString tomlPath = lib->shadersDir() + "/" + med + "/shader.toml";
    check(adapted > 0 && adapted < 100, QString("auto-adapt lowered the session quality to %1%").arg(adapted));
    check(readToml(tomlPath).value("quality").toInt() == 100, "the saved setting is unchanged");
    check(lib->slowMachine(), "slow machine noticed: list previews fall back to stills");
    waitFor([] { return false; }, 300);
    shotAs("adapted");
    key(win, Qt::Key_Escape);

    // Too heavy: a frame far over 500 ms pauses and offers a named lower value.
    const QString hv = lib->saveShader("", {{"name", "Too heavy"}}, heavy(qEnvironmentVariableIntValue("SHADY_HEAVY_ITERS") ?: 30000));
    lib->setQuality(lib->rowOf(hv), 100);
    lib->flush();
    open(hv);
    waitFor([&] { return viewer->property("paused").toBool(); }, 30000);
    check(viewer->property("paused").toBool(), "too-heavy shader pauses");
    const int tryQ = viewer->property("tryQuality").toInt();
    waitFor([] { return false; }, 400);
    shotAs("too-heavy");
    key(win, Qt::Key_Return);
    waitFor([] { return false; }, 900); // settings are batched ~0.5 s
    check(readToml(lib->shadersDir() + "/" + hv + "/shader.toml").value("quality").toInt() == tryQ,
          QString("\"Try %1%\" lowers and saves it (saved %2, viewer %3, paused %4)").arg(tryQ)
              .arg(readToml(lib->shadersDir() + "/" + hv + "/shader.toml").value("quality").toInt())
              .arg(viewer->property("quality").toInt()).arg(viewer->property("paused").toBool()));
    key(win, Qt::Key_Escape);
    if (viewer->isVisible()) key(win, Qt::Key_Escape);

    {   // CRT finishing pass (config crt, env SHADY_CRT): off by default, one toggle,
        // one extra pass. SHADY_CRT_SHOTS=<dir> saves before/after shots; frame
        // times are printed (offscreen/llvmpipe numbers, a rough guide only).
        check(!lib->crt() || qEnvironmentVariableIsSet("SHADY_CRT"), "CRT pass is off by default");
        lib->setCrt(true);
        check(lib->crtAmount() == 50 && readToml(lib->configFile()).value("crt").toInt() == 50, "crt on = 50, saved as crt = 50");
        lib->setCrtAmount(100);
        check(readToml(lib->configFile()).value("crt").toInt() == 100, "crt = 100 is saved in the config");
        lib->setCrtAmount(140);
        check(lib->crtAmount() == 100, "crt strength is clamped to 100");
        lib->setCrt(false);
        check(lib->crtAmount() == 0 && readToml(lib->configFile()).value("crt").toInt() == 0, "crt = 0 is saved in the config");
        check(Library::parseCrtAmount(true, 0) == 50 && Library::parseCrtAmount(false, 70) == 0
              && Library::parseCrtAmount(QStringLiteral("1"), 0) == 50 && Library::parseCrtAmount(QStringLiteral("0"), 50) == 0
              && Library::parseCrtAmount(QStringLiteral("35"), 0) == 35 && Library::parseCrtAmount(QStringLiteral("true"), 0) == 50
              && Library::parseCrtAmount(QVariant(), 0) == 0 && Library::parseCrtAmount(QStringLiteral("x"), 20) == 20,
              "old crt = true/false and SHADY_CRT=1 load as 50/0; numbers load as strength");
        auto *view = win->findChild<QQuickItem *>("viewerView");
        auto *meter = viewer->property("meter").value<QObject *>();
        const QString crtShots = qEnvironmentVariable("SHADY_CRT_SHOTS");
        auto fixture = [](const QString &n) { QFile f(n == QLatin1String("pixel-arcade") ? ":/examples/pixel-arcade.glsl" : ":/selftest/crt/" + n + ".glsl"); if (!f.open(QIODevice::ReadOnly)) return QString(); return QString::fromUtf8(f.readAll()); };
        // Achieved frame time over 3 s at 100% quality and the top fps step.
        // Returns {achieved ms per frame, mean render-start-to-swap ms}.
        auto measure = [&]() {
            waitFor([] { return false; }, 800);
            int f0 = 0, f1 = 0, last = -1, n = 0; double sum = 0;
            QMetaObject::invokeMethod(meter, "frames", Q_RETURN_ARG(int, f0));
            QElapsedTimer t; t.start();
            while (t.elapsed() < 3000) {
                waitFor([] { return false; }, 4);
                int f = 0, ms = 0;
                QMetaObject::invokeMethod(meter, "frames", Q_RETURN_ARG(int, f));
                if (f != last) { QMetaObject::invokeMethod(meter, "lastFrameMs", Q_RETURN_ARG(int, ms)); sum += ms; ++n; last = f; }
            }
            QMetaObject::invokeMethod(meter, "frames", Q_RETURN_ARG(int, f1));
            return std::make_pair(f1 > f0 ? double(t.elapsed()) / (f1 - f0) : -1.0, n ? sum / n : -1.0);
        };
        auto crtPass = [&]() -> QQuickItem * {
            for (QQuickItem *i : allItems(win->contentItem())) if (i->objectName() == "crtPass") return i;
            return nullptr;
        };
        for (const QString &n : {QStringLiteral("pixel-sprite"), QStringLiteral("smooth-gradient"), QStringLiteral("pixel-arcade")}) {
            const QString slug = lib->saveShader("", {{"name", "CRT " + n}}, fixture(n));
            lib->setQuality(lib->rowOf(slug), qEnvironmentVariableIntValue("SHADY_CRT_QUALITY") ?: 50);
            lib->setFps(lib->rowOf(slug), lib->stepFps(1000, 1));
            lib->flush();
            const bool autoAdapt = lib->autoAdapt();
            lib->setAutoAdapt(false); // keep the quality fixed while measuring
            open(slug);
            waitFor([] { return false; }, 1500);
            if (auto *b = win->findChild<QQuickItem *>("badge")) waitFor([b] { return !b->isVisible(); }, 6000);
            if (auto *c = win->findChild<QQuickItem *>("caption")) c->setProperty("shown", false);
            const bool wasPaused = viewer->property("paused").toBool();
            waitFor([] { return false; }, 600);
            const auto offMs = measure();
            const QImage off = win->grabWindow();
            check(!crtPass(), "crt off: no extra pass in the scene");
            lib->setCrt(true);
            view->setProperty("crtGlow", true);
            const auto onMs = measure();
            const QImage on = win->grabWindow();
            auto *pass = crtPass();
            check(pass && pass->isVisible(), "crt on: the finishing pass is in the viewer");
            check(on != off, "crt on changes the picture (" + n + ")");
            QImage noMask;
            if (pass) { // diagnostic: the same frame with the grille off
                pass->setProperty("maskAmount", 0.0);
                waitFor([] { return false; }, 300);
                noMask = win->grabWindow();
                pass->setProperty("maskAmount", 1.0);
            }
            view->setProperty("crtGlow", false);
            const auto cheapMs = measure();
            std::printf("CRT frame time %s (q%d%%, %dx%d, paused %d): frame interval / render ms: off %.2f / %.2f, on %.2f / %.2f, on-no-glow %.2f / %.2f\n",
                        qPrintable(n), lib->get(lib->rowOf(slug)).value("quality").toInt(), win->width(), win->height(),
                        int(wasPaused), offMs.first, offMs.second, onMs.first, onMs.second, cheapMs.first, cheapMs.second);
            {   // strength sweep: the picture differs at each step
                QImage prev = off; bool differs = true;
                view->setProperty("crtGlow", true);
                for (int a : {20, 50, 100}) {
                    lib->setCrtAmount(a);
                    waitFor([] { return false; }, 500);
                    const QImage img = win->grabWindow();
                    differs = differs && img != prev; prev = img;
                    if (!crtShots.isEmpty()) { QDir().mkpath(crtShots); img.save(crtShots + "/" + n + "-crt" + QString::number(a) + ".png"); }
                }
                check(differs, "crt strength 20/50/100 each change the picture (" + n + ")");
            }
            if (!crtShots.isEmpty()) {
                QDir().mkpath(crtShots);
                check(off.save(crtShots + "/" + n + "-before.png") && on.save(crtShots + "/" + n + "-after.png")
                      && (noMask.isNull() || noMask.save(crtShots + "/" + n + "-after-mask-off.png")), "CRT shots saved for " + n);
            }
            lib->setCrt(false);
            view->setProperty("crtGlow", true);
            lib->setAutoAdapt(autoAdapt);
            key(win, Qt::Key_Escape);
            waitFor([] { return false; }, 300);
        }
    }

    std::printf(g_fails ? "POTATO TEST FAILED (%d)\n" : "ALL PASS\n", g_fails);
    QCoreApplication::exit(g_fails ? 1 : 0);
}

// ---- Danish screenshot: list with a selection, then the key sheet.
void runDanishShot(QQuickWindow *win, Library *lib, const QString &shot)
{
    auto *list = win->findChild<QQuickItem *>("list");
    waitFor([&] { return lib->preparing() == 0; }, 60000);
    waitFor([] { return false; }, 400);
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    key(win, Qt::Key_Space, " ");
    key(win, Qt::Key_Right, "", Qt::ShiftModifier);
    waitFor([] { return false; }, 300);
    fits(win, "Danish list");
    if (!shot.isEmpty()) check(saveVaried(win->grabWindow(), shot), "Danish screenshot " + shot);
    key(win, Qt::Key_Escape);
    auto step = [&](const QString &name) {
        waitFor([] { return false; }, 350);
        if (!win->isVisible()) { check(false, "window still open for " + name); return; }
        fits(win, "Danish " + name);
        if (!shot.isEmpty()) { QString p = shot; p.replace(".png", "-" + name + ".png");
                               check(saveVaried(win->grabWindow(), p), "Danish screenshot " + p); }
    };
    auto *editor = win->findChild<QQuickItem *>("editor");
    key(win, Qt::Key_Comma, ","); step("settings"); key(win, Qt::Key_Escape);
    key(win, Qt::Key_Question, "?"); step("keys"); key(win, Qt::Key_Escape);
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    key(win, Qt::Key_Menu); step("menu"); key(win, Qt::Key_Escape);
    key(win, Qt::Key_Delete); key(win, Qt::Key_Return);
    lib->setFilter(Library::Trash);
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    step("trash");
    key(win, Qt::Key_Delete); step("confirm"); key(win, Qt::Key_Escape);
    lib->setFilter(Library::All);
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    key(win, Qt::Key_N, "n"); step("editor");
    if (auto *c = editor ? editor->findChild<QObject *>("code") : nullptr) {
        c->setProperty("text", "void mainImage(out vec4 o, in vec2 p)\n{\n    float a = ukendt * 2.0;\n    vec3 b = vec2(1.0);\n"
                               "    o = vec4(b, a + mangler(p.x));\n}\n");
        QMetaObject::invokeMethod(c, "forceActiveFocus");
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
        if (auto *el = editor->findChild<QQuickItem *>("errorList")) {
            QMetaObject::invokeMethod(el, "forceActiveFocus"); key(win, Qt::Key_Down); waitFor([] { return false; }, 300); }
        step("editor-errors");
        c->setProperty("text", editor->property("template")); // back to unchanged, so Esc closes later
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
    }
    if (editor) { if (editor->findChild<QQuickItem *>("picker")) {
        QMetaObject::invokeMethod(editor, "pickerFor", Q_ARG(QVariant, 0)); step("channels"); key(win, Qt::Key_Escape); } }
    key(win, Qt::Key_Escape); // close the editor (no changes)
    QMetaObject::invokeMethod(list, "focusRow", Q_ARG(QVariant, 0));
    key(win, Qt::Key_Return); waitFor([] { return false; }, 800); step("viewer");
    key(win, Qt::Key_Up);
    if (auto *bl = win->findChild<QQuickItem *>("badgeLabel")) {
        const QString want = QCoreApplication::translate("Viewer", "Quality").toUpper();
        check(bl->property("text").toString() == want, "badge label is translated: " + bl->property("text").toString() + " (want " + want + ")");
    } else check(false, "badge label exists");
    step("badge");
    key(win, Qt::Key_Down);
    if (auto *b = win->findChild<QQuickItem *>("badge")) waitFor([b] { return !b->isVisible(); }, 4000);
    // Narrow tiled window: text must still fit (elide or wrap), nothing spills.
    key(win, Qt::Key_Escape);
    win->resize(440, 700);
    step("narrow");
    key(win, Qt::Key_N, "n"); step("narrow-editor");
    if (auto *c = editor ? editor->findChild<QObject *>("code") : nullptr) {
        c->setProperty("text", "void mainImage(out vec4 o, in vec2 p)\n{\n    float a = ukendt * 2.0;\n    vec3 b = vec2(1.0);\n"
                               "    o = vec4(b, a + mangler(p.x));\n}\n");
        QMetaObject::invokeMethod(c, "forceActiveFocus");
        key(win, Qt::Key_Return, "", Qt::ControlModifier);
        waitFor([&] { return !editor->property("compiling").toBool(); }, 20000);
        if (auto *el = editor->findChild<QQuickItem *>("errorList")) {
            QMetaObject::invokeMethod(el, "forceActiveFocus"); key(win, Qt::Key_Down); waitFor([] { return false; }, 300); }
        step("narrow-editor-errors");
        c->setProperty("text", editor->property("template"));
    }
    key(win, Qt::Key_Escape);
    key(win, Qt::Key_Comma, ","); step("narrow-settings"); key(win, Qt::Key_Escape);
    key(win, Qt::Key_Question, "?"); step("narrow-keys"); key(win, Qt::Key_Escape);
    std::printf(g_fails ? "DANISH SHOT FAILED (%d)\n" : "ALL PASS\n", g_fails);
    QCoreApplication::exit(g_fails ? 1 : 0);
}

// ---- README screenshots: the fresh start page and the editor on an example.
void runDocShots(QQuickWindow *win, Library *lib, const QString &dir)
{
    QDir().mkpath(dir);
    auto *list = win->findChild<QQuickItem *>("list");
    auto *editor = win->findChild<QQuickItem *>("editor");
    if (auto *ui = win->findChild<QObject *>("ui")) ui->setProperty("crisp", true);
    // Pointer off the window: no hover state in the shot.
    QMouseEvent leave(QEvent::Leave, QPointF(-10, -10), QPointF(-10, -10), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(win, &leave);
    waitFor([&] { return lib->preparing() == 0; }, 60000);
    waitFor([] { return false; }, 1500);
    fits(win, "doc list");
    check(win->grabWindow().save(dir + "/list.png"), "saved " + dir + "/list.png");
    QMetaObject::invokeMethod(list, "focusSlug", Q_ARG(QVariant, QStringLiteral("northern-veil")));
    key(win, Qt::Key_E, "", Qt::ControlModifier);
    waitFor([&] { return editor->property("upToDate").toBool() && !editor->property("compiling").toBool(); }, 30000);
    waitFor([] { return false; }, 1500);
    fits(win, "doc editor");
    check(win->grabWindow().save(dir + "/editor.png"), "saved " + dir + "/editor.png");
    std::printf(g_fails ? "DOC SHOTS FAILED (%d)\n" : "ALL PASS\n", g_fails);
    QCoreApplication::exit(g_fails ? 1 : 0);
}

#include <QtTest>
#include <clocale>
#include "CutSaver.h"
#include "Mixer.h"
#include "Mp4TrackNames.h"

// Saves parts of a generated 10 s clip and reads the result back with ffprobe and ffmpeg.
// ECHOPLAY_CUT_CLIP=<a real recording>, ECHOPLAY_CUT_FROM and _TO in seconds: the same checks on it.

namespace {

constexpr int Slow = 30000; // ms: the longest a save may take on a slow runner

QByteArray run(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.start(program, arguments);
    process.waitForFinished(Slow);
    return process.readAllStandardOutput();
}

// "codec_type,codec_name" per stream, sorted, and the duration in seconds.
QStringList streams(const QString &file, double *duration)
{
    QStringList lines = QString::fromUtf8(run(ECHOPLAY_FFPROBE, {"-v", "error", "-show_entries",
        "stream=codec_type,codec_name:format=duration", "-of", "csv=p=0", file})).split('\n', Qt::SkipEmptyParts);
    for (QString &line : lines) line = line.trimmed();
    *duration = lines.isEmpty() ? 0 : lines.takeLast().toDouble(); // format comes last
    lines.sort();
    return lines;
}

QVariantList part(double start, double end, const QString &name = "clip")
{
    return {QVariantMap{{"start", start}, {"end", end}, {"name", name}}};
}

// The first n audio tracks, or these.
QVariantMap keep(int n)
{
    QVariantList ids;
    for (int i = 1; i <= n; ++i) ids << i;
    return {{"tracks", ids}};
}
QVariantMap with(QVariantMap options, const QString &name, const QVariant &value)
{
    options.insert(name, value);
    return options;
}

// Every decoded picture a player shows: time and hash.
QList<QPair<double, QByteArray>> pictures(const QString &file)
{
    static QHash<QString, QList<QPair<double, QByteArray>>> read; // the recordings are looked at again and again
    if (read.contains(file)) return read[file];
    QList<QPair<double, QByteArray>> &found = read[file];
    double unit = 1;
    for (const QByteArray &line : run(ECHOPLAY_FFMPEG, {"-v", "error", "-i", file, "-map", "0:v:0", "-fps_mode", "passthrough", "-enc_time_base", "demux", "-f", "framehash", "-"}).split('\n')) {
        if (line.startsWith("#tb 0: ")) {
            const QList<QByteArray> tb = line.mid(7).trimmed().split('/');
            unit = tb[0].toDouble() / tb[1].toDouble();
        }
        const QList<QByteArray> parts = line.trimmed().split(',');
        if (!line.startsWith('#') && parts.size() >= 6) found.append({parts[2].trimmed().toDouble() * unit, parts.last().trimmed()});
    }
    return found;
}

// Mono samples at 8 kHz, sample n at n / 8000 s of the file's own clock: one audio stream ("0:a:1"), or a graph's [out].
QList<float> samples(const QString &file, const QString &from)
{
    const QString graph = (from.contains('=') ? from + ";[out]" : '[' + from + ']') + "aresample=8000:async=1:first_pts=0[timed]";
    const QByteArray raw = run(ECHOPLAY_FFMPEG, {"-v", "error", "-copyts", "-i", file, "-filter_complex", graph, "-map", "[timed]",
                                                 "-ac", "1", "-f", "f32le", "-"});
    QList<float> out(raw.size() / 4);
    memcpy(out.data(), raw.constData(), size_t(out.size()) * 4);
    return out;
}

// Packet hash -> time in seconds, of one stream ("v:0", "a:1"). NaN: the same packet more than once (a steady tone).
// hidden: the ones an edit list leaves out as well.
QHash<QByteArray, double> packets(const QString &file, const QString &stream, bool hidden = false)
{
    QHash<QByteArray, double> found;
    double unit = 1;
    const QList<QByteArray> lines = run(ECHOPLAY_FFMPEG, QStringList{"-v", "error", "-copyts"} + (hidden ? QStringList{"-ignore_editlist", "1"} : QStringList())
                                                      + QStringList{"-i", file, "-map", "0:" + stream, "-c", "copy", "-f", "framehash", "-"}).split('\n');
    for (const QByteArray &line : lines) {
        if (line.startsWith("#tb 0: ")) {
            const QList<QByteArray> tb = line.mid(7).trimmed().split('/');
            unit = tb[0].toDouble() / tb[1].toDouble();
        }
        const QList<QByteArray> parts = line.trimmed().split(',');
        if (!line.startsWith('#') && parts.size() >= 6) {
            const QByteArray hash = parts.last().trimmed();
            found.insert(hash, found.contains(hash) ? qQNaN() : parts[2].trimmed().toDouble() * unit);
        }
    }
    return found;
}

} // namespace

class TestCutSaver : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_moving;

    // Every packet of the cut is one of the recording's: nothing was encoded again.
    void checkSame(const QString &source, const QString &cut, int audioTracks)
    {
        QStringList names{"v:0"};
        for (int i = 0; i < audioTracks; ++i) names << QString("a:%1").arg(i);
        for (const QString &name : names) {
            const auto from = packets(source, name, true), to = packets(cut, name, true);
            QVERIFY2(to.size() > 10, qPrintable(name));
            for (auto it = to.begin(); it != to.end(); ++it) QVERIFY2(from.contains(it.key()), qPrintable(name + ": a packet the source does not have"));
        }
    }

    // The decoded sound sits on the picture as in the source: how far the picture's packets moved is how far it moved.
    void checkSoundOnPicture(const QString &source, const QString &sourceSound, const QString &cut, const QString &cutSound)
    {
        const auto from = packets(source, "v:0"), to = packets(cut, "v:0");
        QVERIFY(!to.isEmpty());
        double moved = 1e9;
        for (auto it = to.begin(); it != to.end(); ++it) moved = std::min(moved, from.value(it.key()) - it.value());
        QVERIFY2(moved < 1e6, "no picture packet that is only once in the source");
        const QList<float> want = samples(source, sourceSound), got = samples(cut, cutSound);
        const int offset = qRound(moved * 8000);
        QVERIFY(got.size() > 20000 && want.size() > offset + 20000);
        double best = -2;
        int lag = 0;
        for (int shift = -800; shift <= 800; ++shift) { // +-100 ms
            double both = 0, a2 = 0, b2 = 0;
            for (int i = 8000; i < 16000; ++i) {
                const double x = want[i + offset], y = got[i + shift];
                both += x * y, a2 += x * x, b2 += y * y;
            }
            const double alike = both / std::sqrt(a2 * b2);
            if (alike > best) best = alike, lag = shift;
        }
        qInfo("%s: alike %.3f, %.1f ms off the picture", qPrintable(QFileInfo(cut).fileName()), best, lag / 8.0);
        QVERIFY(best > 0.9);
        QVERIFY(std::abs(lag) <= 80); // 10 ms
    }

    // Plays from the exact start to the exact end: the pictures shown are the recording's between the two, none more.
    void checkExact(const QString &source, const QString &cut, const QList<QPair<double, double>> &parts)
    {
        const auto from = pictures(source), got = pictures(cut);
        QList<QByteArray> want;
        for (const auto &[start, end] : parts)
            for (const auto &[at, hash] : from)
                if (at >= start - 0.001 && at < end - 0.001) want << hash;
        QList<QByteArray> hashes;
        for (const auto &picture : got) hashes << picture.second;
        // One picture more or less at an end is rounding of its time.
        QVERIFY2(std::abs(want.size() - hashes.size()) <= 1 * parts.size(), qPrintable(QString("%1 pictures, not %2").arg(hashes.size()).arg(want.size())));
        QCOMPARE(hashes.value(0), want.value(0));
        qsizetype missing = 0;
        for (const QByteArray &hash : std::as_const(want)) missing += !hashes.contains(hash);
        QVERIFY2(missing <= parts.size(), qPrintable(QString("%1 pictures missing").arg(missing)));
        QVERIFY2(got.value(0).first < 0.04, qPrintable(QString("starts at %1").arg(got.value(0).first)));
    }

    // Saves and waits. The folder holds the clips and nothing else of ours.
    QStringList saved(CutSaver &saver, const QString &file, const QVariantList &parts, const QVariantMap &options)
    {
        if (!saver.save(file, parts, options)) return {};
        QElapsedTimer clock;
        clock.start();
        while (saver.state() == "saving" && clock.elapsed() < Slow) QTest::qWait(10);
        if (saver.state() != "done") qWarning("%s: %s", qPrintable(saver.state() + ' ' + saver.problem()), qPrintable(saver.error()));
        const QString folder = options.value("folder", QFileInfo(file).absolutePath()).toString();
        if (!QDir(folder).entryList({".echoplay-cut-*"}, QDir::Dirs | QDir::Hidden).isEmpty()) qWarning("the temporary folder is still there");
        return saver.outputs();
    }

    // The sound at one place of a file is the sound at another place of the other, to 22 ms: an edit list
    // starts a part's sound at a whole AAC frame.
    void checkAlike(const QList<float> &want, double wantAt, const QList<float> &got, double gotAt)
    {
        const int from = qRound(wantAt * 8000), to = qRound(gotAt * 8000), n = 4000;
        QVERIFY(want.size() > from + n && got.size() > to + n + 400 && to > 400);
        double best = -2;
        int lag = 0;
        for (int shift = -400; shift <= 400; ++shift) {
            double both = 0, a2 = 0, b2 = 0;
            for (int i = 0; i < n; ++i) {
                const double x = want[from + i], y = got[to + i + shift];
                both += x * y, a2 += x * x, b2 += y * y;
            }
            const double alike = both / std::sqrt(a2 * b2);
            if (alike > best) best = alike, lag = shift;
        }
        qInfo("%.1f s: alike %.3f, %.1f ms off", wantAt, best, lag / 8.0);
        QVERIFY(best > 0.9);
        QVERIFY(std::abs(lag) <= 176);
    }

private slots:
    void initTestCase()
    {
        std::setlocale(LC_NUMERIC, "C"); // libmpv requires it
        // Every picture and every moment of sound is different; a key frame every 2 s, B-frames between.
        m_moving = m_dir.filePath(QString::fromUtf8("maç özeti.mp4"));
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=60:d=10", "-f", "lavfi", "-i", "anoisesrc=d=10:c=pink:a=0.3", "-f", "lavfi", "-i",
                              "anoisesrc=d=10:c=brown:a=0.3:seed=7", "-map", "0:v", "-map", "1", "-map", "2", "-c:v", "libx264", "-g", "120", "-keyint_min", "120", "-pix_fmt", "yuv420p", "-c:a", "aac", m_moving});
    }

    void names()
    {
        const QString dir = m_dir.filePath("names");
        QVERIFY(QDir().mkpath(dir));
        for (const char *taken : {"a.mp4", "A (2).mp4"}) {
            QFile file(dir + '/' + taken);
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
#ifdef Q_OS_WIN // where a and A are one name
        QCOMPARE(CutSaver::freeNames(dir, {"a", "b", "B", " a "}, ".mp4"), (QStringList{"a (3)", "b", "B (2)", "a (4)"}));
#endif
        QCOMPARE(CutSaver::freeNames(dir, {"a"}, ".mkv"), QStringList{"a"});
        QCOMPARE(CutSaver::nameProblem("Counter-strike 2 2026.10.02 - klip 1"), QString());
        QCOMPARE(CutSaver::nameProblem("  "), QString("empty"));
        for (const char *bad : {"a/b", "a\\b", "a:b", "a?", "a.", "NUL", "com1.x", ".."}) QCOMPARE(CutSaver::nameProblem(bad), QString("signs"));
        QCOMPARE(CutSaver::nameProblem("console"), QString());
        QCOMPARE(CutSaver::nameProblem(QString(241, 'a')), QString("long"));
        QCOMPARE(CutSaver::typeFor("x.M4V"), QString(".mp4"));
        QCOMPARE(CutSaver::typeFor("x.flv"), QString(".mkv"));
        QVERIFY(CutSaver::folderState(dir).value("ok").toBool());
        QVERIFY(CutSaver::folderState(dir).value("free").toDouble() > 0);
        QVERIFY(!CutSaver::folderState(dir + "/not there").value("ok").toBool());
        QCOMPARE(QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 2); // trying leaves nothing
    }


    void savesTheChosenTracksExactly()
    {
        CutSaver saver(nullptr);
        QVERIFY(saver.save(m_moving, part(2.3, 5.1, "x"), keep(2)));
        QCOMPARE(saver.state(), QString("saving"));
        QVERIFY(!saver.save(m_moving, part(2, 5), keep(2))); // one at a time
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QCOMPARE(saver.progress(), 1.0);
        QCOMPARE(saver.outputs(), QStringList{m_dir.filePath("x.mp4")});
        double duration = 0;
        QCOMPARE(streams(saver.outputs().value(0), &duration), (QStringList{"aac,audio", "aac,audio", "h264,video"}));
        QVERIFY2(std::abs(duration - 2.8) < 0.06, qPrintable(QString::number(duration)));
        checkSame(m_moving, saver.outputs().value(0), 2);
        checkExact(m_moving, saver.outputs().value(0), {{2.3, 5.1}});
        checkSoundOnPicture(m_moving, "0:a:1", saver.outputs().value(0), "0:a:1");
        saver.dismiss();
        QCOMPARE(saver.state(), QString("idle"));
        // The same name again: never written over.
        const QByteArray before = run(ECHOPLAY_FFMPEG, {"-v", "error", "-i", m_dir.filePath("x.mp4"), "-c", "copy", "-f", "hash", "-"});
        QCOMPARE(saved(saver, m_moving, part(1, 2, "x"), keep(0)), QStringList{m_dir.filePath("x (2).mp4")});
        QCOMPARE(run(ECHOPLAY_FFMPEG, {"-v", "error", "-i", m_dir.filePath("x.mp4"), "-c", "copy", "-f", "hash", "-"}), before);
        QCOMPARE(streams(m_dir.filePath("x (2).mp4"), &duration), QStringList{"h264,video"}); // no track chosen: silent
    }

    // Ten tracks, some with a name: any of them, in any number, each keeps its own sound and name.
    void anyTracksOfTen()
    {
        QStringList make{"-v", "error", "-y", "-i", m_moving};
        for (int i = 0; i < 10; ++i) make << "-f" << "lavfi" << "-i" << QString("sine=frequency=%1:duration=10").arg(300 + 100 * i);
        make << "-map" << "0:v";
        for (int i = 1; i <= 10; ++i) make << "-map" << QString::number(i);
        const QString ten = m_dir.filePath("ten.mp4");
        run(ECHOPLAY_FFMPEG, make << "-c:v" << "copy" << "-c:a" << "aac" << ten);
        const QStringList names{"System sounds", "", "Discord", "", "", "Spotify", "", "", "", "Microphone"};
        QVERIFY(Mp4TrackNames::writeAudio(ten, names));
        CutSaver saver(nullptr);
        const QString some = saved(saver, ten, part(3.2, 7, "some"), {{"tracks", QVariantList{10, 3, 4}}}).value(0);
        double duration = 0;
        QCOMPARE(streams(some, &duration), (QStringList{"aac,audio", "aac,audio", "aac,audio", "h264,video"}));
        QCOMPARE(Mp4TrackNames::read(some).audio, (QStringList{"Discord", "", "Microphone"}));
        checkSoundOnPicture(ten, "0:a:9", some, "0:a:2");
        const QString one = saved(saver, ten, part(3.2, 5.2, "one"), {{"tracks", QVariantList{6}}}).value(0);
        QCOMPARE(streams(one, &duration), (QStringList{"aac,audio", "h264,video"}));
        QCOMPARE(Mp4TrackNames::read(one).audio, QStringList{"Spotify"});
        QCOMPARE(streams(saved(saver, ten, part(3.2, 5.2, "all"), keep(10)).value(0), &duration).size(), 11);
    }

    // Matroska (OBS's default), to the clip's very end and past it.
    void savesToTheEndAsMatroska()
    {
        const QString mkv = m_dir.filePath("obs.mkv");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0:v", "-map", "0:a:0", "-c", "copy", mkv});
        CutSaver saver(nullptr);
        const QString output = saved(saver, mkv, part(7, 60, "end"), keep(1)).value(0);
        QVERIFY(output.endsWith("end.mkv"));
        double duration = 0;
        QCOMPARE(streams(output, &duration), (QStringList{"aac,audio", "h264,video"}));
        QVERIFY2(duration > 2.9 && duration < 5.2, qPrintable(QString::number(duration))); // from the key frame before
        const QString joined = saved(saver, mkv, part(1, 2, "both") + part(6, 7), with(keep(1), "join", true)).value(0);
        QVERIFY(joined.endsWith("both.mkv"));
        QCOMPARE(streams(joined, &duration), (QStringList{"aac,audio", "h264,video"}));

        // Every picture, B-frames too, one after the other as in the recording: 2.3 to 2.5 lost three in four.
        const auto pictures = [this](const QString &file) {
            QStringList all;
            for (const QByteArray &line : run(ECHOPLAY_FFMPEG, {"-v", "error", "-i", file, "-map", "0:v", "-f", "framemd5", "-"}).split('\n'))
                if (!line.isEmpty() && line[0] != '#') all.append(QString::fromLatin1(line.split(',').last().trimmed()));
            return all;
        };
        const QStringList source = pictures(mkv);
        const auto unbroken = [&](const QStringList &some) { // it is a stretch of the recording with nothing missing
            for (qsizetype at = source.indexOf(some.value(0)); at >= 0; at = source.indexOf(some[0], at + 1))
                if (source.mid(at, some.size()) == some) return true;
            return false;
        };
        const QStringList end = pictures(output), start = pictures(saved(saver, mkv, part(0, 2, "start"), keep(1)).value(0));
        QVERIFY2(end.size() > 60 && unbroken(end) && end.last() == source.last(), qPrintable(QString::number(end.size())));
        QVERIFY2(start.size() > 60 && unbroken(start) && start.first() == source.first(), qPrintable(QString::number(start.size())));
        const QStringList both = pictures(joined);
        qsizetype cut = 1; // where the second part begins; the end, where the key frames before both leave no gap
        while (cut < both.size() && unbroken(both.mid(0, cut + 1))) ++cut;
        QVERIFY2(both.size() > 120 && (cut == both.size() || unbroken(both.mid(cut))), qPrintable(QString("%1 of %2").arg(cut).arg(both.size())));

        // The sounds as one, which takes the picture through one file more. And a codec MP4 does not take.
        const QString two = m_dir.filePath("two.mkv"), vp8 = m_dir.filePath("vp8.webm");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0:v", "-map", "0:a:0", "-map", "0:a:1", "-c", "copy", two});
        const QString mix = "[aid1]volume=1.00[ev1];[aid2]volume=1.00[ev2];[ev1][ev2]amix=inputs=2:normalize=0[ao]";
        const QStringList mixed = pictures(saved(saver, two, part(2.5, 5, "mixed"), with(keep(2), "mix", mix)).value(0));
        QVERIFY2(mixed.size() > 60 && unbroken(mixed), qPrintable(QString::number(mixed.size())));
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-t", "4", "-map", "0:v", "-map", "0:a:0", "-s", "160x90", "-c:v", "libvpx", "-deadline", "realtime", "-g", "30", "-c:a", "libvorbis", vp8});
        const QString old = saved(saver, vp8, part(0.5, 1, "old") + part(2.5, 3), with(keep(1), "join", true)).value(0);
        QCOMPARE(streams(old, &duration), (QStringList{"vorbis,audio", "vp8,video"}));
    }

    // To the end of an MP4; its first pictures; a part shorter than the time between two key frames; no sound; no picture;
    // upright; from the very start.
    void unusualRecordings()
    {
        CutSaver saver(nullptr);
        checkExact(m_moving, saved(saver, m_moving, part(8.4, 60, "last"), keep(2)).value(0), {{8.4, 60}});
        checkExact(m_moving, saved(saver, m_moving, part(0, 0.5, "first"), keep(2)).value(0), {{0, 0.5}});
        checkExact(m_moving, saved(saver, m_moving, part(4.5, 4.7, "short"), keep(2)).value(0), {{4.5, 4.7}});
        const QString silent = m_dir.filePath("silent.mov"), sound = m_dir.filePath("sound.m4v"), upright = m_dir.filePath("upright.mp4"),
                      tiny = m_dir.filePath("tiny.mp4");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0:v", "-c", "copy", silent});
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0:a:0", "-map", "0:a:1", "-c", "copy", "-f", "mp4", sound});
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=360x640:r=60:d=4", "-c:v", "libx264", "-g", "120", "-pix_fmt", "yuv420p", upright});
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-t", "0.6", "-map", "0", "-c", "copy", tiny});
        double duration = 0;
        const QString mov = saved(saver, silent, part(2.5, 4, "no sound"), keep(0)).value(0);
        QVERIFY(mov.endsWith(".mov"));
        checkExact(silent, mov, {{2.5, 4}});
        const QString only = saved(saver, sound, part(2.5, 4, "no picture"), keep(2)).value(0);
        QCOMPARE(streams(only, &duration), (QStringList{"aac,audio", "aac,audio"}));
        QVERIFY2(std::abs(duration - 1.5) < 0.06, qPrintable(QString::number(duration)));
        const QString cover = m_dir.filePath("cover.png"), song = m_dir.filePath("song.m4a");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-frames:v", "1", cover});
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-i", cover, "-map", "0:a:0", "-map", "1", "-c:a", "copy", "-c:v", "copy", "-disposition:v:0", "attached_pic", song});
        QVERIFY(QFileInfo(song).size() > 0);
        QVERIFY2(!saved(saver, song, part(2.5, 4, "song"), keep(1)).isEmpty(), qPrintable(saver.error()));
        checkExact(upright, saved(saver, upright, part(1.3, 3.1, "tall"), keep(0)).value(0), {{1.3, 3.1}});
        checkExact(tiny, saved(saver, tiny, part(0.1, 0.4, "tiny clip"), keep(2)).value(0), {{0.1, 0.4}});
    }

    // Several parts in one go: a file each, or one after the other in one file, without the key frames' extra pictures between.
    void severalParts()
    {
        CutSaver saver(nullptr);
        const QVariantList parts = part(1.2, 3, "a") + part(6.7, 8.9, "b") + part(4.1, 4.6, "c");
        const QStringList each = saved(saver, m_moving, parts, keep(2));
        QCOMPARE(each, (QStringList{m_dir.filePath("a.mp4"), m_dir.filePath("b.mp4"), m_dir.filePath("c.mp4")}));
        checkExact(m_moving, each[1], {{6.7, 8.9}});
        const QStringList one = saved(saver, m_moving, parts, with(keep(2), "join", true));
        QCOMPARE(one, QStringList{m_dir.filePath("a (2).mp4")});
        double duration = 0;
        QCOMPARE(streams(one[0], &duration), (QStringList{"aac,audio", "aac,audio", "h264,video"}));
        QVERIFY2(std::abs(duration - 4.5) < 0.1, qPrintable(QString::number(duration)));
        checkExact(m_moving, one[0], {{1.2, 3}, {6.7, 8.9}, {4.1, 4.6}});
        // In time in every part: the sound of each against the recording's at that place.
        const QList<float> want = samples(m_moving, "0:a:0"), got = samples(one[0], "0:a:0");
        for (const auto &[in, at] : QList<QPair<double, double>>{{0.4, 1.6}, {2.4, 7.3}}) checkAlike(want, at, got, in);
        QVERIFY(!saver.save(m_moving, part(4, 4), keep(2))); // nothing in it
    }

    // One mixed track: the picture's packets are still the recording's, the sound is the tracks together, in time.
    void mixesIntoOneTrack()
    {
        const QString odd = m_dir.filePath(QString::fromUtf8("gürültü; %5%.mp4")); // characters an EDL gives a meaning
        QVERIFY(QFile::copy(m_moving, odd));
        const QString mix = "[aid1]volume=1.00[ev1];[aid2]volume=0.50[ev2];[ev1][ev2]amix=inputs=2:normalize=0[ao]";
        const QString same = "[0:a:0][0:a:1]amix=inputs=2:normalize=0:weights=1 0.5[out]";
        CutSaver saver(nullptr);
        double duration = 0;
        for (const double start : {0.0, 6.3}) {
            const QString output = saved(saver, odd, part(start, start + 3, "mixed"), with(keep(2), "mix", mix)).value(0);
            QCOMPARE(streams(output, &duration), (QStringList{"aac,audio", "h264,video"}));
            checkSame(odd, output, 0);
            checkExact(odd, output, {{start, start + 3}});
            checkAlike(samples(odd, same), start + 1, samples(output, "0:a:0"), 1);
        }
        const QString both = saved(saver, odd, part(1.3, 3.3, "m") + part(6.3, 8.3, "n"), with(with(keep(2), "mix", mix), "join", true)).value(0);
        QCOMPARE(streams(both, &duration), (QStringList{"aac,audio", "h264,video"}));
        checkExact(odd, both, {{1.3, 3.3}, {6.3, 8.3}});
        checkAlike(samples(odd, same), 1.8, samples(both, "0:a:0"), 0.5);
        checkAlike(samples(odd, same), 6.8, samples(both, "0:a:0"), 2.5);
    }

    // One sound cleaned and limited: the pauses go quiet, the words stay as loud and where they were, a blast is pressed down.
    void cleansAndLimits()
    {
        const QString noisy = m_dir.filePath("noisy.mp4");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-f", "lavfi", "-i",
                              // like a voice, a second on, a second off: what cleans a voice would take a plain tone for noise
                              "aevalsrc='0.06*(0.500*sin(1*(2*PI*140*t+2*sin(2*PI*3*t)))+0.600*sin(2*(2*PI*140*t+2*sin(2*PI*3*t)))+0.700*sin(3*(2*PI*140*t+2*sin(2*PI*3*t)))+0.900*sin(4*(2*PI*140*t+2*sin(2*PI*3*t)))+1.000*sin(5*(2*PI*140*t+2*sin(2*PI*3*t)))+0.700*sin(6*(2*PI*140*t+2*sin(2*PI*3*t)))+0.400*sin(7*(2*PI*140*t+2*sin(2*PI*3*t)))+0.500*sin(8*(2*PI*140*t+2*sin(2*PI*3*t)))+0.500*sin(9*(2*PI*140*t+2*sin(2*PI*3*t)))+0.300*sin(10*(2*PI*140*t+2*sin(2*PI*3*t)))+0.150*sin(14*(2*PI*140*t+2*sin(2*PI*3*t)))+0.200*sin(18*(2*PI*140*t+2*sin(2*PI*3*t)))+0.150*sin(20*(2*PI*140*t+2*sin(2*PI*3*t))))*(0.55+0.45*sin(2*PI*4*t))*lt(mod(t,2),1)"
                              "+0.02*(random(0)-0.5)+0.02*sin(2*PI*50*t)+0.95*sin(2*PI*700*t)*between(t,7.2,7.6)':s=48000:d=10",
                              "-map", "0:v", "-map", "1", "-c:v", "copy", "-c:a", "aac", "-b:a", "256k", noisy});
        const QString limit = QString("[aid1]anull,%1[ao]").arg(Mixer::Limiting), both = QString("[aid1]%1,volume=1.00,%2[ao]").arg(Mixer::cleaning(), Mixer::Limiting);
        const auto level = [](const QList<float> &sound, double from, double to) { // dB
            double sum = 0;
            for (int i = int(from * 8000); i < int(to * 8000); ++i) sum += double(sound[i]) * sound[i];
            return 10 * std::log10(sum / ((to - from) * 8000) + 1e-12);
        };
        const QList<float> before = samples(noisy, "0:a:0");
        CutSaver saver(nullptr);
        double untouched = 0;
        for (const QString &mix : {limit, both}) {
            const QString output = saved(saver, noisy, part(1, 9, "treated"), with(keep(1), "mix", mix)).value(0);
            QVERIFY2(!output.isEmpty(), qPrintable(saver.error()));
            double duration = 0;
            QCOMPARE(streams(output, &duration), (QStringList{"aac,audio", "h264,video"}));
            checkExact(noisy, output, {{1, 9}});
            const QList<float> after = samples(output, "0:a:0"); // 1 s earlier
            const double word = level(after, 3.3, 3.8) - level(before, 4.3, 4.8), pause = level(after, 2.4, 2.9) - level(before, 3.4, 3.9);
            const double blast = (level(after, 6.3, 6.55) - level(after, 5.3, 5.8)) - (level(before, 7.3, 7.55) - level(before, 6.3, 6.8));
            const double onset = level(after, 3.02, 3.05) - level(after, 2.95, 2.98); // the word begins at 3
            qInfo() << "word" << word << "pause" << pause << "blast" << blast << "onset" << onset;
            // The model knows real voices, and takes part of this made-up one for noise: here only that it is still there, in time.
            const bool model = mix == both && Mixer::cleaning() != Mixer::Cleaning;
            QVERIFY(word < 4.5 && word > (model ? -20 : -4.5));
            QVERIFY(blast < -4);
            QVERIFY(onset > 10);
            if (mix == limit) untouched = pause;
            else QVERIFY(pause < untouched - 9);
        }
    }

    void realRecording()
    {
        const QString source = qEnvironmentVariable("ECHOPLAY_CUT_CLIP");
        if (source.isEmpty()) QSKIP("ECHOPLAY_CUT_CLIP names no recording");
        const QString link = m_dir.filePath("real." + QFileInfo(source).suffix()); // the cut lands in the test's folder
        QVERIFY(QFile::copy(source, link));
        const double from = qEnvironmentVariable("ECHOPLAY_CUT_FROM").toDouble(), to = qEnvironmentVariable("ECHOPLAY_CUT_TO").toDouble();
        CutSaver saver(nullptr);
        QElapsedTimer clock;
        clock.start();
        QVERIFY(saver.save(link, part(from, to), keep(2)));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        double duration = 0;
        const QStringList kinds = streams(saver.outputs().value(0), &duration);
        qInfo("%.2f-%.2f s: %lld ms, %lld MB, %.2f s, %s, names %s", from, to, clock.elapsed(), QFileInfo(saver.outputs().value(0)).size() / 1048576,
              duration, qPrintable(kinds.join(' ')), qPrintable(Mp4TrackNames::read(saver.outputs().value(0)).audio.join('|')));
        checkSame(link, saver.outputs().value(0), 2);
        checkExact(link, saver.outputs().value(0), {{from, to}});
        if (qEnvironmentVariableIsSet("ECHOPLAY_CUT_KEEP")) QFile::copy(saver.outputs().value(0), qEnvironmentVariable("ECHOPLAY_CUT_KEEP")); // to look at it
    }

    // Into a size: never over it, the right length, one sound, an MP4 whatever the recording was. By Windows' own encoder.
    void fitsIntoASize()
    {
        if (!CutSaver::canShrink()) QSKIP("no encoder here");
        CutSaver saver(nullptr);
        const QString mix = "[aid1]volume=1.00[ev1];[aid2]volume=0.50[ev2];[ev1][ev2]amix=inputs=2:normalize=0[ao]";
        const QString mkv = m_dir.filePath("small-source.mkv");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0:v", "-map", "0:a", "-c", "copy", mkv});
        const double limit = 400e3;
        QVERIFY(!saver.save(m_moving, part(1, 4), with(keep(2), "limit", limit))); // two sounds and nothing said about mixing them
        double duration = 0;
        for (const QString &source : {m_moving, mkv}) {
            const QString one = saved(saver, source, part(1.5, 6.5, "small"), with(with(keep(2), "mix", mix), "limit", limit)).value(0);
            QVERIFY(one.endsWith(".mp4"));
            QCOMPARE(streams(one, &duration), (QStringList{"aac,audio", "h264,video"}));
            QVERIFY2(QFileInfo(one).size() <= limit && QFileInfo(one).size() > limit / 5, qPrintable(QString::number(QFileInfo(one).size())));
            QVERIFY2(std::abs(duration - 5) < 0.15, qPrintable(QString::number(duration)));
            const qsizetype shown = pictures(one).size(); // 60 a second would be too many for so few bits
            QVERIFY2(shown > 140 && shown < 160, qPrintable(QString::number(shown)));
        }
        const QStringList both = saved(saver, m_moving, part(1, 2, "s1") + part(6, 7.5, "s2"), with(keep(1), "limit", limit));
        QCOMPARE(both.size(), 2);
        const QString joined = saved(saver, m_moving, part(1, 2, "sj") + part(6, 7.5), with(with(keep(1), "limit", limit), "join", true)).value(0);
        QCOMPARE(streams(joined, &duration), (QStringList{"aac,audio", "h264,video"}));
        QVERIFY2(std::abs(duration - 2.5) < 0.2, qPrintable(QString::number(duration)));
        QCOMPARE(streams(saved(saver, m_moving, part(1, 2, "mute"), with(keep(0), "limit", limit)).value(0), &duration), QStringList{"h264,video"});
        QVERIFY(CutSaver::longest(10e6) > 150 && CutSaver::longest(10e6) < 240);
    }

    // An upright clip is that slice of the picture and nothing else: left third red, middle green, right blue.
    void takesAnUprightSlice()
    {
        QCOMPARE(CutSaver::slice({1920, 1080, 60, false, -1}), QByteArray());
        QCOMPARE(CutSaver::slice({1920, 1080, 60, false, 0}), QByteArray("crop=w=606:h=1080:x=0:y=0"));
        QCOMPARE(CutSaver::slice({1920, 1080, 60, false, 1}), QByteArray("crop=w=606:h=1080:x=1314:y=0"));
        QCOMPARE(CutSaver::slice({606, 1080, 60, false, 0.5}), QByteArray()); // it is one already
        if (!CutSaver::canShrink()) QSKIP("no encoder here");
        const QString source = m_dir.filePath("three.mp4");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-f", "lavfi", "-i", "color=red:s=428x720:r=30:d=4", "-f", "lavfi", "-i", "color=lime:s=424x720:r=30:d=4",
                              "-f", "lavfi", "-i", "color=blue:s=428x720:r=30:d=4", "-f", "lavfi", "-i", "sine=d=4", "-filter_complex", "[0][1][2]hstack=3[v]",
                              "-map", "[v]", "-map", "3", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", source});
        CutSaver saver(nullptr);
        const QList<QPair<double, int>> places = {{0, 0}, {0.5, 1}, {1, 2}}; // and which color is there
        for (const auto &[place, color] : places) {
            const QString output = saved(saver, source, part(1, 3, "upright"), with(with(keep(1), "limit", 10e6), "upright", place)).value(0);
            QVERIFY2(!output.isEmpty(), qPrintable(saver.error()));
            const QByteArray size = run(ECHOPLAY_FFPROBE, {"-v", "error", "-select_streams", "v", "-show_entries", "stream=width,height", "-of", "csv=p=0", output}).trimmed();
            QCOMPARE(size, QByteArray("404,720"));
            const QByteArray pixel = run(ECHOPLAY_FFMPEG, {"-v", "error", "-ss", "1", "-i", output, "-frames:v", "1", "-vf", "scale=1:1:flags=area", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"});
            QCOMPARE(pixel.size(), 3);
            for (int i = 0; i < 3; ++i) QVERIFY2((uchar(pixel[i]) > 200) == (i == color) && (i == color || uchar(pixel[i]) < 60), pixel.toHex().constData());
        }
        // HDR goes through other filters: the same slice, an even size from an odd one.
        const QString hdr = m_dir.filePath("hdr-wide.mkv");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=1284x722:r=30:d=3", "-f", "lavfi", "-i", "sine=d=3", "-c:v", "libx264", "-preset", "ultrafast",
                              "-pix_fmt", "yuv420p10le", "-color_primaries", "bt2020", "-color_trc", "smpte2084", "-colorspace", "bt2020nc", "-c:a", "aac", hdr});
        const QString output = saved(saver, hdr, part(0.5, 2.5, "hdr"), with(with(keep(1), "limit", 10e6), "upright", 0.3)).value(0);
        QVERIFY2(!output.isEmpty(), qPrintable(saver.error()));
        QCOMPARE(run(ECHOPLAY_FFPROBE, {"-v", "error", "-select_streams", "v", "-show_entries", "stream=width,height", "-of", "csv=p=0", output}).trimmed(),
                 QByteArray("406,722"));
    }

    // A phone's recording lies on its side and says "turn me": the small clip stands as the recording does.
    void turnedIntoASize()
    {
        if (!CutSaver::canShrink()) QSKIP("no encoder here");
        const QString flat = m_dir.filePath("flat.mp4");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-f", "lavfi", "-i", "color=red:s=640x720:r=30:d=4", "-f", "lavfi", "-i", "color=blue:s=640x720:r=30:d=4",
                              "-f", "lavfi", "-i", "sine=d=4", "-filter_complex", "[0][1]hstack[v]", "-map", "[v]", "-map", "2", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", flat});
        CutSaver saver(nullptr);
        for (const char *turn : {"90", "180", "270"}) {
            const QString file = m_dir.filePath(QString("turned%1.mp4").arg(turn));
            run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-display_rotation", turn, "-i", flat, "-map", "0", "-c", "copy", file});
            const QString output = saved(saver, file, part(1, 3, "small"), with(keep(1), "limit", 5e6)).value(0);
            QVERIFY2(!output.isEmpty(), qPrintable(saver.error()));
            const auto look = [](const QString &of) { // the four corners as a player shows them, and which side is longer
                return run(ECHOPLAY_FFMPEG, {"-v", "error", "-ss", "1", "-i", of, "-frames:v", "1", "-vf", "scale='if(gt(iw,ih),4,2)':'if(gt(iw,ih),2,4)':flags=area", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"});
            };
            const QByteArray wanted = look(file), got = look(output);
            QCOMPARE(got.size(), 24);
            for (int i = 0; i < 24; ++i) QVERIFY2(std::abs(uchar(got[i]) - uchar(wanted[i])) < 40, (QByteArray(turn) + ": " + got.toHex() + " not " + wanted.toHex()).constData());
            // An option the encoder does not understand is dropped without a word, and Baseline looks worse at the same size.
            QCOMPARE(run(ECHOPLAY_FFPROBE, {"-v", "error", "-select_streams", "v", "-show_entries", "stream=profile", "-of", "csv=p=0", output}).trimmed(), QByteArray("High"));
        }
    }

    // Odd sizes, upright, HDR, wide sound, very short, picture that never compresses, and a limit far too small.
    void unusualIntoASize()
    {
        if (!CutSaver::canShrink()) QSKIP("no encoder here");
        CutSaver saver(nullptr);
        double duration = 0;
        const auto make = [this](const char *name, const QStringList &how) {
            const QString file = m_dir.filePath(name);
            run(ECHOPLAY_FFMPEG, QStringList{"-v", "error", "-y"} + how + QStringList{file});
            return file;
        };
        const QStringList sound = {"-f", "lavfi", "-i", "anoisesrc=d=6:c=pink:a=0.3"};
        const QStringList x264 = {"-c:v", "libx264", "-g", "60", "-c:a", "aac"};
        const QList<QPair<QString, double>> all = {
            {make("odd.mkv", QStringList{"-f", "lavfi", "-i", "testsrc2=s=641x363:r=30:d=6"} + sound + QStringList{"-pix_fmt", "yuv444p"} + x264), 400e3},
            {make("upright2.mp4", QStringList{"-f", "lavfi", "-i", "testsrc2=s=1080x1920:r=60:d=6"} + sound + QStringList{"-pix_fmt", "yuv420p"} + x264), 800e3},
            {make("hdr.mp4", QStringList{"-f", "lavfi", "-i", "testsrc2=s=1280x720:r=30:d=6"} + sound + QStringList{"-pix_fmt", "yuv420p10le", "-color_primaries", "bt2020", "-color_trc", "smpte2084", "-colorspace", "bt2020nc"} + x264), 800e3},
            {make("six.mkv", QStringList{"-f", "lavfi", "-i", "testsrc2=s=640x360:r=25:d=6"} + sound + QStringList{"-pix_fmt", "yuv420p", "-ac", "6"} + x264), 400e3},
            {make("noise.mp4", QStringList{"-f", "lavfi", "-i", "nullsrc=s=640x360:r=30:d=6,geq=random(1)*255:128:128"} + sound + QStringList{"-pix_fmt", "yuv420p"} + x264), 600e3}};
        for (const auto &[file, limit] : all) {
            for (const auto &[from, to] : {QPair<double, double>{1.2, 5.4}, {2.0, 2.3}}) {
                const QString one = saved(saver, file, part(from, to, "fit"), with(keep(1), "limit", limit)).value(0);
                QVERIFY2(!one.isEmpty(), qPrintable(file + ": " + saver.error()));
                QCOMPARE(streams(one, &duration), (QStringList{"aac,audio", "h264,video"}));
                QVERIFY2(QFileInfo(one).size() <= limit, qPrintable(file + ' ' + QString::number(QFileInfo(one).size())));
                QVERIFY2(std::abs(duration - (to - from)) < 0.2, qPrintable(file + ' ' + QString::number(duration)));
            }
        }
        const QString folder = m_dir.filePath("nofit");
        QVERIFY(QDir().mkpath(folder));
        saved(saver, m_moving, part(0, 9), with(with(keep(1), "limit", 20e3), "folder", folder)); // cannot be: said, nothing left
        QCOMPARE(saver.state(), QString("failed"));
        QVERIFY(QDir(folder).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }

    // tools/size-quality.py: ECHOPLAY_SIZE_CLIP saved as ECHOPLAY_SIZE_JOBS, "start end MB upright name" each, into ECHOPLAY_SIZE_OUT.
    void forSizeQuality()
    {
        const QString clip = qEnvironmentVariable("ECHOPLAY_SIZE_CLIP");
        if (clip.isEmpty()) QSKIP("tools/size-quality.py");
        CutSaver saver(nullptr);
        for (const QString &job : qEnvironmentVariable("ECHOPLAY_SIZE_JOBS").split(';')) {
            const QStringList of = job.split(' ');
            QVariantMap options = with(with(keep(1), "folder", qEnvironmentVariable("ECHOPLAY_SIZE_OUT")), "limit", of[2].toDouble() * 1e6);
            options["upright"] = of[3].toDouble();
            QElapsedTimer took;
            took.start();
            QVERIFY(saver.save(clip, part(of[0].toDouble(), of[1].toDouble(), of[4]), options));
            QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", 280000);
            QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
            qInfo("%s took %.1f s", qPrintable(of[4]), took.elapsed() / 1000.0);
        }
    }

    // ECHOPLAY_CUT_ROUNDS=<n>: that many saves with everything drawn by lot, some stopped halfway. The recording stays as it
    // is, no file is lost or written over, and nothing half done stays. ECHOPLAY_CUT_SEED repeats a run,
    // ECHOPLAY_CUT_ONLY=<n> from its nth save on.
    void anythingAtRandom()
    {
        const int rounds = qEnvironmentVariableIntValue("ECHOPLAY_CUT_ROUNDS");
        if (!rounds) QSKIP("ECHOPLAY_CUT_ROUNDS names no number");
        const quint32 seed = qEnvironmentVariableIsSet("ECHOPLAY_CUT_SEED") ? qEnvironmentVariable("ECHOPLAY_CUT_SEED").toUInt() : QRandomGenerator::global()->generate();
        qInfo() << "seed" << seed;
        QRandomGenerator lot(seed);
        const QString folder = m_dir.filePath("random"), mkv = m_dir.filePath("random-source.mkv");
        QVERIFY(QDir().mkpath(folder));
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0", "-c", "copy", mkv});
        const auto hash = [](const QString &file) {
            QFile f(file);
            QCryptographicHash h(QCryptographicHash::Sha1);
            return f.open(QIODevice::ReadOnly) && h.addData(&f) ? h.result() : QByteArray();
        };
        const QByteArray before = hash(m_moving) + hash(mkv);
        QHash<QString, QByteArray> there;
        CutSaver saver(nullptr);
        int made = 0, stopped = 0;
        for (int n = 0; n < rounds; ++n) {
            QVariantList parts;
            for (int i = 0, count = lot.bounded(1, 4); i < count; ++i) {
                const double start = lot.bounded(9.0);
                parts += part(start, std::min(10.0, start + 0.2 + lot.bounded(4.0)), QString("r%1").arg(lot.bounded(3)));
            }
            QVariantMap options = with(with(keep(lot.bounded(3)), "folder", folder), "join", bool(lot.bounded(2)));
            const bool fit = CutSaver::canShrink() && lot.bounded(3) == 0;
            if (options["tracks"].toList().size() == 2 && (fit || lot.bounded(2)))
                options["mix"] = "[aid1]volume=1.50[ev1];[aid2]volume=0.00[ev2];[ev1][ev2]amix=inputs=2:normalize=0[ao]";
            if (fit) options["limit"] = 1e6;
            const QString source = lot.bounded(2) ? m_moving : mkv;
            if (n < qEnvironmentVariableIntValue("ECHOPLAY_CUT_ONLY")) { if (lot.bounded(4) == 0) lot.bounded(1500); continue; }
            QVERIFY(saver.save(source, parts, options));
            if (lot.bounded(4) == 0) {
                QTest::qWait(lot.bounded(1500));
                saver.cancel();
                ++stopped;
            }
            QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow * 2);
            QVERIFY2(saver.state() != "failed", qPrintable(QString("round %1: %2; %3").arg(n).arg(saver.error(), QDebug::toString(QVariantList{source, parts, options}))));
            if (saver.state() == "done") made += int(saver.outputs().size());
            for (const QString &one : saver.state() == "done" ? saver.outputs() : QStringList()) {
                QVERIFY2(!there.contains(one), qPrintable(one));
                there[one] = hash(one);
                if (fit) QVERIFY(QFileInfo(one).size() <= 1000000);
            }
            saver.dismiss();
            QCOMPARE(QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), there.size());
        }
        for (auto it = there.begin(); it != there.end(); ++it) QCOMPARE(hash(it.key()), it.value());
        QCOMPARE(hash(m_moving) + hash(mkv), before);
        qInfo() << rounds << "saves," << made << "clips," << stopped << "stopped";
    }

    void cancelLeavesNothing()
    {
        const QString folder = m_dir.filePath("cancelled");
        QVERIFY(QDir().mkpath(folder));
        CutSaver saver(nullptr);
        QVERIFY(saver.save(m_moving, part(0, 9), with(keep(2), "folder", folder)));
        QTest::qWait(30);
        saver.cancel();
        QCOMPARE(saver.state(), QString("idle"));
        QVERIFY(QDir(folder).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
        QCOMPARE(saved(saver, m_moving, part(1, 2, "after"), with(keep(2), "folder", folder)), QStringList{folder + "/after.mp4"}); // and it works again
    }

    // ECHOPLAY_FULL_DISK: a folder on a disk smaller than the clip (CI and WSL: a tmpfs of 1 MB). It fills while writing.
    void fullDisk()
    {
        const QString folder = qEnvironmentVariable("ECHOPLAY_FULL_DISK");
        if (folder.isEmpty()) QSKIP("ECHOPLAY_FULL_DISK names no small disk");
        CutSaver saver(nullptr);
        for (int i = 0; i < 2; ++i) { // and tried again
            QCOMPARE(saved(saver, m_moving, part(0, 9.5), with(keep(2), "folder", folder)), QStringList());
            QCOMPARE(saver.state(), QString("failed"));
            QCOMPARE(saver.problem(), QString("full"));
            QVERIFY(QDir(folder).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
        }
    }

    // Says why, writes nothing, and can be tried again.
    // A recording that ends in the middle of the file, as after a crash or a bad copy: what is there is saved, and how much is
    // missing is said. A part of which nothing is there is no clip.
    void damagedRecording()
    {
        const QString whole = m_dir.filePath("whole.mp4"), half = m_dir.filePath("half.mp4");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-map", "0", "-c", "copy", "-movflags", "+faststart", whole});
        QFile from(whole), to(half);
        QVERIFY(from.open(QIODevice::ReadOnly) && to.open(QIODevice::WriteOnly));
        to.write(from.read(from.size() / 2));
        to.close();
        CutSaver saver(nullptr);
        const QStringList made = saved(saver, half, part(1, 9, "damaged"), keep(2));
        QCOMPARE(saver.state(), QString("done"));
        double length = 0;
        streams(made.value(0), &length);
        const double missing = saver.missing().value(0).toDouble();
        qInfo("%.2f s of 8 saved, %.2f s said to be missing", length, missing);
        QVERIFY2(missing > 1 && std::abs(length + missing - 8) < 0.7, qPrintable(QString("%1 + %2").arg(length).arg(missing)));
        QVERIFY(saved(saver, half, part(8, 9.5, "nothing"), keep(2)).isEmpty());
        QCOMPARE(saver.problem(), QString("source"));
    }

    // One sound that ends long before the picture, or a part that asks for more than there is: nothing is missing.
    void nothingMissing()
    {
        const QString uneven = m_dir.filePath("uneven.mp4");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_moving, "-t", "3", "-i", m_moving, "-map", "0:v", "-map", "0:a:0", "-map", "1:a:1", "-c", "copy", uneven});
        CutSaver saver(nullptr);
        QCOMPARE(saved(saver, uneven, part(1, 9, "uneven"), keep(2)).size(), 1);
        QCOMPARE(saver.missing().value(0).toDouble(), 0.0);
        QCOMPARE(saved(saver, m_moving, part(8, 60, "past the end"), keep(2)).size(), 1);
        QCOMPARE(saver.missing().value(0).toDouble(), 0.0);
    }

    void failures()
    {
        CutSaver saver(nullptr);
        saved(saver, m_moving, part(0, 1), with(keep(2), "folder", m_dir.filePath("unplugged")));
        QCOMPARE(saver.state(), QString("failed"));
        QCOMPARE(saver.problem(), QString("folder"));
        saved(saver, m_dir.filePath("gone.mp4"), part(0, 1), keep(1));
        QCOMPARE(saver.problem(), QString("source"));
        const QString junk = m_dir.filePath("junk.mp4");
        QFile file(junk);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(4096, 'x'));
        file.close();
        saved(saver, junk, part(0, 1, "never"), keep(1));
        QCOMPARE(saver.problem(), QString("other"));
        QVERIFY(!saver.error().isEmpty());
        QVERIFY(!QFileInfo::exists(m_dir.filePath("never.mp4")));
        QCOMPARE(saved(saver, m_moving, part(1, 2, "again"), keep(2)).size(), 1);
    }
};

QTEST_GUILESS_MAIN(TestCutSaver)
#include "tst_cutsaver.moc"

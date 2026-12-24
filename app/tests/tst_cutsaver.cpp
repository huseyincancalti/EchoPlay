#include <QtTest>
#include <clocale>
#include "CutSaver.h"
#include "Mp4TrackNames.h"

// Saves parts of the generated 10 s clip with two audio tracks (tests/CMakeLists.txt, clipinfo-clips), then reads the
// result back with ffprobe and ffmpeg. ECHOPLAY_CUT_CLIP=<a real recording>: the same check on it, 40 s to 60 s.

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

QVariantList part(double start, double end) { return {QVariantMap{{"start", start}, {"end", end}}}; }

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
QHash<QByteArray, double> packets(const QString &file, const QString &stream)
{
    QHash<QByteArray, double> found;
    double unit = 1;
    const QList<QByteArray> lines = run(ECHOPLAY_FFMPEG, {"-v", "error", "-copyts", "-i", file, "-map", "0:" + stream, "-c", "copy",
                                                          "-f", "framehash", "-"}).split('\n');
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
    QString m_clip;

    // Every packet of the cut is one of the source's, and all streams moved by the same time: nothing encoded, in sync.
    void checkSame(const QString &source, const QString &cut, int audioTracks)
    {
        QStringList names{"v:0"};
        for (int i = 0; i < audioTracks; ++i) names << QString("a:%1").arg(i);
        double low = 1e9, high = -1e9;
        for (const QString &name : names) {
            const auto from = packets(source, name), to = packets(cut, name);
            QVERIFY2(to.size() > 10, qPrintable(name));
            for (auto it = to.begin(); it != to.end(); ++it) {
                QVERIFY2(from.contains(it.key()), qPrintable(name + ": a packet the source does not have"));
                if (qIsNaN(from[it.key()]) || qIsNaN(it.value())) continue;
                low = std::min(low, from[it.key()] - it.value());
                high = std::max(high, from[it.key()] - it.value());
            }
        }
        QVERIFY2(high - low < 0.03, qPrintable(QString("streams moved apart by %1 s").arg(high - low)));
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

private slots:
    void initTestCase()
    {
        std::setlocale(LC_NUMERIC, "C"); // libmpv requires it
        QVERIFY2(QFileInfo::exists(ECHOPLAY_CLIPINFO_TWO), "the clip is made by ctest's clipinfo-clips step");
        m_clip = m_dir.filePath(QString::fromUtf8("maç özeti.mp4")); // a Turkish name has to reach libmpv as UTF-8
        QVERIFY(QFile::copy(ECHOPLAY_CLIPINFO_TWO, m_clip));
    }

    void outputPath()
    {
        const QString dir = m_dir.path();
        QCOMPARE(CutSaver::outputPath(dir + "/a.b.mp4", 5.9, 95), dir + "/a.b 0.05-1.35.mp4");
        QCOMPARE(CutSaver::outputPath(dir + "/x.mkv", 3725, 3726), dir + "/x 1.02.05-1.02.06.mkv");
        QCOMPARE(CutSaver::outputPath(dir + "/x.flv", 1, 2), dir + "/x 0.01-0.02.mkv");
        QFile taken(dir + "/y 0.01-0.02.mp4");
        QVERIFY(taken.open(QIODevice::WriteOnly));
        taken.close();
        QCOMPARE(CutSaver::outputPath(dir + "/y.mp4", 1, 2), dir + "/y 0.01-0.02 (2).mp4");
    }

    void savesEveryTrackUntouched()
    {
        CutSaver saver(nullptr);
        QVERIFY(saver.save(m_clip, part(2, 5), 2));
        QCOMPARE(saver.state(), QString("saving"));
        QVERIFY(!saver.save(m_clip, part(2, 5), 2)); // one at a time
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QCOMPARE(saver.progress(), 1.0);
        QCOMPARE(saver.outputs().value(0), m_dir.filePath(QString::fromUtf8("maç özeti 0.02-0.05.mp4")));
        double duration = 0;
        QCOMPARE(streams(saver.outputs().value(0), &duration), (QStringList{"aac,audio", "aac,audio", "h264,video"}));
        QVERIFY2(duration > 2.9 && duration < 10, qPrintable(QString::number(duration))); // from the key frame before
        checkSame(m_clip, saver.outputs().value(0), 2);
        saver.dismiss();
        QCOMPARE(saver.state(), QString("idle"));
    }

    // NVIDIA's names ("System sounds") are kept, and the file still plays: the box that grew is the last one.
    void keepsTrackNames()
    {
        const QString named = m_dir.filePath("named.mp4");
        QVERIFY(QFile::copy(m_clip, named));
        const QStringList names{"System sounds", QString::fromUtf8("Mikrofon ığ")};
        QVERIFY(Mp4TrackNames::writeAudio(named, names));
        QCOMPARE(Mp4TrackNames::read(named).audio, names);
        CutSaver saver(nullptr);
        QVERIFY(saver.save(named, part(1, 4), 2));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QCOMPARE(Mp4TrackNames::read(saver.outputs().value(0)).audio, names);
        checkSame(named, saver.outputs().value(0), 2);
    }

    // To the clip's very end, and into Matroska (OBS's default), one track.
    void savesToTheEndAsMatroska()
    {
        const QString mkv = m_dir.filePath("obs.mkv");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_clip, "-map", "0:v", "-map", "0:a:0", "-c", "copy", mkv});
        CutSaver saver(nullptr);
        QVERIFY(saver.save(mkv, part(0, 60), 1)); // the end is past the clip's
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QVERIFY(saver.outputs().value(0).endsWith(".mkv"));
        double duration = 0;
        QCOMPARE(streams(saver.outputs().value(0), &duration), (QStringList{"aac,audio", "h264,video"}));
        QVERIFY2(duration > 9.5, qPrintable(QString::number(duration)));
    }

    // Several parts in one go: a file each.
    void savesSeveralParts()
    {
        CutSaver saver(nullptr);
        QVERIFY(saver.save(m_clip, part(1, 3) + part(6, 9), 2));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QCOMPARE(saver.outputs(), (QStringList{m_dir.filePath(QString::fromUtf8("maç özeti 0.01-0.03.mp4")),
                                               m_dir.filePath(QString::fromUtf8("maç özeti 0.06-0.09.mp4"))}));
        for (const QString &output : saver.outputs()) checkSame(m_clip, output, 2);
        QVERIFY(!saver.save(m_clip, part(4, 4), 2)); // nothing in it
    }

    // One mixed track: the picture's packets are still the source's, and the sound is the two tracks together, in time.
    void mixesIntoOneTrack()
    {
        const QString noise = m_dir.filePath(QString::fromUtf8("gürültü; %5%.mp4")); // characters an EDL gives a meaning
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=10", "-f", "lavfi", "-i", "anoisesrc=d=10:c=pink:a=0.3", "-f", "lavfi", "-i",
                              "anoisesrc=d=10:c=brown:a=0.3:seed=7", "-map", "0:v", "-map", "1", "-map", "2", "-c:v", "libx264", "-preset", "ultrafast", "-g", "60", "-pix_fmt", "yuv420p", "-c:a", "aac", noise});
        const QString mix = "[aid1]volume=1.00[ev1];[aid2]volume=0.50[ev2];[ev1][ev2]amix=inputs=2:normalize=0[ao]";
        const QStringList tracks{"0:a:0", "0:a:1"};
        for (const double start : {1.0, 6.0}) { // from the clip's very beginning (its key frame), and from its middle
            CutSaver plain(nullptr), saver(nullptr);
            QVERIFY(plain.save(noise, part(start, start + 3), 2));
            QTRY_VERIFY_WITH_TIMEOUT(plain.state() == "done", Slow);
            for (const QString &track : tracks) checkSoundOnPicture(noise, track, plain.outputs().value(0), track);
            QVERIFY(saver.save(noise, part(start, start + 3), 2, mix));
            QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
            QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
            const QString output = saver.outputs().value(0);
            double duration = 0;
            QCOMPARE(streams(output, &duration), (QStringList{"aac,audio", "h264,video"}));
            checkSame(noise, output, 0);
            checkSoundOnPicture(noise, "[0:a:0][0:a:1]amix=inputs=2:normalize=0:weights=1 0.5[out]", output, "0:a:0");
        }
    }

    void realRecording()
    {
        const QString source = qEnvironmentVariable("ECHOPLAY_CUT_CLIP");
        if (source.isEmpty()) QSKIP("ECHOPLAY_CUT_CLIP names no recording");
        const QString link = m_dir.filePath("real." + QFileInfo(source).suffix()); // the cut lands in the test's folder
        QVERIFY(QFile::copy(source, link));
        const int from = qEnvironmentVariableIntValue("ECHOPLAY_CUT_FROM"), to = qEnvironmentVariableIntValue("ECHOPLAY_CUT_TO");
        CutSaver saver(nullptr);
        QElapsedTimer clock;
        clock.start();
        QVERIFY(saver.save(link, part(from, to), 2));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        double duration = 0;
        const QStringList kinds = streams(saver.outputs().value(0), &duration);
        qInfo("%d-%d s: %lld ms, %lld MB, %.2f s, %s, names %s", from, to, clock.elapsed(), QFileInfo(saver.outputs().value(0)).size() / 1048576,
              duration, qPrintable(kinds.join(' ')), qPrintable(Mp4TrackNames::read(saver.outputs().value(0)).audio.join('|')));
        checkSame(link, saver.outputs().value(0), 2);
    }

    void cancelRemovesTheFile()
    {
        CutSaver saver(nullptr);
        QVERIFY(saver.save(m_clip, part(0, 9), 2));
        const QString output = saver.outputs().value(0);
        saver.cancel();
        QCOMPARE(saver.state(), QString("idle"));
        QVERIFY(!QFileInfo::exists(output));
    }

    void brokenFileFails()
    {
        const QString junk = m_dir.filePath("junk.mp4");
        QFile file(junk);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(4096, 'x'));
        file.close();
        CutSaver saver(nullptr);
        QVERIFY(saver.save(junk, part(0, 1), 1));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QCOMPARE(saver.state(), QString("failed"));
        QVERIFY(!saver.error().isEmpty());
        QVERIFY(!QFileInfo::exists(saver.outputs().value(0)));
    }
};

QTEST_GUILESS_MAIN(TestCutSaver)
#include "tst_cutsaver.moc"

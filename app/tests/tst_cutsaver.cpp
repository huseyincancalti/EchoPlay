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
        QVERIFY(saver.save(m_clip, 2, 5, 2));
        QCOMPARE(saver.state(), QString("saving"));
        QVERIFY(!saver.save(m_clip, 2, 5, 2)); // one at a time
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QCOMPARE(saver.progress(), 1.0);
        QCOMPARE(saver.output(), m_dir.filePath(QString::fromUtf8("maç özeti 0.02-0.05.mp4")));
        double duration = 0;
        QCOMPARE(streams(saver.output(), &duration), (QStringList{"aac,audio", "aac,audio", "h264,video"}));
        QVERIFY2(duration > 2.9 && duration < 10, qPrintable(QString::number(duration))); // from the key frame before
        checkSame(m_clip, saver.output(), 2);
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
        QVERIFY(saver.save(named, 1, 4, 2));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QCOMPARE(Mp4TrackNames::read(saver.output()).audio, names);
        checkSame(named, saver.output(), 2);
    }

    // To the clip's very end, and into Matroska (OBS's default), one track.
    void savesToTheEndAsMatroska()
    {
        const QString mkv = m_dir.filePath("obs.mkv");
        run(ECHOPLAY_FFMPEG, {"-v", "error", "-y", "-i", m_clip, "-map", "0:v", "-map", "0:a:0", "-c", "copy", mkv});
        CutSaver saver(nullptr);
        QVERIFY(saver.save(mkv, 0, 60, 1)); // the end is past the clip's
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        QVERIFY(saver.output().endsWith(".mkv"));
        double duration = 0;
        QCOMPARE(streams(saver.output(), &duration), (QStringList{"aac,audio", "h264,video"}));
        QVERIFY2(duration > 9.5, qPrintable(QString::number(duration)));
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
        QVERIFY(saver.save(link, from, to, 2));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QVERIFY2(saver.state() == "done", qPrintable(saver.error()));
        double duration = 0;
        const QStringList kinds = streams(saver.output(), &duration);
        qInfo("%d-%d s: %lld ms, %lld MB, %.2f s, %s, names %s", from, to, clock.elapsed(), QFileInfo(saver.output()).size() / 1048576,
              duration, qPrintable(kinds.join(' ')), qPrintable(Mp4TrackNames::read(saver.output()).audio.join('|')));
        checkSame(link, saver.output(), 2);
    }

    void cancelRemovesTheFile()
    {
        CutSaver saver(nullptr);
        QVERIFY(saver.save(m_clip, 0, 9, 2));
        const QString output = saver.output();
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
        QVERIFY(saver.save(junk, 0, 1, 1));
        QTRY_VERIFY_WITH_TIMEOUT(saver.state() != "saving", Slow);
        QCOMPARE(saver.state(), QString("failed"));
        QVERIFY(!saver.error().isEmpty());
        QVERIFY(!QFileInfo::exists(saver.output()));
    }
};

QTEST_GUILESS_MAIN(TestCutSaver)
#include "tst_cutsaver.moc"

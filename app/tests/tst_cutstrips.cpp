#include <QtTest>
#include <clocale>
#include "FilmStrip.h"
#include "SoundWave.h"

// The cut screen's pictures and waves, read from ctest's clips: a picture that gets brighter every second
// (thumbnailer-clip), and four sounds: a tone, silence, a quiet tone, silence then a tone from 15 s (silencecheck-clip).
class TestCutStrips : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { std::setlocale(LC_NUMERIC, "C"); }

    void framesShowTheirMoment()
    {
        FilmFrames frames;
        QVERIFY(frames.nearest(3).isNull());
        frames.setFile(ECHOPLAY_THUMB_CLIP);
        const QList<double> times{2, 10, 20, 30, 38};
        frames.want(1, times, 10);
        frames.want(0, {24}, 1);
        const auto light = [&](double at) { return qGray(frames.nearest(at).pixel(10, 10)); };
        QTRY_VERIFY_WITH_TIMEOUT(light(38) > light(30) && light(30) > light(24) && light(24) > light(20) && light(20) > light(10) && light(10) > light(2), 15000);
        QCOMPARE(frames.nearest(2).height(), FilmFrames::Height);
        frames.setFile("not there.mp4");
        QVERIFY(!frames.ready());
        frames.want(0, {1}, 1); // must not hang or crash
        QTest::qWait(100);
    }

    void peaksAreEachTracksOwn()
    {
        SoundPeaks peaks;
        QCOMPARE(peaks.peak(1, 1, 2), -1.f);
        peaks.setFile(ECHOPLAY_SILENCE_CLIP);
        peaks.want({1, 2, 3, 4}, 0, 20);
        QTRY_VERIFY_WITH_TIMEOUT(peaks.peak(4, 1, 2) >= 0, 15000);
        QVERIFY(peaks.peak(1, 5, 6) > 0.05);
        QVERIFY(peaks.peak(2, 0, 20) < 0.001);
        QVERIFY(peaks.peak(3, 5, 6) > 0 && peaks.peak(3, 5, 6) < peaks.peak(1, 5, 6) / 10);
        QVERIFY(peaks.peak(4, 0, 14.9) < 0.001 && peaks.peak(4, 15.1, 16) > 0.05);
        peaks.want({1, 9}, 0, 65); // past the end, and a track that is not there: silent, and it goes on
        QTRY_COMPARE_WITH_TIMEOUT(peaks.peak(9, 60, 61), 0.f, 15000);
        QCOMPARE(peaks.peak(1, 45, 46), 0.f);
    }
};

QTEST_MAIN(TestCutStrips)
#include "tst_cutstrips.moc"

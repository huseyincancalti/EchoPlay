#include <QtTest>
#include "CutMarks.h"

class TestCutMarks : public QObject
{
    Q_OBJECT

    static QVariantList parts(double start, double end) { return {QVariantMap{{"start", start}, {"end", end}, {"name", QString::fromUtf8("klip ığ")}}}; }

private slots:
    void surviveARestart()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sub/cuts.json");
        {
            CutMarks marks(path);
            QVERIFY(marks.marks("C:/v/a.mp4", 100).isEmpty());
            marks.keep("C:/v/a.mp4", 100, parts(3.25, 9.5), false);
            marks.keep("C:/v/b.mp4", 50, parts(1, 2), true);
        }
        CutMarks marks(path);
        QCOMPARE(marks.marks("C:/v/a.mp4", 100.2), (QVariantMap{{"parts", parts(3.25, 9.5)}, {"saved", false}}));
#ifdef Q_OS_WIN
        QVERIFY(!marks.marks("C:\\v\\a.mp4", 100).isEmpty());
#endif
        QCOMPARE(marks.marks("C:/v/b.mp4", 50).value("saved").toBool(), true);
        QVERIFY(marks.marks("C:/v/b.mp4", 70).isEmpty()); // another recording under that name
        marks.keep("C:/v/b.mp4", 50, {}, false);
        QVERIFY(marks.marks("C:/v/b.mp4", 50).isEmpty());
        QVERIFY(CutMarks(path).marks("C:/v/b.mp4", 50).isEmpty());
    }

    // A recording that is still being written keeps its marks as it grows; another one under its name has none.
    void theRecordingItself()
    {
        QTemporaryDir dir;
        const QString recording = dir.filePath("live.mkv");
        const auto make = [&](const QString &path) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("x");
        };
        make(recording);
        if (!QFileInfo(recording).birthTime().isValid()) QSKIP("this disk does not say when a file was made");
        CutMarks marks(dir.filePath("cuts.json"));
        marks.keep(recording, 60, parts(3, 5), false);
        QVERIFY(!marks.marks(recording, 200).isEmpty());
        QTest::qWait(20);
        make(dir.filePath("new.mkv"));
        QVERIFY(QFile::rename(recording, dir.filePath("old.mkv")) && QFile::rename(dir.filePath("new.mkv"), recording));
        if (QFileInfo(recording).birthTime() == QFileInfo(dir.filePath("old.mkv")).birthTime()) QSKIP("Windows gives a name its old time back for 15 s");
        QVERIFY(marks.marks(recording, 60).isEmpty());
    }

    void damagedFilesAndEntriesAreSkipped()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("cuts.json");
        const auto write = [&](const QByteArray &data) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(data);
        };
        write("{\"entries\": {");
        QVERIFY(CutMarks(path).marks("a", 10).isEmpty());
        QVERIFY(QFileInfo::exists(path + ".bad")); // not thrown away
        CutMarks marks(path);
        marks.keep("a", 10, parts(5, 3) + parts(2, 40) + parts(1, 2), false); // backwards, past the end, right
        QCOMPARE(CutMarks(path).marks("a", 10).value("parts").toList(), parts(1, 2));
    }

    // The mark key: a clip round the moment; where clips meet they become one, and nothing else is touched.
    void aMomentWhileWatching()
    {
        QTemporaryDir dir;
        CutMarks marks(dir.filePath("cuts.json"));
        const auto made = [](int number, double start, double end, const char *change) {
            return QVariantMap{{"number", number}, {"start", start}, {"end", end}, {"change", change}};
        };
        const auto kept = [&] { return marks.marks("a", 100).value("parts").toList(); };
        QCOMPARE(marks.mark("a", 100, 50, 15, 5), made(1, 35.0, 55.0, "new"));
        QCOMPARE(marks.mark("a", 100, 4, 15, 5), made(1, 0.0, 9.0, "new")); // near the start: shorter, and before the other
        QCOMPARE(marks.mark("a", 100, 100, 15, 5), made(3, 85.0, 100.0, "new")); // at the very end
        QCOMPARE(kept().size(), 3);
        QCOMPARE(marks.mark("a", 100, 60, 15, 5), made(2, 35.0, 65.0, "longer")); // the moment went on
        QCOMPARE(kept().size(), 3);
        QCOMPARE(marks.mark("a", 100, 52, 15, 5), made(2, 35.0, 65.0, "none"));
        QCOMPARE(marks.mark("a", 100, 75, 15, 10), made(2, 35.0, 100.0, "longer")); // it reaches the next one too
        QCOMPARE(kept().size(), 2);
        // A clip with a name of its own keeps it, and clips that were saved have something new among them.
        marks.keep("a", 100, parts(10, 20), true);
        QCOMPARE(marks.mark("a", 100, 24, 15, 5), made(1, 9.0, 29.0, "longer"));
        QCOMPARE(kept().first().toMap().value("name"), parts(0, 1).first().toMap().value("name"));
        QCOMPARE(marks.marks("a", 100).value("saved").toBool(), false);
        QVERIFY(!kept().first().toMap().contains("saved")); // it is not the clip that was saved any more
        marks.keep("a", 100, parts(10, 20), true);
        marks.mark("a", 100, 70, 15, 5);
        QCOMPARE(kept().value(0).toMap().value("saved").toBool(), true); // the old one still is
        QVERIFY(!kept().value(1).toMap().contains("saved"));
        QVERIFY(marks.mark("a", 0.1, 0, 15, 5).isEmpty()); // too short for a clip
    }

    void keepsTheNewest()
    {
        QTemporaryDir dir;
        CutMarks marks(dir.filePath("cuts.json"));
        for (int i = 0; i < CutMarks::MaxEntries + 5; ++i) marks.keep(QString::number(i), 10, parts(1, 2), false);
        int kept = 0;
        for (int i = 0; i < CutMarks::MaxEntries + 5; ++i) kept += !marks.marks(QString::number(i), 10).isEmpty();
        QCOMPARE(kept, CutMarks::MaxEntries);
    }
};

QTEST_GUILESS_MAIN(TestCutMarks)
#include "tst_cutmarks.moc"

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

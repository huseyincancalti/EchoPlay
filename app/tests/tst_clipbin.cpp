#include <QtTest>
#include "ClipBin.h"

class TestClipBin : public QObject
{
    Q_OBJECT

    static void make(const QString &path, int size = 1000)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(size, 'v'));
    }

private slots:
    void thereAndBack()
    {
        QTemporaryDir dir;
        const QString clip = dir.filePath(QString::fromUtf8("klip ığ 1.mp4"));
        make(clip);
        ClipBin bin(dir.filePath("bin"), nullptr);
        QCOMPARE(bin.count(), 0);
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        bin.put(clip);
        QTRY_COMPARE(deleted.size(), 1);
        QVERIFY(!QFileInfo::exists(clip));
        QCOMPARE(bin.count(), 1);
        QCOMPARE(bin.bytes(), 1000.0);
        make(clip, 5); // another one took its name: never written over
        bin.restore(deleted[0][1].toString());
        QTRY_COMPARE(restored.size(), 1);
        QCOMPARE(restored[0][0].toString(), dir.filePath(QString::fromUtf8("klip ığ 1 (2).mp4")));
        QCOMPARE(QFileInfo(restored[0][0].toString()).size(), 1000);
        QCOMPARE(QFileInfo(clip).size(), 5);
        QCOMPARE(bin.count(), 0);
        bin.put(dir.filePath("not there.mp4"));
        bin.restore("../bin");
        QCOMPARE(failed.size(), 2);
        QCOMPARE(bin.count(), 0);
    }

    // Too old or too many go, the oldest first; the last one stays whatever its size.
    void limits()
    {
        QTemporaryDir dir;
        ClipBin bin(dir.filePath("bin"), nullptr);
        const auto put = [&](const char *id, int size) {
            QVERIFY(QDir().mkpath(dir.filePath(QString("bin/") + id)));
            make(dir.filePath(QString("bin/%1/a.mp4").arg(id)), size);
            make(dir.filePath(QString("bin/%1/from").arg(id)), 3);
        };
        const QString today = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmsszzz");
        put("20200101-000000000", 100);
        put(qPrintable(today), 600);
        put(qPrintable(today + "-2"), 600);
        bin.tidy(0, 0);
        QCOMPARE(bin.count(), 3); // no limit at all
        bin.tidy(30, 0);
        QCOMPARE(bin.count(), 2);
        bin.tidy(30, 1000);
        QCOMPARE(bin.count(), 1);
        bin.tidy(30, 10);
        QCOMPARE(bin.count(), 1);
        bin.empty();
        QCOMPARE(bin.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestClipBin)
#include "tst_clipbin.moc"

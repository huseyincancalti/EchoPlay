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

    // Too old or too many go, the oldest first; the last one stays whatever its size, but not for ever.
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
        QSignalSpy restored(&bin, &ClipBin::restored);
        QFile from(dir.filePath("bin/" + today + "-2/from"));
        QVERIFY(from.open(QIODevice::WriteOnly));
        from.write(dir.filePath("back.mp4").toUtf8());
        from.close();
        make(dir.filePath("back.mp4.part"), 7); // somebody's own file
        bin.restoreLast();
        QTRY_COMPARE(restored.size(), 1);
        QCOMPARE(QFileInfo(dir.filePath("back.mp4")).size(), 600);
        QCOMPARE(QFileInfo(dir.filePath("back.mp4.part")).size(), 7);
        QCOMPARE(bin.count(), 0);
        put("20200101-000000000", 100); // alone and too old
        QVERIFY(QDir().mkpath(dir.filePath("bin/20200102-000000000"))); // half a copy a power cut left
        make(dir.filePath("bin/20200102-000000000/a.mp4.part"), 100);
        QVERIFY(QDir().mkpath(dir.filePath("bin/" + today))); // one on its way right now
        make(dir.filePath("bin/" + today + "/a.mp4.part"), 100);
        QVERIFY(QDir().mkpath(dir.filePath("bin/mine"))); // not ours
        bin.tidy(0, 0);
        QCOMPARE(QDir(dir.filePath("bin")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name), (QStringList{"20200101-000000000", today, "mine"}));
        bin.tidy(30, 0);
        QCOMPARE(QDir(dir.filePath("bin")).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name), (QStringList{today, "mine"}));
    }

    // Many at once, one held open by another program (Windows does not let it go), one read-only: nothing is lost.
    void manyAndHeld()
    {
        QTemporaryDir dir;
        ClipBin bin(dir.filePath("bin"), nullptr);
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        for (int i = 0; i < 20; ++i) make(dir.filePath(QString("c%1.mp4").arg(i)), 1000 + i);
        QFile::setPermissions(dir.filePath("c3.mp4"), QFile::ReadOwner | QFile::ReadUser);
        QFile held(dir.filePath("c5.mp4"));
        QVERIFY(held.open(QIODevice::ReadOnly));
        for (int i = 0; i < 20; ++i) {
            bin.put(dir.filePath(QString("c%1.mp4").arg(i)));
            bin.put(dir.filePath(QString("c%1.mp4").arg(i))); // clicked twice
        }
        QTRY_COMPARE(deleted.size() + failed.size(), 20);
        held.close();
        for (int i = 0; i < 20; ++i) // here or there, never both, never neither
            QCOMPARE(int(QFileInfo::exists(dir.filePath(QString("c%1.mp4").arg(i))))
                         + int(std::any_of(deleted.begin(), deleted.end(), [&](const QList<QVariant> &d) { return d[0].toString() == dir.filePath(QString("c%1.mp4").arg(i)); })), 1);
        QCOMPARE(bin.count(), int(deleted.size()));
        const int gone = int(deleted.size());
        for (const QList<QVariant> &one : std::as_const(deleted)) bin.restore(one[1].toString());
        QTRY_COMPARE(restored.size(), gone);
        for (int i = 0; i < 20; ++i) QCOMPARE(QFileInfo(dir.filePath(QString("c%1.mp4").arg(i))).size(), 1000 + i);
        QCOMPARE(bin.count(), 0);
        QFile::setPermissions(dir.filePath("c3.mp4"), QFile::ReadOwner | QFile::ReadUser | QFile::WriteOwner | QFile::WriteUser);
    }

    // ECHOPLAY_OTHER_DISK: a folder on another disk than the temporary folder. There a move is a copy.
    void otherDisk()
    {
        const QString other = qEnvironmentVariable("ECHOPLAY_OTHER_DISK");
        if (other.isEmpty()) QSKIP("ECHOPLAY_OTHER_DISK names no folder on another disk");
        QTemporaryDir dir, there(other + "/echoplay-bin-XXXXXX");
        QVERIFY(there.isValid());
        const QString clip = there.filePath("clip.mp4");
        make(clip, 30000000);
        ClipBin bin(dir.filePath("bin"), nullptr);
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        QFile held(clip); // open elsewhere: it stays, and only there
        QVERIFY(held.open(QIODevice::ReadOnly));
        bin.put(clip);
        QTRY_COMPARE(deleted.size() + failed.size(), 1);
        held.close();
        if (failed.size()) {
            QCOMPARE(QFileInfo(clip).size(), 30000000);
            QCOMPARE(bin.count(), 0);
            bin.put(clip);
        }
        QTRY_COMPARE(deleted.size(), 1);
        QVERIFY(!QFileInfo::exists(clip));
        bin.restore(deleted[0][1].toString());
        QTRY_COMPARE(restored.size(), 1);
        QCOMPARE(QFileInfo(clip).size(), 30000000);
    }
};

QTEST_GUILESS_MAIN(TestClipBin)
#include "tst_clipbin.moc"

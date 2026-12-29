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
        const QString clip = dir.filePath(QString::fromUtf8("klip ığ 1.mp4")), list = dir.filePath("list.txt");
        make(clip);
        ClipBin bin(list, nullptr);
        QCOMPARE(bin.count(), 0);
        QCOMPARE(bin.folder(), QString());
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        bin.put(clip);
        QCOMPARE(deleted.size(), 1); // at once: nothing is copied
        QVERIFY(!QFileInfo::exists(clip));
        QCOMPARE(bin.count(), 1);
        QCOMPARE(bin.bytes(), 1000.0);
        QCOMPARE(bin.folder(), dir.filePath(".echoplay-deleted"));
        QVERIFY(QFileInfo(bin.folder()).isHidden());
        make(clip, 5); // another one took its name: never written over
        ClipBin later(list, nullptr); // EchoPlay started again
        QCOMPARE(later.count(), 1);
        bin.restore(deleted[0][1].toString());
        QCOMPARE(restored.size(), 1);
        QCOMPARE(restored[0][0].toString(), dir.filePath(QString::fromUtf8("klip ığ 1 (2).mp4")));
        QCOMPARE(QFileInfo(restored[0][0].toString()).size(), 1000);
        QCOMPARE(QFileInfo(clip).size(), 5);
        QCOMPARE(bin.count(), 0);
        QVERIFY(!QFileInfo::exists(dir.filePath(".echoplay-deleted"))); // nothing stays behind
        bin.put(dir.filePath("not there.mp4"));
        bin.restore(dir.path());
        QCOMPARE(failed.size(), 2);
        QCOMPARE(bin.count(), 0);
        bin.restoreLast(); // none: nothing happens
        QCOMPARE(failed.size(), 2);
    }

    // Too old or too many go, the oldest first; the last one stays whatever its size, but not for ever.
    void limits()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("a") && QDir(dir.path()).mkdir("b"));
        QFile list(dir.filePath("list.txt"));
        QVERIFY(list.open(QIODevice::WriteOnly));
        list.write((dir.filePath("a") + '\n' + dir.filePath("b") + "\nQ:/unplugged").toUtf8());
        list.close();
        ClipBin bin(list.fileName(), nullptr);
        const auto put = [&](const QString &folder, const QString &id, int size) {
            const QString home = dir.filePath(folder + "/.echoplay-deleted/" + id);
            QVERIFY(QDir().mkpath(home));
            make(home + "/c.mp4", size);
        };
        const QString today = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmsszzz");
        put("b", "20200101-000000000", 100);
        put("b", today, 600);
        put("a", today + "-2", 600); // the newest, in the other folder
        put("a", "mine", 1);         // not ours: never touched
        bin.tidy(0, 0);
        QCOMPARE(bin.count(), 3); // no limit at all
        bin.tidy(30, 0);
        QCOMPARE(bin.count(), 2);
        bin.tidy(30, 1000);
        QCOMPARE(bin.count(), 1);
        QVERIFY(!QFileInfo::exists(dir.filePath("b/.echoplay-deleted")));
        bin.tidy(30, 10);
        QCOMPARE(bin.count(), 1);
        QVERIFY(QFileInfo::exists(dir.filePath("a/.echoplay-deleted/mine/c.mp4")));
        QVERIFY(QDir(dir.filePath("a/.echoplay-deleted/mine")).removeRecursively());
        QSignalSpy restored(&bin, &ClipBin::restored);
        bin.restoreLast();
        QCOMPARE(restored.size(), 1);
        QCOMPARE(QFileInfo(dir.filePath("a/c.mp4")).size(), 600);
        put("a", "20200101-000000000", 100); // alone and too old
        bin.tidy(30, 0);
        QCOMPARE(bin.count(), 0);
    }

    // The same folder on the list by two names: still one clip, and it is not thrown away for being too much.
    void oneFolderTwoNames()
    {
#ifndef Q_OS_WIN
        QSKIP("names differ in case there");
#endif
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("Clips"));
        ClipBin bin(dir.filePath("list.txt"), nullptr);
        QSignalSpy deleted(&bin, &ClipBin::deleted);
        make(dir.filePath("Clips/one.mp4"), 600);
        make(dir.filePath("Clips/two.mp4"), 600);
        bin.put(dir.filePath("Clips/one.mp4"));
        bin.put(dir.filePath("clips/two.mp4"));
        QCOMPARE(bin.count(), 2);
        QCOMPARE(bin.bytes(), 1200.0);
        bin.tidy(0, 700);
        QCOMPARE(bin.count(), 1);
        bin.tidy(0, 100);
        QCOMPARE(bin.count(), 1);
        bin.restore(deleted[1][1].toString()); // Undo, by the name it was deleted with
        QVERIFY(QFileInfo::exists(dir.filePath("Clips/two.mp4")));
    }

    // Many at once, one held open by another program (Windows does not let it go), one read-only: nothing is lost.
    void manyAndHeld()
    {
        QTemporaryDir dir;
        ClipBin bin(dir.filePath("list.txt"), nullptr);
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        const auto name = [&](int i) { return dir.filePath(QString("c%1.mp4").arg(i)); };
        for (int i = 0; i < 20; ++i) make(name(i), 1000 + i);
        QFile::setPermissions(name(3), QFile::ReadOwner | QFile::ReadUser);
        QFile held(name(5));
        QVERIFY(held.open(QIODevice::ReadOnly));
        for (int i = 0; i < 20; ++i) bin.put(name(i));
        held.close();
        QCOMPARE(deleted.size() + failed.size(), 20);
        int here = 0;
        for (int i = 0; i < 20; ++i) here += QFileInfo::exists(name(i));
        QCOMPARE(here, int(failed.size()));
        QCOMPARE(bin.count(), int(deleted.size()));
        const qsizetype gone = deleted.size();
        for (qsizetype i = 0; i < gone; ++i) bin.restoreLast();
        QCOMPARE(restored.size(), gone);
        for (int i = 0; i < 20; ++i) QCOMPARE(QFileInfo(name(i)).size(), 1000 + i);
        QFile::setPermissions(name(3), QFile::ReadOwner | QFile::ReadUser | QFile::WriteOwner | QFile::WriteUser);
    }
};

QTEST_GUILESS_MAIN(TestClipBin)
#include "tst_clipbin.moc"

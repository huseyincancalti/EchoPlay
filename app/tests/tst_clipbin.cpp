#include <QtTest>
#include "ClipBin.h"

class TestClipBin : public QObject
{
    Q_OBJECT

    const QString Name = QString::fromUtf8("Silinen klipler ığ");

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
        const QString clip = dir.filePath(QString::fromUtf8("klip ığ 1.mp4")), list = dir.filePath("list.json"), bin1 = dir.filePath(Name);
        make(clip);
        ClipBin bin(list, nullptr);
        QCOMPARE(bin.count(), 0);
        QCOMPARE(bin.folder(), QString());
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        bin.put(clip, Name);
        QCOMPARE(deleted.size(), 1); // at once: nothing is copied
        QVERIFY(!QFileInfo::exists(clip));
        QCOMPARE(deleted[0][1].toString(), bin1 + QString::fromUtf8("/klip ığ 1.mp4")); // under its own name
        QVERIFY(QFileInfo::exists(deleted[0][1].toString()));
        QCOMPARE(bin.count(), 1);
        QCOMPARE(bin.bytes(), 1000.0);
        QCOMPARE(bin.folder(), bin1);
        make(clip, 5); // another one took its name: never written over, neither here nor there
        bin.put(clip, Name);
        QCOMPARE(QFileInfo(bin1 + QString::fromUtf8("/klip ığ 1 (2).mp4")).size(), 5);
        make(clip, 7);
        ClipBin later(list, nullptr); // EchoPlay started again
        QCOMPARE(later.count(), 2);
        bin.restore(deleted[0][1].toString());
        QCOMPARE(restored.size(), 1);
        QCOMPARE(restored[0][0].toString(), dir.filePath(QString::fromUtf8("klip ığ 1 (2).mp4")));
        QCOMPARE(QFileInfo(restored[0][0].toString()).size(), 1000);
        QCOMPARE(QFileInfo(clip).size(), 7);
        bin.restoreLast();
        QCOMPARE(bin.count(), 0);
        QVERIFY(!QFileInfo::exists(bin1)); // the empty folder goes
        bin.put(dir.filePath("not there.mp4"), Name);
        bin.restore(clip); // not one of the deleted
        QCOMPARE(failed.size(), 2);
        QVERIFY(QFileInfo::exists(clip) && !QFileInfo::exists(bin1));
        bin.restoreLast(); // none: nothing happens
        QCOMPARE(failed.size(), 2);
        ClipBin blocked(dir.filePath("no such folder/list.json"), nullptr); // the list cannot be written: then nothing moves
        QSignalSpy no(&blocked, &ClipBin::failed);
        blocked.put(clip, Name);
        QCOMPARE(no.size(), 1);
        QVERIFY(QFileInfo::exists(clip));
    }

    // Only when asked for: too old or too many go, the oldest first; the last one stays whatever its size, but not for ever.
    void limits()
    {
        QTemporaryDir dir;
        const auto entry = [&](const char *name, const QDateTime &since, int size) {
            const QString file = dir.filePath(QString(name));
            if (!QString(name).startsWith("Q")) {
                QDir().mkpath(QFileInfo(file).absolutePath());
                make(file, size);
            }
            return QJsonObject{{"file", QString(name).startsWith("Q") ? QString(name) : file}, {"since", since.toString(Qt::ISODate)}, {"size", size}};
        };
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QFile list(dir.filePath("list.json"));
        QVERIFY(list.open(QIODevice::WriteOnly));
        list.write(QJsonDocument(QJsonArray{entry("a/del/old.mp4", now.addDays(-40), 100), entry("Q:/unplugged/del/x.mp4", now.addDays(-2), 1), entry("a/del/taken.mp4", now.addDays(-1), 50),
                                            entry("b/del/one.mp4", now.addSecs(-50), 600), entry("a/del/two.mp4", now, 600)}).toJson());
        list.close();
        make(dir.filePath("a/del/mine.mp4"), 9000); // put there by the user: never touched, never counted
        ClipBin bin(list.fileName(), nullptr);
        bin.tidy(0, 0);
        QCOMPARE(bin.count(), 5); // no limit: nothing goes
        QVERIFY(QFile::remove(dir.filePath("a/del/taken.mp4"))); // by hand
        bin.tidy(30, 0);
        QCOMPARE(bin.count(), 3);
        QVERIFY(!QFileInfo::exists(dir.filePath("a/del/old.mp4")));
        bin.tidy(30, 1000);
        QCOMPARE(bin.count(), 2);
        QVERIFY(!QFileInfo::exists(dir.filePath("b/del")));
        bin.tidy(30, 10);
        QVERIFY(QFileInfo::exists(dir.filePath("a/del/two.mp4")));
        bin.restoreLast();
        QCOMPARE(QFileInfo(dir.filePath("a/two.mp4")).size(), 600);
        QCOMPARE(QFileInfo(dir.filePath("a/del/mine.mp4")).size(), 9000);
        QCOMPARE(bin.count(), 1); // the unplugged disk's
    }

    // What a limit would erase is said first, and asking erases nothing.
    void saysWhatALimitErases()
    {
        QTemporaryDir dir;
        ClipBin bin(dir.filePath("list.json"), nullptr);
        for (int i = 0; i < 3; ++i) {
            make(dir.filePath(QString("c%1.mp4").arg(i)), 1000);
            bin.put(dir.filePath(QString("c%1.mp4").arg(i)), Name);
        }
        const QVariantMap would = bin.wouldErase(0, 1500);
        QCOMPARE(would.value("count").toInt(), 2);
        QCOMPARE(would.value("bytes").toDouble(), 2000.0);
        QCOMPARE(bin.wouldErase(0, 0).value("count").toInt(), 0);
        QCOMPARE(bin.wouldErase(1, 0).value("count").toInt(), 0);
        QCOMPARE(bin.count(), 3);
        bin.tidy(0, 1500);
        QCOMPARE(bin.count(), 1);
    }

    // A list nobody can read is kept, not written over: it is the only word on where those clips are.
    void damagedListIsKept()
    {
        QTemporaryDir dir;
        const QString list = dir.filePath("list.json"), clip = dir.filePath("x.mp4");
        QFile file(list);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[{\"file\": \"C:/a/dele");
        file.close();
        ClipBin bin(list, nullptr);
        make(clip);
        bin.put(clip, Name);
        QCOMPARE(bin.count(), 1);
        QFile bad(list + ".bad");
        QVERIFY(bad.open(QIODevice::ReadOnly));
        QVERIFY(bad.readAll().contains("C:/a/dele"));
    }

    // Taken out of the folder by hand, and another clip of that name deleted later: the old date is not the new one's.
    void sameNameAgain()
    {
        QTemporaryDir dir;
        const QString clip = dir.filePath("x.mp4"), there = dir.filePath(Name + "/x.mp4");
        QFile list(dir.filePath("list.json"));
        QVERIFY(list.open(QIODevice::WriteOnly));
        list.write(QJsonDocument(QJsonArray{QJsonObject{{"file", there}, {"since", "2020-01-01T00:00:00Z"}, {"size", 1000}},
                                            QJsonObject{{"file", "Q:/unplugged/del/big.mp4"}, {"since", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"size", 9e9}}}).toJson());
        list.close();
        ClipBin bin(list.fileName(), nullptr);
        make(clip);
        bin.put(clip, Name);
        QCOMPARE(bin.count(), 2);
        bin.tidy(30, 0);
        QVERIFY(QFileInfo::exists(there));
        make(clip, 900);
        bin.put(clip, Name);
        bin.tidy(0, 5000); // the unplugged disk's 9 GB are not in the way
        QCOMPARE(bin.count(), 3);
        QVERIFY(QFile::remove(there));
        bin.tidy(0, 0); // forgotten without any limit, too
        QCOMPARE(bin.count(), 2);
    }

    // Many at once, one held open by another program (Windows does not let it go), one read-only: nothing is lost.
    void manyAndHeld()
    {
        QTemporaryDir dir;
        ClipBin bin(dir.filePath("list.json"), nullptr);
        QSignalSpy deleted(&bin, &ClipBin::deleted), restored(&bin, &ClipBin::restored), failed(&bin, &ClipBin::failed);
        const auto name = [&](int i) { return dir.filePath(QString("c%1.mp4").arg(i)); };
        for (int i = 0; i < 20; ++i) make(name(i), 1000 + i);
        QFile::setPermissions(name(3), QFile::ReadOwner | QFile::ReadUser);
        QFile held(name(5));
        QVERIFY(held.open(QIODevice::ReadOnly));
        for (int i = 0; i < 20; ++i) bin.put(name(i), Name);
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

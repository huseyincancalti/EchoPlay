#include <QtTest>
#include <QTemporaryDir>
#include "MediaFiles.h"

class TestMediaFiles : public QObject
{
    Q_OBJECT

    static void touch(const QString &path)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
    }

private slots:
    // The installer registers the same types EchoPlay opens: "Open with" and Windows' Default apps page.
    void theInstallerKnowsTheSameTypes()
    {
        QFile iss(ECHOPLAY_INSTALLER_ISS);
        QVERIFY(iss.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString text = QString::fromUtf8(iss.readAll());
        QSet<QString> expected;
        for (const QString &list : {MediaFiles::videoExtensions(), MediaFiles::audioExtensions()})
            for (const QString &extension : list.split(','))
                expected.insert(extension);
        QCOMPARE(expected.size(), 53);
        for (const char *block : {"SupportedTypes", "Capabilities\\\\FileAssociations"}) {
            QSet<QString> found;
            const QRegularExpression line(QString("%1\"; ValueType: string; ValueName: \"\\.(\\w+)\"").arg(block));
            for (auto it = line.globalMatch(text); it.hasNext();) found.insert(it.next().captured(1));
            QCOMPARE(found, expected);
        }
    }

    void aFileIsItself()
    {
        QTemporaryDir dir;
        const QString clip = dir.filePath("clip.mp4");
        touch(clip);
        QCOMPARE(MediaFiles::pathToOpen(QUrl::fromLocalFile(clip)), clip);
    }

    void aFolderOpensItsFirstVideoByNaturalSort()
    {
        QTemporaryDir dir;
        touch(dir.filePath("clip10.mp4"));
        touch(dir.filePath("clip2.MKV")); // extensions in any case
        touch(dir.filePath("a-notes.txt"));
        touch(dir.filePath("a-cover.jpg"));
        QVERIFY(QDir(dir.path()).mkdir("a-subfolder.mp4")); // a subfolder never counts, whatever its name
        QCOMPARE(MediaFiles::pathToOpen(QUrl::fromLocalFile(dir.path())), dir.filePath("clip2.MKV"));
    }

    void aFolderWithoutVideosOpensNothing()
    {
        QTemporaryDir dir;
        touch(dir.filePath("notes.txt"));
        QCOMPARE(MediaFiles::pathToOpen(QUrl::fromLocalFile(dir.path())), QString());
    }

    void aLinkStaysALink()
    {
        const QUrl link("https://example.com/clip.mp4");
        QCOMPARE(MediaFiles::pathToOpen(link), link.toString());
    }

    void subtitleFilesByExtension()
    {
        QTemporaryDir dir;
        touch(dir.filePath("a.SRT")); // any case
        touch(dir.filePath("b.ass"));
        touch(dir.filePath("c.mp4"));
        QVERIFY(QDir(dir.path()).mkdir("d.srt")); // a folder never counts, whatever its name
        QVERIFY(MediaFiles::isSubtitle(QUrl::fromLocalFile(dir.filePath("a.SRT"))));
        QVERIFY(MediaFiles::isSubtitle(QUrl::fromLocalFile(dir.filePath("b.ass"))));
        QVERIFY(!MediaFiles::isSubtitle(QUrl::fromLocalFile(dir.filePath("c.mp4"))));
        QVERIFY(!MediaFiles::isSubtitle(QUrl::fromLocalFile(dir.filePath("d.srt"))));
        QVERIFY(!MediaFiles::isSubtitle(QUrl::fromLocalFile(dir.path())));
        QVERIFY(!MediaFiles::isSubtitle(QUrl::fromLocalFile(dir.filePath("missing.srt"))));
        QVERIFY(!MediaFiles::isSubtitle(QUrl("https://example.com/a.srt")));
        QCOMPARE(MediaFiles::subtitleGlobs(), QString("*.ass *.srt *.ssa *.sub *.sup *.vtt"));
    }

    void onlyVideos()
    {
        for (const char *no : {"C:/a/Photo.PNG", "b.jpg", "notes.txt", "a.pdf", "setup.exe", "a.zip"}) QVERIFY2(!MediaFiles::opens(no), no);
        for (const char *yes : {"b.mp4", "b.MKV", "song.mp3", "list.m3u8", "", "noname", "https://example.com/a.php"}) QVERIFY2(MediaFiles::opens(yes), yes);
        for (const QString &video : MediaFiles::videoExtensions().split(',')) QVERIFY2(MediaFiles::opens("a." + video), qPrintable(video));
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("My.Clips") && MediaFiles::opens(dir.filePath("My.Clips")));
        const auto make = [&](const char *name, const QByteArray &begin) {
            QFile file(dir.filePath(name));
            if (file.open(QIODevice::WriteOnly)) file.write(begin + QByteArray(2000, '\0'));
            return file.fileName();
        };
        const QByteArray mp4("\0\0\0\x20" "ftypisom\0\0\2\0isomiso2avc1mp41", 32);
        QVERIFY(MediaFiles::opens(make("Match 2026.10.05", mp4))); // a dot in the name is not a type
        QVERIFY(MediaFiles::opens(make("clip.mp4.bak", mp4)));
        QVERIFY(!MediaFiles::opens(make("photo.2026", QByteArray("\x89PNG\r\n\x1a\n", 8))));
        QVERIFY(!MediaFiles::opens(make("notes.2026", "some words")));
    }

    void displayNames()
    {
        QTemporaryDir dir;
        QCOMPARE(MediaFiles::displayName(QUrl::fromLocalFile(dir.filePath("My clip.mp4"))), QString("My clip.mp4"));
    }
};

QTEST_GUILESS_MAIN(TestMediaFiles)
#include "tst_mediafiles.moc"

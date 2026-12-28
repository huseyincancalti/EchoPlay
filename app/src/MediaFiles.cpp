#include "MediaFiles.h"

#include <QClipboard>
#include <QCollator>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <algorithm>
#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#endif

namespace {

// mpv's own video-exts and audio-exts (mpv --list-options), and video types other players open too: camcorder .mts and
// .m2t, DVD .vob, .f4v, .divx, .asf, .rm. Main.qml gives both lists to mpv, so the folder playlist, the open dialog and
// the installer's file types (installer/windows/v2/EchoPlay.iss, checked by tst_mediafiles) all take the same files.
const QStringList VideoExtensions = {"3g2", "3gp", "asf", "avi", "divx", "f4v", "flv", "ivf", "m2t", "m2ts", "m4v",
                                     "mj2", "mkv", "mov", "mp4", "mpeg", "mpg", "mts", "mxf", "ogv", "rm", "rmvb",
                                     "ts", "vob", "webm", "wmv", "y4m"};
const QStringList AudioExtensions = {"aac", "ac3", "aiff", "ape", "au", "dff", "dsf", "dts", "eac3", "flac", "m4a",
                                     "mka", "mp1", "mp2", "mp3", "mpc", "oga", "ogg", "ogm", "opus", "tak", "thd",
                                     "tta", "wav", "wma", "wv"};

const QStringList PlaylistExtensions = {"m3u", "m3u8", "pls"};
const QStringList SubtitleExtensions = {"ass", "srt", "ssa", "sub", "sup", "vtt"};

QStringList globs(const QStringList &extensions)
{
    QStringList result;
    for (const QString &extension : extensions) result << "*." + extension;
    return result;
}

} // namespace

QString MediaFiles::mediaGlobs()
{
    return globs(VideoExtensions + AudioExtensions).join(' ');
}

QString MediaFiles::videoExtensions()
{
    return VideoExtensions.join(',');
}

QString MediaFiles::audioExtensions()
{
    return AudioExtensions.join(',');
}

QString MediaFiles::subtitleGlobs()
{
    return globs(SubtitleExtensions).join(' ');
}

bool MediaFiles::isSubtitle(const QUrl &url)
{
    if (!url.isLocalFile()) return false;
    const QFileInfo file(url.toLocalFile());
    return file.isFile() && SubtitleExtensions.contains(file.suffix(), Qt::CaseInsensitive);
}

bool MediaFiles::opens(const QString &path)
{
    static const QRegularExpression link("^[a-z][a-z0-9+.-]+://", QRegularExpression::CaseInsensitiveOption);
    const QString type = QFileInfo(path).suffix();
    if (type.isEmpty() || link.match(path).hasMatch() || QFileInfo(path).isDir()) return true;
    if ((VideoExtensions + AudioExtensions + PlaylistExtensions).contains(type, Qt::CaseInsensitive)) return true;
    // "Match 2026.10.05" or "clip.mp4.bak": the name says nothing, the file itself may.
    const QString kind = QFileInfo(path).isFile() ? QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchContent).name() : QString();
    return kind.startsWith("video/") || kind.startsWith("audio/");
}

QString MediaFiles::pathToOpen(const QUrl &url)
{
    if (!url.isLocalFile()) return url.toString();
    const QString path = url.toLocalFile();
    if (!QFileInfo(path).isDir()) return path;

    QDir folder(path);
    // By suffix in any case: Linux and macOS name filters are case-sensitive, and cameras write .MP4.
    QStringList videos;
    for (const QString &name : folder.entryList(QDir::Files | QDir::Readable))
        if (VideoExtensions.contains(QFileInfo(name).suffix(), Qt::CaseInsensitive)) videos << name;
    if (videos.isEmpty()) return {};
    // The C locale (LANG=C.UTF-8 on a bare Linux) has no numeric collation: clip10 came before clip2 there.
    QCollator natural(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
    natural.setNumericMode(true);
    natural.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(videos.begin(), videos.end(), natural);
    return folder.filePath(videos.first());
}

QString MediaFiles::displayName(const QUrl &url)
{
    return url.isLocalFile() ? QFileInfo(url.toLocalFile()).fileName() : url.toString();
}

void MediaFiles::showInFolder(const QString &path)
{
#ifdef Q_OS_WIN
    // The shell's own call, not "explorer /select,": a comma in the path breaks that one. COM is up: Qt's GUI thread
    // starts OLE.
    if (PIDLIST_ABSOLUTE item = ILCreateFromPathW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(path).utf16()))) {
        const HRESULT shown = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        ILFree(item);
        if (SUCCEEDED(shown)) return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

bool MediaFiles::copyFiles(const QStringList &paths)
{
    QList<QUrl> urls;
    for (const QString &path : paths) {
        if (!QFileInfo(path).isFile()) return false;
        urls << QUrl::fromLocalFile(path);
    }
    if (urls.isEmpty()) return false;
    auto *files = new QMimeData;
    files->setUrls(urls);
    QGuiApplication::clipboard()->setMimeData(files);
    return true;
}

bool MediaFiles::moveToTrash(const QString &path)
{
    return QFile::moveToTrash(path);
}

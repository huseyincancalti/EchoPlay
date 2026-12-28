#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

// What opening a file or a folder means, and what the right-click menu does with a clip. A folder plays its first
// video; mpv's autocreate-playlist builds the rest.
class MediaFiles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString mediaGlobs READ mediaGlobs CONSTANT) // for the open dialog's filter: video and audio
    Q_PROPERTY(QString videoExtensions READ videoExtensions CONSTANT) // mpv's video-exts and audio-exts, comma-separated
    Q_PROPERTY(QString audioExtensions READ audioExtensions CONSTANT)
    Q_PROPERTY(QString subtitleGlobs READ subtitleGlobs CONSTANT)

public:
    explicit MediaFiles(QObject *parent = nullptr) : QObject(parent) {}

    static QString mediaGlobs();
    static QString videoExtensions();
    static QString audioExtensions();
    static QString subtitleGlobs();
    // An existing local file with a subtitle extension (any case); a folder, a missing file or a link is not.
    Q_INVOKABLE static bool isSubtitle(const QUrl &url);
    // False for a file whose name says it is something else (a photo, a text): mpv would show some of them as a still. Videos,
    // sounds, playlists, links and folders open, and so does a name without a type: mpv finds out.
    Q_INVOKABLE static bool opens(const QString &path);
    // A file: its path. A folder: its first video by natural sort (clip2 before clip10), "" when it has none. Not
    // a local file (a link): the URL as it is, mpv opens those too.
    Q_INVOKABLE static QString pathToOpen(const QUrl &url);
    Q_INVOKABLE static QString localPath(const QUrl &url) { return url.toLocalFile(); }
    // File or folder name, for the drop overlay.
    Q_INVOKABLE static QString displayName(const QUrl &url);
    // Explorer on the clip's folder with the clip selected.
    Q_INVOKABLE static void showInFolder(const QString &path);
    // The files themselves onto the clipboard, as Explorer's Copy does: Ctrl+V in a chat or a folder. False: one is gone.
    Q_INVOKABLE static bool copyFiles(const QStringList &paths);
    // For dragging a file out of the window: "text/uri-list".
    Q_INVOKABLE static QString uriList(const QString &path) { return QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded()); }
    // To the Recycle Bin, never deleted for good. False: it is still there (no rights, another program locks it).
    Q_INVOKABLE static bool moveToTrash(const QString &path);
};

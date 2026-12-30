#include "ClipBin.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <filesystem>

namespace {

// A new name on the same disk: at once whatever the size, all or nothing. Not QFile::rename: that copies when Windows refuses.
bool rename(const QString &from, const QString &to)
{
    if (QFileInfo::exists(to)) return false;
    std::error_code error;
    std::filesystem::rename(QFileInfo(from).filesystemFilePath(), QFileInfo(to).filesystemFilePath(), error);
    return !error;
}

QString freeName(const QString &folder, const QFileInfo &clip)
{
    QString to = folder + '/' + clip.fileName();
    for (int n = 2; QFileInfo::exists(to); ++n) to = folder + '/' + clip.completeBaseName() + QString(" (%1).").arg(n) + clip.suffix();
    return to;
}

} // namespace

ClipBin::ClipBin(const QString &list, QObject *parent) : QObject(parent), m_list(list), m_loaded(load()) {}

// A damaged list is put aside, not written over: it says where deleted clips are.
bool ClipBin::load()
{
    QFile file(m_list);
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!document.isArray()) {
        QFile::remove(m_list + ".bad");
        QFile::rename(m_list, m_list + ".bad");
    }
    QList<Clip> clips;
    for (const QJsonValue &value : document.array()) {
        const Clip clip{value["file"].toString(), QDateTime::fromString(value["since"].toString(), Qt::ISODate), value["size"].toDouble()};
        if (!clip.file.isEmpty() && clip.since.isValid()) clips.append(clip);
    }
    m_clips = clips + m_clips;
    return true;
}

double ClipBin::bytes() const
{
    double all = 0;
    for (const Clip &clip : m_clips) all += clip.size;
    return all;
}

QString ClipBin::folder() const { return m_clips.isEmpty() ? QString() : QFileInfo(m_clips.last().file).absolutePath(); }

void ClipBin::put(const QString &path, const QString &folderName)
{
    if (!m_loaded) m_loaded = load();
    const QFileInfo clip(path);
    const QString folder = clip.absolutePath() + '/' + folderName, to = freeName(folder, clip);
    // Written before it moves: a deleted clip is never forgotten.
    const QList<Clip> before = m_clips;
    QList<Clip> others = before; // a free name that is on the list: that clip was taken out by hand
    others.removeIf([&to](const Clip &other) { return other.file == to; });
    if (!clip.isFile() || folderName.isEmpty() || !write(others + QList<Clip>{{to, QDateTime::currentDateTimeUtc(), double(clip.size())}})) {
        emit failed(path);
        return;
    }
    if (!QDir().mkpath(folder) || !rename(path, to)) {
        QDir().rmdir(folder); // only an empty one goes
        write(before);
        emit failed(path);
        return;
    }
    emit changed();
    emit deleted(path, to);
}

void ClipBin::restore(const QString &id)
{
    const auto at = std::find_if(m_clips.cbegin(), m_clips.cend(), [&id](const Clip &clip) { return clip.file == id; });
    const QFileInfo clip(id);
    const QString to = freeName(QFileInfo(clip.absolutePath()).absolutePath(), clip);
    if (at == m_clips.cend() || !rename(id, to)) {
        emit failed(id);
        return;
    }
    QList<Clip> rest = m_clips;
    rest.removeAt(at - m_clips.cbegin());
    write(rest);
    QDir().rmdir(clip.absolutePath());
    emit changed();
    emit restored(to);
}

void ClipBin::restoreLast()
{
    forgetTaken();
    if (!m_clips.isEmpty()) restore(m_clips.last().file);
}

QList<ClipBin::Clip> ClipBin::leaving(int days, double bytes) const
{
    QList<Clip> out;
    if (days <= 0 && bytes <= 0) return out;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    double held = 0; // what is there: an unplugged disk's clips take no room
    for (const Clip &clip : m_clips) held += QFileInfo::exists(clip.file) ? clip.size : 0;
    for (qsizetype i = 0; i < m_clips.size(); ++i) {
        const Clip &clip = m_clips[i];
        const bool old = days > 0 && clip.since.secsTo(now) >= days * 86400LL;
        const bool many = bytes > 0 && held > bytes && i + 1 < m_clips.size();
        if ((!old && !many) || !QFileInfo::exists(clip.file)) continue;
        held -= clip.size;
        out.append(clip);
    }
    return out;
}

QVariantMap ClipBin::wouldErase(int days, double bytes) const
{
    double size = 0;
    const QList<Clip> clips = leaving(days, bytes);
    for (const Clip &clip : clips) size += clip.size;
    return {{"count", int(clips.size())}, {"bytes", size}};
}

void ClipBin::tidy(int days, double bytes)
{
    forgetTaken();
    QList<Clip> rest = m_clips;
    for (const Clip &clip : leaving(days, bytes)) {
        if (!QFile::remove(clip.file)) continue; // open somewhere: the next time
        QDir().rmdir(QFileInfo(clip.file).absolutePath());
        rest.removeIf([&clip](const Clip &other) { return other.file == clip.file; });
    }
    if (rest.size() == m_clips.size()) return;
    write(rest);
    emit changed();
}

// Someone took them out of the folder by hand. Not those whose folder is not there: an unplugged disk comes back.
void ClipBin::forgetTaken()
{
    QList<Clip> rest;
    for (const Clip &clip : std::as_const(m_clips))
        if (QFileInfo::exists(clip.file) || !QFileInfo::exists(QFileInfo(QFileInfo(clip.file).absolutePath()).absolutePath())) rest.append(clip);
    if (rest.size() == m_clips.size()) return;
    write(rest);
    emit changed();
}

bool ClipBin::write(const QList<Clip> &clips)
{
    if (!m_loaded) return false; // nothing is written over a list that could not be read: put() reads it again
    QJsonArray list;
    for (const Clip &clip : clips) list.append(QJsonObject{{"file", clip.file}, {"since", clip.since.toString(Qt::ISODate)}, {"size", clip.size}});
    QSaveFile file(m_list);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(list).toJson()) <= 0 || !file.commit()) return false;
    m_clips = clips;
    return true;
}

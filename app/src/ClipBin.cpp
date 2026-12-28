#include "ClipBin.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>

namespace {
const QString From = QStringLiteral("from");

// The clip in one of the bin's folders; empty while it is still on its way.
QFileInfo clipIn(const QString &folder)
{
    for (const QFileInfo &file : QDir(folder).entryInfoList(QDir::Files | QDir::Hidden))
        if (file.fileName() != From && !file.fileName().endsWith(".part")) return file;
    return {};
}
} // namespace

ClipBin::ClipBin(const QString &folder, QObject *parent) : QObject(parent), m_folder(folder) {}

ClipBin::~ClipBin()
{
    for (QThread *thread : std::as_const(m_moving)) {
        thread->wait();
        delete thread;
    }
}

QStringList ClipBin::ids() const { return QDir(m_folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name); }

int ClipBin::count() const
{
    int all = 0;
    for (const QString &id : ids()) all += clipIn(m_folder + '/' + id).exists();
    return all;
}

double ClipBin::bytes() const
{
    double all = 0;
    for (const QString &id : ids()) all += double(clipIn(m_folder + '/' + id).size());
    return all;
}

// Copied under another name first: half a file never passes for the clip, and the clip goes only when the copy is whole.
bool ClipBin::move(const QString &from, const QString &to)
{
    const QString half = to + ".part";
    if (QFileInfo::exists(to)) return false;
    if (QDir(QFileInfo(from).absolutePath()).rootPath() == QDir(QFileInfo(to).absolutePath()).rootPath()
        && QFileInfo(from).absoluteFilePath().left(3).compare(QFileInfo(to).absoluteFilePath().left(3), Qt::CaseInsensitive) == 0
        && QFile::rename(from, to))
        return true;
    if (!QFile::copy(from, half) || QFileInfo(half).size() != QFileInfo(from).size() || !QFile::rename(half, to)) {
        QFile::remove(half);
        return false;
    }
    if (QFile::remove(from)) return true;
    QFile::remove(to); // another program holds it: then it stays, and only there
    return false;
}

void ClipBin::put(const QString &path)
{
    const QFileInfo clip(path);
    // By time, so the names sort by age; a number for two in one moment.
    const QString stamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmsszzz");
    QString id = stamp;
    for (int n = 2; QFileInfo::exists(m_folder + '/' + id); ++n) id = stamp + '-' + QString::number(n);
    const QString home = m_folder + '/' + id;
    QFile from(home + '/' + From);
    if (!clip.isFile() || !QDir().mkpath(home) || !from.open(QIODevice::WriteOnly) || from.write(clip.absoluteFilePath().toUtf8()) <= 0) {
        QDir(home).removeRecursively();
        emit failed(path);
        return;
    }
    from.close();
    QThread *thread = QThread::create([this, path, home, id, name = clip.fileName()] {
        const bool there = move(path, home + '/' + name);
        QMetaObject::invokeMethod(this, [this, there, path, home, id] {
            if (!there) QDir(home).removeRecursively();
            emit changed();
            if (there) emit deleted(path, id);
            else emit failed(path);
        }, Qt::QueuedConnection);
    });
    m_moving.append(thread);
    thread->start();
}

void ClipBin::restore(const QString &id)
{
    const QString home = m_folder + '/' + id;
    QFile from(home + '/' + From);
    const QFileInfo clip = clipIn(home);
    if (id.isEmpty() || id.contains('/') || id.contains('\\') || !clip.exists() || !from.open(QIODevice::ReadOnly)) {
        emit failed(QString());
        return;
    }
    const QFileInfo was(QString::fromUtf8(from.readAll()));
    from.close();
    QString to = was.absoluteFilePath();
    for (int n = 2; QFileInfo::exists(to); ++n) to = was.absolutePath() + '/' + was.completeBaseName() + QString(" (%1).").arg(n) + was.suffix();
    QThread *thread = QThread::create([this, home, to, path = clip.absoluteFilePath()] {
        const bool there = QDir().mkpath(QFileInfo(to).absolutePath()) && move(path, to);
        QMetaObject::invokeMethod(this, [this, there, to, home] {
            if (there) QDir(home).removeRecursively();
            emit changed();
            if (there) emit restored(to);
            else emit failed(to);
        }, Qt::QueuedConnection);
    });
    m_moving.append(thread);
    thread->start();
}

void ClipBin::empty()
{
    for (const QString &id : ids())
        if (clipIn(m_folder + '/' + id).exists()) QDir(m_folder + '/' + id).removeRecursively();
    emit changed();
}

void ClipBin::tidy(int days, double bytes)
{
    QStringList all;
    for (const QString &id : ids())
        if (clipIn(m_folder + '/' + id).exists()) all.append(id);
    double held = this->bytes();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    bool gone = false;
    for (qsizetype i = 0; i + 1 < all.size(); ++i) {
        const QString home = m_folder + '/' + all[i];
        QDateTime since = QDateTime::fromString(all[i].left(18), "yyyyMMdd-HHmmsszzz");
        since.setTimeZone(QTimeZone::UTC);
        const bool old = days > 0 && since.isValid() && since.daysTo(now) >= days;
        if (!old && (bytes <= 0 || held <= bytes)) continue;
        held -= double(clipIn(home).size());
        gone = QDir(home).removeRecursively() || gone;
    }
    if (gone) emit changed();
}

#include "ClipBin.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTimeZone>
#include <algorithm>
#include <filesystem>
#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {
const QString Place = QStringLiteral(".echoplay-deleted");

// When it was deleted, by its folder's name; not valid for a folder that is not ours.
QDateTime since(const QFileInfo &home)
{
    QDateTime time = QDateTime::fromString(home.fileName().left(18), "yyyyMMdd-HHmmsszzz");
    time.setTimeZone(QTimeZone::UTC);
    return time;
}

QFileInfo clipIn(const QString &home) { return QDir(home).entryInfoList(QDir::Files | QDir::Hidden).value(0); }

// A folder on another computer: when that is off, only looking takes many seconds.
bool isFar(const QString &folder)
{
#ifdef Q_OS_WIN
    const QString root = QDir::toNativeSeparators(folder.left(3));
    return folder.startsWith("//") || GetDriveTypeW(LPCWSTR(root.utf16())) == DRIVE_REMOTE;
#else
    Q_UNUSED(folder)
    return false;
#endif
}

// A new name on the same disk: at once whatever the size, all or nothing. Not QFile::rename: that copies when Windows refuses.
bool rename(const QString &from, const QString &to)
{
    if (QFileInfo::exists(to)) return false;
    std::error_code error;
    std::filesystem::rename(QFileInfo(from).filesystemFilePath(), QFileInfo(to).filesystemFilePath(), error);
    return !error;
}
} // namespace

ClipBin::ClipBin(const QString &list, QObject *parent) : QObject(parent), m_list(list)
{
    QFile file(m_list);
    if (file.open(QIODevice::ReadOnly)) m_folders = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
}

QStringList ClipBin::homes() const
{
    QFileInfoList all;
    for (const QString &folder : m_folders)
        if (!isFar(folder) || m_near.contains(folder)) all += QDir(folder + '/' + Place).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
    std::sort(all.begin(), all.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.fileName() < b.fileName(); });
    QStringList homes;
    // One folder can be on the list by two names: another case, a mapped drive, a junction.
    const auto known = [&homes](const QFileInfo &home) {
        return std::any_of(homes.cbegin(), homes.cend(), [&home](const QString &other) {
            std::error_code error;
            return QFileInfo(other).fileName() == home.fileName()
                   && std::filesystem::equivalent(QFileInfo(other).filesystemFilePath(), home.filesystemFilePath(), error);
        });
    };
    for (const QFileInfo &home : std::as_const(all))
        if (since(home).isValid() && clipIn(home.absoluteFilePath()).exists() && !known(home)) homes.append(home.absoluteFilePath());
    return homes;
}

int ClipBin::count() const { return int(homes().size()); }

double ClipBin::bytes() const
{
    double all = 0;
    for (const QString &home : homes()) all += double(clipIn(home).size());
    return all;
}

QString ClipBin::folder() const
{
    const QStringList all = homes();
    return all.isEmpty() ? QString() : QFileInfo(all.last()).absolutePath();
}

void ClipBin::put(const QString &path)
{
    const QFileInfo clip(path);
    const QString folder = clip.absolutePath(), place = folder + '/' + Place;
    // By time, so the names sort by age; a number for two in one moment.
    const QString stamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmsszzz");
    QString home = place + '/' + stamp;
    for (int n = 2; QFileInfo::exists(home); ++n) home = place + '/' + stamp + '-' + QString::number(n);
    if (!clip.isFile() || !remember(folder) || !QDir().mkpath(home) || !rename(path, home + '/' + clip.fileName())) {
        leave(home);
        emit failed(path);
        return;
    }
#ifdef Q_OS_WIN
    SetFileAttributesW(LPCWSTR(QDir::toNativeSeparators(place).utf16()), FILE_ATTRIBUTE_HIDDEN);
#endif
    emit changed();
    emit deleted(path, home);
}

void ClipBin::restore(const QString &home)
{
    const QFileInfo clip = clipIn(home);
    if (!clip.exists() || !since(QFileInfo(home)).isValid() || QFileInfo(QFileInfo(home).absolutePath()).fileName() != Place) {
        emit failed(QString());
        return;
    }
    const QDir folder(QFileInfo(home).absolutePath() + "/..");
    QString to = QDir::cleanPath(folder.absoluteFilePath(clip.fileName()));
    for (int n = 2; QFileInfo::exists(to); ++n)
        to = QDir::cleanPath(folder.absoluteFilePath(clip.completeBaseName() + QString(" (%1).").arg(n) + clip.suffix()));
    if (!rename(clip.absoluteFilePath(), to)) {
        emit failed(to);
        return;
    }
    leave(home);
    emit changed();
    emit restored(to);
}

void ClipBin::restoreLast()
{
    const QStringList all = homes();
    if (!all.isEmpty()) restore(all.last());
}

void ClipBin::tidy(int days, double bytes)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QStringList all = homes();
    double held = this->bytes();
    bool gone = false;
    for (qsizetype i = 0; i < all.size(); ++i) {
        const bool old = days > 0 && since(QFileInfo(all[i])).secsTo(now) >= days * 86400LL;
        const bool many = bytes > 0 && held > bytes && i + 1 < all.size();
        if (!old && !many) continue;
        const QFileInfo clip = clipIn(all[i]);
        if (!QFile::remove(clip.absoluteFilePath())) continue;
        held -= double(clip.size());
        leave(all[i]);
        gone = true;
    }
    if (gone) emit changed();
}

// The empty folders of a clip that left. rmdir: with anything in them they stay.
void ClipBin::leave(const QString &home)
{
    QDir().rmdir(home);
    QDir().rmdir(QFileInfo(home).absolutePath());
}

// Written before anything moves, so no deleted clip is ever forgotten. A folder that is gone or unplugged stays on the list:
// its disk may come back.
bool ClipBin::remember(const QString &folder)
{
    if (!m_near.contains(folder)) m_near.append(folder);
    if (m_folders.contains(folder)) return true;
    QStringList all = m_folders;
    all.append(folder);
    QSaveFile file(m_list);
    if (!file.open(QIODevice::WriteOnly) || file.write(all.join('\n').toUtf8()) <= 0 || !file.commit()) return false;
    m_folders = all;
    return true;
}

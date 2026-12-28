#include "CutMarks.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include "ResumeStore.h"

namespace {
// When the file was made. It stays while a recording is still growing. 0: the disk does not say.
double madeAt(const QString &recording)
{
    const QDateTime made = QFileInfo(recording).birthTime();
    return made.isValid() ? double(made.toMSecsSinceEpoch()) : 0;
}
} // namespace

CutMarks::CutMarks(const QString &path, QObject *parent) : QObject(parent), m_path(path) { m_read = load(); }

bool CutMarks::load()
{
    QFile file(m_path);
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!document.isObject()) {
        QFile::remove(m_path + ".bad");
        QFile::rename(m_path, m_path + ".bad");
    }
    const QJsonObject entries = document.object().value("entries").toObject();
    for (auto it = entries.begin(); it != entries.end(); ++it)
        if (!m_entries.contains(it.key())) m_entries.insert(it.key(), it.value());
    return true;
}

QVariantMap CutMarks::marks(const QString &recording, double duration) const
{
    const QJsonObject entry = m_entries.value(ResumeStore::key(recording)).toObject();
    const double made = entry.value("made").toDouble(), now = madeAt(recording);
    if (made > 0 && now > 0 ? made != now : std::abs(entry.value("duration").toDouble(-10) - duration) > 1) return {};
    QVariantList parts;
    for (const QJsonValue &value : entry.value("parts").toArray()) {
        const QJsonObject part = value.toObject();
        const double start = part.value("start").toDouble(-1), end = part.value("end").toDouble(-1);
        if (start >= 0 && end > start && end <= duration + 1)
        {
            QVariantMap made{{"start", start}, {"end", end}, {"name", part.value("name").toString()}};
            if (part.value("saved").toBool() || entry.value("saved").toBool()) made.insert("saved", true);
            parts.append(made);
        }
    }
    if (parts.isEmpty()) return {};
    return {{"parts", parts}, {"saved", entry.value("saved").toBool()}};
}

QVariantMap CutMarks::mark(const QString &recording, double duration, double at, double before, double after)
{
    double start = std::max(0.0, at - before), end = std::min(duration, at + after);
    if (end - start < 0.2) return {};
    QVariantList parts;
    QString name, change = "new";
    for (const QVariant &value : marks(recording, duration).value("parts").toList()) {
        const QVariantMap part = value.toMap();
        const double from = part.value("start").toDouble(), to = part.value("end").toDouble();
        if (to < start || from > end) {
            parts.append(part);
            continue;
        }
        if (name.isEmpty()) name = part.value("name").toString();
        change = from <= start && to >= end ? "none" : "longer";
        start = std::min(start, from);
        end = std::max(end, to);
    }
    int place = 0;
    while (place < parts.size() && parts[place].toMap().value("start").toDouble() < start) ++place;
    if (change != "none") {
        parts.insert(place, QVariantMap{{"start", start}, {"end", end}, {"name", name}});
        keep(recording, duration, parts, false);
    }
    return {{"number", place + 1}, {"start", start}, {"end", end}, {"change", change}};
}

void CutMarks::keep(const QString &recording, double duration, const QVariantList &parts, bool saved)
{
    if (!m_read) m_read = load(); // the rest of it, before this is written
    const QString key = ResumeStore::key(recording);
    if (parts.isEmpty()) {
        if (!m_entries.contains(key)) return;
        m_entries.remove(key);
    } else {
        m_entries.insert(key, QJsonObject{{"parts", QJsonArray::fromVariantList(parts)}, {"saved", saved}, {"duration", duration}, {"made", madeAt(recording)},
                                          {"at", QDateTime::currentSecsSinceEpoch()}});
    }
    while (m_entries.size() > MaxEntries) { // the oldest goes
        QString oldest;
        double at = INFINITY;
        for (auto it = m_entries.constBegin(); it != m_entries.constEnd(); ++it) {
            const double age = it->toObject().value("at").toDouble();
            if (age < at) at = age, oldest = it.key();
        }
        m_entries.remove(oldest);
    }
    if (!m_read) return; // still locked: here in memory, written with the next change
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path); // a temporary file, then a rename: a power cut keeps the old one
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(QJsonObject{{"schema", 1}, {"entries", m_entries}}).toJson(QJsonDocument::Compact)) < 0
        || !file.commit())
        qWarning("CutMarks: could not save %s: %s", qPrintable(m_path), qPrintable(file.errorString()));
}

#include "CutMarks.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <cmath>
#include "ResumeStore.h"

CutMarks::CutMarks(const QString &path, QObject *parent) : QObject(parent), m_path(path)
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) m_entries = QJsonDocument::fromJson(file.readAll()).object().value("entries").toObject();
}

QVariantMap CutMarks::marks(const QString &recording, double duration) const
{
    const QJsonObject entry = m_entries.value(ResumeStore::key(recording)).toObject();
    if (std::abs(entry.value("duration").toDouble(-10) - duration) > 1) return {};
    QVariantList parts;
    for (const QJsonValue &value : entry.value("parts").toArray()) {
        const QJsonObject part = value.toObject();
        const double start = part.value("start").toDouble(-1), end = part.value("end").toDouble(-1);
        if (start >= 0 && end > start && end <= duration + 1)
            parts.append(QVariantMap{{"start", start}, {"end", end}, {"name", part.value("name").toString()}});
    }
    if (parts.isEmpty()) return {};
    return {{"parts", parts}, {"saved", entry.value("saved").toBool()}};
}

void CutMarks::keep(const QString &recording, double duration, const QVariantList &parts, bool saved)
{
    const QString key = ResumeStore::key(recording);
    if (parts.isEmpty()) {
        if (!m_entries.contains(key)) return;
        m_entries.remove(key);
    } else {
        m_entries.insert(key, QJsonObject{{"parts", QJsonArray::fromVariantList(parts)}, {"saved", saved}, {"duration", duration},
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
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path); // a temporary file, then a rename: a power cut keeps the old one
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(QJsonObject{{"schema", 1}, {"entries", m_entries}}).toJson(QJsonDocument::Compact)) < 0
        || !file.commit())
        qWarning("CutMarks: could not save %s: %s", qPrintable(m_path), qPrintable(file.errorString()));
}

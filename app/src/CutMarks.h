#pragma once

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// The clips marked in each recording, so leaving the cut screen, closing EchoPlay or a power cut loses none of them. In
// its own cuts.json, written on every change. A recording that was replaced by another one under its name (another length)
// has no marks. Loaded once in the constructor; a damaged file or entry is skipped.
class CutMarks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static constexpr int MaxEntries = 300;

    explicit CutMarks(const QString &path, QObject *parent = nullptr);

    // {parts: [{start, end, name}], saved: they were saved as clips already}. Empty: none.
    Q_INVOKABLE QVariantMap marks(const QString &recording, double duration) const;
    // No parts: forgets the recording.
    Q_INVOKABLE void keep(const QString &recording, double duration, const QVariantList &parts, bool saved);

    static CutMarks *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static void setInstance(CutMarks *marks) { s_instance = marks; } // before QML loads

private:
    static inline CutMarks *s_instance = nullptr;
    QString m_path;
    QJsonObject m_entries; // ResumeStore::key(recording) -> {parts, saved, duration, at}
};

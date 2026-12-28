#pragma once

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// The clips marked in each recording, so leaving the cut screen, closing EchoPlay or a power cut loses none of them. In
// its own cuts.json, written on every change. A recording that was replaced by another one under its name (made at another
// time; another length where the disk does not say when) has no marks. Loaded once in the constructor: a file that cannot be
// opened then is read again before anything is written over it, a damaged one is kept aside as cuts.json.bad.
class CutMarks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static constexpr int MaxEntries = 300;

    explicit CutMarks(const QString &path, QObject *parent = nullptr);

    // {parts: [{start, end, name, saved}], saved: all of them were saved as clips already}. A part has saved only when it was.
    // Empty: none.
    Q_INVOKABLE QVariantMap marks(const QString &recording, double duration) const;
    // No parts: forgets the recording.
    Q_INVOKABLE void keep(const QString &recording, double duration, const QVariantList &parts, bool saved);
    // The mark key while watching: a clip from `before` seconds before `at` to `after` seconds after it. Where it meets clips
    // that are there already they become one: a moment that went on, not two halves of it.
    // {number: the clip's place, start, end, change: "new", "longer" or "none" (it was inside one)}. Empty: nothing to mark.
    Q_INVOKABLE QVariantMap mark(const QString &recording, double duration, double at, double before, double after);

    static CutMarks *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static void setInstance(CutMarks *marks) { s_instance = marks; } // before QML loads

private:
    bool load(); // false: it is there and cannot be opened

    static inline CutMarks *s_instance = nullptr;
    QString m_path;
    QJsonObject m_entries; // ResumeStore::key(recording) -> {parts, saved, duration, made, at}
    bool m_read = false;
};

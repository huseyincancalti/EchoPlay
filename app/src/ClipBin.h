#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Where clips go that someone deletes after saving them. Nothing is deleted: the clip moves into a folder beside it, "Deleted
// clips" in the user's language, under its own name, where anybody can find it. On the same disk, so it is a new name and nothing
// is copied. They stay there for good, unless the user sets a number of days or a size (PlayerSettings.cut); then the oldest
// leave first. A list in EchoPlay's settings folder says which files those are: no other file is ever touched. Only clips EchoPlay
// made: a recording never comes here.
class ClipBin : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(double bytes READ bytes NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)

public:
    explicit ClipBin(const QString &list, QObject *parent); // no default: QML would construct the singleton itself

    int count() const { return int(m_clips.size()); }
    double bytes() const;
    QString folder() const; // the one with the clip deleted last; empty without any

    // Into the folder of that name beside it. Then deleted(path, id), or failed(path): the clip is still where it was.
    Q_INVOKABLE void put(const QString &path, const QString &folderName);
    // Back out of the folder, under a free name. Then restored(path), or failed(path). id: where it is now.
    Q_INVOKABLE void restore(const QString &id);
    Q_INVOKABLE void restoreLast(); // the one deleted last
    // For good: those too old or too many. Too much never takes the one that came last. days 0: for ever; bytes 0: no limit.
    Q_INVOKABLE void tidy(int days, double bytes);
    // What tidy() would erase now with those limits: {count, bytes}. Asked before a new limit is taken.
    Q_INVOKABLE QVariantMap wouldErase(int days, double bytes) const;

    static ClipBin *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static void setInstance(ClipBin *bin) { s_instance = bin; } // before QML loads

signals:
    void changed();
    void deleted(const QString &path, const QString &id);
    void restored(const QString &path);
    void failed(const QString &path);

private:
    struct Clip
    {
        QString file;
        QDateTime since;
        double size = 0;
    };
    bool load(); // false: the list is there, but cannot be read just now
    QList<Clip> leaving(int days, double bytes) const;
    bool write(const QList<Clip> &clips); // the list; false: it stays as it was
    void forgetTaken();

    static inline ClipBin *s_instance = nullptr;
    QString m_list;
    QList<Clip> m_clips; // oldest first
    bool m_loaded = false;
};

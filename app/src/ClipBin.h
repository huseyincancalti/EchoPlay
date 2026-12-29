#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

// Where clips go that someone deletes after saving them, so a wrong click can be taken back: a hidden folder beside the clip,
// ".echoplay-deleted". On the same disk, so it is a new name and nothing is copied. They stay there for so many days and, all
// together, up to so many bytes (PlayerSettings.cut), the oldest leave first. Only for clips EchoPlay made: a recording never comes
// here. Each has a folder of its own, named by the time. A list in EchoPlay's settings folder says where such folders are.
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

    int count() const;
    double bytes() const;
    QString folder() const; // the hidden folder with the one deleted last; empty without any

    // Then deleted(path, id), or failed(path): the clip is still where it was.
    Q_INVOKABLE void put(const QString &path);
    // Back beside its hidden folder, under a free name. Then restored(path), or failed(path).
    Q_INVOKABLE void restore(const QString &id);
    Q_INVOKABLE void restoreLast(); // the one deleted last
    // For good: those too old or too many. Too much never takes the one that came last. days 0: for ever; bytes 0: no limit.
    Q_INVOKABLE void tidy(int days, double bytes);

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
    QStringList homes() const; // the clips' own folders, oldest first
    bool remember(const QString &folder);
    static void leave(const QString &home);

    static inline ClipBin *s_instance = nullptr;
    QString m_list;
    QStringList m_folders; // where clips were deleted
    QStringList m_near;    // the ones since EchoPlay started: folders on other computers are only looked at then
};

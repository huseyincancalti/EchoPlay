#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QThread>
#include <QtQml/qqmlregistration.h>

// Where clips go that someone deletes after saving them: a folder of EchoPlay's own, so a wrong click can be taken back. They stay
// there for so many days and up to so many bytes (PlayerSettings.cut), the oldest leave first. Only for clips EchoPlay made: a
// recording never comes here. Each has a folder of its own, with the file "from" beside it saying where it was.
// Moving to another disk copies, so it happens on a thread; the destructor waits for it.
class ClipBin : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(double bytes READ bytes NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)

public:
    explicit ClipBin(const QString &folder, QObject *parent); // no default: QML would construct the singleton itself
    ~ClipBin() override;

    int count() const;
    double bytes() const;
    QString folder() const { return m_folder; }

    // Then deleted(path, id), or failed(path): the clip is still where it was.
    Q_INVOKABLE void put(const QString &path);
    // Back where it was, under a free name. Then restored(path), or failed(path).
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
    QStringList ids() const; // oldest first
    static bool move(const QString &from, const QString &to);

    static inline ClipBin *s_instance = nullptr;
    QString m_folder;
    QList<QThread *> m_moving;
    QSet<QString> m_going; // clips on their way in
};

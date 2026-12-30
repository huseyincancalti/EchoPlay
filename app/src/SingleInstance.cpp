#include "SingleInstance.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileOpenEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QThread>
#include <QtGlobal>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int HandOverMs = 3000;       // one that was started a moment earlier: until it answers
constexpr int ConnectTimeoutMs = 300; // a live instance answers at once; a dead name must not delay start-up
}

SingleInstance::SingleInstance(const QString &serverName, QObject *parent) : QObject(parent), m_name(serverName)
{
    connect(&m_server, &QLocalServer::newConnection, this, &SingleInstance::onNewConnection);
}

QString SingleInstance::defaultName()
{
#ifdef Q_OS_WIN
    return "echoplay-" + qEnvironmentVariable("USERNAME");
#else
    return "echoplay-" + qEnvironmentVariable("USER");
#endif
}

bool SingleInstance::sendToRunning(const QString &file, qint64 sentAtEpochMs)
{
    QLocalSocket socket;
    socket.connectToServer(m_name);
    if (!socket.waitForConnected(ConnectTimeoutMs)) return false;
#ifdef Q_OS_WIN
    // Windows blocks focus stealing; this process was just launched by the user, so it may pass the right on.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    const QJsonObject msg{{"file", file}, {"sent_ms", sentAtEpochMs}};
    socket.write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
    // Without the waits the process can exit before the bytes leave (named pipes lose them).
    const bool sent = socket.waitForBytesWritten(ConnectTimeoutMs);
    socket.disconnectFromServer();
    if (socket.state() != QLocalSocket::UnconnectedState) socket.waitForDisconnected(ConnectTimeoutMs);
    return sent;
}

bool SingleInstance::takeOver(const QString &file, qint64 sentAtEpochMs)
{
    if (sendToRunning(file, sentAtEpochMs)) return false;
    QElapsedTimer clock;
    clock.start();
#ifdef Q_OS_WIN
    // Two started together both found nobody, and Windows lets both listen under one name: two players, each writing over the
    // other's settings. The one that has this is the player; the other waits until it answers. If it ends instead, it is us.
    while (!(m_only = CreateMutexW(nullptr, FALSE, reinterpret_cast<LPCWSTR>((m_name + "-only").utf16()))) || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (m_only) CloseHandle(m_only);
        m_only = nullptr;
        if (sendToRunning(file, sentAtEpochMs)) return false;
        if (clock.elapsed() > HandOverMs) break; // it hangs: better two players than none
        QThread::msleep(20);
    }
#else
    // The name is taken, but nobody answers: one that was started a moment earlier, or what a crashed one left (listen() clears it).
    while (!m_server.listen(m_name) && clock.elapsed() < ConnectTimeoutMs) {
        if (sendToRunning(file, sentAtEpochMs)) return false;
        QThread::msleep(20);
    }
#endif
    listen();
    return true;
}

void SingleInstance::stopListening()
{
    m_server.close();
#ifdef Q_OS_WIN
    if (m_only) CloseHandle(m_only);
    m_only = nullptr;
#endif
}

SingleInstance::~SingleInstance() { stopListening(); }

bool SingleInstance::listen()
{
    if (QCoreApplication *app = QCoreApplication::instance()) app->installEventFilter(this);
    if (m_server.isListening() || m_server.listen(m_name)) return true;
    if (m_server.serverError() != QAbstractSocket::AddressInUseError) return false;
    // Unix: a crashed instance leaves its socket file behind. Only called after sendToRunning found no
    // live instance, so the name is stale.
    QLocalServer::removeServer(m_name);
    return m_server.listen(m_name);
}

bool SingleInstance::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::FileOpen) return QObject::eventFilter(watched, event);
    const QString file = static_cast<QFileOpenEvent *>(event)->file();
    if (!file.isEmpty()) emit fileRequested(file, QDateTime::currentMSecsSinceEpoch());
    return true;
}

void SingleInstance::onNewConnection()
{
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { readMessages(socket); });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        readMessages(socket); // the sender may have written before we connected the signal
    }
}

// One JSON object per line. Anything else is ignored: the pipe is open to every process of this user.
void SingleInstance::readMessages(QLocalSocket *socket)
{
    while (socket->canReadLine()) {
        const QJsonObject msg = QJsonDocument::fromJson(socket->readLine()).object();
        if (msg.value("file").isString())
            emit fileRequested(msg.value("file").toString(), msg.value("sent_ms").toInteger());
    }
}

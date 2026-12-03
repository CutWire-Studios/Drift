#pragma once

#include <QHash>
#include <QMutex>
#include <QHostAddress>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>

#include <functional>

class QTcpServer;
class QTcpSocket;

namespace drift::mcp {

class McpHttp : public QObject
{
    Q_OBJECT

public:
    using RpcHandler = std::function<QJsonValue(const QString &path, const QJsonValue &body)>;

    explicit McpHttp(QObject *parent = nullptr);

    // Any thread: the server swaps it from its own while this one may be checking a request.
    void setToken(const QString &token)
    {
        QMutexLocker lock(&m_tokenMutex);
        m_token = token;
    }
    void setRpcHandler(RpcHandler handler) { m_handler = std::move(handler); }
    // What GET /health answers; set before listen(). A false "ok" is served as 503 so a
    // container health check fails on the status alone.
    void setHealth(const QJsonObject &health) { m_health = health; }

    quint16 port() const { return m_port; }

public slots:
    // exactPort: fail when the port is taken instead of falling back to a free one.
    bool listen(const QHostAddress &address, quint16 preferredPort, bool exactPort);
    void close();

signals:
    void listening(quint16 port);
    void failed(const QString &error);

private:
    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    void handleRequest(QTcpSocket *socket, const QByteArray &header, const QByteArray &body);
    bool authorized(const QByteArray &header) const;

    QTcpServer *m_server = nullptr;
    mutable QMutex m_tokenMutex;
    QString m_token;
    RpcHandler m_handler;
    QJsonObject m_health{{QStringLiteral("ok"), true}};
    quint16 m_port = 0;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

} // namespace drift::mcp

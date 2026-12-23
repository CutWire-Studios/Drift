#pragma once

#include "ui/nodes/ListDiff.h"

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>

// One socket or inline control of a node. value is typed by the port type (number, bool or string),
// so it stays a QVariant; the optional parts carry explicit flags.
struct NodePortChoice
{
    Q_GADGET
    Q_PROPERTY(QVariant value MEMBER value FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QVariant value;
    QString label;
    bool operator==(const NodePortChoice &) const = default;
};

struct NodePortView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString typeLabel MEMBER typeLabel FINAL)
    Q_PROPERTY(bool connected MEMBER connected FINAL)
    Q_PROPERTY(bool hidePort MEMBER hidePort FINAL)
    Q_PROPERTY(QString widget MEMBER widget FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
    Q_PROPERTY(bool hasMin MEMBER hasMin FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(bool hasMax MEMBER hasMax FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(bool hasStep MEMBER hasStep FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(bool hasOptions MEMBER hasOptions FINAL)
    Q_PROPERTY(QList<NodePortChoice> options MEMBER options FINAL)
    Q_PROPERTY(bool hasExposed MEMBER hasExposed FINAL)
    Q_PROPERTY(QString exposed MEMBER exposed FINAL)
    Q_PROPERTY(bool exposable MEMBER exposable FINAL)
public:
    QString id;
    QString label;
    QString type;
    // What the port tooltip calls the type; the raw type without one.
    QString typeLabel;
    bool connected = false;
    bool hidePort = false;
    QString widget;
    QVariant value;
    bool hasMin = false;
    double min = 0;
    bool hasMax = false;
    double max = 0;
    bool hasStep = false;
    double step = 0;
    bool hasOptions = false;
    QList<NodePortChoice> options;
    bool hasExposed = false;
    QString exposed;
    // Set by the Audio Forge node info only: whether this input can become a slider.
    bool exposable = false;
    bool operator==(const NodePortView &) const = default;
};

// One node as the canvas sees it. accent names a key of the nodeDelegate accent tokens.
struct NodeItem
{
    Q_GADGET
    Q_PROPERTY(QString nodeId MEMBER nodeId FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString accent MEMBER accent FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double width MEMBER width FINAL)
    Q_PROPERTY(QList<NodePortView> inputs MEMBER inputs FINAL)
    Q_PROPERTY(QList<NodePortView> outputs MEMBER outputs FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
    Q_PROPERTY(bool deletable MEMBER deletable FINAL)
    Q_PROPERTY(bool dimmed MEMBER dimmed FINAL)
public:
    QString nodeId;
    QString type;
    QString title;
    QString category;
    QString accent;
    qreal x = 0;
    qreal y = 0;
    qreal width = 0;
    QList<NodePortView> inputs;
    QList<NodePortView> outputs;
    bool selected = false;
    QString error;
    QString thumbnail;
    bool deletable = true;
    bool dimmed = false; // takes no part in the result
    bool operator==(const NodeItem &) const = default;
};

class NodeListModel : public QAbstractListModel, public ListDiff<NodeListModel, NodeItem>
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by NodeGraphController")

public:
    enum Role {
        NodeIdRole = Qt::UserRole + 1,
        TypeRole,
        TitleRole,
        CategoryRole,
        AccentRole,
        XRole,
        YRole,
        WidthRole,
        InputsRole,
        OutputsRole,
        SelectedRole,
        ErrorRole,
        ThumbnailRole,
        DeletableRole,
        DimmedRole,
    };
    Q_ENUM(Role)

    explicit NodeListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setNodes(const QList<NodeItem> &nodes);
    const QList<NodeItem> &nodes() const { return m_nodes; }
    void setSelected(const QStringList &ids);

    Q_INVOKABLE int rowOfNode(const QString &id) const;
    Q_INVOKABLE NodeItem get(int row) const;

private:
    friend class ListDiff<NodeListModel, NodeItem>;
    static QString idOf(const NodeItem &n) { return n.nodeId; }
    QList<int> changedRoles(const NodeItem &a, const NodeItem &b) const;

    QList<NodeItem> m_nodes;
    QHash<QString, int> m_rows;
    QSet<QString> m_selected;
};

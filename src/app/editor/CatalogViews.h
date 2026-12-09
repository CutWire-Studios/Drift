#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// Rows of the catalogs the editor lists (stickers, emoji, shapes, generators, procedural
// packages). The producers in AppController return these; QML reads the fields, MCP serializes
// them through drift::json (app/mcp/ViewJson.h).

struct StickerView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
public:
    QString id;
    QString label;
    QString category;
    QString path;
    bool operator==(const StickerView &) const = default;
};

struct StickerCategoryView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString packId MEMBER packId FINAL)
    Q_PROPERTY(bool custom MEMBER custom FINAL)
public:
    QString id;
    QString label;
    QString packId;
    bool custom = false;
    bool operator==(const StickerCategoryView &) const = default;
};

struct StickerPackView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
public:
    QString id;
    QString name;
    int count = 0;
    bool operator==(const StickerPackView &) const = default;
};

// The result of importing a sticker pack: the installed pack id and its sticker count.
struct StickerPackImportView
{
    Q_GADGET
    Q_PROPERTY(QString installed MEMBER installed FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
public:
    QString installed;
    int count = 0;
    bool operator==(const StickerPackImportView &) const = default;
};

struct EmojiView
{
    Q_GADGET
    Q_PROPERTY(QString emoji MEMBER emoji FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QString keywords MEMBER keywords FINAL)
public:
    QString emoji;
    QString name;
    QString group;
    QString keywords;
    bool operator==(const EmojiView &) const = default;
};

// A library shape, or a user shape (user true, with a thumbnail that carries its revision).
struct ShapeView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double aspect MEMBER aspect FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
public:
    QString id;
    QString label;
    QString category;
    QString kind;
    double aspect = 1.0;
    bool user = false;
    QString thumbnail;
    bool operator==(const ShapeView &) const = default;
};

struct ShapeCategoryView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const ShapeCategoryView &) const = default;
};

// A generator kind, or a preset of one (preset true, kindId the kind it starts from).
struct GeneratorView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString kindId MEMBER kindId FINAL)
    Q_PROPERTY(bool preset MEMBER preset FINAL)
public:
    QString id;
    QString label;
    QString category;
    QString description;
    QString kindId;
    bool preset = false;
    bool operator==(const GeneratorView &) const = default;
};

struct GeneratorCategoryView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const GeneratorCategoryView &) const = default;
};

struct ProceduralPackageView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
public:
    QString id;
    QString name;
    QString description;
    QString category;
    QString thumbnail;
    bool operator==(const ProceduralPackageView &) const = default;
};

} // namespace drift

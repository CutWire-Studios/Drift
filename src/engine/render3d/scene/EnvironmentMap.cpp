#include "engine/render3d/scene/EnvironmentMap.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

namespace drift {

namespace {

constexpr double kPi = std::numbers::pi;

// Decoded, a picture takes twelve bytes a pixel until it is reduced.
#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
constexpr qint64 kMaxFileWidth = 4096;
#else
constexpr qint64 kMaxFileWidth = 8192;
#endif
constexpr qint64 kMaxFilePixels = kMaxFileWidth * kMaxFileWidth / 2;

// Maps kept while no frame uses them.
constexpr int kMaxEntries = 16;

constexpr float kMaxHalf = 65504.f;

QString message(const char *text)
{
    return QCoreApplication::translate("EnvironmentMap", text);
}

struct Picture
{
    int width = 0;
    int height = 0;
    std::vector<float> rgb;
};

// How the rows or columns of one size overlap those of another: for each target, its first source and
// the share of each.
struct Overlap
{
    int first = 0;
    std::vector<float> shares;
};

std::vector<Overlap> overlaps(int from, int to)
{
    std::vector<Overlap> out;
    out.resize(size_t(to));
    for (int i = 0; i < to; ++i) {
        const double start = double(i) * from / to;
        const double end = double(i + 1) * from / to;
        Overlap &overlap = out[size_t(i)];
        overlap.first = int(start);
        for (int s = overlap.first; s < from && s < end; ++s)
            overlap.shares.push_back(float((std::min(end, s + 1.0) - std::max(start, double(s))) / (end - start)));
    }
    return out;
}

// `pixel(x, y)` averaged over the area each target pixel covers.
template <typename Pixel>
Picture resized(int fromWidth, int fromHeight, int width, int height, const Pixel &pixel)
{
    Picture out{width, height, std::vector<float>(size_t(width) * size_t(height) * 3)};
    const std::vector<Overlap> columns = overlaps(fromWidth, width);
    const std::vector<Overlap> rows = overlaps(fromHeight, height);
    float *target = out.rgb.data();
    for (const Overlap &row : rows) {
        for (const Overlap &column : columns) {
            QVector3D sum;
            for (size_t y = 0; y < row.shares.size(); ++y) {
                for (size_t x = 0; x < column.shares.size(); ++x)
                    sum += pixel(column.first + int(x), row.first + int(y)) * (row.shares[y] * column.shares[x]);
            }
            *target++ = sum.x();
            *target++ = sum.y();
            *target++ = sum.z();
        }
    }
    return out;
}

Picture halved(const Picture &p)
{
    return resized(p.width, p.height, p.width / 2, p.height / 2, [&p](int x, int y) {
        const float *c = &p.rgb[size_t(y * p.width + x) * 3];
        return QVector3D(c[0], c[1], c[2]);
    });
}

// `source` as a surface of `roughness` mirrors it, with the lobe that <drift/lighting.glsl> looks at the
// built-in rigs with. Between two rows the weight depends on the difference in longitude alone, and it
// wraps round, so there is no seam. The weights of a pixel add up to 1: one colour stays that colour.
Picture blurred(const Picture &source, int width, int height, double roughness)
{
    const double a = std::max(roughness * roughness, 0.01);
    const double sharpness = 2.0 + 0.5 / (a * a);
    constexpr double kLeast = -9.0; // the exponent past which a weight does not count
    const int step = source.width / width;

    Picture out{width, height, std::vector<float>(size_t(width) * size_t(height) * 3)};
    std::vector<std::pair<int, float>> weights;
    std::vector<double> sums(size_t(width) * 3);
    for (int y = 0; y < height; ++y) {
        const double down = (y + 0.5) / height * kPi;
        std::fill(sums.begin(), sums.end(), 0.0);
        double total = 0.0;
        for (int sy = 0; sy < source.height; ++sy) {
            const double sourceDown = (sy + 0.5) / source.height * kPi;
            const double along = std::cos(down) * std::cos(sourceDown);
            const double around = std::sin(down) * std::sin(sourceDown);
            if (sharpness * (along + around - 1.0) < kLeast)
                continue;
            weights.clear();
            for (int d = 0; d < source.width; ++d) {
                const double turn = 2.0 * kPi * ((d + 0.5) / source.width - 0.5 / width);
                const double exponent = sharpness * (along + around * std::cos(turn) - 1.0);
                if (exponent < kLeast)
                    continue;
                const double weight = std::exp(exponent) * std::sin(sourceDown);
                weights.emplace_back(d, float(weight));
                total += weight;
            }
            const float *row = &source.rgb[size_t(sy) * size_t(source.width) * 3];
            for (int x = 0; x < width; ++x) {
                double *sum = &sums[size_t(x) * 3];
                for (const auto &[d, weight] : weights) {
                    const float *c = row + size_t((x * step + d) % source.width) * 3;
                    sum[0] += double(c[0]) * weight;
                    sum[1] += double(c[1]) * weight;
                    sum[2] += double(c[2]) * weight;
                }
            }
        }
        float *target = &out.rgb[size_t(y) * size_t(width) * 3];
        for (size_t i = 0; i < sums.size(); ++i)
            target[i] = float(sums[i] / total);
    }
    return out;
}

std::vector<qfloat16> halfFloats(const Picture &p)
{
    std::vector<qfloat16> out;
    out.reserve(p.rgb.size() / 3 * 4);
    for (size_t i = 0; i < p.rgb.size(); i += 3) {
        for (size_t c = 0; c < 3; ++c)
            out.push_back(qfloat16(std::min(p.rgb[i + c], kMaxHalf)));
        out.push_back(qfloat16(1.f));
    }
    return out;
}

// The light on a matte surface, from the second order spherical harmonics of the picture, which is within
// a few percent of the exact answer.
std::array<QVector3D, 9> diffuseOf(const Picture &p)
{
    constexpr double kFactors[9] = {1.0, 2.0, 2.0, 2.0, 15.0 / 4.0, 15.0 / 4.0, 15.0 / 4.0, 5.0 / 16.0, 15.0 / 16.0};
    std::array<std::array<double, 3>, 9> sums{};
    double total = 0.0;
    for (int row = 0; row < p.height; ++row) {
        const double up = ((row + 0.5) / p.height - 0.5) * kPi;
        const double y = std::sin(up);
        const double weight = std::cos(up);
        for (int column = 0; column < p.width; ++column) {
            const double turn = ((column + 0.5) / p.width - 0.5) * 2.0 * kPi;
            const double x = weight * std::sin(turn);
            const double z = weight * std::cos(turn);
            const double terms[9] = {1.0, x, y, z, x * y, y * z, x * z, 3.0 * z * z - 1.0, x * x - y * y};
            const float *c = &p.rgb[size_t(row * p.width + column) * 3];
            for (size_t t = 0; t < 9; ++t) {
                for (size_t i = 0; i < 3; ++i)
                    sums[t][i] += double(c[i]) * terms[t] * weight;
            }
            total += weight;
        }
    }
    std::array<QVector3D, 9> out;
    for (size_t t = 0; t < 9; ++t) {
        const double factor = kFactors[t] / total;
        out[t] = QVector3D(float(sums[t][0] * factor), float(sums[t][1] * factor), float(sums[t][2] * factor));
    }
    return out;
}

std::shared_ptr<const EnvironmentMap> mapFrom(Picture sharp)
{
    const Picture half = halved(sharp);
    const Picture quarter = halved(half);
    const Picture eighth = halved(quarter);
    const Picture *const sources[EnvironmentMap::kLevels] = {&sharp, &half, &quarter, &eighth, &eighth, &eighth};
    auto map = std::make_shared<EnvironmentMap>();
    map->diffuse = diffuseOf(sharp);
    map->levels[0] = halfFloats(sharp);
    for (int i = 1; i < EnvironmentMap::kLevels; ++i) {
        map->levels[size_t(i)] = halfFloats(blurred(*sources[i], EnvironmentMap::kWidth >> i, EnvironmentMap::kHeight >> i,
                                                    double(i) / (EnvironmentMap::kLevels - 1)));
    }
    return map;
}

} // namespace

std::shared_ptr<const EnvironmentMap> makeEnvironmentMap(const std::vector<float> &rgb, int width, int height)
{
    return mapFrom(resized(width, height, EnvironmentMap::kWidth, EnvironmentMap::kHeight, [&](int x, int y) {
        const float *c = &rgb[(size_t(y) * size_t(width) + size_t(x)) * 3];
        return QVector3D(c[0], c[1], c[2]);
    }));
}

QString environmentFileProblem(const QString &path)
{
    QFile file(path);
    if (!QFileInfo(path).isFile())
        return message(QT_TRANSLATE_NOOP("EnvironmentMap", "The panorama file is missing."));
    if (!file.open(QIODevice::ReadOnly))
        return message(QT_TRANSLATE_NOOP("EnvironmentMap", "The panorama file cannot be opened."));
    const QByteArray head = file.read(4096);
    if (!head.startsWith("#?RADIANCE\n") && !head.startsWith("#?RGBE\n"))
        return message(QT_TRANSLATE_NOOP("EnvironmentMap", "The file is not a Radiance .hdr picture."));
    static const QRegularExpression size(QStringLiteral("\\n\\n-Y (\\d+) \\+X (\\d+)\\n"));
    const QRegularExpressionMatch found = size.match(QString::fromLatin1(head));
    if (found.hasMatch() && found.captured(1).toLongLong() * found.captured(2).toLongLong() > kMaxFilePixels) {
        return message(QT_TRANSLATE_NOOP("EnvironmentMap", "The panorama is too large. The limit is %1 x %2 pixels."))
            .arg(kMaxFileWidth).arg(kMaxFileWidth / 2);
    }
    return {};
}

Expected<std::shared_ptr<const EnvironmentMap>> readEnvironmentMap(const QString &path)
{
    if (const QString problem = environmentFileProblem(path); !problem.isEmpty())
        return std::unexpected(problem);
    const QString broken = message(QT_TRANSLATE_NOOP("EnvironmentMap", "The panorama file is damaged or uses an unusual layout."));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::unexpected(message(QT_TRANSLATE_NOOP("EnvironmentMap", "The panorama file cannot be opened.")));
    QByteArray bytes = file.readAll();
    // The two names mean the same format, and the decoder knows only the first.
    if (bytes.startsWith("#?RGBE\n"))
        bytes.replace(0, 6, "#?RADIANCE");

    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_RADIANCE_HDR);
    const std::unique_ptr<AVCodecContext, void (*)(AVCodecContext *)> context(
        avcodec_alloc_context3(codec), [](AVCodecContext *c) { avcodec_free_context(&c); });
    const std::unique_ptr<AVPacket, void (*)(AVPacket *)> packet(av_packet_alloc(), [](AVPacket *p) { av_packet_free(&p); });
    const std::unique_ptr<AVFrame, void (*)(AVFrame *)> frame(av_frame_alloc(), [](AVFrame *f) { av_frame_free(&f); });
    if (!codec || !context || !packet || !frame)
        return std::unexpected(message(QT_TRANSLATE_NOOP("EnvironmentMap", "This build of Drift cannot read .hdr files.")));
    context->max_pixels = kMaxFilePixels;
    if (avcodec_open2(context.get(), codec, nullptr) < 0 || av_new_packet(packet.get(), int(bytes.size())) < 0)
        return std::unexpected(broken);
    std::memcpy(packet->data, bytes.constData(), size_t(bytes.size()));
    bytes.clear();
    int result = avcodec_send_packet(context.get(), packet.get());
    if (result >= 0)
        result = avcodec_receive_frame(context.get(), frame.get());
    if (result < 0 || frame->format != AV_PIX_FMT_GBRPF32)
        return std::unexpected(broken);
    av_packet_unref(packet.get());

    return mapFrom(resized(frame->width, frame->height, EnvironmentMap::kWidth, EnvironmentMap::kHeight, [&](int x, int y) {
        const auto at = [&](int plane) {
            return reinterpret_cast<const float *>(frame->data[plane] + qsizetype(y) * frame->linesize[plane])[x];
        };
        return QVector3D(at(2), at(0), at(1));
    }));
}

EnvironmentMaps &EnvironmentMaps::shared()
{
    static EnvironmentMaps maps;
    return maps;
}

EnvironmentMaps::EntryPtr EnvironmentMaps::entryFor(const QString &path)
{
    const QFileInfo info(path);
    const QString key = QStringLiteral("%1|%2|%3").arg(path).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
    EntryPtr &entry = m_entries[key];
    if (!entry)
        entry = std::make_shared<Entry>();
    entry->lastUsed = ++m_uses;
    const EntryPtr out = entry; // removing another entry moves the reference
    while (m_entries.size() > kMaxEntries) {
        auto oldest = m_entries.begin();
        for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
            if (it.value()->lastUsed < oldest.value()->lastUsed)
                oldest = it;
        }
        m_entries.erase(oldest);
    }
    return out;
}

void EnvironmentMaps::read(const QString &path, const EntryPtr &entry)
{
    QMutexLocker lock(&m_mutex);
    if (entry->claimed)
        return;
    entry->claimed = true;
    lock.unlock();
    auto map = readEnvironmentMap(path);
    lock.relock();
    if (map)
        entry->map = *map;
    else
        entry->problem = map.error();
    entry->done = true;
    m_done.wakeAll();
    const std::function<void()> listener = entry->awaited ? m_listener : nullptr;
    lock.unlock();
    if (listener)
        listener();
}

std::shared_ptr<const EnvironmentMap> EnvironmentMaps::load(const QString &path)
{
    QMutexLocker lock(&m_mutex);
    const EntryPtr entry = entryFor(path);
    // Here rather than after a reader still waiting for a thread, which this one may be keeping from it.
    lock.unlock();
    read(path, entry);
    lock.relock();
    while (!entry->done)
        m_done.wait(&m_mutex);
    return entry->map;
}

EnvironmentMaps::EntryPtr EnvironmentMaps::startReading(const QString &path)
{
    const EntryPtr entry = entryFor(path);
    if (!entry->done && !entry->awaited) {
        entry->awaited = true;
        QThreadPool::globalInstance()->start([this, path, entry] { read(path, entry); });
    }
    return entry;
}

std::shared_ptr<const EnvironmentMap> EnvironmentMaps::loadLater(const QString &path)
{
    const QMutexLocker lock(&m_mutex);
    return startReading(path)->map;
}

EnvironmentMaps::Status EnvironmentMaps::status(const QString &path)
{
    const QMutexLocker lock(&m_mutex);
    const EntryPtr entry = startReading(path);
    return {!entry->done, entry->problem};
}

void EnvironmentMaps::setListener(std::function<void()> listener)
{
    const QMutexLocker lock(&m_mutex);
    m_listener = std::move(listener);
}

} // namespace drift

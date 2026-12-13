#include "app/online/CloudProviders.h"

#include "core/base/Json.h"

#include <QEventLoop>
#include <QFile>
#include <QHttpMultiPart>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrent>

#include <cmath>
#include <optional>
#include <variant>

namespace {

QString settingsKey(const QString &provider, const char *field)
{
    return QStringLiteral("cloud/%1/%2").arg(provider, QLatin1String(field));
}

QString envKeyName(const QString &provider)
{
    return provider == QLatin1String(CloudProviders::kElevenLabs) ? QStringLiteral("ELEVENLABS_API_KEY")
                                                                  : QStringLiteral("FISH_API_KEY");
}

bool knownProvider(const QString &provider)
{
    return provider == QLatin1String(CloudProviders::kElevenLabs) || provider == QLatin1String(CloudProviders::kFish);
}

QString defaultSetting(const QString &provider, const QString &key)
{
    if (provider == QLatin1String(CloudProviders::kElevenLabs)) {
        if (key == QLatin1String("stt_model"))
            return QStringLiteral("scribe_v2");
        if (key == QLatin1String("tts_model"))
            return QStringLiteral("eleven_multilingual_v2");
    } else if (key == QLatin1String("tts_model")) {
        return QStringLiteral("s2.1-pro");
    }
    return {};
}

} // namespace

CloudProviders::CloudProviders(QObject *parent) : QObject(parent) {}

void CloudProviders::bump()
{
    ++m_revision;
    emit changed();
}

QString CloudProviders::apiKey(const QString &provider) const
{
    if (!knownProvider(provider))
        return {};
    const QString env = qEnvironmentVariable(envKeyName(provider).toUtf8().constData()).trimmed();
    if (!env.isEmpty())
        return env;
    return QSettings().value(settingsKey(provider, "apiKey")).toString().trimmed();
}

bool CloudProviders::configured(const QString &provider) const
{
    return !apiKey(provider).isEmpty();
}

bool CloudProviders::keyFromEnvironment(const QString &provider) const
{
    return knownProvider(provider)
           && !qEnvironmentVariable(envKeyName(provider).toUtf8().constData()).trimmed().isEmpty();
}

QString CloudProviders::maskedKey(const QString &provider) const
{
    const QString key = apiKey(provider);
    if (key.size() < 8)
        return key.isEmpty() ? QString() : QStringLiteral("••••");
    return key.left(3) + QStringLiteral("…") + key.right(4);
}

void CloudProviders::setApiKey(const QString &provider, const QString &key)
{
    if (!knownProvider(provider))
        return;
    QSettings settings;
    if (key.trimmed().isEmpty())
        settings.remove(settingsKey(provider, "apiKey"));
    else
        settings.setValue(settingsKey(provider, "apiKey"), key.trimmed());
    bump();
}

bool CloudProviders::shown() const
{
    const QVariant stored = QSettings().value(QStringLiteral("cloud/shown"));
    if (stored.isValid())
        return stored.toBool();
    return configured(QString::fromLatin1(kElevenLabs)) || configured(QString::fromLatin1(kFish));
}

void CloudProviders::setShown(bool shown)
{
    QSettings().setValue(QStringLiteral("cloud/shown"), shown);
    bump();
}

bool CloudProviders::consent(const QString &provider) const
{
    return knownProvider(provider) && QSettings().value(settingsKey(provider, "consent")).toBool();
}

void CloudProviders::setConsent(const QString &provider, bool granted)
{
    if (!knownProvider(provider))
        return;
    QSettings().setValue(settingsKey(provider, "consent"), granted);
    bump();
}

QString CloudProviders::setting(const QString &provider, const QString &key) const
{
    if (!knownProvider(provider))
        return {};
    const QString stored = QSettings().value(QStringLiteral("cloud/%1/%2").arg(provider, key)).toString();
    return stored.isEmpty() ? defaultSetting(provider, key) : stored;
}

void CloudProviders::setSetting(const QString &provider, const QString &key, const QString &value)
{
    if (!knownProvider(provider))
        return;
    QSettings().setValue(QStringLiteral("cloud/%1/%2").arg(provider, key), value.trimmed());
    bump();
}

void CloudProviders::testKey(const QString &provider)
{
    const QString key = apiKey(provider);
    if (key.isEmpty()) {
        emit keyTested(provider, false, tr("No key set"));
        return;
    }
    QPointer<CloudProviders> self(this);
    (void)QtConcurrent::run([self, provider, key]() {
        drift::cloud::CloudError error;
        const bool ok = provider == QLatin1String(kElevenLabs) ? drift::cloud::elevenlabs::checkKey(key, &error)
                                                               : drift::cloud::fish::checkKey(key, &error);
        if (!self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, provider, ok, error]() {
            if (self)
                emit self->keyTested(provider, ok, ok ? tr("Key works") : error.message);
        }, Qt::QueuedConnection);
    });
}

QJsonObject CloudProviders::statusJson() const
{
    QJsonObject out;
    for (const QString &provider : {QString::fromLatin1(kElevenLabs), QString::fromLatin1(kFish)}) {
        QJsonObject p{{QStringLiteral("configured"), configured(provider)},
                      {QStringLiteral("key_source"), !configured(provider) ? QStringLiteral("none")
                                                     : keyFromEnvironment(provider) ? QStringLiteral("env")
                                                                                    : QStringLiteral("settings")},
                      {QStringLiteral("consent"), consent(provider)},
                      {QStringLiteral("tts_model"), setting(provider, QStringLiteral("tts_model"))},
                      {QStringLiteral("default_voice"), setting(provider, QStringLiteral("voice"))}};
        if (provider == QLatin1String(kElevenLabs))
            p.insert(QStringLiteral("stt_model"), setting(provider, QStringLiteral("stt_model")));
        out.insert(provider, p);
    }
    return out;
}

namespace drift::cloud {

// Not in the anonymous namespace: Glaze reflects them, which needs linkage. Provider replies carry
// more fields than are listed here, and a provider adding one must not break parsing.
namespace wire {

struct ErrorDetail
{
    QString message;
};

struct ErrorItem
{
    QString msg;
};

struct ErrorBody
{
    std::optional<std::variant<QString, ErrorDetail, std::vector<ErrorItem>>> detail;
    QString message;
};

struct ScribeWord
{
    QString text;
    std::optional<double> start;
    std::optional<double> end;
    QString type;
    std::optional<double> logprob;
    std::optional<QString> speaker_id;
};

struct ScribeResponse
{
    std::optional<QString> language_code;
    std::vector<ScribeWord> words;
};

struct ElevenVoice
{
    std::optional<QString> voice_id;
    std::optional<QString> name;
    std::optional<QString> category;
    std::optional<QVariantMap> labels;
    std::optional<QString> preview_url;
};

struct ElevenVoices
{
    std::vector<ElevenVoice> voices;
    bool has_more{};
    std::optional<QString> next_page_token;
};

struct FishVoice
{
    std::optional<QString> type;
    std::optional<QString> _id;
    std::optional<QString> title;
    std::optional<std::vector<QString>> languages;
    std::optional<std::vector<QString>> tags;
};

struct FishVoices
{
    std::vector<FishVoice> items;
    std::optional<int> total;
    bool has_more{};
};

struct ElevenSpeechBody
{
    QString text;
    QString model_id;
    std::optional<QVariantMap> voice_settings;
    std::optional<QString> language_code;
};

struct ElevenSoundBody
{
    QString text;
    double prompt_influence{};
    std::optional<double> duration_seconds;
    std::optional<bool> loop;
};

struct FishProsody
{
    double speed{};
};

struct FishSpeechBody
{
    QString text;
    QString format;
    int mp3_bitrate{};
    bool normalize{};
    std::optional<QString> reference_id;
    std::optional<FishProsody> prosody;
};

} // namespace wire

namespace {

const QString kElevenBase = QStringLiteral("https://api.elevenlabs.io");
const QString kFishBase = QStringLiteral("https://api.fish.audio");

struct Response
{
    int status = 0;
    QByteArray body;
};

QString errorMessageFrom(const QByteArray &body)
{
    const auto parsed = drift::json::readTolerant<wire::ErrorBody>(body);
    if (!parsed)
        return QString::fromUtf8(body.left(300));
    if (parsed->detail) {
        if (const auto *text = std::get_if<QString>(&*parsed->detail))
            return *text;
        if (const auto *detail = std::get_if<wire::ErrorDetail>(&*parsed->detail))
            return detail->message;
        if (const auto *items = std::get_if<std::vector<wire::ErrorItem>>(&*parsed->detail); items && !items->empty())
            return items->front().msg;
    }
    return parsed->message.isEmpty() ? QString::fromUtf8(body.left(300)) : parsed->message;
}

void classify(const Response &r, CloudError *error)
{
    if (!error || (r.status >= 200 && r.status < 300))
        return;
    const QString message = errorMessageFrom(r.body);
    switch (r.status) {
    case 401:
    case 403:
        *error = {QStringLiteral("unauthorized"), message.isEmpty() ? QStringLiteral("The API key was rejected") : message};
        break;
    case 402:
        *error = {QStringLiteral("quota_exceeded"), message};
        break;
    case 400:
    case 404:
    case 422:
        *error = {QStringLiteral("bad_args"), message};
        break;
    case 429:
        *error = {QStringLiteral("rate_limited"), message};
        break;
    default:
        *error = {QStringLiteral("provider_error"),
                  QStringLiteral("HTTP %1: %2").arg(r.status).arg(message)};
    }
    // ElevenLabs reports quota as 401 with a quota status.
    if (message.contains(QStringLiteral("quota"), Qt::CaseInsensitive))
        error->code = QStringLiteral("quota_exceeded");
}

// One blocking request on the calling (job) thread. `send` issues it on the manager it is given.
Response run(const std::function<QNetworkReply *(QNetworkAccessManager &)> &send, int /*timeoutMs*/,
             const CancelFn &cancel, const ProgressFn &uploadProgress, CloudError *error)
{
    Response out;
    for (int attempt = 0; attempt < 2; ++attempt) {
        QNetworkAccessManager nam;
        QNetworkReply *reply = send(nam);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        if (uploadProgress) {
            QObject::connect(reply, &QNetworkReply::uploadProgress, &loop, [&](qint64 sent, qint64 total) {
                if (total > 0)
                    uploadProgress(static_cast<double>(sent) / total);
            });
        }
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            if (cancel && cancel())
                reply->abort();
        });
        poll.start(200);
        loop.exec();
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        out.body = reply->readAll();
        const QNetworkReply::NetworkError netError = reply->error();
        const QByteArray retryAfter = reply->rawHeader("Retry-After");
        reply->deleteLater();
        if (cancel && cancel()) {
            if (error)
                *error = {QStringLiteral("cancelled"), QStringLiteral("Cancelled")};
            return out;
        }
        if (out.status == 0 && netError != QNetworkReply::NoError) {
            if (error)
                *error = {QStringLiteral("network"), QStringLiteral("Network error (%1)").arg(int(netError))};
            return out;
        }
        // One polite retry on a rate limit; anything more is the caller's call to make.
        if (out.status == 429 && attempt == 0) {
            const int wait = qBound(1, retryAfter.toInt(), 30);
            for (int i = 0; i < wait * 5 && !(cancel && cancel()); ++i)
                QThread::msleep(200);
            continue;
        }
        break;
    }
    classify(out, error);
    return out;
}

QNetworkRequest elevenRequest(const QString &path, const QString &key, int timeoutMs)
{
    QNetworkRequest req{QUrl(kElevenBase + path)};
    req.setRawHeader("xi-api-key", key.toUtf8());
    req.setTransferTimeout(timeoutMs);
    return req;
}

QNetworkRequest fishRequest(const QString &path, const QString &key, int timeoutMs)
{
    QNetworkRequest req{QUrl(kFishBase + path)};
    req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
    req.setTransferTimeout(timeoutMs);
    return req;
}

QHttpPart textPart(const QString &name, const QString &value)
{
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QStringLiteral("form-data; name=\"%1\"").arg(name));
    part.setBody(value.toUtf8());
    return part;
}

} // namespace

std::shared_ptr<Transcript> transcriptFromScribe(QByteArrayView json, const QString &model)
{
    const auto response = drift::json::readTolerant<wire::ScribeResponse>(json);
    if (!response)
        return nullptr;
    auto t = std::make_shared<Transcript>();
    t->engine = QStringLiteral("elevenlabs:") + model;
    t->language = response->language_code.value_or(QString());
    t->createdAt = QDateTime::currentDateTimeUtc();
    t->wordTimingsAligned = true;
    QHash<QString, int> speakerIndex;
    for (const wire::ScribeWord &o : response->words) {
        if (!o.start || !o.end)
            continue;
        TranscriptWord w;
        w.text = o.text;
        w.startUs = secondsToUs(*o.start);
        w.endUs = std::max(w.startUs, secondsToUs(*o.end));
        const QString &type = o.type;
        if (type == QLatin1String("spacing"))
            w.type = TranscriptTokenType::Spacing;
        else if (type == QLatin1String("audio_event"))
            w.type = TranscriptTokenType::AudioEvent;
        else
            w.type = isFillerWord(w.text) ? TranscriptTokenType::Filler : TranscriptTokenType::Word;
        if (o.logprob)
            w.confidence = static_cast<float>(std::exp(*o.logprob));
        const QString speaker = o.speaker_id.value_or(QString());
        if (!speaker.isEmpty()) {
            if (!speakerIndex.contains(speaker)) {
                speakerIndex.insert(speaker, speakerIndex.size());
                const int n = speakerIndex.size();
                t->speakers.append({QStringLiteral("S%1").arg(n), QStringLiteral("Speaker %1").arg(n)});
            }
            w.speaker = static_cast<qint16>(speakerIndex.value(speaker));
        }
        t->words.append(w);
    }
    std::stable_sort(t->words.begin(), t->words.end(),
                     [](const TranscriptWord &a, const TranscriptWord &b) { return a.startUs < b.startUs; });
    t->diarized = !speakerIndex.isEmpty();
    return t;
}

namespace elevenlabs {

std::shared_ptr<Transcript> speechToText(const QString &key, const QString &model, const QString &audioPath,
                                         const QString &language, bool diarize, int numSpeakers,
                                         const QStringList &keyterms, const CancelFn &cancel,
                                         const ProgressFn &uploadProgress, CloudError *error)
{
    QFile file(audioPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = {QStringLiteral("bad_args"), QStringLiteral("Could not read audio file: %1").arg(audioPath)};
        return nullptr;
    }
    const Response r = run(
        [&](QNetworkAccessManager &nam) {
            auto *multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
            multi->append(textPart(QStringLiteral("model_id"), model));
            multi->append(textPart(QStringLiteral("timestamps_granularity"), QStringLiteral("word")));
            multi->append(textPart(QStringLiteral("tag_audio_events"), QStringLiteral("true")));
            multi->append(textPart(QStringLiteral("diarize"), diarize ? QStringLiteral("true") : QStringLiteral("false")));
            if (!language.isEmpty())
                multi->append(textPart(QStringLiteral("language_code"), language));
            if (numSpeakers > 0)
                multi->append(textPart(QStringLiteral("num_speakers"), QString::number(qMin(numSpeakers, 32))));
            for (const QString &term : keyterms)
                multi->append(textPart(QStringLiteral("keyterms"), term));
            QHttpPart filePart;
            filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                               QStringLiteral("form-data; name=\"file\"; filename=\"audio.flac\""));
            filePart.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("audio/flac"));
            file.seek(0);
            filePart.setBodyDevice(&file);
            multi->append(filePart);
            QNetworkReply *reply = nam.post(elevenRequest(QStringLiteral("/v1/speech-to-text"), key, 60 * 60 * 1000), multi);
            multi->setParent(reply);
            return reply;
        },
        60 * 60 * 1000, cancel, uploadProgress, error);
    if (error && error->isError())
        return nullptr;
    auto transcript = transcriptFromScribe(r.body, model);
    if (!transcript && error)
        *error = {QStringLiteral("provider_error"), QStringLiteral("ElevenLabs returned a response that could not be read")};
    return transcript;
}

QByteArray textToSpeech(const QString &key, const QString &voice, const QString &model, const QString &text,
                        const QJsonObject &voiceSettings, const QString &language, const CancelFn &cancel,
                        CloudError *error)
{
    wire::ElevenSpeechBody body{text, model, {}, {}};
    if (!voiceSettings.isEmpty())
        body.voice_settings = voiceSettings.toVariantMap();
    if (!language.isEmpty())
        body.language_code = language;
    const QByteArray payload = drift::json::write(body);
    const Response r = run(
        [&](QNetworkAccessManager &nam) {
            QNetworkRequest req = elevenRequest(
                QStringLiteral("/v1/text-to-speech/%1?output_format=mp3_44100_128").arg(voice), key, 5 * 60 * 1000);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            return nam.post(req, payload);
        },
        5 * 60 * 1000, cancel, {}, error);
    return error && error->isError() ? QByteArray() : r.body;
}

QByteArray soundEffect(const QString &key, const QString &prompt, double durationSeconds,
                       double promptInfluence, bool loop, const CancelFn &cancel, CloudError *error)
{
    wire::ElevenSoundBody body{prompt, qBound(0.0, promptInfluence, 1.0), {}, {}};
    if (durationSeconds > 0)
        body.duration_seconds = qBound(0.5, durationSeconds, 30.0);
    if (loop)
        body.loop = true;
    const QByteArray payload = drift::json::write(body);
    const Response r = run(
        [&](QNetworkAccessManager &nam) {
            QNetworkRequest req =
                elevenRequest(QStringLiteral("/v1/sound-generation?output_format=mp3_44100_128"), key, 5 * 60 * 1000);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            return nam.post(req, payload);
        },
        5 * 60 * 1000, cancel, {}, error);
    return error && error->isError() ? QByteArray() : r.body;
}

QJsonObject voices(const QString &key, const QString &search, const QString &pageToken, int limit,
                   CloudError *error)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("page_size"), QString::number(qBound(1, limit, 100)));
    if (!search.isEmpty())
        q.addQueryItem(QStringLiteral("search"), search);
    if (!pageToken.isEmpty())
        q.addQueryItem(QStringLiteral("next_page_token"), pageToken);
    const Response r = run(
        [&](QNetworkAccessManager &nam) {
            return nam.get(elevenRequest(QStringLiteral("/v2/voices?") + q.toString(QUrl::FullyEncoded), key, 30000));
        },
        30000, {}, {}, error);
    if (error && error->isError())
        return {};
    const auto parsed = drift::json::readTolerant<wire::ElevenVoices>(r.body);
    if (!parsed) {
        if (error)
            *error = {QStringLiteral("provider_error"), QStringLiteral("ElevenLabs returned a voice list that could not be read")};
        return {};
    }
    QJsonArray list;
    for (const wire::ElevenVoice &voice : parsed->voices) {
        QJsonObject entry;
        if (voice.voice_id)
            entry.insert(QStringLiteral("id"), *voice.voice_id);
        if (voice.name)
            entry.insert(QStringLiteral("name"), *voice.name);
        if (voice.category)
            entry.insert(QStringLiteral("category"), *voice.category);
        if (voice.labels)
            entry.insert(QStringLiteral("labels"), QJsonObject::fromVariantMap(*voice.labels));
        if (voice.preview_url)
            entry.insert(QStringLiteral("preview_url"), *voice.preview_url);
        list.append(entry);
    }
    QJsonObject out{{QStringLiteral("voices"), list}};
    if (parsed->has_more && parsed->next_page_token)
        out.insert(QStringLiteral("next"), *parsed->next_page_token);
    return out;
}

bool checkKey(const QString &key, CloudError *error)
{
    run([&](QNetworkAccessManager &nam) { return nam.get(elevenRequest(QStringLiteral("/v1/user"), key, 20000)); },
        20000, {}, {}, error);
    return !(error && error->isError());
}

} // namespace elevenlabs

namespace fish {

QByteArray textToSpeech(const QString &key, const QString &model, const QString &voice, const QString &text,
                        double speed, const CancelFn &cancel, CloudError *error)
{
    wire::FishSpeechBody body{text, QStringLiteral("mp3"), 128, true, {}, {}};
    if (!voice.isEmpty())
        body.reference_id = voice;
    if (speed > 0 && !qFuzzyCompare(speed, 1.0))
        body.prosody = wire::FishProsody{qBound(0.5, speed, 2.0)};
    const QByteArray payload = drift::json::write(body);
    const Response r = run(
        [&](QNetworkAccessManager &nam) {
            QNetworkRequest req = fishRequest(QStringLiteral("/v1/tts"), key, 5 * 60 * 1000);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            if (!model.isEmpty())
                req.setRawHeader("model", model.toUtf8());
            return nam.post(req, payload);
        },
        5 * 60 * 1000, cancel, {}, error);
    return error && error->isError() ? QByteArray() : r.body;
}

QJsonObject voices(const QString &key, const QString &search, bool mine, int page, int limit, CloudError *error)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("page_size"), QString::number(qBound(1, limit, 100)));
    q.addQueryItem(QStringLiteral("page_number"), QString::number(qMax(1, page)));
    if (!search.isEmpty())
        q.addQueryItem(QStringLiteral("title"), search);
    if (mine)
        q.addQueryItem(QStringLiteral("self"), QStringLiteral("true"));
    const Response r = run(
        [&](QNetworkAccessManager &nam) {
            return nam.get(fishRequest(QStringLiteral("/model?") + q.toString(QUrl::FullyEncoded), key, 30000));
        },
        30000, {}, {}, error);
    if (error && error->isError())
        return {};
    const auto parsed = drift::json::readTolerant<wire::FishVoices>(r.body);
    if (!parsed) {
        if (error)
            *error = {QStringLiteral("provider_error"), QStringLiteral("Fish Audio returned a voice list that could not be read")};
        return {};
    }
    const auto strings = [](const std::vector<QString> &values) {
        QJsonArray array;
        for (const QString &value : values)
            array.append(value);
        return array;
    };
    QJsonArray list;
    for (const wire::FishVoice &voice : parsed->items) {
        if (voice.type.value_or(QString()) != QLatin1String("tts"))
            continue;
        QJsonObject entry;
        if (voice._id)
            entry.insert(QStringLiteral("id"), *voice._id);
        if (voice.title)
            entry.insert(QStringLiteral("name"), *voice.title);
        if (voice.languages)
            entry.insert(QStringLiteral("languages"), strings(*voice.languages));
        if (voice.tags)
            entry.insert(QStringLiteral("tags"), strings(*voice.tags));
        list.append(entry);
    }
    QJsonObject out{{QStringLiteral("voices"), list}};
    if (parsed->total)
        out.insert(QStringLiteral("total"), *parsed->total);
    if (parsed->has_more || page * limit < parsed->total.value_or(0))
        out.insert(QStringLiteral("next"), page + 1);
    return out;
}

bool checkKey(const QString &key, CloudError *error)
{
    voices(key, {}, true, 1, 1, error);
    return !(error && error->isError());
}

} // namespace fish

} // namespace drift::cloud

#include "moc_CloudProviders.cpp"

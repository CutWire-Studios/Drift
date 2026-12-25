#include "app/farm/RenderJob.h"

#include "core/base/Json.h"

namespace drift::farm {

QString jobStateName(JobState state)
{
    switch (state) {
    case JobState::Held: return QStringLiteral("held");
    case JobState::Queued: return QStringLiteral("queued");
    case JobState::Running: return QStringLiteral("running");
    case JobState::Done: return QStringLiteral("done");
    case JobState::Failed: return QStringLiteral("failed");
    case JobState::Cancelled: return QStringLiteral("cancelled");
    }
    return QStringLiteral("held");
}

namespace stored {

struct Job
{
    QString id;
    QString name;
    QString projectPath;
    QVariantMap settings;
    QString output;
    JobTarget target = JobTarget::Local;
    JobState state = JobState::Held;
    double progress = 0.0;
    QString error;
    QStringList log;
    QDateTime created;
    QDateTime started;
    QDateTime finished;
    QVariantMap source;
};

} // namespace stored

} // namespace drift::farm

template <>
struct glz::meta<drift::farm::JobTarget>
{
    using enum drift::farm::JobTarget;
    static constexpr auto value = glz::enumerate("local", Local, "farm", Farm);
};

template <>
struct glz::meta<drift::farm::JobState>
{
    using enum drift::farm::JobState;
    static constexpr auto value = glz::enumerate("held", Held, "queued", Queued, "running", Running, "done", Done,
                                                 "failed", Failed, "cancelled", Cancelled);
};

namespace drift::farm {

QByteArray writeJobs(const QList<RenderJob> &jobs)
{
    QList<stored::Job> out;
    out.reserve(jobs.size());
    for (const RenderJob &job : jobs) {
        out.append({job.id, job.name, job.projectPath, job.settings, job.output, job.target, job.state, job.progress,
                    job.error, job.log, job.created, job.started, job.finished, job.source.toVariantMap()});
    }
    return drift::json::write(out);
}

Expected<QList<RenderJob>> readJobs(QByteArrayView json)
{
    const auto in = drift::json::read<QList<stored::Job>>(json);
    if (!in)
        return std::unexpected(in.error());
    QList<RenderJob> jobs;
    jobs.reserve(in->size());
    for (const stored::Job &s : *in) {
        RenderJob job;
        job.id = s.id;
        job.name = s.name;
        job.projectPath = s.projectPath;
        job.settings = s.settings;
        job.output = s.output;
        job.target = s.target;
        job.state = s.state;
        job.progress = s.progress;
        job.error = s.error;
        job.log = s.log;
        job.created = s.created.toLocalTime();
        job.started = s.started.toLocalTime();
        job.finished = s.finished.toLocalTime();
        job.source = QJsonObject::fromVariantMap(s.source);
        jobs.append(job);
    }
    return jobs;
}

void RenderJob::appendLog(const QString &line)
{
    log.append(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss ")) + line);
    while (log.size() > 200)
        log.removeFirst();
}

} // namespace drift::farm

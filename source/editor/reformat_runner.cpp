/**
 * @file editor/reformat_runner.cpp
 * @brief Implementation of the reformat task runner.
 */
#include "editor/reformat_runner.h"

#include <QThread>
#include <QTimer>

#include <memory>

namespace ts_ide
{

c_reformat_runner::c_reformat_runner(QObject* parent) : QObject(parent) {}

void c_reformat_runner::start(const QStringList& files, prepare_t prepare, apply_t apply)
{
    m_files = files;
    m_index = -1;
    m_canceled = false;
    m_prepare = std::move(prepare);
    m_apply = std::move(apply);
    QTimer::singleShot(0, this, &c_reformat_runner::next);
}

void c_reformat_runner::cancel()
{
    m_canceled = true;
}

void c_reformat_runner::next()
{
    while (true)
    {
        ++m_index;
        if (m_canceled || m_index >= m_files.size())
        {
            emit finished(m_canceled);
            return;
        }
        const QString path = m_files.at(m_index);
        emit file_started(m_index, static_cast<int>(m_files.size()), path);
        auto job = std::make_shared<reformat_job_t>();
        job->path = path;
        if (!m_prepare(path, *job))
        {
            continue;
        }
        auto result = std::make_shared<format_result_t>();
        QThread* worker = QThread::create([job, result]()
                                          { *result = c_code_formatter::format(job->path, job->text, job->request); });
        connect(worker, &QThread::finished, this,
                [this, worker, job, result]()
                {
                    worker->deleteLater();
                    m_apply(*job, *result);
                    next();
                });
        worker->start();
        return;
    }
}

} // namespace ts_ide

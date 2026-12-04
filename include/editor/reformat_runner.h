/**
 * @file editor/reformat_runner.h
 * @brief Runs the formatter over a list of files off the UI thread, one file at a time, with cancellation.
 */
#pragma once

#include "editor/code_formatter.h"

#include <QObject>
#include <QStringList>

#include <functional>

namespace ts_ide
{

/**
 * @brief One file to format.
 */
struct reformat_job_t
{
    QString path;             ///< Absolute file path.
    QString text;             ///< Text before formatting.
    format_request_t request; ///< Formatter request.
};

/**
 * @brief Drives a reformat task like the reference's AbstractLayoutCodeProcessor.ProcessingTask.
 *
 * The files are processed in order. For each file the prepare callback runs on the UI thread (it reads the text,
 * computes the VCS changed lines and may skip the file), the formatter runs in a worker thread, and the apply
 * callback writes the result back on the UI thread. A cancel request is honoured between files, as the reference
 * checks the indicator before each file.
 */
class c_reformat_runner : public QObject
{
    Q_OBJECT

public:
    /// Prepares a job on the UI thread; returns false to skip the file.
    using prepare_t = std::function<bool(const QString& path, reformat_job_t& job)>;
    /// Applies a formatter result on the UI thread.
    using apply_t = std::function<void(const reformat_job_t& job, const format_result_t& result)>;

    /**
     * @brief Creates an idle runner.
     * @param parent Owner.
     */
    explicit c_reformat_runner(QObject* parent = nullptr);

    /**
     * @brief Starts processing; returns immediately.
     * @param files   Files in processing order.
     * @param prepare Job preparation callback.
     * @param apply   Result callback.
     */
    void start(const QStringList& files, prepare_t prepare, apply_t apply);

    /** @brief Requests cancellation; the file being formatted finishes first. */
    void cancel();

    /**
     * @brief Returns whether cancellation was requested.
     * @return True after cancel().
     */
    bool is_canceled() const { return m_canceled; }

signals:
    /**
     * @brief Processing of a file begins.
     * @param index 0-based file index.
     * @param total Number of files.
     * @param path  File path.
     */
    void file_started(int index, int total, const QString& path);

    /**
     * @brief All files are processed or the task was canceled.
     * @param canceled True if cancellation stopped the task.
     */
    void finished(bool canceled);

private:
    QStringList m_files;     ///< Files to process.
    int m_index = -1;        ///< Index of the current file.
    bool m_canceled = false; ///< True after cancel().
    prepare_t m_prepare;     ///< Job preparation callback.
    apply_t m_apply;         ///< Result callback.

    /** @brief Continues with the next file or finishes. */
    void next();
};

} // namespace ts_ide

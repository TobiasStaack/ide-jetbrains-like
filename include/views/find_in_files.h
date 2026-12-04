/**
 * @file views/find_in_files.h
 * @brief The reference "Find in Files" / "Replace in Files" popup: search options, scope tabs, file mask, result
 *        list and preview pane.
 */
#pragma once

#include <QFrame>
#include <QRegularExpression>

#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QToolButton;
class QTreeWidget;

namespace ts_ide
{

/**
 * @brief Scope tabs of the popup.
 */
enum class e_find_scope
{
    project,   ///< All project files.
    directory, ///< Files below a chosen directory.
    open_files ///< Files open in editors.
};

/**
 * @brief One match.
 */
struct find_hit_t
{
    QString path;   ///< Absolute file path.
    int line = 0;   ///< 1-based line.
    int column = 0; ///< 0-based column of the match.
    int length = 0; ///< Match length.
    QString text;   ///< Line text.
};

/**
 * @brief Find / Replace in Files popup.
 */
class c_find_in_files : public QFrame
{
    Q_OBJECT

public:
    /**
     * @brief Creates the popup.
     * @param parent Window the popup is centred on.
     */
    explicit c_find_in_files(QWidget* parent);

    /**
     * @brief Shows the popup.
     * @param root       Project root.
     * @param replace    True for Replace in Files.
     * @param initial    Initial query (the editor selection).
     * @param open_files Files open in editors (the Open Files scope).
     */
    void popup(const QString& root, bool replace, const QString& initial, const QStringList& open_files);

    /**
     * @brief Sets a callback that returns the unsaved text of an open file (empty function = read from disk).
     * @param reader Returns true and fills the text if the file is open.
     */
    void set_document_reader(std::function<bool(const QString& path, QString& text)> reader);

    /**
     * @brief Runs the search synchronously with the current options (also used by the tests).
     * @return Matches.
     */
    QList<find_hit_t> search();

    /**
     * @brief Replaces every match of the current search in the files on disk or through the writer.
     * @return Number of replaced occurrences.
     */
    int replace_all();

    /**
     * @brief Sets a callback that writes new text into an open document instead of the file.
     * @param writer Returns true if the file was open and was updated.
     */
    void set_document_writer(std::function<bool(const QString& path, const QString& text)> writer);

    QLineEdit* query_field() const { return m_query; }     ///< Search field.
    QLineEdit* replace_field() const { return m_replace; } ///< Replace field.
    QLineEdit* mask_field() const { return m_mask; }       ///< File mask field.
    QToolButton* case_button() const { return m_case; }    ///< Match case toggle.
    QToolButton* words_button() const { return m_words; }  ///< Words toggle.
    QToolButton* regex_button() const { return m_regex; }  ///< Regex toggle.

signals:
    /**
     * @brief A result was opened.
     * @param path   File.
     * @param line   1-based line.
     * @param column 1-based column.
     */
    void open_requested(const QString& path, int line, int column);

protected:
    /**
     * @brief Handles Up/Down/Enter/Escape in the fields.
     * @param watched Watched object.
     * @param event   Event.
     * @return True if handled.
     */
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /** @brief Re-runs the search and fills the result list. */
    void update_results();

    /** @brief Shows the selected result in the preview pane. */
    void update_preview();

    /**
     * @brief Builds the regular expression of the current options.
     * @return Expression (invalid when the query is empty or malformed).
     */
    QRegularExpression pattern() const;

    /**
     * @brief Lists the files of the current scope that pass the mask.
     * @return Absolute paths.
     */
    QStringList candidate_files() const;

    /**
     * @brief Reads a file (through the document reader if it is open).
     * @param path File.
     * @return Text.
     */
    QString read(const QString& path) const;

    QString m_root;                                               ///< Project root.
    QStringList m_open_files;                                     ///< Open editor files.
    QLineEdit* m_query = nullptr;                                 ///< Search text.
    QLineEdit* m_replace = nullptr;                               ///< Replacement text.
    QWidget* m_replace_row = nullptr;                             ///< Replace row (hidden for Find).
    QToolButton* m_case = nullptr;                                ///< Match case.
    QToolButton* m_words = nullptr;                               ///< Words.
    QToolButton* m_regex = nullptr;                               ///< Regex.
    QCheckBox* m_mask_check = nullptr;                            ///< File mask enabled.
    QLineEdit* m_mask = nullptr;                                  ///< File mask.
    QButtonGroup* m_scopes = nullptr;                             ///< Scope tabs.
    QLineEdit* m_directory = nullptr;                             ///< Directory of the Directory scope.
    QLabel* m_title = nullptr;                                    ///< "Find in Files" / "Replace in Files".
    QLabel* m_count = nullptr;                                    ///< "N matches in M files".
    QTreeWidget* m_results = nullptr;                             ///< Results.
    QLabel* m_preview_path = nullptr;                             ///< Preview file name.
    QPlainTextEdit* m_preview = nullptr;                          ///< Preview pane.
    QPushButton* m_replace_all = nullptr;                         ///< "Replace All".
    QList<find_hit_t> m_hits;                                     ///< Current matches.
    std::function<bool(const QString&, QString&)> m_reader;       ///< Open document reader.
    std::function<bool(const QString&, const QString&)> m_writer; ///< Open document writer.
    class QTimer* m_debounce = nullptr;                           ///< Debounces typing.
};

} // namespace ts_ide

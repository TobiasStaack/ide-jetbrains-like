/**
 * @file dialogs/settings_pages_appearance.h
 * @brief "Appearance & Behavior" settings pages (Appearance, Accessibility, Menus and Toolbars, System Settings
 *        with its children, File Colors, Scopes, Notifications, Quick Lists, Required Plugins, Trusted Locations,
 *        Path Variables, Presentation Assistant) laid out like the reference.
 */
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>

class QCheckBox;

namespace ts_ide
{

class c_settings_dialog;
struct ide_settings_t;
struct settings_page_options_t;

/**
 * @brief Reads an IDE option stored by the settings pages (QSettings "ts-ide").
 * @param key      Key such as "system/confirm_exit".
 * @param fallback Default value (the reference default).
 * @return Stored value or @p fallback.
 */
QVariant ide_option(const QString& key, const QVariant& fallback = {});

/**
 * @brief Applies the "Use custom font" option of Appearance to the whole application (startup and Apply).
 */
void apply_custom_ui_font();

/**
 * @brief Builds and registers the Appearance & Behavior pages.
 *
 * Options the IDE implements are applied (status bar, tool window bars, autosave, custom UI font, smaller tree
 * indents, confirm on exit, reopen projects, default project directory); everything else is stored under
 * "appearance/…", "system/…" and "notifications/…" in QSettings.
 */
class c_appearance_pages : public QObject
{
    Q_OBJECT

public:
    /** @brief Factory for the dialog's core page options (apply emits the dialog's applied signal). */
    using options_factory_t = std::function<settings_page_options_t(bool project_level, QStringList keywords)>;

    /**
     * @brief Creates the pages.
     * @param settings Current core settings (status bar, tool window bars, autosave).
     * @param parent   QObject parent (the dialog).
     */
    c_appearance_pages(const ide_settings_t& settings, QObject* parent);

    /**
     * @brief Registers every page under "Appearance & Behavior".
     * @param dialog Settings dialog.
     * @param core   Factory for options whose apply also emits the dialog's core settings.
     */
    void register_pages(c_settings_dialog& dialog, const options_factory_t& core);

    /** @return "Show status bar" check box (core setting). */
    QCheckBox* status_bar() const { return m_status_bar; }
    /** @return "Show tool window bars" check box (core setting). */
    QCheckBox* tool_strips() const { return m_tool_strips; }
    /** @return "Save files when switching to a different application" check box (core autosave). */
    QCheckBox* autosave() const { return m_autosave; }

private:
    /** @brief Writes every option of the pages to QSettings and applies the implemented ones. */
    void save();

    QCheckBox* m_status_bar = nullptr;  ///< Core: status bar.
    QCheckBox* m_tool_strips = nullptr; ///< Core: tool window bars.
    QCheckBox* m_autosave = nullptr;    ///< Core: autosave on deactivation.
    QObject* m_store = nullptr;         ///< Holder of the key → widget bindings (children carry "ts_key").
    QList<QWidget*> m_pages;            ///< Created pages (searched for bound widgets on save).
};

} // namespace ts_ide

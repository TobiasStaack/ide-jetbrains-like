/**
 * @file dialogs/settings_pages_binder.h
 * @brief Private helper: binds settings widgets to QSettings keys (load on creation, save on apply).
 */
#pragma once

#include "dialogs/settings_dialog.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

namespace ts_ide::settings_pages
{

/**
 * @brief Collects widget ↔ QSettings key bindings of one page.
 *
 * Widgets are initialised from the store when bound; apply() writes every bound value back.
 * The dialog's generic snapshot handles change detection and "Revert changes".
 */
class c_settings_binder
{
public:
    static QSettings store() { return QSettings(QStringLiteral("ts-ide"), QStringLiteral("ts-ide")); }

    QCheckBox* check(QCheckBox* box, const QString& key, bool fallback)
    {
        auto load = [box, key, fallback]() { box->setChecked(store().value(key, fallback).toBool()); };
        load();
        m_loaders.push_back(load);
        m_values.push_back([box]() { return QString::number(box->isChecked()); });
        m_savers.push_back([box, key](QSettings& s) { s.setValue(key, box->isChecked()); });
        return box;
    }

    QLineEdit* text(QLineEdit* edit, const QString& key, const QString& fallback = {})
    {
        auto load = [edit, key, fallback]() { edit->setText(store().value(key, fallback).toString()); };
        load();
        m_loaders.push_back(load);
        m_values.push_back([edit]() { return edit->text(); });
        m_savers.push_back([edit, key](QSettings& s) { s.setValue(key, edit->text()); });
        return edit;
    }

    QSpinBox* number(QSpinBox* spin, const QString& key, int fallback)
    {
        auto load = [spin, key, fallback]() { spin->setValue(store().value(key, fallback).toInt()); };
        load();
        m_loaders.push_back(load);
        m_values.push_back([spin]() { return QString::number(spin->value()); });
        m_savers.push_back([spin, key](QSettings& s) { s.setValue(key, spin->value()); });
        return spin;
    }

    QDoubleSpinBox* real(QDoubleSpinBox* spin, const QString& key, double fallback)
    {
        auto load = [spin, key, fallback]() { spin->setValue(store().value(key, fallback).toDouble()); };
        load();
        m_loaders.push_back(load);
        m_values.push_back([spin]() { return QString::number(spin->value()); });
        m_savers.push_back([spin, key](QSettings& s) { s.setValue(key, spin->value()); });
        return spin;
    }

    QComboBox* combo(QComboBox* box, const QString& key, const QString& fallback)
    {
        auto load = [box, key, fallback]()
        {
            const QString value = store().value(key, fallback).toString();
            if (box->isEditable())
            {
                box->setCurrentText(value);
            }
            else
            {
                const int index = box->findText(value);
                box->setCurrentIndex(index >= 0 ? index : 0);
            }
        };
        load();
        m_loaders.push_back(load);
        m_values.push_back([box]() { return box->currentText(); });
        m_savers.push_back([box, key](QSettings& s) { s.setValue(key, box->currentText()); });
        return box;
    }

    /** @brief Radio group storing the index of the checked button. */
    void radios(const std::vector<QRadioButton*>& buttons, const QString& key, int fallback)
    {
        auto* group = new QButtonGroup(buttons.front());
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            group->addButton(buttons[i], static_cast<int>(i));
        }
        auto load = [group, key, fallback]()
        {
            QAbstractButton* button = group->button(store().value(key, fallback).toInt());
            if (button)
            {
                button->setChecked(true);
            }
        };
        load();
        m_loaders.push_back(load);
        m_values.push_back([group]() { return QString::number(group->checkedId()); });
        m_savers.push_back([group, key](QSettings& s) { s.setValue(key, qMax(0, group->checkedId())); });
    }

    /** @brief Adds a custom binding (saver, optional value getter for change detection, optional loader). */
    void on_apply(std::function<void(QSettings&)> saver, std::function<QString()> value = {},
                  std::function<void()> loader = {})
    {
        m_savers.push_back(std::move(saver));
        if (value)
        {
            m_values.push_back(std::move(value));
        }
        if (loader)
        {
            m_loaders.push_back(std::move(loader));
        }
    }

    /** @return Serialised bound values (change detection). */
    QString fingerprint() const
    {
        QStringList parts;
        for (const auto& value : m_values)
        {
            parts << value();
        }
        return parts.join(QChar(0x1f));
    }

    /** @brief Re-reads every bound widget from the store ("Revert changes"). */
    void revert() const
    {
        for (const auto& loader : m_loaders)
        {
            loader();
        }
    }

    void apply() const
    {
        QSettings s = store();
        for (const auto& saver : m_savers)
        {
            saver(s);
        }
    }

private:
    std::vector<std::function<void(QSettings&)>> m_savers;
    std::vector<std::function<QString()>> m_values;
    std::vector<std::function<void()>> m_loaders;
};

using binder_ptr = std::shared_ptr<c_settings_binder>;

/** @brief Page options wired to a binder (fingerprint / apply / revert). */
inline void bind_options(settings_page_options_t& options, const binder_ptr& binder)
{
    options.fingerprint = [binder]() { return binder->fingerprint(); };
    options.apply = [binder]() { binder->apply(); };
    options.revert = [binder]() { binder->revert(); };
}

} // namespace ts_ide::settings_pages

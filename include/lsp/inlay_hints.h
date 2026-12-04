/**
 * @file lsp/inlay_hints.h
 * @brief Parameter and type hints (the reference inlay hints) from textDocument/inlayHint, drawn through the
 *        editor's inline hint layer (editor_hooks_t::inline_hint_gaps / paint_inline_hints).
 */
#pragma once

#include <QObject>

namespace ts_ide
{

class c_code_editor;
class c_lsp_manager;

/**
 * @brief Requests inlay hints for attached editors and paints them.
 */
class c_inlay_hints : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Creates the controller and installs the editor hooks.
     * @param lsp    Language servers.
     * @param parent Owner.
     */
    c_inlay_hints(c_lsp_manager* lsp, QObject* parent);

    /**
     * @brief Starts showing hints in an editor (refreshed after edits).
     * @param editor Editor.
     */
    void attach(c_code_editor* editor);

    /**
     * @brief Tells whether hints are enabled (Editor | Inlay Hints | C/C++ "Enable Inlay Hints" and the default
     * visibility).
     * @return True if enabled.
     */
    static bool enabled();

private:
    c_lsp_manager* m_lsp; ///< Language servers.

    /**
     * @brief Requests the hints of an editor and stores them.
     * @param editor Editor.
     */
    void request(c_code_editor* editor);
};

} // namespace ts_ide

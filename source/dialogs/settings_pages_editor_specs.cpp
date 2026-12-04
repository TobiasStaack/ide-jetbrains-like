/**
 * @file dialogs/settings_pages_editor_specs.cpp
 * @brief Transcriptions of the reference Editor settings pages that are only stored (see settings_spec_page.h).
 *
 * Every line is transcribed from the reference 2026.3 screenshots (scratchpad/settings_ref). Combo boxes list
 * only the values visible in the captures; other values were not captured (popups were never opened).
 */
#include "dialogs/settings_pages_editor.h"

#include <QHash>

namespace ts_ide
{

namespace
{

/** @brief Page path (without "Editor|") → transcription. */
const QHash<QString, QString>& specs()
{
    static const QHash<QString, QString> map = {
        // 027 — Editor › General › Auto Import
        { QStringLiteral("General|Auto Import"), QStringLiteral(R"(## XML
[x] Show auto-import tooltip
## TypeScript / JavaScript
[x] Add JavaScript imports automatically
  -- Find more configuration options in Code Style
  [x] On code completion
  [x] With auto-import tooltip
[x] Add TypeScript imports automatically
  -- Find more configuration options in Code Style
  [x] On code completion
  [x] With auto-import tooltip
  [ ] Unambiguous imports on the fly ¦ ?
## Rust
[ ] Show import popup
[x] Import out-of-scope items on completion
[x] Insert imports on paste
Add crate dependencies on paste: ¦ <Ask>
[ ] Add unambiguous imports on the fly ¦ ?
Exclude from auto-import and completion:
table: Item or module ¦ Apply to ¦ Scope
row: std::borrow::Borrow ¦ Methods only ¦ IDE
row: std::borrow::BorrowMut ¦ Methods only ¦ IDE
row: core::borrow::Borrow ¦ Methods only ¦ IDE
row: core::borrow::BorrowMut ¦ Methods only ¦ IDE
-- Specify each path just as you would in a use declaration. Add ::* to a path if you want to disable auto-import for all items whose paths include the given prefix. When excluding traits, specify whether you want to disable auto-import only for trait methods or for the trait name too. Note that a use declaration overwrites these settings.
## Python
[ ] Show auto-import tooltip
Preferred import style:
  (o) from <module> import <name>
  ( ) import <module>.<name>)") },

        // 029 — Editor › General › Breadcrumbs
        { QStringLiteral("General|Breadcrumbs"), QStringLiteral(R"([x] Show breadcrumbs
  Placement: ¦ ( ) Top ¦ (o) Bottom
  Languages:
  grid 3: [x] C/C++ ¦ [x] CMake ¦ [ ] CSS ¦ [x] Devicetree ¦ [ ] HTML ¦ [ ] JavaScript ¦ [ ] JSON ¦ [ ] Less ¦ [ ] Markdown ¦ [ ] Python ¦ [ ] Rust ¦ [ ] Sass ¦ [ ] SCSS ¦ [ ] SQL ¦ [ ] TypeScript ¦ [ ] XHTML ¦ [ ] XML ¦ [ ] YAML
@Manage colors@)") },

        // 031 — Editor › General › Code Completion › Popup
        { QStringLiteral("General|Code Completion|Popup"), QStringLiteral(R"(text: Displays suggestions in a popup while typing, based on static analysis of the code
[x] Match case: ¦ (o) First letter only ¦ ( ) All letters
Automatically insert single suggestions for:
  [x] Basic Completion ¦ ~Ctrl+Space~
  [x] Type-Matching Completion ¦ ~Ctrl+Shift+Space~
[ ] Sort suggestions alphabetically
[x] Show suggestions as you type
  [ ] Insert selected suggestion by pressing space, dot, or other context-dependent keys
[x] Show the documentation popup in ¦ {500} ¦ ms
Automatically insert parentheses after completion: ¦ <Both opening and closing>
[x] Enter inserts suggestion even if completion popup is not focused (gray selection)
[x] Space inserts selected suggestion when completion popup is focused (blue selection)
[x] Show import items in basic completion
Behavior of import items: ¦ <Add '#include' in the .cpp file and show menu in the header file>
[x] Show free functions in member completion
[x] Add '#include' after completion of a member of an incomplete class
[x] Start a new statement after completing the current one
[ ] Show function signatures
## HTML
[x] Enable auto-popup of tag name code completion when typing in HTML text
## JavaScript
[ ] Only type-based completion
  -- Show fewer completion suggestions based on type information. May significantly improve performance.
[x] Suggest items with optional chaining for nullable types
[x] Expand method bodies in completion for overrides
Completion of names
[ ] Suggest variable and parameter names
[ ] Suggest names for class fields
[ ] Add type annotations for suggested parameter names
## Python
[x] Suggest importable names in basic completion ¦ ?
[x] Copy type annotations from stubs when overriding methods
## Parameter Info
[ ] Show parameter name hints on completion
[x] Show the parameter info popup in ¦ {1000} ¦ ms
[ ] Show full method signatures
## Rust
[x] Suggest out-of-scope items
[x] Highlight move errors in completion list
## SQL
Suggest objects from:
  ( ) The current search path only
  (o) The current scope
  ( ) All available schemas
Qualify object with:
  Database: ¦ <Always>
  Schema: ¦ <Always>
  Table/View: ¦ <Always>
  Table/view alias: ¦ <Always>
Qualify object in:
  Basic completion ¦ <On collisions>
  JOIN completion ¦ <Always>
  Refactoring ¦ <On collisions>
  Live templates ¦ <On collisions>
  Drag-n-Drop ¦ <On collisions>
JOIN clauses:
  [x] Use aliases in completion for JOIN
  [ ] Invert order of operands in auto-generated ON clause
  [x] Suggest non-strict foreign keys based on the name matching
Table aliases:
  [ ] Automatically add aliases when completing table names
  [x] Suggest alias names in completion after table names
  table: Table name ¦ Custom alias ; No custom aliases
Additional characters to accept completion: ¦ [[]])") },

        // 032 — Editor › General › Code Completion › Inline
        { QStringLiteral("General|Code Completion|Inline"), QStringLiteral(R"(text: Displays AI suggestions as inline gray text while typing ¦ ?
[x] Enable inline completion using language models:
  (o) Local
  ( ) Cloud and local ¦ @Go to activation@
  ( ) Cloud
  -- Configure a custom model in AI Assistant | Providers & API Keys
## Next Edit Suggestions
[ ] Enable next edit suggestions
  -- Available only with Cloud completion
  [ ] Preview instantly
    -- Show suggestions with fewer confirmation prompts
  [ ] Chain suggestions
    -- Automatically request another suggestion after accepting one
## Display Suggestions For
[x] C/C++
[ ] CSS-like ¦ @Download (100 MB)@
[ ] HTML ¦ @Download (100 MB)@
[ ] JavaScript / TypeScript ¦ @Download (100 MB)@
[ ] Python ¦ @Download (100 MB)@
[ ] Rust ¦ @Download (100 MB)@
## Behavior
[x] Enable multi-line suggestions
  -- If disabled, only single-line suggestions will be shown
[ ] Synchronize inline and popup completion
  -- When enabled, inline completions will be shown in the completion popup to avoid shortcut conflicts
Download models: ¦ <Ask before downloading>)") },

        // 033 — Editor › General › Code Folding
        { QStringLiteral("General|Code Folding"), QStringLiteral(R"([x] Show code folding arrows ¦ <On mouse hover>
  [ ] Show bottom arrows
Fold by default:
  ## General
  [x] File header
  [x] Imports
  [ ] Documentation comments
  [ ] Method bodies
  [ ] Custom folding regions
  ## C/C++
  [ ] Multiline comments
  [x] Conditionally non-compiled code
  [ ] Template parameters
  [ ] Lambdas
  [x] Space instead of new line before '{', if collapsed
  [x] Preprocessor regions
  ## JavaScript
  [ ] One-line functions in JavaScript and TypeScript
  [ ] Object literals
  [ ] Array literals
  [ ] XML literals
  ## JSON
  [x] Show key count in folded JSON
  [ ] Show the first key in folded JSON
    -- Always show the first key in a folded JSON object. Otherwise, "id" or "name" keys will be shown if present.
  ## LinkerScript
  [ ] Top level commands
  ## Markdown
  [x] Collapse front matter
  [x] Collapse links
  [ ] Collapse tables
  [ ] Collapse code fences
  [x] Collapse table of contents
  ## Python
  [ ] Long string literals
  [ ] Long collection literals
  [ ] Sequential comments
  [ ] Type annotations
    -- When unchecked, type annotations remain expanded on first "Collapse All" action
  ## Rust
  [x] One-line methods
  ## SQL
  [ ] Put underscores inside numeric literals (6-digit or longer)
  ## XML
  [ ] XML tags
  [x] HTML 'style' attribute
  [x] XML entities
  [x] Data URIs
  ## YAML
  [x] Limit folded keys and values to ¦ {20} ¦ characters)") },

        // 034 — Editor › General › Console
        { QStringLiteral("General|Console"), QStringLiteral(R"([ ] Use soft wraps in console
Console commands history size: ¦ {300}
[ ] Override console cycle buffer size (1024 KB) ¦ {1024} ¦ KB
Default Encoding: ¦ <<System Default: UTF-8>>
Fold console lines that contain:
table: - ; Fold nothing
Exceptions:
table: - ; No exceptions)") },

        // 036 — Editor › General › Gutter Icons (list continues below the captured viewports: TODO)
        { QStringLiteral("General|Gutter Icons"), QStringLiteral(R"([x] Show gutter icons
center: Air
[x] Code Notes in Diffs
[ ] Code Notes in Source Files
center: Common
[x] Color preview
[x] Documentation comments in-place rendering
[x] LSP Overridden and Implemented Declarations
[x] Run line marker
center: Database Tools and SQL
[x] Recursive call
center: Dev Containers
[x] Add Modified Settings from IDE
center: Devicetree
[x] Overriding property
center: Docker
[x] Version control ignored directories
center: GitHub
[x] Action color
[x] Action icon
center: HTTP Client
[x] HTTP Client line markers
[x] HTTP response diff
[x] Run HTTP Request
[x] Set certificate passphrase
center: JavaScript and TypeScript
[x] Implemented
[x] Implementing
[x] JavaScript source
[x] Overridden
[x] Overriding
[x] Recursive call
center: Markdown
[x] Alerts
[x] Configure HTML image
[x] Configure Markdown image
[x] Install Mermaid plugin
[x] Install PlantUML
center: Natural Languages
[x] AI agent specifications analysis
center: Rust
[x] Axum route handler
[x] Generated TypeScript declarations
[x] Implemented item
[x] Implementing item
[x] Macro expansion
[x] Open documentation
[x] Open documentation (TOML)
[x] Open macro tester dialog
[x] Overriding item
[x] Recursive call)") },

        // 038 — Editor › General › Smart Keys
        { QStringLiteral("General|Smart Keys"), QStringLiteral(R"([x] Home moves caret to first non-whitespace character
[x] End on blank line moves caret to indent position
[x] Insert paired brackets (), [], {}, <>
[x] Insert pair quote
[x] Reformat block on typing '}'
[ ] Use "CamelHumps" words
[x] Honor "CamelHumps" words settings when selecting on double click
[x] Surround selection on typing quote or brace
[x] Add multiple carets on double Ctrl with arrow keys
[x] Jump outside closing bracket/quote with Tab when typing
## Enter
[x] Smart indent
[x] Insert pair '}'
[x] Close block comment
[x] Insert documentation comment stub
Unindent on Backspace: ¦ <To proper indent position>
Reformat on paste: ¦ <Indent each line>
[ ] Reformat again to remove custom line breaks)") },

        // 039–048 — Editor › General › Smart Keys children
        { QStringLiteral("General|Smart Keys|YAML"), QStringLiteral(R"([x] Auto expand key sequences upon paste)") },
        { QStringLiteral("General|Smart Keys|JSON"), QStringLiteral(R"([x] Insert missing comma on Enter
[x] Insert missing comma after matching braces and quotes
[x] Automatically manage commas when pasting JSON fragments
[x] Escape text on paste in string literals
[x] Automatically add quotes to property names when typing ':'
[x] Automatically add whitespace when typing ':' after property names
[ ] Automatically move ':' after the property name if typed inside quotes
[ ] Automatically move comma after the property value or array element if inside quotes)") },
        { QStringLiteral("General|Smart Keys|Markdown"), QStringLiteral(R"(## Tables
[ ] Reformat table when typing
[x] Insert HTML line break ('<br/>') instead of new line inside table cells
[x] Use Shift+Enter to insert new table row
[x] Use Tab/Shift+Tab to navigate table cells
## Lists
[x] Adjust indentation on type
[x] Use smart Enter and Backspace
[ ] Renumber list when typing
List numerating: ¦ <Sequentially>
## Other
[x] Insert links to images or files on drag-and-drop
Emphasis style
  (o) Asterisks: *italic*, **bold**
  ( ) Underscores: _italic_, __bold__)") },
        { QStringLiteral("General|Smart Keys|Rust"), QStringLiteral(R"(## Rust
[x] Insert paired hash '#' signs for raw strings)") },
        { QStringLiteral("General|Smart Keys|HTML/CSS"), QStringLiteral(R"(## XML/HTML
[x] Insert closing tag on tag completion
[x] Insert required attributes on tag completion
[x] Insert required subtags on tag completion
[x] Start attribute on tag completion
[x] Add quotes for attribute value on typing '=' and attribute completion
[x] Auto-close tag on typing '</'
[x] Simultaneous '<tag></tag>' editing
## CSS
[x] Select whole CSS identifiers on double click)") },
        { QStringLiteral("General|Smart Keys|JavaScript"), QStringLiteral(R"([x] Automatically replace string literal with template string on typing '${'
[ ] Start template string interpolation on typing '$'
[x] Escape text on paste in string literals
[x] Close HTML single tags when pasting code into JSX files
[x] Escape JSDoc leading asterisks on copy and paste)") },
        { QStringLiteral("General|Smart Keys|React"), QStringLiteral(R"([x] Convert HTML attribute names when pasting code into React JSX files)") },
        { QStringLiteral("General|Smart Keys|SQL"), QStringLiteral(R"([x] Insert string concatenation on Enter
[x] Close code blocks on Enter)") },
        { QStringLiteral("General|Smart Keys|C/C++"), QStringLiteral(R"(text: Note that the Auto-format on semicolon and Auto-format on closing brace options do not apply
[x] Reindent on closing brace
[x] Generate documentation comments
[ ] Insert '*/' after '/*')") },
        { QStringLiteral("General|Smart Keys|Python"), QStringLiteral(R"([ ] Smart indent pasted lines
[x] Use parentheses instead of backslashes for breaking lines
[x] Insert 'self' when defining a method
[ ] Insert type placeholders in the documentation comment stub)") },

        // 049 — Editor › General › Sticky Lines
        { QStringLiteral("General|Sticky Lines"), QStringLiteral(R"([x] Show sticky lines while scrolling
  Maximum number of lines: ¦ {5}
  Languages:
  grid 3: [x] C/C++ ¦ [x] CMake ¦ [x] CSS ¦ [x] Devicetree ¦ [x] HTML ¦ [x] JavaScript ¦ [x] JSON ¦ [x] Less ¦ [x] Markdown ¦ [x] Python ¦ [x] Rust ¦ [x] Sass ¦ [x] SCSS ¦ [x] SQL ¦ [x] TypeScript ¦ [x] XHTML ¦ [x] XML ¦ [x] YAML
@Manage colors@)") },

        // 050 — Editor › Code Editing
        { QStringLiteral("Code Editing"), QStringLiteral(R"(## Highlight on Caret Movement
[x] Matched brace
[ ] Current scope
[x] Usages of element at caret
## Quick Documentation
[x] Show quick documentation on hover
## Refactorings
Specify refactoring options:
  (o) In the editor
  ( ) In modal dialogs
[x] Preselect current symbol name for Rename refactoring
[x] Show inline dialog for local variables
## Error Highlighting
Error stripe mark min height: ¦ {2} ¦ pixels
Autoreparse delay: ¦ {300} ¦ milliseconds
The 'Next Error' action goes through: ¦ <The problems with the highest priority>
## Editor Tooltips
Tooltip delay: ¦ {500} ¦ milliseconds)") },

        // 145 — Editor › File Encodings
        { QStringLiteral("File Encodings"), QStringLiteral(R"(Global Encoding: ¦ <UTF-8>
Project Encoding: ¦ <<System Default: UTF-8>>
table: Path ¦ Encoding ; Encodings are not configured
-- Add the path to a file or directory and select the encoding TS IDE should use. Files and directories inherit the encoding from the parent directory or from the Project Encoding. Built-in file encodings in JSP, HTML, and XML files override these settings.
Default encoding for properties files: ¦ <<Properties Default: UTF-8>>
  [ ] Transparent native-to-ascii conversion
Create UTF-8 files: ¦ <with NO BOM>
  -- TS IDE will NOT add UTF-8 BOM to every created file in UTF-8 encoding)") },

        // 147–149 — Editor › Copyright
        { QStringLiteral("Copyright"), QStringLiteral(R"(Default project copyright: ¦ <No copyright>
table: Scope ¦ Copyright ; Nothing to show
@Select Scopes to add new scopes or modify existing ones@)") },
        { QStringLiteral("Copyright|Copyright Profiles"), QStringLiteral(R"(table: - ; No copyright profiles added.
text: Select a profile to view or edit its details here)") },

        // 168–174 — Editor › Inlay Hints › C/C++
        { QStringLiteral("Inlay Hints|C/C++"), QStringLiteral(R"([x] Enable Inlay Hints
[x] Reserve double-press-and-hold of the Ctrl key for Push-To-Hint
  -- If you choose Push-to-Hint visibility mode, you can press the Ctrl key twice and hold it to view Inlay Hints
Default visibility: ¦ <*Show Always|Push-to-Hint|Never>)") },
        { QStringLiteral("Inlay Hints|C/C++|Aggregate Initialization"), QStringLiteral(R"(text: You can set the default visibility of Inlay Hints on the Editor | Inlay Hints settings page.
## Element names in aggregate initialization
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
[x] Hide if the intention of the argument is clear from usage
## Element indices in array initialization
Visibility: ¦ <Default (Show Always)|Show Always|*Push-to-Hint|Never>
## Element indices in std::initializer_list
Visibility: ¦ <Default (Show Always)|Show Always|*Push-to-Hint|Never>
text: No aggregate initialization hints will be shown for classes matching any of the following patterns:
table: - ;
row: std::array)") },
        { QStringLiteral("Inlay Hints|C/C++|Other"), QStringLiteral(R"(text: You can set the default visibility of Inlay Hints on the Editor | Inlay Hints settings page.
## Namespace name hints
text: Show the namespace name after the closing namespace bracket
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
## Preprocessor directive hints
text: Show the matching preprocessor directive
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
## Reference hints
text: Show function arguments passed by non-const reference
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>)") },
        { QStringLiteral("Inlay Hints|C/C++|Parameter Name Hints"), QStringLiteral(R"(text: You can set the default visibility of Inlay Hints on the Editor | Inlay Hints settings page.
Visibility for function parameters: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
Visibility for macro parameters: ¦ <Default (Show Always)|Show Always|*Push-to-Hint|Never>
[x] Hide for non-literals
  [x] Show for method invocations
  [x] Show for lambda expressions and anonymous methods
  [x] Show for unclear object creation expressions
  [x] Show for constants and enumeration members
  [x] Show for non-literals in case of multiple parameters with the same type
[x] Hide for builder-like methods
[x] Hide if method parameters only differ by numbered suffix
[x] Hide if intention of first parameter is clear from method name
[x] Hide if intention of argument is clear from usage
[x] Show Inlay Hints in dependent C++ code (might affect performance when enabled)
text: No parameter name hints will be shown for methods or parameters matching any of these patterns:
table: - ; Nothing to show)") },
        { QStringLiteral("Inlay Hints|C/C++|Type Conversion Hints"), QStringLiteral(R"(text: You can set the default visibility of Inlay Hints on the Editor | Inlay Hints settings page.
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
[x] Show type conversion hints as icons
Show type conversions hints for:
[x] Non-trivial copy constructors
[x] Non-special constructors and aggregate initialization
[x] Conversion operators
[ ] Standard conversions
  [ ] Numeric
  [ ] Boolean
  [ ] C++/CLI boxing
  [ ] HLSL conversions
text: No type conversion hints will be shown for classes matching any of the following patterns:
table: - ;
row: std::basic_string_view
row: std::shared_ptr
row: std::span
row: std::unique_ptr)") },
        { QStringLiteral("Inlay Hints|C/C++|Type Name Hints"), QStringLiteral(R"(text: You can set the default visibility of Inlay Hints on the Editor | Inlay Hints settings page.
## General
[x] Use compact type name presentation
[x] Hide if the type name is evident from the variable name
[x] Show type name hints in dependent C++ code (might affect performance when enabled)
## Function return type after function calls
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
[x] Hide for single function calls and one-line function call chains
[x] Hide for the last function call when the hint is irrelevant
[x] Join hints for sequences of function calls with the same return type
  Mode: ¦ <Show hint for last invocation in sequence>
## Implicitly typed variables
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
[x] Hide if the type of the variable is evident
## Function return type in function declarations
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>
## Lambda return types
Visibility: ¦ <*Default (Show Always)|Show Always|Push-to-Hint|Never>)") },

        // 176–179 — Editor › Emmet
        { QStringLiteral("Emmet"), QStringLiteral(R"(Expand abbreviation with ¦ <Tab>)") },
        { QStringLiteral("Emmet|HTML"), QStringLiteral(R"([x] Enable XML/HTML Emmet
[ ] Enable abbreviation preview
[x] Enable automatic URL recognition while wrapping text with <a> tag
[ ] Add edit point at the end of template
## BEM
Element separator in class names: ¦ {__}
Modifier separator in class names: ¦ {_}
Short element prefix: ¦ {-}
## Filters enabled by default
[ ] XSL tuning
[ ] Comment tags
[ ] Escape
[ ] Single line
[ ] BEM
[ ] Trim line markers)") },
        { QStringLiteral("Emmet|JSX"), QStringLiteral(R"([x] Enable JSX Emmet)") },
        // TODO: the vendor prefix table continues far below the captured viewport (12 screenshots, not transcribed).
        { QStringLiteral("Emmet|CSS"), QStringLiteral(R"([x] Enable CSS Emmet
[ ] Enable fuzzy search among CSS abbreviations
[ ] Enable expansion of unknown properties ('unknown' to 'unknown: ;')
[x] Auto insert css vendor prefixes
table: Property ¦ -webkit ¦ -moz ¦ -ms ¦ -o ¦ -khtml)") },

        // 182, 184 — Editor › Live Templates
        { QStringLiteral("Live Templates"), QStringLiteral(R"(@C/C++@
@Other Languages@)") },

        // 186–188 — Editor › Natural Languages
        { QStringLiteral("Natural Languages"), QStringLiteral(R"(Languages:
table: - ;
row: English (USA)
@Configure 'Proofreading' inspections...@
[ ] Download language updates automatically
[ ] Automatically fix simple issues as you type (e.g., convert hyphens to dashes)
[ ] Use Oxford Spelling for British English
[ ] Enable AI agent specification analysis
  -- Find contradictions, ambiguities, gaps, and other specification issues. This analysis may consume AI credits.)") },
        // TODO: "Grammar and Style" was still loading when captured.
        { QStringLiteral("Natural Languages|Grammar and Style"), QStringLiteral(R"(text: Loading...)") },
        { QStringLiteral("Natural Languages|Spelling"), QStringLiteral(R"([ ] Use single dictionary for saving words: ¦ <project-level>
Custom dictionaries (plain text word lists, hunspell):
table: - ;
row: Application-level dictionary [built-in]
row: Project-level dictionary [built-in]
Accepted words:
table: - ; No words added
@Configure 'Spelling' inspection...@)") },

        // 189 — Editor › Reader Mode
        { QStringLiteral("Reader Mode"), QStringLiteral(R"([x] Enable Reader mode
  -- Available for library and read-only files. Makes the code convenient to read using the options below.
  Show in Reader mode:
    [x] Rendered documentation comments
    [x] Error and warning highlighting, inspection widget
    [ ] Font ligatures
    [ ] Increased line height ¦ ~Increased by 1.2~
  [ ] Format code according to preferred style
    (o) Use active scheme: Default
    ( ) Choose scheme: ¦ <Default IDE>)") },

        // 191 — Editor › TODO
        { QStringLiteral("TODO"), QStringLiteral(R"([x] Treat indented text on the following lines as part of the same TODO
Patterns:
table: Icon ¦ Case Sensitive ¦ Pattern ;
row:  ¦  ¦ \btodo\b.*
row:  ¦  ¦ \bfixme\b.*
Filters:
table: Name ¦ Patterns ; No filters configured)") },

        // 175 — Editor › Duplicates (left: language list, right: options of the selected language)
        { QStringLiteral("Duplicates"), QStringLiteral(R"(grid 1: [x] Style Sheets ¦ [ ] XML ¦ [ ] HTML ¦ [ ] XHTML ¦ [x] JavaScript ¦ [x] TypeScript ¦ [x] Rust
Detect duplicates with different:
  [ ] Property names
  [ ] Property values)") },
    };
    return map;
}

} // namespace

QString c_editor_settings_pages::spec_for(const QString& path)
{
    return specs().value(path);
}

} // namespace ts_ide

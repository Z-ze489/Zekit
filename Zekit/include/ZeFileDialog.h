/// @file ZeFileDialog.h
/// @brief File dialogs: system-native open / save / pick folder
/// Show* is synchronous (modal); paths are always UTF-8.

#pragma once

#include <string>
#include <vector>

namespace Kit {

    class Window;

    // Request description (pure data, shared by Kit and Plat)

    /// @brief Request description for a system-native file dialog, with no platform types.
    /// Filters are two parallel arrays (filterLabels/filterPatterns paired by index), not pairs.
    /// @param filterLabels/filterPatterns must have equal length and be index-aligned.
    struct FileDialogDesc {
        /// @brief Dialog kind (determines title bar semantics and button text)
        enum class Mode : int {
            Open = 0,    /// < Open file (multi-select allowed)
            Save,        /// < Save file (overwrite confirmation)
            PickFolder,  /// < Pick folder (`allowMultiple` has no effect on most platforms)
        };

        Mode        mode = Mode::Open;
        std::string title;          /// < Dialog title; empty = platform default ("Open" / "Save")
        std::string initialDir;     /// < Initial directory (UTF-8 absolute path); empty = system last location
        std::string defaultName;    /// < Default file name for save mode (including extension)
        std::string defaultExt;     /// < Default extension for save mode (without dot, e.g. "txt")

        std::vector<std::string> filterLabels;    /// < Filter display name ("Images" / "CSV files")
        std::vector<std::string> filterPatterns;  /// < Wildcards paired with labels ("*.png;*.jpg")
        int  filterIndex = 0;       /// < Index of the filter selected by default (0-based)
        bool allowMultiple = false; /// < Allow selecting multiple (Open only)
        bool overwritePrompt = true;/// < Whether to show an overwrite confirmation when the file already exists on Save
    };

    // Chainable wrapper

    /// @brief File dialog (value semantics, chainable configuration)
    /// Configure, then call ShowOpen/ShowSave/ShowPickFolder;
    /// each Show* clears the previous result, so the object is reusable.
    /// Owns no platform resources; owner is only borrowed as the modal parent during Show*.
    class FileDialog {
    public:
        FileDialog() = default;

        // ---- Configuration (all return *this, chainable) ----

        /// @brief Dialog title (empty = platform default)
        FileDialog& SetTitle(std::string title);
        /// @brief Initial directory (UTF-8 absolute path;
        /// the platform falls back to the default location if it does not exist)
        FileDialog& SetInitialDirectory(std::string dir);
        /// @brief Default file name for save mode (including extension)
        FileDialog& SetDefaultName(std::string name);
        /// @brief Default extension for save mode (without dot, e.g. "txt")
        FileDialog& SetDefaultExt(std::string ext);

        /// @brief Appends a filter
        /// @param patterns Wildcards, semicolon-separated ("*.png;*.jpg")
        /// @note Once any filter is added, "All files (*.*)" is automatically appended by the platform implementation.
        FileDialog& AddFilter(std::string label, std::string patterns);
        /// @brief Clears all filters (back to "no filtering")
        FileDialog& ClearFilters();
        /// @brief Index of the filter selected by default (0-based)
        FileDialog& SetFilterIndex(int index);

        /// @brief Allows selecting multiple files (`ShowOpen` only, default false)
        FileDialog& AllowMultiple(bool on = true);
        /// @brief Whether to show "file already exists, overwrite?" on save (default true)
        FileDialog& SetOverwritePrompt(bool on);

        // ---- Execution (synchronous / modal) ----

        /// @brief Pops up the "Open" dialog
        /// @param owner Modal parent window (must already be created;
        /// a child window is fine, the top-level is taken internally)
        /// @return true = the user confirmed (result in `files()`); false = cancelled / not supported by the platform
        bool ShowOpen(Window& owner);
        /// @brief Pops up the "Save" dialog
        /// @return true = the user confirmed (result in `file()`)
        bool ShowSave(Window& owner);
        /// @brief Pops up the "Pick folder" dialog
        /// @return true = the user confirmed (result in `file()`)
        bool ShowPickFolder(Window& owner);

        // ---- Results ----

        /// @brief Whether the last `Show*` succeeded (equivalent to `!files().empty()`)
        bool ok() const { return ok_; }
        /// @brief All result paths (in user selection order for multi-select; empty if not confirmed)
        const std::vector<std::string>& files() const { return files_; }
        /// @brief First result path (empty string if not confirmed); convenience for single-select cases
        const std::string& file() const { return first_; }
        /// @brief Clears the previous result; no need to call manually when reusing an object, `Show*` clears it
        void Clear();

        // ---- Capability query ----

        /// @brief Whether the platform of the given window supports system-native file dialogs
        /// @note When unsupported, `Show*` always returns false and prints one line to stderr.
        /// The real switch on the platform side is `Capability::NativeFileDialog`.
        static bool IsSupported(const Window& owner);

    private:
        /// @brief Common implementation of `Show*`
        bool show(Window& owner, FileDialogDesc::Mode mode);

        // Configuration
        std::string title_;
        std::string initialDir_;
        std::string defaultName_;
        std::string defaultExt_;
        std::vector<std::string> filterLabels_;
        std::vector<std::string> filterPatterns_;
        int  filterIndex_ = 0;
        bool allowMultiple_ = false;
        bool overwritePrompt_ = true;

        // Results
        bool ok_ = false;
        std::vector<std::string> files_;
        std::string first_;
    };

} // namespace Kit

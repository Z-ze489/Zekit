/// @file ZeBuiltinFileDialog.h
/// @brief In-process fallback file dialog built from Zekit's own widgets.
///
/// Used when no system file dialog backend (zenity / kdialog on X11) is available,
/// or when `ZEKIT_FILE_DIALOG=builtin`. Keeps the synchronous Show() semantics of
/// Kit::FileDialog: returns true and fills `out` with absolute UTF-8 paths, or false
/// when cancelled. The host window keeps pumping/rendering while the dialog is open.
///
/// Internal header (lives in Zekit/, not Zekit/include): the public entry point stays
/// Kit::FileDialog / Window::ShowFileDialog; this type is also directly usable by the
/// verification probes.

#pragma once

#include "Zekit.h"
#include "include/ZeFileDialog.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Kit {

    class BuiltinFileDialog {
    public:
        enum class Backend {
            Native,
            Builtin,
        };

        struct BackendInfo {
            Backend     backend = Backend::Builtin;
            std::string used;                 /// < "builtin", "zenity", "kdialog" or "native"
        };

        /// @brief Resolves the backend from `ZEKIT_FILE_DIALOG=native|builtin|auto` (default auto).
        /// auto: uses the external backend when zenity/kdialog exists, otherwise builtin.
        static BackendInfo ResolveBackend();

        /// @brief Whether the in-process dialog can be shown on this platform (desktop builds: yes).
        static bool Available();

        /// @brief Shows the built-in dialog modally (synchronous, pumps the host event loop).
        /// @param host Parent window (its theme is inherited by the dialog window).
        /// @param desc Request description (mode / filters / allowMultiple / overwritePrompt / ...).
        /// @param out Selected absolute paths in picking order; empty when cancelled.
        /// @return true if confirmed; false if cancelled or the dialog could not be created.
        static bool Show(Window& host, const FileDialogDesc& desc, std::vector<std::string>& out);

        /// @brief Test automation hook: invoked once on the UI thread right after the first
        /// frame has been laid out and painted. The callback drives the dialog through the
        /// public methods below and/or synthesized window events. Pass empty to clear.
        using TestDriver = std::function<void(BuiltinFileDialog&)>;
        static void SetTestDriver(TestDriver driver);

        ~BuiltinFileDialog();

        // ---- Inspection / programmatic actions (same implementation as UI handlers) ----

        Window& window() const;
        const std::string& currentDir() const;
        const std::string& fileName() const;
        void setFileName(const std::string& name);

        bool showHidden() const;
        void setShowHidden(bool on);

        int  filterIndex() const;
        void setFilterIndex(int index);
        const std::string& filterSummary() const;

        /// @brief Number of visible rows in the right-hand list (directories + filtered files).
        std::size_t entryCount() const;
        std::size_t fileCount() const;
        std::size_t dirCount() const;

        /// @brief Row rectangle in dialog client coordinates (for synthesized clicks).
        bool entryRect(const std::string& name, float& x, float& y, float& w, float& h) const;

        /// @brief Navigate to an absolute directory (same path validation as the path box).
        bool enterDirectory(const std::string& path);
        /// @brief Apply the path input text (the same routine Enter in the path box uses).
        bool submitPathText(const std::string& text);
        bool goUp();
        /// @brief Activate an entry by name (directory -> enter; file -> pick + confirm).
        bool activateEntry(const std::string& name);

        /// @brief Same as clicking the confirm button.
        bool confirm();
        /// @brief Same as clicking cancel / pressing Esc.
        void cancel();
        /// @brief Answer the overwrite prompt when visible.
        void confirmOverwrite(bool yes);
        bool overwritePromptVisible() const;

        const std::string& pathHint() const;
        bool accepted() const;
        const std::vector<std::string>& results() const;

        /// @brief Pumps the host event loop for the given duration while the dialog stays open.
        void processEvents(int ms);

    private:
        BuiltinFileDialog();
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

} // namespace Kit

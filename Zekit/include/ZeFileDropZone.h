/// @brief File drop zone: an area that accepts files dragged in from the file explorer.
/// Construction enables file drop on the widget and opens the owning window's drop channel;
/// add the widget to a window for drops to arrive.
/// Drag enter/over/leave toggle active styling; SetExtensions filters accepted drags.

#pragma once
#include "ZeLabel.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <functional>
#include <string>
#include <vector>

namespace Kit {

    class FileDropZone : public Label {
    public:
        // Theme section patched by Kit::style<FileDropZone>;
        // declared by the widget so a type is never given a section it does not read.
        static FileDropZoneStyle& StyleSlot(Theme& t) { return t.fileDropZone; }
        /// @brief Constructs the drop zone
        /// @param hint Main hint text (may contain '\n' to split lines)
        /// The default text is "Drop files here". It becomes a drop target on construction;
        /// no need to call `SetAcceptFileDrop` again.
        explicit FileDropZone(std::string hint = std::string());

        // Text

        /// @brief Main hint (large text)
        void SetHint(const std::string& hint);
        /// @brief Sub hint (small text; overwritten by "Release to drop N files" while dragging)
        /// @param sub Empty string = no sub hint (main hint is vertically centered)
        void SetSubHint(const std::string& sub);

        // Behavior

        /// @brief Callback after files are dropped (runs on the UI thread)
        /// @param cb Argument is the absolute paths of the dropped files (UTF-8)
        void SetOnFilesDropped(std::function<void(const std::vector<std::string>&)> cb);

        /// @brief Whether multiple files may be dropped at once (default true)
        /// @note When disabled, only the first file is taken and passed to the callback; the drop is not rejected.
        void SetMultiple(bool on);
        bool multiple() const { return multiple_; }

        /// @brief Accepts only these extensions (case-insensitive; `".csv"` / `"csv"` / `"*"` all work)
        /// @param exts Empty array = accept any file (default)
        /// With a non-empty filter, directories and extensionless files are rejected unless explicitly
        /// allowed (directories via `SetAcceptDirectories(true)`; extensionless names listed in `exts`).
        void SetExtensions(std::vector<std::string> exts);
        const std::vector<std::string>& extensions() const { return extensions_; }

        /// @brief Whether directories are accepted (default false)
        /// @note When a directory is dropped, `files` contains the directory path; the application decides whether to recurse.
        void SetAcceptDirectories(bool on);
        bool acceptsDirectories() const { return acceptDirs_; }

        /// @brief Disabling clears any drag-active feedback; disabled zones ignore drag enter/over/drop.
        void onSetEnabled(bool enabled) override;

        // State query / appearance

        /// @brief Whether files are currently dragged over this widget (used by painting, also for external coordination)
        bool isDragActive() const { return dragActive_; }
        /// @brief Number of files currently dragged over (0 when not dragging)
        int dragFileCount() const { return dragCount_; }

        /// @brief Text color in the drag-active state (overrides the theme)
        void SetActiveTextColor(const Color4f& c);
        /// @brief Background color in the drag-active state (overrides the theme's activeBox.background)
        void SetActiveBackColor(const Color4f& c);
        /// @brief Border color in the drag-active state (overrides the theme's activeBox.border)
        void SetActiveBorderColor(const Color4f& c);

        // Drop callbacks: overrides of base-class virtual functions.
        bool OnFileDragEnter(float x, float y, const std::vector<std::string>& files) override;
        bool OnFileDragOver(float x, float y) override;
        void OnFileDragLeave() override;
        bool OnFileDrop(float x, float y, const std::vector<std::string>& files) override;

    protected:
        /// @brief Default box style comes from the theme's fileDropZone section (the normal-state entry)
        const BoxStyle& themeBox(const Theme& t) const override;
        /// @brief Default text style comes from the theme's fileDropZone section
        const TextStyle& themeText(const Theme& t) const override;
        /// @brief Only rest / drag-active / disabled visuals exist; hover/press/focus do not swap colors.
        WidgetState currentState() const override;
        /// @brief Re-injects the theme: base-class part plus drag-active box and sub-hint styles.
        void ApplyTheme(const Theme& t) override;

        /// @brief Paints the main hint and sub hint with separate styles (sub hint smaller and fainter).
        /// @note Each line takes its own style; the main segment plus spacing plus sub segment is centered as one block.
        void paintContent(FrameCollector& fc) const override;
        /// @brief Natural height must include the sub-hint segment (otherwise the block clips itself)
        float hintHeight() const override;
        /// @brief Natural width is the widest line of the two segments
        float hintWidth() const override;

    private:
        /// @brief Whether any of these files is accepted by this widget
        bool AcceptsThese(const std::vector<std::string>& files) const;
        /// @brief Picks out the accepted files by extension (keeps only the first when `SetMultiple(false)`)
        std::vector<std::string> Filter(const std::vector<std::string>& files) const;
        /// @brief Toggles the drag-active state (idempotent; requests a repaint only on an actual change)
        void SetDragActive(bool on, int count);
        /// @brief Assembles the current state (dragging or not / main and sub hints) into the Label's text_
        /// @note Reuses the Label paint path (multi-line splitting + centering + ellipsis) instead of MeasureText + paintTextAt,
        /// which has hit the "every other character dropped" bug (see ZeTheme.h).
        void RefreshText();

        std::string hint_;        /// < Main hint
        std::string subHint_;     /// < Sub hint (empty = not painted)
        bool subHintAuto_ = false; /// < Whether subHint_ was generated from extensions (cleared with the filter)

        std::function<void(const std::vector<std::string>&)> onDropped_;

        bool multiple_ = true;                 /// < Allow multiple
        bool acceptDirs_ = false;              /// < Accept directories
        std::vector<std::string> extensions_;   /// < Extension whitelist (empty = accept all)

        bool dragActive_ = false;   /// < Files are dragged over
        int  dragCount_ = 0;        /// < Number of files dragged over

        // Drag-active appearance (from the theme, overridable by SetActive*)
        BoxStyle  activeBox_;                 /// < Drag-active box (border / background)
        Color4f   activeText_{ 1.0f, 1.0f, 1.0f, 1.0f };  /// < Drag-active text color
        TextStyle subStyle_;                  /// < Sub-hint text style (smaller and fainter)
        /// @brief Snapshot of the normal-state box (`box_` is swapped for activeBox_ while dragging,
        ///        restored on release / leave)
        /// @note Why not store `styleTheme_` and re-inject: that would also wipe the user's SetBox
        ///       changes. The snapshot is "the one from before entering the drag-active state"; only a
        ///       byte-for-byte restore loses nothing.
        BoxStyle  savedBox_;

        // Override flags for user-modified values (true = the theme no longer overrides it)
        bool overrideActiveText_ = false;
        bool overrideActiveBack_ = false;
        bool overrideActiveBorder_ = false;
        Color4f activeTextOverride_{ 1.0f, 1.0f, 1.0f, 1.0f };   /// < Value recorded by SetActiveTextColor
        Color4f activeBackOverride_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < Value recorded by SetActiveBackColor
        Color4f activeBorderOverride_{ 0.0f, 0.0f, 0.0f, 0.0f }; /// < Value recorded by SetActiveBorderColor
    };

} // namespace Kit

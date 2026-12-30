// Shared editing core for text widgets: text buffer, caret, selection, clipboard, IME.
// Derived classes only implement layout;
// buildLayout() is the sole layout virtual, and hintWidth()/hintHeight() are mandatory for leaf widgets.
// Declares no destructor/copy/assignment so implicit moves stay available for AddWidget's make_unique<T>(std::move(x)).

#pragma once
#include "ZeSelfAction.h"    // Event callback protocol: self is injected by the library at dispatch
#include "ZeTextWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace Kit {

    // One line of the layout (soft-wrapped lines count too).
    // begin/end are UTF-8 byte indices, half-open [begin, end), always on character boundaries;
    // wrapping must never cut a multi-byte character.
    // The '\n' belongs to no line;
    struct EditLine {
        std::size_t begin = 0;      // Byte index of the line start
        std::size_t end = 0;        // Byte index of the line end (excluding '\n')
        bool        hard = false;   // Ends with '\n' (or end of text) -- hard boundary
        float       width = 0.0f;   // Rendered width in pixels
        float       top = 0.0f;     // Line top (content-local coordinates, first line = 0)
    };

    // One frame's layout result (the output of buildLayout).
    // Derived buildLayout() fills lines only;
    // the base class computes top / totalH / maxWidth / caretLine, so derived classes must not maintain their own.
    // Line-top accumulation has exactly one implementation.
    struct EditLayout {
        std::vector<EditLine> lines;   // All lines (at least one)
        float lineHeight = 0.0f;       // Line height (= ascent + descent, uniform per line)
        float maxWidth = 0.0f;         // Longest line width (upper bound for horizontal scrolling)
        float totalH = 0.0f;           // Total height of all lines
        float areaX = 0.0f;            // Content area top-left (absolute client coordinates)
        float areaY = 0.0f;
        float areaW = 0.0f;            // Content area size
        float areaH = 0.0f;
        std::size_t caretLine = 0;     // Line the caret is on (computed by the base from caret_)
        bool valid = false;            // Whether this layout is valid (rebuilt by the base when invalid)
    };

    // Front-end search primitives: a byte range [begin, end) in the UTF-8 text.
    // Matches never modify the text or the undo history.
    struct MatchRange {
        std::size_t begin = 0;   // Start byte offset (on a UTF-8 boundary)
        std::size_t end = 0;     // End byte offset (exclusive, on a UTF-8 boundary)
    };

    // Shared editing core for editable text widgets; not instantiated directly because buildLayout is pure virtual.
    // Derived classes override buildLayout to wrap Text() into lines and provide hintWidth / hintHeight.
    class TextEditBase : public TextWidget {
    public:
        // Theme section patched by Kit::style<TextEditBase>;
        // declared by the widget itself so a type is never given a section it does not read.
        static InputStyle& StyleSlot(Theme& t) { return t.input; }
        // Constructor; declares SetFocusable(true).
        // placeholder: shown when Text() is empty, in the theme's muted color.
        explicit TextEditBase(std::string placeholder = std::string());

        // -------------------------------------------------------------------
        // Content
        // -------------------------------------------------------------------

        // Sets the text, moves the caret to the end, collapses the selection and fires OnTextChanged.
        // Shadows the non-virtual TextWidget::SetText; call it to set text and follow the caret to the end.
        // Also clears both undo and redo history (external assignment starts a new document state).
        void SetText(const std::string& text);
        using TextWidget::Text;              // Text() comes straight from the base

        // Clears the content (same as SetText(""), also clears undo/redo history).
        void Clear() {
            if (rejectIfMovedFrom(__func__)) return;
                SetText(std::string()); }
        // Public editing helpers shared by all derived widgets; each edit is recorded in undo history.
        // InsertText inserts at the caret (replacing any selection), AppendText appends at the end.
        void InsertText(const std::string& utf8) { insertText(utf8); }
        void AppendText(const std::string& utf8);

        // -------------------------------------------------------------------
        // Undo / redo history
        // -------------------------------------------------------------------
        // Undo/Redo restore the full text plus caret and selection; return true iff state changed.
        // Read-only widgets reject both (return false) without touching history.
        bool Undo();
        bool Redo();
        // Whether an undo / redo step is available.
        bool canUndo() const { return !undoStack_.empty(); }
        bool canRedo() const { return !redoStack_.empty(); }
        // Drops both stacks and ends any active typing merge run.
        void ClearUndoHistory();
        // Maximum number of undo steps (default 100; n <= 0 is treated as 1); oldest entries are dropped.
        void SetUndoLimit(int n);
        int UndoLimit() const { return undoLimit_; }

        // Sets the placeholder text (shown when content is empty)
        void SetPlaceholder(const std::string& text) {
            if (rejectIfMovedFrom(__func__)) return;
                placeholder_ = text;  RequestWindowRedraw();}        const std::string& Placeholder() const { return placeholder_; }

        // Read-only: no input or deletion, but the caret still moves and Copy works. Enforced once at the data layer
        // (insertText / eraseChars / deleteSelection each check readOnly_), so every entry point including the IME
        // GCS_RESULTSTR commit path is blocked. Switching to read-only cancels any in-flight composition.
        void SetReadOnly(bool ro) {
            if (rejectIfMovedFrom(__func__)) return;
            if (readOnly_ == ro) return;
            readOnly_ = ro;
            if (ro) cancelComposition();
            // Read-only changes wantsIme(): update the platform IME context immediately
            // when this widget currently owns focus (there is no focus edge to do it).
            if (hasFocus()) refreshPlatformIme();
            RequestWindowRedraw();
        }
        bool isReadOnly() const { return readOnly_; }

        // Default content length limit in characters (not bytes): 50000. Limits external input so pasting huge text cannot freeze the UI.
        // Characters are the user-perceived length;
        // UTF-8 byte counts differ (3 bytes per CJK char). 50k fits code, logs and long documents.
        static constexpr std::size_t kDefaultMaxLength = 50000;

        // Sets the content length limit in characters (UTF-8 code points); 0 = unlimited.
        // Enforced at the data layer (insertText / SetText), so keyboard, paste, IME and completions all pass through it.
        // Truncation cuts on complete characters only; existing content over the limit is not truncated immediately.
        void SetMaxLength(std::size_t n) {
            if (rejectIfMovedFrom(__func__)) return;
                maxLength_ = n;  RequestWindowRedraw();}        std::size_t MaxLength() const { return maxLength_; }

        // Current character count (UTF-8 code points, same measure as MaxLength)
        std::size_t TextLength() const;

        // Whether the content is empty (equivalent to Text().empty(), nicer to read)
        bool IsEmpty() const { return text_.empty(); }

        // Selection / clipboard
        // Public methods and Ctrl+A/C/X/V shortcuts share one implementation; shortcuts forward to these methods.
        // Clipboard goes through the platform layer (Windows CF_UNICODETEXT / X11 Selection), usable across processes.

        // Selects all (Ctrl+A)
        void SelectAll();

        // Clears the selection (no-op without one)
        void ClearSelection();

        // Whether a selection exists (anchor != caret)
        bool HasSelection() const { return selAnchor_ != caret_; }

        // Vertical scroll offset of the inner scroll (content-local, 0 = top).
        // Non-zero only when content is taller than the content area;
        // changed by OnMouseWheel and clamped again during paint to follow the caret.
        float scrollY() const { return scrollY_; }

        // Horizontal scroll offset (content-local, 0 = leftmost)
        float scrollX() const { return scrollX_; }

        // Selected text (empty string without a selection)
        std::string SelectedText() const;
        // ---- Find primitives (no text change, no undo history entry) ----
        // Finds all non-overlapping occurrences of `needle` in Text(), returned as ascending,
        // UTF-8 boundary-aligned byte ranges. Empty needle yields an empty list.
        // caseSensitive=false folds ASCII (plus Latin-1 / Greek / Cyrillic) case per code point.
        std::vector<MatchRange> FindMatches(const std::string& needle, bool caseSensitive = false) const;
        // Stores ranges to paint as match highlights (rendering only; currentIndex < 0 = no current item).
        void SetMatchHighlights(const std::vector<MatchRange>& all, int currentIndex);
        // Clears all match highlights / current item.
        void ClearMatchHighlights();
        // Sets the selection to [begin, end) (clamped to UTF-8 boundaries), puts the caret at end
        // and requests scrolling the caret into view. Does not touch text or undo history.
        void SelectRange(std::size_t begin, std::size_t end);
        // Read-only inspection of the highlight state (count = number of stored match ranges).
        std::size_t MatchHighlightCount() const { return matchHighlights_.size(); }
        int CurrentMatchIndex() const { return matchCurrent_; }
        // Ranges currently stored for match highlighting.
        const std::vector<MatchRange>& MatchHighlights() const { return matchHighlights_; }


        // Copies selection if any, otherwise the whole text (Ctrl+C). Returns true if something was written to the clipboard;
        // false when there is nothing to copy. Allowed while read-only; empty content does not touch the clipboard.
        bool Copy() const;

        // Cuts: copy selection + delete (Ctrl+X). Returns true if executed;
        // false = read-only / no selection (no action in either case).
        // Without a selection it does nothing rather than cutting the whole text, which would wipe the box on an accidental press.
        bool Cut();

        // Pastes clipboard text at the caret, replacing any selection (Ctrl+V).
        // Returns true if pasted; false = read-only / clipboard has no text.
        // No clipboard text = do nothing; never delete the selection.
        bool Paste();

        // Content padding (inside the border, around the text). Defaults come from Theme::input.box.padding
        // (8/6/8/6 left/top/right/bottom, i.e. horizontal >= 6 and vertical >= 4); explicit values survive theme switches.
        // SetPadding order matches BoxWidget::SetPadding (top, right, bottom, left).
        void SetPadding(float top, float right, float bottom, float left);
        void SetPadding(float horizontal, float vertical);
        void SetPadding(float all);
        // Convenience order: left, top, right, bottom (matching Padding struct / CSS shorthand).
        void SetContentPadding(float left, float top, float right, float bottom) {
            if (rejectIfMovedFrom(__func__)) return;
            SetPadding(top, right, bottom, left);
        }
        const Padding& contentPadding() const { return box_.padding; }

        /// @brief Re-injects box/text style from the theme, preserving explicitly configured content padding.
        void ApplyTheme(const Theme& t) override;

        // Appearance: caret and placeholder colors default to the theme (primary and muted).
        // SetCaretColor and SetPlaceholderColor override the defaults and request a window redraw.

        void SetCaretColor(const Color4f& c) {
            if (rejectIfMovedFrom(__func__)) return;
                caretColor_ = c; caretColorSet_ = true;  RequestWindowRedraw();}        void SetPlaceholderColor(const Color4f& c) {
            if (rejectIfMovedFrom(__func__)) return;
                placeholderColor_ = c; placeholderColorSet_ = true;  RequestWindowRedraw();}
        // Callbacks (protocol types in ZeSelfAction.h, single library-wide copy).
        // Two signatures coexist: the plain one is simplest;
        // the self variant also receives the sender (Kit::As<T>(self) to recover the concrete interface).
        // self is injected by the library at dispatch and always points at the tree entity;

        // The commit key was pressed (single-line Enter / multi-line Ctrl+Enter)
        void SetOnReturn(std::function<void(const std::string&)> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onReturn_ = std::move(cb); }        // Text changed (typing / deleting / pasting / SetText all count)
        void SetOnTextChanged(std::function<void(const std::string&)> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onTextChanged_ = std::move(cb); }
        // Commit (sender variant)
        void SetOnReturn(SelfAction1<const std::string&> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                selfOnReturn_ = std::move(cb); }        // Text changed (sender variant). Both variants may be registered at once;
        // dispatch runs the plain one first, then the sender one.
        void SetOnTextChanged(SelfAction1<const std::string&> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                selfOnTextChanged_ = std::move(cb); }
    protected:
        // Derived classes must implement layout.

        // Wraps Text() into lines by content-area width and fills out.lines.
        // fc is only available during painting, so layout happens at paint time;
        // out.areaX/Y/W/H and lineHeight are preset, only lines needs filling.
        // begin/end must be UTF-8 boundaries;
        virtual void buildLayout(FrameCollector& fc, EditLayout& out) const = 0;

        // Whether Enter means newline (true) or commit (false). Single line: false (Enter commits;
        // pasted newlines are folded into spaces).
        // Multi line: true (Enter inserts a newline, Ctrl+Enter commits).
        virtual bool acceptsNewline() const { return false; }

        // Whether Tab inserts an indent (true) or goes back to the window for
        // focus traversal (false)
        virtual bool acceptsTab() const { return false; }

        // How many spaces one Tab equals (effective when acceptsTab() is true)
        virtual int tabSpaces() const { return 4; }

        // Up/down: moves the caret across lines. delta: +1 next / -1 previous;
        // select: Shift held (keep the selection anchor).
        // Returns true if handled; false = this widget has no vertical movement (passed back up). Default false.
        // Multi-line implementations record the target column and defer the real conversion to paint time.
        virtual bool keyVerticalMove(int delta, bool select) { (void)delta; (void)select; return false; }

        // Declares natural width (pure virtual: leaf widgets must provide).
        // Pure virtual so a missing override is a compile error instead of a silent zero-width layout.
        float hintWidth() const override = 0;
        // Declares natural height (pure virtual) -- same reason
        float hintHeight() const override = 0;

        // Natural height from a visible-line count (shared by TextArea / CodeEditor).
        // visibleLines: lines to show (>= 1); <= 0 = font not ready, fall back to Widget::hintHeight().
        // Line-height convention must match layout: TextStyle::lineHeight when > 0, else font ascent + descent.
        float linesHintHeight(int visibleLines) const;

        // Primitives for derived classes.

        // Latest layout result, computed at paint time and read at keyboard time.
        // It is the previous frame's, so line bounds may lag one frame right after an edit.
        // Home/End line start/end decisions tolerate this; the next frame aligns.
        const EditLayout& layout() const { return layout_; }

        // The caret's line index into layout().lines (always valid)
        std::size_t caretLineIndex() const;

        // Marks the layout invalid; it is rebuilt next frame. The base calls this after text changes;
        // derived classes changing wrap-affecting parameters must call it too.
        void markLayoutDirty() { layoutDirty_ = true; }

        // Shared editing-state helpers (used by derived widgets such as CodeEditor's find bar).
        // Resets the blink phase anchor so the caret is immediately visible after an edit.
        void resetBlink() { caretAnchor_ = std::chrono::steady_clock::now(); }
        // Cancels a pending vertical move; any non-vertical operation must call this to clear it.
        void cancelVerticalPending();
        // Requests "keep the caret in view" (scroll clamped once on next paint)
        void requestCaretVisible() { ensureCaretVisible_ = true; }
        // Ends an active typing merge run (any caret/selection move or non-typing action calls this).
        void breakTypingCoalesce();

        // Editing internals for derived classes that trigger edits.

        // Inserts UTF-8 at the caret, replacing any selection first and firing OnTextChanged.
        // Control characters fold per acceptsNewline(): single line turns newline/tab into spaces; multi line
        // normalizes \r\n / \r to \n and expands \t to tabSpaces() spaces.
        void insertText(const std::string& utf8);
        // Deletes count characters before/after the caret (UTF-8 safe)
        void eraseChars(bool before, std::size_t count);
        // Deletes the current selection (no-op without one)
        void deleteSelection();
        // Fires both OnTextChanged callbacks (all text changes funnel here)
        void changed();
        // Fires both OnReturn callbacks (Enter / Ctrl+Enter land here)
        void Submit();

        // Moves the caret to `byte` (clamped to a legal character boundary) and collapses the selection when not selecting.
        void setCaret(std::size_t byte, bool select);

        // Starts a vertical move (up/down). delta: +1 next / -1 previous; select: Shift held (keep the selection anchor).
        // Always returns true (this only records; the real conversion happens at paint time).
        // Repeated presses keep the original column.
        bool beginVerticalMove(int delta, bool select);

        // Theme / painting / events (derived classes usually need no overrides)

        // Extra left inset inside the content rect (pixels); derived widgets such as CodeEditor use it
        // for a leading gutter. Affects text layout, hit testing and clipping consistently.
        virtual float leadingContentInset() const { return 0.0f; }

        // Default box style from the theme's input section (focused border = primary)
        const BoxStyle& themeBox(const Theme& t) const override;
        // Default text style from the theme's input section
        const TextStyle& themeText(const Theme& t) const override;

        // Common paint skeleton (see the class comment's layer split)
        void paintContent(FrameCollector& fc) const override;

        bool OnMousePress(MouseEvent& e) override;
        // Drag-select: extends the selection while moving after a press (no-op without one)
        bool OnMouseMove(MouseEvent& e) override;
        // Release ends drag-select
        bool OnMouseRelease(MouseEvent& e) override;
        // Wheel: consumed only when actually scrolled; at either end it bubbles up (nestable inside ScrollView).
        // Returns false when content fits or already at the boundary in that direction;
        // vertical first, horizontal only with Shift held.
        // Same source as ScrollView::OnMouseWheel.
        bool OnMouseWheel(MouseEvent& e) override;
        bool OnKeyPress(KeyEvent& e) override;
        bool OnCharInput(KeyEvent& e) override;
        void OnFocusIn() override;
        void OnFocusOut() override;

        // Called after any document mutation (typing / paste / erase / undo / SetText) before the
        // change callbacks fire. Derived widgets use it to keep auxiliary per-line state (e.g. folding)
        // consistent with the new text.
        virtual void onTextMutated() {}

        // Painted immediately after a line's text; derived widgets use it for line-end decorations
        // (e.g. a collapsed-block ellipsis). Default draws nothing.
        virtual void paintLineOverlay(FrameCollector& fc, const EditLine& ln,
            std::string_view body, float lx, float ly,
            const TextMetrics& tm, const ColorSet& cs) const {
            (void)fc; (void)ln; (void)body; (void)lx; (void)ly; (void)tm; (void)cs;
        }

        // Painted behind the text and behind match/selection highlights. Derived widgets use it
        // for row/indent/bracket decor; default draws nothing.
        virtual void paintBackdrop(FrameCollector& fc,
            float blockOffsetX, float blockOffsetY) const {
            (void)fc; (void)blockOffsetX; (void)blockOffsetY;
        }

        // Editable widgets should pop the on-screen keyboard on focus (mobile); no-op on desktop
        bool WantsSoftKeyboard() const override { return true; }

        // Read-only widgets do not want the IME (they reject all text input anyway).
        bool wantsIme() const override;

        // IME (IMM32) overrides: draws the composition string and positions the candidate window.
        // OnImeCompositionText is the platform-neutral variant: the preedit
        // arrives already decoded as UTF-8, so no native IME API is touched.
        bool OnImeStartComposition() override;
        bool OnImeComposition(uint32_t flags, uintptr_t lParam) override;
        bool OnImeCompositionText(const std::string& text) override;
        bool OnImeEndComposition() override;
        bool OnImeChar(wchar_t ch) override;
        bool OnImeCommitText(const std::string& text) override;

        // Paint-time caches for derived classes (geometry needed at keyboard time).

        // Caret x in widget coordinates, computed during the previous paint.
        // Keyboard time has no measurer, so only this cache is readable.
        float caretPixelX() const { return caretPixelX_; }
        // Caret y / line height in widget coordinates from the previous paint, and byte-offset accessors
        // used by derived widgets (e.g. CodeEditor's find bar saving/restoring the pre-open selection).
        float caretPixelY() const { return caretPixelY_; }
        float caretLineHeight() const { return caretLineH_; }
        std::size_t caretByte() const { return caret_; }
        std::size_t selectionAnchorByte() const { return selAnchor_; }
        void setSelectionBytes(std::size_t anchor, std::size_t caret) {
            selAnchor_ = anchor;
            caret_ = caret;
        }

        // Geometry (needs the measurer -- callable only during painting)

        // Prefix width within a line: pixel width of [line.begin, byteIdx).
        // byteIdx is an absolute byte index the caller guarantees lies within [line.begin, line.end].
        // Measures incrementally per character, so total measurements stay on the order of the character count.
        float linePrefixWidth(FrameCollector& fc, const EditLine& line, std::size_t byteIdx) const;

        // Line-local x -> byte index via binary search (prefix width is monotonic in the index).
        // x: pixel offset relative to line start (scroll and alignment removed).
        // Returns an absolute byte index on a character boundary.
        std::size_t byteAtXInLine(FrameCollector& fc, const EditLine& line, float x) const;

        // Content-local coordinates -> byte index (line by y first, then binary search by x)
        // localX/localY: content-local coordinates (scroll offsets already added back)
        std::size_t pointToCaret(FrameCollector& fc, float localX, float localY) const;

        // Syntax highlighting hook: default paints the whole line in one color; CodeEditor overrides for per-token coloring.

        // Paints one line's colored segments; paintLines calls it per line. Default paints the whole line in cs.text.
        // Override to split body into tokens and paint each with paintTextAt. lx/ly are absolute client coords;
        // baseline = ly + tm.ascent.
        // @param cs opacity-folded color set, used as the fallback when not highlighting.
        virtual void paintLineToken(FrameCollector& fc, std::string_view body,
            float lx, float ly, const TextMetrics& tm, const ColorSet& cs) const;

    private:
        // ---- Edit actions (shared by shortcuts and public methods) ----
        // Whether a selection exists (anchor != caret)
        bool hasSelection() const { return selAnchor_ != caret_; }
        // Collapses the selection (anchor follows the caret)
        void clearSelection() { selAnchor_ = caret_; }
        // Inserts an indent (Tab goes here when acceptsTab() is true)
        void insertTabIndent();
        // Outdents (Shift+Tab: removes up to one Tab width of spaces before the caret on this line)
        void outdentLine();

        // ---- Paint-time sub-steps (split out of paintContent) ----
        // Rebuilds the layout (only when text / content size / line height changed)
        void ensureLayout(FrameCollector& fc, float cx, float cy, float cw, float ch) const;
        // Applies paint-time pending items: press/drag coordinates, vertical moves.
        void applyPendingInputs(FrameCollector& fc) const;
        // Applies a pending vertical move (converts the target column x to a byte index)
        void applyPendingVertical(FrameCollector& fc) const;
        // Clamps scroll offsets so the caret stays in view
        void clampScroll(FrameCollector& fc) const;
        // Paints all-match / current-match highlight rects (primary@12% / primary@32% + 2px left bar)
        void paintMatchHighlights(FrameCollector& fc, float blockOffsetX, float blockOffsetY) const;
        // Paints the selection highlight (per-line rects; translucent blue)
        void paintSelection(FrameCollector& fc, float blockOffsetX, float blockOffsetY) const;
        // Paints each line's text (or the placeholder)
        void paintLines(FrameCollector& fc, float blockOffsetX, float blockOffsetY) const;
        // Paints the IME composition string (drawn at the caret + underline)
        void paintComposition(FrameCollector& fc, float blockOffsetX, float blockOffsetY) const;
        // Paints the caret (blinking) + schedules the next flip
        void paintCaret(FrameCollector& fc, float blockOffsetX, float blockOffsetY) const;
        // Computes horizontal/vertical alignment offsets of the text block, converting the content area's leftover space into a start point.
        void blockOffsets(float& offsetX, float& offsetY) const;

        // ---- Undo / redo internals ----
        struct UndoSnapshot {
            std::string text;
            std::size_t caret = 0;
            std::size_t selAnchor = 0;
        };
        // Pushes the current state onto the undo stack before a mutation.
        // coalesce: this edit may merge into the previous run if < 500 ms, the run kind matches
        // and no caret/selection/other action happened in between.
        // kind: 1 = typed character, 2 = Backspace, 3 = Delete (0 = non-coalescing).
        void pushUndoState(bool coalesce, int coalesceKind = 1);
        // Restores a snapshot without touching the stacks; fires changed().
        void restoreUndoState(UndoSnapshot s);
        // Internal insert with explicit coalescing flag and run kind
        // (OnCharInput uses kind 1, IME character commits use kind 4 so they
        // merge into one undo step per committed segment without merging into typing).
        void insertTextImpl(const std::string& utf8, bool coalesce, int coalesceKind = 1);
        // Erases byte range [lo, hi) on character boundaries, recording one undo snapshot (optionally coalesced).
        void eraseRange(std::size_t lo, std::size_t hi, bool coalesce, int coalesceKind);
        // Word-wise caret movement (dir: -1 left / +1 right); select keeps the selection anchor.
        void moveWord(int dir, bool select);
        // Word-wise deletion (before: true = Ctrl+Backspace, false = Ctrl+Delete).
        void deleteWord(bool before);
        // Deletes the current selection without recording history; caller records first.
        void deleteSelectionRaw();
        void trimUndoStack(std::vector<UndoSnapshot>& stack);

        // ---- IME internals ----
        // Cancels an unfinished composition (on blur / deactivate / click)
        void cancelComposition();
        // Moves the IME candidate / composition window to the caret (client coordinates)
        void updateImeCaretRect() const;
        // Consumes the duplicated character re-sent after an IME commit (returns true = swallowed, do not insert again).
        // ch is the full code point (char32_t); the two re-send channels pass different types (WM_IME_CHAR gives wchar_t,
        // WM_CHAR gives char32_t), so comparing code points avoids surrogate-pair mismatches.
        bool consumePendingImeChar(char32_t ch);

        // State
        std::string placeholder_;
        Padding     savedContentPadding_{};
        bool        contentPaddingCustom_ = false;
        Color4f placeholderColor_{};
        bool    placeholderColorSet_ = false;
        Color4f caretColor_{};
        bool    caretColorSet_ = false;
        bool    readOnly_ = false;

        // Content length limit in characters (0 = unlimited). Defaults to kDefaultMaxLength, not 0.
        // Explicit SetMaxLength(0) lifts it.
        std::size_t maxLength_ = kDefaultMaxLength;

        // The following are mutable: caret-by-click, scroll clamping, selection changes and caret position caching all happen at PAINT time.
        // The measurer is only available in paintContent, so editing state is written even in const painting.
        // This is the established shape of this library's self-drawn widgets.
        mutable std::size_t caret_ = 0;        // Caret = UTF-8 byte index (always on a character boundary)
        mutable std::size_t selAnchor_ = 0;    // Selection anchor (!= caret_ means a selection exists)
        mutable float scrollX_ = 0.0f;         // Horizontal scroll offset (clamped with the caret at paint time)
        mutable float scrollY_ = 0.0f;         // Vertical scroll offset (same; always 0 for single line)

        // Match highlight state (rendering only; never touches text or undo)
        std::vector<MatchRange> matchHighlights_;  // All ranges to paint
        int                     matchCurrent_ = -1; // Current range index (-1 = none)

        mutable EditLayout layout_;            // This frame's layout (derived fills lines, base completes)
        mutable bool layoutDirty_ = true;      // Text/size/line height changed -> rebuilt next frame

        // Caret position cache: written at paint time, read at keyboard time and by updateImeCaretRect.
        // Single shared copy so the IME candidate window and placeholder cannot drift apart.
        mutable float caretPixelX_ = 0.0f;     // Caret x (widget coordinates, alignment and scroll included)
        mutable float caretPixelY_ = 0.0f;     // Top y of the caret's line (widget coordinates)
        mutable float caretLineH_ = 0.0f;      // Line height (ascent + descent)

        // Pending input (events record coordinates only; paint time converts)
        mutable float pressX_ = 0.0f;          // Press point (content-local coordinates)
        mutable float pressY_ = 0.0f;
        mutable bool  hasPress_ = false;
        mutable float dragX_ = 0.0f;           // Drag-select move point (content-local coordinates)
        mutable float dragY_ = 0.0f;
        mutable bool  hasDrag_ = false;
        mutable bool  dragging_ = false;       // Mouse drag-select in progress (left button held, moving inside)

        // Click counting (double-click selects a word, triple-click selects a line) + word-drag state.
        float lastClickX_ = 0.0f;
        float lastClickY_ = 0.0f;
        unsigned long long lastClickMs_ = 0;
        int   lastClickCount_ = 0;
        mutable bool hasClickSelect_ = false;  // Pending double/triple-click selection (applied at paint time)
        mutable int  pendingClickCount_ = 0;   // 2 = word, 3 = line
        mutable bool dragByWord_ = false;      // Drag extends the selection word by word
        mutable std::size_t wordAnchorLo_ = 0; // Initial double-click word range (bytes)
        mutable std::size_t wordAnchorHi_ = 0;

        // Vertical moves (up/down) convert the target column x to a byte index at paint time, same deferred path as "point".
        // vertRun_ keeps the ORIGINAL column during repeated presses, otherwise moving to a short line loses the column.
        mutable int   pendingVertDelta_ = 0;   // Pending vertical line offset (0 = none)
        mutable bool  pendingVertSelect_ = false; // Whether that move keeps the selection anchor
        mutable bool  vertRun_ = false;        // Whether a continuous vertical move is in progress
        mutable float vertGoalX_ = 0.0f;       // Target column x (widget coordinates)

        // Whether to keep the caret in view (scroll follow). Set on edits / caret moves, cleared after one paint-time clamp;
        // user wheel scrolling away does NOT drag the caret back. Always true for single line (horizontal scrolling always follows the caret).
        mutable bool ensureCaretVisible_ = true;

        // Blink phase anchor: reset on focus and on every edit so the caret lights up for 530ms first.
        // Paint time schedules the next frame via Window::RequestFrameWake(time to next phase); do not override
        // wantsAnimationFrame(), since a focused idle box would then keep producing frames and burn CPU under OnDemand.
        std::chrono::steady_clock::time_point caretAnchor_{};

        // ---- IME (IMM32) state ----
        bool         imeComposing_ = false;   // Composing (blocks normal keys/chars during composition)
        std::wstring imeCompText_;            // Composition pinyin (preedit string, self-drawn)
        std::wstring imeLastCommit_;          // Last committed result string (dedup)
        unsigned long long imeLastCommitMs_ = 0;   // Last commit time (dedup window)
        std::u32string imePending_;           // Pending re-sent code points (two-channel dedup)
        unsigned long long imePendingMs_ = 0;      // Start of the re-send dedup window

        // Undo / redo history: snapshots are "before edit" states; redo stores the state overwritten by undo.
        std::vector<UndoSnapshot> undoStack_;
        std::vector<UndoSnapshot> redoStack_;
        int undoLimit_ = 100;
        bool coalesceActive_ = false;                 // Previous edit was a mergeable edit
        int  coalesceKind_ = 0;                       // 1 typed / 2 Backspace / 3 Delete / 0 none
        unsigned long long coalesceTimeMs_ = 0;       // Timestamp of the last mergeable edit in the run

        std::function<void(const std::string&)> onReturn_;
        std::function<void(const std::string&)> onTextChanged_;
        SelfAction1<const std::string&> selfOnReturn_;
        SelfAction1<const std::string&> selfOnTextChanged_;
    };

} // namespace Kit

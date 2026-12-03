/// @file ZeText.h
/// @brief UI strings and date formats;
/// follows the system language, ships Chinese/English/Korean/German/Russian tables.
/// @note Not thread-safe: call SetUiLanguage() once on the UI thread before or after creating windows, never during painting.

#pragma once

#include <string>
#include <string_view>

namespace Kit {

    /// @brief The UI languages built into the library
    /// @note `Auto` is the default value; it means "determine from the system language" -- it is not a string language.
    enum class UiLanguage {
        Auto = 0,   /// < Follow the system (default; failed detection / unknown language -> English)
        English,
        Chinese,
        Korean,
        German,
        Russian
    };

    /// @brief The strings the library draws itself (only these; app strings are not handled here)
    enum class TextId {
        Ok = 0,        /// < OK / OK / 확인 / OK / ОК
        Cancel,        /// < Cancel / Cancel / 취소 / Abbrechen / Отмена
        Today,         /// < Today / Today / 오늘 / Heute / Сегодня
        Now,           /// < Now / Now / 지금 / Jetzt / Сейчас
        Hour,          /// < Hour / Hour / 시 / Std / Час
        Minute,        /// < Min / Min / 분 / Min / Мин
        Second,        /// < Sec / Sec / 초 / Sek / Сек
        DropHere,      /// < Drop files here / Drop files here / …
        DropRelease,   /// < Contains `%d`: Release to import %d file(s) / Release to import %d file(s) / …
        Supports,      /// < Contains `%s`: Supports %s / Supports %s / …
        Loading,       /// < Loading… / Loading… / …
        PreviewHint,   /// < Bottom action hint of the image preview
        Count          /// < Sentinel (do not use as a string)
    };

    /// @brief The UI language actually in effect (an `Auto` setting is resolved to a concrete language before returning)
    /// Never returns `Auto`;
    /// compare directly with `UiLanguage::Chinese` etc. to set menu check states. Use `UiLanguageSetting()` to see if the user chose follow-system.
    UiLanguage CurrentUiLanguage();

    /// @brief The language set by the app (may be `Auto`)
    /// @note Unlike `CurrentUiLanguage()`, returns the value you set, unchanged.
    UiLanguage UiLanguageSetting();

    /// @brief Overrides the UI language; passing `Auto` hands it back to system detection
    /// @note Only affects strings fetched afterwards; already painted strings are not recomputed automatically.
    void SetUiLanguage(UiLanguage lang);

    /// @brief Returns a string (plain text)
    /// @note Named `UiText` because `TextWidget::Text()` would shadow a free function named `Text` in every widget subclass.
    std::string UiText(TextId id);

    /// @brief Returns a string with a count (`%d` is substituted)
    /// @note Returns the string unchanged if it has no `%d`; `n < 0` is treated as 0.
    std::string UiText(TextId id, int n);

    /// @brief Returns a string with a string argument (`%s` is substituted)
    std::string UiText(TextId id, std::string_view arg);

    /// @brief Date and time format for one language
    /// Plain POD consumed by the formatting function; no locale data is used.
    struct DateFormat {
        /// @brief Short weekday names, 7 entries, index 0 = Sunday (same order as `tm_wday` / `DateTime::weekday`)
        const char* const* weekdays = nullptr;
        /// @brief Month names, 12 entries, index 0 = January (used only for `%M`; numeric months use `%m`)
        const char* const* months = nullptr;
        /// @brief Year-month pattern, supports three tokens: `%Y` four-digit year, `%m` two-digit month, `%M` month name
        /// @note Chinese is `"%Y年%m月"`, English / German / Russian is `"%M %Y"`, Korean is `"%Y년 %m월"`
        const char* yearMonth = "%M %Y";
        /// @brief AM / PM (used for 12-hour display)
        const char* am = "AM";
        const char* pm = "PM";
        /// @brief Whether the language defaults to 24-hour time (used as the initial value when constructing `TimePicker`)
        bool use24Hour = true;
    };

    /// @brief Date format of the current language
    const DateFormat& CurrentDateFormat();

    /// @brief Assembles "year month" using the current language's pattern
    /// @param month 1~12; out-of-range values are clamped to 1~12
    /// @return For example `2026年11月` / `November 2026` / `2026년 11월`
    std::string FormatYearMonth(int year, int month);

} // namespace Kit

#pragma once

#include <string>
#include <string_view>

namespace uf::core {

/// UI language. System follows the Windows display language when it is Spanish
/// and falls back to English for every other language.
enum class Language {
    System,
    English,
    Spanish,
};

[[nodiscard]] std::wstring_view language_id(Language language);
bool language_from_id(std::wstring_view id, Language& out);

/// Resolves Language::System through the current Windows UI language.
[[nodiscard]] Language resolve_language(Language language);

void set_language(Language language);
[[nodiscard]] Language language();

/// Translates one English UI string. Unknown strings and the English language
/// return the input unchanged, so a missing translation never hides text.
[[nodiscard]] std::wstring tr(std::wstring_view english);

/// Translates a template containing "{}" placeholders and substitutes the
/// arguments in order.
[[nodiscard]] std::wstring tr(std::wstring_view english,
                              std::initializer_list<std::wstring_view> arguments);

/// Chooses the singular or plural English template and fills in the count for
/// the plural form.
[[nodiscard]] std::wstring count_message(std::size_t count, std::wstring_view singular,
                                         std::wstring_view plural);

} // namespace uf::core

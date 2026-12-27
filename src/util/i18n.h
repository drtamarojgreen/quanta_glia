#ifndef GLIA_UTIL_I18N_H
#define GLIA_UTIL_I18N_H

#include <string>
#include <vector>

// The language of the interactive interface. The English text is the key to a translation,
// so English needs no catalog and a missing entry shows English.
//
// The catalogs are data/locales/CODE.inc, compiled in. A file of the same format in
// $GLIA_HOME/locales adds a language, or replaces entries of one.
namespace glia::util::i18n {

using Args = std::vector<std::string>;

struct Language {
    std::string code;
    std::string name;  // in the language itself
};

// Marks text that is translated later, where it is shown, so that it can be found.
constexpr const char* mark(const char* text) noexcept {
    const char* same = text;
    return same;
}

// The translation, with {0}, {1} and so on replaced by the arguments.
std::string tr(const std::string& english, const Args& args = {});
// The singular or the plural, as the language has it for the count, which is {0}.
std::string trCount(const std::string& one, const std::string& many, long long count, Args args = {});
// Text that was put together, or stored, in English: an entry, or one that matches with
// values in its positions. Only for text of glia's own, never for what the user wrote.
std::string trText(const std::string& english);

std::vector<Language> languages();
const Language& language();
// Takes a code or a locale, such as "de" or "de_DE.UTF-8". Returns false, and changes
// nothing, if there is no such language.
bool setLanguage(const std::string& wanted);
// $GLIA_LANG, the saved choice, then the system's language, then English.
void usePreferredLanguage();
bool saveLanguage();

// Reads a catalog's entries. Lines that aren't entries are skipped.
std::vector<std::pair<std::string, std::string>> parseCatalog(const std::string& content);

}

#endif

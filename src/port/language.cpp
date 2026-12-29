// Backstreet Billiards PC port by djultra64.
#include "language.hpp"
#include "preferences.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string_view>

namespace billiards::i18n {
namespace {
struct Locale { const char* code; const char* name; };
constexpr Locale locales[]{
    {"en", "English"}, {"es", "Español (Latinoamérica)"}, {"pt", "Português (Brasil)"},
    {"fr", "Français"}, {"it", "Italiano"}, {"de", "Deutsch"}
};

using Translations = std::array<const char*, std::size(locales)-1>;
struct Label {
    std::string_view key;
    Translations text;
};
struct Lesson {
    std::string_view key;
    std::array<const char*, std::size(locales)> text;
};
struct Passage {
    std::uint64_t hash;
    Translations text;
};
#include "bb_languages.inc"

std::filesystem::path preference() {
    auto dir = preferenceDirectory();
    return dir.empty() ? dir : dir / "language.ini";
}

int indexOf(std::string_view code) {
    for (int i = 0; i < languageCount(); ++i)
        if (code == locales[i].code) return i;
    return -1;
}

int initialLanguage() {
    std::string code;
    // The standalone file contains just the code. In a portable profile the
    // launcher edits it as a named INI key, including an optional "auto".
    std::ifstream file(preference());
    while (std::getline(file,code)) {
        std::erase_if(code, [](char c) { return c==' ' || c=='\t' || c=='\r'; });
        if (code.starts_with("language=")) code.erase(0,9);
        if (indexOf(code) >= 0) return indexOf(code);
    }
    int count = 0, selected = -1;
    if (auto list = SDL_GetPreferredLocales(&count)) {
        for (int i = 0; i < count && selected < 0; ++i)
            if (list[i]->language) selected = indexOf(list[i]->language);
        SDL_free(list);
    }
    return std::max(0, selected);
}

std::atomic<int>& active() {
    static std::atomic<int> current{initialLanguage()};
    return current;
}

// FNV-1a on the printable bytes. Guest words can be wrapped differently or
// separated by more than one space when reconstructed from glyph positions.
const char* lookup(std::string_view input, int lang) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : input) {
        if (c <= ' ') continue;
        hash = (hash ^ c) * 1099511628211ULL;
    }
    const auto it = std::lower_bound(std::begin(passages),std::end(passages),hash,
        [](const Passage& p, std::uint64_t key) { return p.hash < key; });
    if (it != std::end(passages) && it->hash == hash) return it->text[lang-1];
    return nullptr;
}
} // namespace

int language() { return active().load(std::memory_order_relaxed); }
int languageCount() { return int(std::size(locales)); }
const char* languageName(int index) {
    return index >= 0 && index < languageCount() ? locales[index].name : "";
}

bool setLanguage(int index) {
    if (index < 0 || index >= languageCount()) return false;
    const auto path = preference();
    if (path.empty()) return false;
    auto tmp = path;
    tmp += "." + std::to_string(SDL_GetCurrentThreadID()) + ".tmp";
    std::ofstream file(tmp, std::ios::trunc);
    if (!psx_host_data_dir().empty()) file << "language=";
    file << locales[index].code << '\n';
    file.close();
    std::error_code ec;
    if (file) std::filesystem::rename(tmp, path, ec);
    if (!file || ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    active().store(index, std::memory_order_relaxed);
    return true;
}

const char* tr(const char* english) {
    const int lang = language();
    if (!english || !*english) return english;
    const std::string_view key(english);
    if (key.starts_with("tutorial."))
        for (const auto& lesson : lessons)
            if (lesson.key == key) return lesson.text[lang];
    if (!lang) return english;
    const auto it = std::lower_bound(std::begin(labels), std::end(labels), key,
        [](const Label& row, std::string_view s) { return row.key < s; });
    if (it != std::end(labels) && it->key == key) return it->text[lang-1];
    if (const auto* translated = lookup(key, lang)) return translated;
    return english;
}
} // namespace billiards::i18n

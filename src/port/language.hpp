// Backstreet Billiards PC port by djultra64.
#pragma once

namespace billiards::i18n {
int language();
int languageCount();
const char* languageName(int index);
bool setLanguage(int index);
const char* tr(const char* english);
}

#include "lang.h"

#include <string.h>

namespace yt {
namespace {

struct Entry { const char* word; const char* name; };

// ISO 639-2 / 639-1 codes and the language's own English name (lower case).
const Entry kCodes[] = {
    {"tel", "Telugu"}, {"te", "Telugu"}, {"hin", "Hindi"}, {"hi", "Hindi"}, {"tam", "Tamil"}, {"ta", "Tamil"},
    {"kan", "Kannada"}, {"kn", "Kannada"}, {"mal", "Malayalam"}, {"ml", "Malayalam"},
    {"pan", "Punjabi"}, {"pa", "Punjabi"}, {"ben", "Bengali"}, {"bn", "Bengali"}, {"mar", "Marathi"}, {"mr", "Marathi"},
    {"guj", "Gujarati"}, {"gu", "Gujarati"}, {"urd", "Urdu"}, {"ur", "Urdu"}, {"ori", "Odia"}, {"ory", "Odia"},
    {"asm", "Assamese"}, {"bho", "Bhojpuri"}, {"nep", "Nepali"}, {"ne", "Nepali"}, {"san", "Sanskrit"},
    {"eng", "English"}, {"en", "English"}, {"spa", "Spanish"}, {"es", "Spanish"}, {"fra", "French"}, {"fre", "French"},
    {"fr", "French"}, {"deu", "German"}, {"ger", "German"}, {"de", "German"}, {"por", "Portuguese"}, {"pt", "Portuguese"},
    {"ita", "Italian"}, {"it", "Italian"}, {"rus", "Russian"}, {"ru", "Russian"}, {"ara", "Arabic"}, {"ar", "Arabic"},
    {"zho", "Chinese"}, {"chi", "Chinese"}, {"zh", "Chinese"}, {"jpn", "Japanese"}, {"ja", "Japanese"},
    {"kor", "Korean"}, {"ko", "Korean"}, {"tha", "Thai"}, {"th", "Thai"}, {"tur", "Turkish"}, {"tr", "Turkish"},
    {"vie", "Vietnamese"}, {"vi", "Vietnamese"}, {"ind", "Indonesian"}, {"id", "Indonesian"}, {"sin", "Sinhala"},
    {0, 0}};

// words that name a language (or its film industry) when they stand alone in a genre / album / artist / folder
const Entry kWords[] = {
    {"telugu", "Telugu"}, {"tollywood", "Telugu"}, {"hindi", "Hindi"}, {"bollywood", "Hindi"},
    {"tamil", "Tamil"}, {"kollywood", "Tamil"}, {"kannada", "Kannada"}, {"sandalwood", "Kannada"},
    {"malayalam", "Malayalam"}, {"mollywood", "Malayalam"}, {"punjabi", "Punjabi"}, {"panjabi", "Punjabi"},
    {"bengali", "Bengali"}, {"bangla", "Bengali"}, {"marathi", "Marathi"}, {"gujarati", "Gujarati"},
    {"urdu", "Urdu"}, {"odia", "Odia"}, {"oriya", "Odia"}, {"assamese", "Assamese"}, {"bhojpuri", "Bhojpuri"},
    {"nepali", "Nepali"}, {"sanskrit", "Sanskrit"}, {"english", "English"}, {"spanish", "Spanish"},
    {"french", "French"}, {"german", "German"}, {"portuguese", "Portuguese"}, {"italian", "Italian"},
    {"russian", "Russian"}, {"arabic", "Arabic"}, {"chinese", "Chinese"}, {"mandarin", "Chinese"},
    {"cantonese", "Chinese"}, {"japanese", "Japanese"}, {"jpop", "Japanese"}, {"korean", "Korean"}, {"kpop", "Korean"},
    {"thai", "Thai"}, {"turkish", "Turkish"}, {"vietnamese", "Vietnamese"}, {"indonesian", "Indonesian"},
    {"sinhala", "Sinhala"}, {"latin", "Spanish"},
    {0, 0}};

char Low(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }

const char* Lookup(const Entry* aTab, const Str& aWord) {
    for (int i = 0; aTab[i].word; i++)
        if (aWord == aTab[i].word) return aTab[i].name;
    return 0;
}

// Splits on anything that is not an ASCII letter or digit; returns the first word found in aTab.
const char* FindWord(const Entry* aTab, const Str& aText) {
    Str w;
    for (size_t i = 0; i <= aText.size(); i++) {
        char c = i < aText.size() ? Low(aText[i]) : ' ';
        bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (alnum) { w += c; continue; }
        if (!w.empty()) {
            const char* n = Lookup(aTab, w);
            if (n) return n;
            w.clear();
        }
    }
    return 0;
}

// Next UTF-8 code point (invalid bytes count as one). Advances aPos.
unsigned long Next(const Str& s, size_t& aPos) {
    unsigned char c = static_cast<unsigned char>(s[aPos]);
    size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (aPos + n > s.size()) n = 1;
    unsigned long cp = n == 1 ? c : (n == 2 ? (c & 0x1F) : (n == 3 ? (c & 0x0F) : (c & 0x07)));
    for (size_t k = 1; k < n; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[aPos + k]) & 0x3F);
    aPos += n;
    return cp;
}

const char* ScriptOf(unsigned long cp) {
    if (cp >= 0x0900 && cp <= 0x097F) return "Hindi";        // Devanagari (Marathi shares it)
    if (cp >= 0x0980 && cp <= 0x09FF) return "Bengali";
    if (cp >= 0x0A00 && cp <= 0x0A7F) return "Punjabi";      // Gurmukhi
    if (cp >= 0x0A80 && cp <= 0x0AFF) return "Gujarati";
    if (cp >= 0x0B00 && cp <= 0x0B7F) return "Odia";
    if (cp >= 0x0B80 && cp <= 0x0BFF) return "Tamil";
    if (cp >= 0x0C00 && cp <= 0x0C7F) return "Telugu";
    if (cp >= 0x0C80 && cp <= 0x0CFF) return "Kannada";
    if (cp >= 0x0D00 && cp <= 0x0D7F) return "Malayalam";
    if (cp >= 0x0D80 && cp <= 0x0DFF) return "Sinhala";
    if (cp >= 0x0E00 && cp <= 0x0E7F) return "Thai";
    if ((cp >= 0x0600 && cp <= 0x06FF) || (cp >= 0x0750 && cp <= 0x077F) || (cp >= 0xFB50 && cp <= 0xFDFF) ||
        (cp >= 0xFE70 && cp <= 0xFEFF)) return "Arabic";
    if (cp >= 0x0400 && cp <= 0x04FF) return "Russian";      // Cyrillic
    if ((cp >= 0xAC00 && cp <= 0xD7AF) || (cp >= 0x1100 && cp <= 0x11FF)) return "Korean";
    if (cp >= 0x3040 && cp <= 0x30FF) return "Japanese";
    if ((cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF)) return "Chinese";
    return 0;
}

// the script with the most letters in the text, or 0
const char* ScriptGuess(const Str& aText) {
    static const char* const names[] = {"Hindi", "Bengali", "Punjabi", "Gujarati", "Odia", "Tamil", "Telugu", "Kannada",
                                        "Malayalam", "Sinhala", "Thai", "Arabic", "Russian", "Korean", "Japanese", "Chinese"};
    const int kN = sizeof(names) / sizeof(names[0]);
    int count[16];
    for (int i = 0; i < kN; i++) count[i] = 0;
    size_t pos = 0;
    while (pos < aText.size()) {
        unsigned long cp = Next(aText, pos);
        if (cp < 0x0370) continue;
        const char* s = ScriptOf(cp);
        if (!s) continue;
        for (int i = 0; i < kN; i++)
            if (strcmp(s, names[i]) == 0) { count[i]++; break; }
    }
    int best = -1;
    for (int i = 0; i < kN; i++)
        if (count[i] > 0 && (best < 0 || count[i] > count[best])) best = i;
    // Japanese titles mix kana with kanji: any kana wins over the Chinese count
    if (best >= 0 && strcmp(names[best], "Chinese") == 0 && count[14] > 0) best = 14;
    return best < 0 ? 0 : names[best];
}

}  // namespace

Str LangFromCode(const Str& aCode) {
    Str w;
    for (size_t i = 0; i < aCode.size(); i++) w += Low(aCode[i]);
    // trim spaces
    while (!w.empty() && (w[0] == ' ' || w[0] == '\t')) w.erase(0, 1);
    while (!w.empty() && (w[w.size() - 1] == ' ' || w[w.size() - 1] == '\t')) w.erase(w.size() - 1, 1);
    const char* n = Lookup(kCodes, w);
    if (!n) n = Lookup(kWords, w);
    return n ? Str(n) : Str();
}

Str GuessLanguage(const Str& aLangTag, const Str& aGenre, const Str& aAlbum, const Str& aArtist,
                  const Str& aPath, const Str& aTitle) {
    // (a) the tag: several languages may be listed; the first known one wins
    {
        Str w;
        for (size_t i = 0; i <= aLangTag.size(); i++) {
            char c = i < aLangTag.size() ? aLangTag[i] : ',';
            if (c == ',' || c == ';' || c == '/' || c == '\0' || c == '|') {
                if (!w.empty()) {
                    Str n = LangFromCode(w);
                    if (!n.empty()) return n;
                    w.clear();
                }
            } else {
                w += c;
            }
        }
    }
    // (b) a language word in the genre, album, artist or folder path
    const Str* fields[4] = {&aGenre, &aAlbum, &aArtist, &aPath};
    for (int i = 0; i < 4; i++) {
        const char* n = FindWord(kWords, *fields[i]);
        if (n) return Str(n);
    }
    // (c) the script of the title, artist and album
    {
        const char* s = ScriptGuess(aTitle + " " + aArtist + " " + aAlbum);
        if (s) return Str(s);
    }
    return Str("Other");
}

}  // namespace yt

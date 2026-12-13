#include "latiddo_end_mark.h"

#include <cctype>
#include <cstring>

namespace latiddo_end_mark {

namespace {

constexpr const char* kPunct = "[]<>(){}|*_#\"'.,;:!?-";
constexpr const char* kBrackets = "[]<>{}|*";

bool IsPunct(char c) {
    return c != '\0' && std::strchr(kPunct, c) != nullptr;
}

bool AllPunct(const std::string& s, size_t from) {
    for (size_t i = from; i < s.size(); i++) {
        if (!IsPunct(s[i])) {
            return false;
        }
    }
    return true;
}

// A whole word that is a mark
bool IsMark(const std::string& token) {
    size_t a = 0, b = token.size();
    bool bracketed = false;
    while (a < b && IsPunct(token[a])) {
        bracketed = bracketed || std::strchr(kBrackets, token[a]) != nullptr;
        a++;
    }
    while (b > a && IsPunct(token[b - 1])) {
        bracketed = bracketed || std::strchr(kBrackets, token[b - 1]) != nullptr;
        b--;
    }
    const std::string core = token.substr(a, b - a);
    if (core == "END" || core.compare(0, 4, "END_") == 0) {
        return true;
    }
    if (!bracketed) {
        return false;
    }
    std::string upper = core;
    for (auto& c : upper) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    for (const char* word : {"END", "FIN", "EOT", "ENDOFTEXT", "IM_END", "STOP", "EXIT"}) {
        if (upper == word) {
            return true;
        }
    }
    return false;
}

// Where a mark glued to the end of a word starts, or npos: "luegoEND" -> 5, "luego[END]" -> 5
size_t GluedMark(const std::string& token) {
    for (size_t k = 1; k < token.size(); k++) {
        const char c = token[k];
        if (std::strchr("[<{|*", c) != nullptr && IsMark(token.substr(k)) && !IsPunct(token[k - 1])) {
            return k;
        }
        if (token.compare(k, 3, "END") == 0 && AllPunct(token, k + 3)) {
            const unsigned char before = static_cast<unsigned char>(token[k - 1]);
            if (!(before >= 'A' && before <= 'Z')) {  // "WEEKEND" stays
                return k;
            }
        }
    }
    return std::string::npos;
}

}  // namespace

std::string Strip(const std::string& in, bool* ended) {
    std::string out;
    bool last_was_mark = false;
    size_t i = 0;
    while (i < in.size()) {
        if (std::isspace(static_cast<unsigned char>(in[i]))) {
            out += in[i++];
            continue;
        }
        size_t j = i;
        while (j < in.size() && !std::isspace(static_cast<unsigned char>(in[j]))) {
            j++;
        }
        std::string token = in.substr(i, j - i);
        i = j;
        if (IsMark(token)) {
            last_was_mark = true;
            continue;
        }
        const size_t glued = GluedMark(token);
        if (glued != std::string::npos) {
            token.resize(glued);
            last_was_mark = true;
        } else if (!AllPunct(token, 0)) {
            last_was_mark = false;  // a real word after the mark (punctuation alone does not count)
        }
        out += token;
    }
    // spaces left behind by a dropped word
    std::string tidy;
    for (char c : out) {
        if (c == ' ' && (tidy.empty() || tidy.back() == ' ' || tidy.back() == '\n')) {
            continue;
        }
        tidy += c;
    }
    while (!tidy.empty() && std::isspace(static_cast<unsigned char>(tidy.back()))) {
        tidy.pop_back();
    }
    if (ended != nullptr) {
        *ended = last_was_mark;
    }
    return tidy;
}

}  // namespace latiddo_end_mark

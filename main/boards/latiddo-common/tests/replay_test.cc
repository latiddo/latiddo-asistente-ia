// Latiddo (0.6.32): the written chat with messages a real server sent (tests/fixtures/servidor/*.txt,
// captured with tools/capturar_servidor.py). Each message goes through the same rules the firmware
// uses (latiddo_textchat_rules: Heard, Said, NotDone, Answer), as application.cc does with it:
//   stt|"..."           Heard (a tool the server ran: «% self_screen_draw»; the user's text: left out)
//   say|"..."           tts sentence_start: Said
//   tool|<name>         an MCP tools/call; in a Telegram turn self.screen.draw does nothing: NotDone
//   stop                tts stop: the answer (Answer, kDone)
//   espera|"..."        the answer expected for the turn just over
//   canal|portal|telegram, pregunta|"..." (a new turn), # comments
// Besides the expected answer, for any answer: no words glued where two pieces meet, no piece said
// twice in a row, and «🔧 dibujo» only when it drew.
// `replay_test --muestra` prints each answer (to write the «espera» lines of a new fixture).
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../latiddo_textchat_rules.h"

namespace {

namespace rules = latiddo_textchat_rules;

int checks = 0;
int failures = 0;

void Check(const std::string& what, bool ok) {
    checks++;
    if (!ok) failures++;
    printf("%s  %s\n", ok ? "ok   " : "FAIL ", what.c_str());
}

void AppendUtf8(std::string* out, unsigned cp) {
    if (cp < 0x80) {
        *out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        *out += static_cast<char>(0xC0 | (cp >> 6));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        *out += static_cast<char>(0xE0 | (cp >> 12));
        *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        *out += static_cast<char>(0xF0 | (cp >> 18));
        *out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        *out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// A JSON string literal ("..." with \" \\ \/ \n \t \r \b \f \uXXXX); false if it is not one
bool JsonString(const std::string& in, std::string* out) {
    out->clear();
    if (in.size() < 2 || in.front() != '"' || in.back() != '"') return false;
    for (size_t i = 1; i + 1 < in.size(); i++) {
        const char c = in[i];
        if (c != '\\') {
            *out += c;
            continue;
        }
        if (++i + 1 >= in.size()) return false;  // a backslash just before the closing quote
        switch (in[i]) {
            case '"': *out += '"'; break;
            case '\\': *out += '\\'; break;
            case '/': *out += '/'; break;
            case 'n': *out += '\n'; break;
            case 't': *out += '\t'; break;
            case 'r': *out += '\r'; break;
            case 'b': *out += '\b'; break;
            case 'f': *out += '\f'; break;
            case 'u': {
                auto hex4 = [&](size_t at, unsigned* v) {
                    if (at + 4 > in.size() - 1) return false;
                    *v = static_cast<unsigned>(std::stoul(in.substr(at, 4), nullptr, 16));
                    return true;
                };
                unsigned cp = 0;
                if (!hex4(i + 1, &cp)) return false;
                i += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < in.size() && in[i + 1] == '\\' && in[i + 2] == 'u') {
                    unsigned lo = 0;
                    if (!hex4(i + 3, &lo)) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    i += 6;
                }
                AppendUtf8(out, cp);
                break;
            }
            default: return false;
        }
    }
    return true;
}

// The text as a JSON string literal (for --muestra: the «espera» line to paste)
std::string JsonQuote(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            default: out += c; break;
        }
    }
    return out + "\"";
}

// A letter or digit at that end of the text (any UTF-8 byte above ASCII counts: «á», «ñ»...)
bool WordChar(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

std::string LastWord(const std::string& s) {
    size_t i = s.size();
    while (i > 0 && WordChar(static_cast<unsigned char>(s[i - 1]))) i--;
    return s.substr(i);
}

std::string FirstWord(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && WordChar(static_cast<unsigned char>(s[i]))) i++;
    return s.substr(0, i);
}

struct Replay {
    std::string file;
    std::string canal = "portal";
    std::string pregunta;
    rules::Turn turn;
    std::vector<std::string> pieces;  // as they came (Said cleans them)
    bool drew = false;                // self.screen.draw called and not blocked
    bool open = false;
    bool waiting_expected = false;
    std::string answer;
};

void Invariants(const Replay& r) {
    const std::string at = r.file + " «" + r.pregunta + "»: ";
    // where two pieces meet with a word on each side, the answer has a space between them
    bool glued = false;
    for (size_t i = 0; i + 1 < r.pieces.size(); i++) {
        const std::string a = rules::Clean(r.pieces[i]);
        const std::string b = rules::Clean(r.pieces[i + 1]);
        const std::string tail = LastWord(a), head = FirstWord(b);
        if (!tail.empty() && !head.empty() && r.answer.find(tail + head) != std::string::npos) glued = true;
    }
    Check(at + "no words glued where two pieces meet", !glued);
    bool twice = false;
    for (const auto& p : r.pieces) {
        const std::string c = rules::Clean(p);
        if (c.size() > 10 && (r.answer.find(c + " " + c) != std::string::npos || r.answer.find(c + c) != std::string::npos)) {
            twice = true;
        }
    }
    Check(at + "no piece said twice in a row", !twice);
    const bool footer = r.answer.find("dibujo") != std::string::npos && r.answer.find("🔧") != std::string::npos;
    Check(at + (r.drew ? "«🔧 dibujo» under the answer (it drew)" : "no «🔧 dibujo» (it did not draw)"),
          footer == r.drew);
}

void RunFile(const std::filesystem::path& path, bool show) {
    std::ifstream in(path, std::ios::binary);
    Replay r;
    r.file = path.filename().string();
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
        n++;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t bar = line.find('|');
        const std::string key = line.substr(0, bar);
        const std::string value = bar == std::string::npos ? "" : line.substr(bar + 1);
        std::string text;
        const bool quoted = JsonString(value, &text);
        const std::string where = r.file + ":" + std::to_string(n);
        if (key == "canal") {
            r.canal = value;
        } else if (key == "pregunta") {
            Check(where + " a JSON string", quoted);
            r.pregunta = text;
            r.turn = rules::Turn{};
            r.pieces.clear();
            r.drew = false;
            r.open = true;
        } else if (key == "stt") {
            Check(where + " a JSON string", quoted);
            rules::Heard(&r.turn, text);
        } else if (key == "say") {
            Check(where + " a JSON string", quoted);
            r.pieces.push_back(text);
            rules::Said(&r.turn, text);
        } else if (key == "tool") {
            if (r.canal == "telegram" && value == "self.screen.draw") {
                rules::NotDone(&r.turn, value);  // latiddo_draw.cc: a Telegram turn does not draw
            } else if (value == "self.screen.draw") {
                r.drew = true;
            }
        } else if (key == "stop") {
            if (!r.open) continue;  // a stop with no turn (the server's own)
            r.answer = rules::Answer(r.turn, rules::End::kDone);
            r.open = false;
            r.waiting_expected = true;
            if (show) printf("%s «%s»\nespera|%s\n", r.file.c_str(), r.pregunta.c_str(), JsonQuote(r.answer).c_str());
            Invariants(r);
        } else if (key == "espera") {
            Check(where + " a JSON string", quoted);
            Check(r.file + " «" + r.pregunta + "»: the answer expected", r.waiting_expected && r.answer == text);
            if (r.answer != text) printf("        got:      %s\n        expected: %s\n", r.answer.c_str(), text.c_str());
            r.waiting_expected = false;
        } else {
            Check(where + " a known line (" + key + ")", false);
        }
    }
    Check(r.file + ": every turn has its expected answer", !r.waiting_expected && !r.open);
}

}  // namespace

int main(int argc, char** argv) {
    bool show = false;
    std::string dir = "fixtures/servidor";
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--muestra") show = true;
        else dir = a;
    }
    std::vector<std::filesystem::path> files;
    if (std::filesystem::is_directory(dir)) {
        for (const auto& e : std::filesystem::directory_iterator(dir)) {
            if (e.path().extension() == ".txt") files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    Check("fixtures in " + dir, !files.empty());
    for (const auto& f : files) {
        printf("-- %s\n", f.filename().string().c_str());
        RunFile(f, show);
    }

    printf("-- the checks themselves\n");
    std::string s;
    Check("JSON string with escapes", JsonString("\" a\\\"b\\\\c\\n\\u00e1\"", &s) && s == " a\"b\\c\n\xc3\xa1");
    Check("JSON string, a surrogate pair", JsonString("\"\\ud83d\\udd27\"", &s) && s == "🔧");
    Check("not a JSON string", !JsonString("sin comillas", &s));
    Check("JSON quoting and back", JsonString(JsonQuote("a \"b\"\\\n🔧 dibujo"), &s) && s == "a \"b\"\\\n🔧 dibujo");
    Check("words at the edges", LastWord("en un triángulo rectángulo") == "rectángulo" && FirstWord("el cuadrado") == "el");
    Check("no word at an edge after a stop", LastWord("son 60.").empty());

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

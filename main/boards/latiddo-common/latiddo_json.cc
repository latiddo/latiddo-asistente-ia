#include "latiddo_json.h"

#include <cctype>
#include <cmath>
#include <cstdlib>

namespace latiddo_json {

namespace {

class Reader {
public:
    explicit Reader(const std::string& s) : s_(s) {}

    bool Document(Value* out) {
        Space();
        if (!Any(out, 0)) {
            return false;
        }
        Space();
        return p_ == s_.size();
    }

private:
    void Space() {
        while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n' || s_[p_] == '\r')) {
            p_++;
        }
    }

    bool Literal(const char* word) {
        size_t i = 0;
        for (; word[i] != '\0'; i++) {
            if (p_ + i >= s_.size() || s_[p_ + i] != word[i]) {
                return false;
            }
        }
        p_ += i;
        return true;
    }

    bool Any(Value* v, int depth) {
        if (depth > kMaxDepth || p_ >= s_.size()) {
            return false;
        }
        const char c = s_[p_];
        if (c == '{') return Object(v, depth);
        if (c == '[') return Array(v, depth);
        if (c == '"') {
            v->type = Value::Type::kString;
            return Str(&v->string);
        }
        if (c == 't' && Literal("true")) {
            v->type = Value::Type::kBool;
            v->boolean = true;
            return true;
        }
        if (c == 'f' && Literal("false")) {
            v->type = Value::Type::kBool;
            v->boolean = false;
            return true;
        }
        if (c == 'n' && Literal("null")) {
            v->type = Value::Type::kNull;
            return true;
        }
        return Num(v);
    }

    bool Num(Value* v) {
        const size_t start = p_;
        if (p_ < s_.size() && s_[p_] == '-') p_++;
        if (p_ >= s_.size() || !isdigit(static_cast<unsigned char>(s_[p_]))) return false;
        if (s_[p_] == '0') {
            p_++;
        } else {
            while (p_ < s_.size() && isdigit(static_cast<unsigned char>(s_[p_]))) p_++;
        }
        if (p_ < s_.size() && s_[p_] == '.') {
            p_++;
            if (p_ >= s_.size() || !isdigit(static_cast<unsigned char>(s_[p_]))) return false;
            while (p_ < s_.size() && isdigit(static_cast<unsigned char>(s_[p_]))) p_++;
        }
        if (p_ < s_.size() && (s_[p_] == 'e' || s_[p_] == 'E')) {
            p_++;
            if (p_ < s_.size() && (s_[p_] == '+' || s_[p_] == '-')) p_++;
            if (p_ >= s_.size() || !isdigit(static_cast<unsigned char>(s_[p_]))) return false;
            while (p_ < s_.size() && isdigit(static_cast<unsigned char>(s_[p_]))) p_++;
        }
        const std::string text = s_.substr(start, p_ - start);
        v->type = Value::Type::kNumber;
        v->number = strtod(text.c_str(), nullptr);
        return std::isfinite(v->number);
    }

    static void Utf8(unsigned cp, std::string* out) {
        if (cp < 0x80) {
            out->push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool Hex4(unsigned* out) {
        if (p_ + 4 > s_.size()) return false;
        unsigned v = 0;
        for (int i = 0; i < 4; i++) {
            const char c = s_[p_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        *out = v;
        return true;
    }

    bool Str(std::string* out) {
        p_++;  // "
        out->clear();
        while (p_ < s_.size()) {
            const unsigned char c = static_cast<unsigned char>(s_[p_++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c != '\\') {
                out->push_back(static_cast<char>(c));
                continue;
            }
            if (p_ >= s_.size()) return false;
            const char e = s_[p_++];
            switch (e) {
                case '"': out->push_back('"'); break;
                case '\\': out->push_back('\\'); break;
                case '/': out->push_back('/'); break;
                case 'b': out->push_back('\b'); break;
                case 'f': out->push_back('\f'); break;
                case 'n': out->push_back('\n'); break;
                case 'r': out->push_back('\r'); break;
                case 't': out->push_back('\t'); break;
                case 'u': {
                    unsigned cp = 0;
                    if (!Hex4(&cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        unsigned lo = 0;
                        if (p_ + 2 > s_.size() || s_[p_] != '\\' || s_[p_ + 1] != 'u') return false;
                        p_ += 2;
                        if (!Hex4(&lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return false;
                    }
                    Utf8(cp, out);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    bool Array(Value* v, int depth) {
        p_++;  // [
        v->type = Value::Type::kArray;
        Space();
        if (p_ < s_.size() && s_[p_] == ']') {
            p_++;
            return true;
        }
        while (true) {
            Space();
            Value item;
            if (!Any(&item, depth + 1)) return false;
            v->array.push_back(std::move(item));
            Space();
            if (p_ >= s_.size()) return false;
            if (s_[p_] == ',') {
                p_++;
                continue;
            }
            if (s_[p_] == ']') {
                p_++;
                return true;
            }
            return false;
        }
    }

    bool Object(Value* v, int depth) {
        p_++;  // {
        v->type = Value::Type::kObject;
        Space();
        if (p_ < s_.size() && s_[p_] == '}') {
            p_++;
            return true;
        }
        while (true) {
            Space();
            if (p_ >= s_.size() || s_[p_] != '"') return false;
            std::string key;
            if (!Str(&key)) return false;
            Space();
            if (p_ >= s_.size() || s_[p_] != ':') return false;
            p_++;
            Space();
            Value item;
            if (!Any(&item, depth + 1)) return false;
            v->object[key] = std::move(item);  // a repeated key: the last one wins
            Space();
            if (p_ >= s_.size()) return false;
            if (s_[p_] == ',') {
                p_++;
                continue;
            }
            if (s_[p_] == '}') {
                p_++;
                return true;
            }
            return false;
        }
    }

    const std::string& s_;
    size_t p_ = 0;
};

}  // namespace

const Value* Value::Get(const std::string& key) const {
    if (type != Type::kObject) {
        return nullptr;
    }
    auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

bool Value::Number(const std::string& key, double* out) const {
    const Value* v = Get(key);
    if (v == nullptr || !v->IsNumber()) {
        return false;
    }
    *out = v->number;
    return true;
}

bool Value::String(const std::string& key, std::string* out) const {
    const Value* v = Get(key);
    if (v == nullptr || !v->IsString()) {
        return false;
    }
    *out = v->string;
    return true;
}

bool Parse(const std::string& text, Value* out) {
    Value v;
    Reader r(text);
    if (!r.Document(&v)) {
        return false;
    }
    *out = std::move(v);
    return true;
}

}  // namespace latiddo_json

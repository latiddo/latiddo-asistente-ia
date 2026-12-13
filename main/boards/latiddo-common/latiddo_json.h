#ifndef LATIDDO_JSON_H
#define LATIDDO_JSON_H

#include <map>
#include <memory>
#include <string>
#include <vector>

// A small JSON reader (RFC 8259), plain C++ (no ESP-IDF, no cJSON), so the code that reads
// JSON from outside (the Claude data of the Pulse, the Open-Meteo answer) is unit-tested on the
// PC (tests/info_test.cc). Read only; numbers as double; depth limited to kMaxDepth.
namespace latiddo_json {

constexpr int kMaxDepth = 16;

struct Value {
    enum class Type { kNull, kBool, kNumber, kString, kArray, kObject };
    Type type = Type::kNull;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Value> array;
    std::map<std::string, Value> object;

    bool IsNumber() const { return type == Type::kNumber; }
    bool IsString() const { return type == Type::kString; }
    bool IsObject() const { return type == Type::kObject; }
    bool IsArray() const { return type == Type::kArray; }

    // Object member, or nullptr (also when this is not an object)
    const Value* Get(const std::string& key) const;
    // Member as a number / string, or false when missing or of another type
    bool Number(const std::string& key, double* out) const;
    bool String(const std::string& key, std::string* out) const;
};

// The whole text must be one JSON value (spaces around it allowed). False on any error.
bool Parse(const std::string& text, Value* out);

}  // namespace latiddo_json

#endif  // LATIDDO_JSON_H

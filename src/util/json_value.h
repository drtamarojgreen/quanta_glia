#ifndef GLIA_UTIL_JSON_VALUE_H
#define GLIA_UTIL_JSON_VALUE_H

#include <string>
#include <utility>
#include <vector>

// The JSON that glia exchanges with a TissDB server. Text is UTF-8 both ways.
namespace glia::util::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    std::string text;  // a string's, or a number's as it was written
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> members;  // in the order they came

    const Value* find(const std::string& key) const;
    // A member that is a string, or "" without one.
    std::string string(const std::string& key) const;
};

// A JSON string literal of the text, with its quotes.
std::string quote(const std::string& text);

// Returns what is wrong with the text, or "" once it is read into value.
std::string parse(const std::string& text, Value& value);

}

#endif

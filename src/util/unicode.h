#ifndef GLIA_UTIL_UNICODE_H
#define GLIA_UTIL_UNICODE_H

#include <cstddef>
#include <string>

// UTF-8 text as a terminal shows it: in columns and whole characters.
namespace glia::util {

struct CodePoint {
    char32_t value = 0;
    size_t size = 1;    // bytes
    int width = 0;      // columns
    bool valid = true;  // otherwise a byte that isn't UTF-8, shown as U+FFFD
};

CodePoint codePointAt(const std::string& text, size_t at);
void appendUtf8(std::string& out, char32_t value);

// Boundaries of what is moved over and erased as one character, with its combining marks.
size_t nextCluster(const std::string& text, size_t at);
size_t previousCluster(const std::string& text, size_t at);
// The boundary at or before a position.
size_t clusterStart(const std::string& text, size_t at);

int textWidth(const std::string& text);
// The byte of the character that covers the column, or the end of the text.
size_t byteAtColumn(const std::string& text, int column);

// Whether a line can break before and after the character without a space, as in Chinese.
bool breaksAnywhere(char32_t value);
// Whether a line mustn't start with the character, such as a closing bracket.
bool staysWithPrevious(char32_t value);
// Whether it could control the terminal or reorder what is shown.
bool unsafeToShow(char32_t value);

}

#endif

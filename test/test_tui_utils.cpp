#include <cassert>
#include <iostream>
#include <vector>
#include "app/tui/tui_planning.h"
#include "app/tui/tui_screen.h"
#include "cli/cli.h"
#include "util/i18n.h"
#include "util/string_utils.h"
#include "util/unicode.h"

using namespace glia::cli;
using namespace glia::util;

void test_table_utility() {
    std::vector<std::string> headers = {"A", "B"};
    std::vector<std::vector<std::string>> rows = {{"z", "2"}, {"a", "1"}};

    std::cout << "Testing table sorting (visual check needed if manual):\n";
    Terminal::printTable(headers, rows, true);
    Terminal::printTable(headers, rows, false);
}

void test_fuzzy_match() {
    assert(fuzzyMatch("abc", "Abc") == true);
    assert(fuzzyMatch("abc", "Abc", true) == false);
    assert(fuzzyMatch("/[0-9]/", "item1") == true);
    assert(fuzzyMatch("/[0-9]/", "item") == false);
    std::cout << "test_fuzzy_match passed" << std::endl;
}

void test_international_text() {
    const std::string accent = "e\xCC\x81";          // e and a combining acute
    const std::string tokyo = "\xE6\x9D\xB1\xE4\xBA\xAC";  // two wide characters
    assert(textWidth(accent) == 1);
    assert(textWidth(tokyo) == 4);
    assert(textWidth("\xF0\x9F\x98\x80") == 2);
    assert(nextCluster(accent + "x", 0) == accent.size());
    assert(previousCluster(accent, accent.size()) == 0);
    assert(byteAtColumn(tokyo, 2) == 3 && byteAtColumn(tokyo, 1) == 0);
    assert(!codePointAt("\xC3", 0).valid);
    assert(!codePointAt("\xC0\xAF", 0).valid);  // overlong
    assert(unsafeToShow(0x9B) && unsafeToShow(0x202E) && !unsafeToShow(0xE9));

    using namespace glia::app;
    assert(displayWidth(fitText(tokyo + tokyo, 5)) <= 5);
    assert(displayWidth(padText(tokyo, 7)) == 7);
    assert(wrapText(tokyo + tokyo, 5).size() == 2);
    assert(wrapWords(tokyo + tokyo, 4).size() == 2);
    assert(wrapWords("one two", 3).size() == 2);

    PlanningEditor editor;
    editor.insertText(tokyo);
    editor.insertText(accent);
    assert(editor.cursorColumn() == 5);
    editor.backspace();
    assert(editor.lines()[0] == tokyo);
    editor.backspace();
    assert(editor.lines()[0] == tokyo.substr(0, 3));
    editor.moveCursor(0, -1);
    editor.deleteChar();
    assert(editor.lines()[0].empty());
    std::cout << "test_international_text passed" << std::endl;
}

void test_translation() {
    namespace i18n = glia::util::i18n;
    assert(i18n::tr("Saved rev {0}", {"7"}) == "Saved rev 7");
    assert(i18n::setLanguage("de_DE.UTF-8"));
    assert(i18n::tr("Cancel") != "Cancel");
    assert(i18n::tr("not in the catalog") == "not in the catalog");
    assert(i18n::trText("Theme switched to ocean").find("ocean") != std::string::npos);
    assert(i18n::trText("Theme switched to ocean") != "Theme switched to ocean");
    assert(i18n::trText("Delete each empty line") == "Delete each empty line");  // not "{0} line"
    assert(i18n::tr("{0}-{1} of {2}", {"{1}", "b", "c"}).find("{1}") != std::string::npos);  // values aren't read again
    assert(!i18n::setLanguage("../../etc"));
    assert(!i18n::setLanguage("zh-TW"));
    assert(i18n::language().code == "de");
    assert(i18n::setLanguage("en"));
    std::cout << "test_translation passed" << std::endl;
}

int main() {
    test_table_utility();
    test_fuzzy_match();
    test_international_text();
    test_translation();
    return 0;
}

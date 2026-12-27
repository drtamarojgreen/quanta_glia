#ifndef GLIA_APP_TUI_MENU_H
#define GLIA_APP_TUI_MENU_H

#include "tui_widgets.h"
#include <cstddef>
#include <string>
#include <vector>

namespace glia::app {

struct NavItem;

// The menu bar: a title for each group of items, and a drop-down for the one that is open.
class MainMenu {
public:
    struct Title {
        std::string id;  // the group in English, so that translations can't make two the same
        std::string text;
        bool active = false;  // holds the open page
    };
    static std::vector<Title> titlesOf(const std::vector<NavItem>& items);

    bool isOpen() const;
    // Opens the group, or without one the group of the open page.
    void open(const std::vector<NavItem>& items, int group = -1);
    // Takes the items again, as their labels change with what they do.
    void refresh(const std::vector<NavItem>& items);
    void close();
    int group() const;
    void select(int group);
    void turn(int direction);  // to the next menu
    void step(int direction);  // within it
    void first();
    void last();
    const NavItem* selected() const;
    // The item of any menu with the key, in either case if none has it exactly.
    const NavItem* withKey(const std::string& key) const;

    struct Box {
        int width = 0;
        int first = 0;  // the item at the top
        int height = 0;
        bool more = false;
        std::vector<const NavItem*> items;
    };
    // Lays the open menu out for the space below the bar, with the selection in view.
    Box layout(int columns, int rows);
    const std::vector<NavItem>& items() const;

private:
    std::vector<size_t> members() const;

    std::vector<NavItem> m_items;
    std::vector<Title> m_titles;
    int m_group = 0;
    int m_selected = 0;  // in the group
    int m_first = 0;
    bool m_open = false;
};

}

#endif

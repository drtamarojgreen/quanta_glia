#include "tui_menu.h"
#include "tui_screen.h"
#include "../../util/string_utils.h"
#include <algorithm>

namespace glia::app {

std::vector<MainMenu::Title> MainMenu::titlesOf(const std::vector<NavItem>& items) {
    std::vector<Title> titles;
    for (const auto& item : items) {
        const auto same = [&](const Title& title) {
            const bool found = title.id == item.groupId;
            return found;
        };
        auto title = std::find_if(titles.begin(), titles.end(), same);
        if (title == titles.end()) {
            titles.push_back({item.groupId, item.group, false});
            title = titles.end() - 1;
        }
        title->active = title->active || item.active;
    }
    return titles;
}

bool MainMenu::isOpen() const {
    const bool open = m_open;
    return open;
}

const std::vector<NavItem>& MainMenu::items() const {
    const auto& list = m_items;
    return list;
}

int MainMenu::group() const {
    const int open = m_group;
    return open;
}

void MainMenu::open(const std::vector<NavItem>& items, int group) {
    m_items = items;
    m_titles = titlesOf(items);
    m_open = !items.empty();
    if (!m_open) return;
    if (group < 0) {
        group = 0;
        for (size_t i = 0; i < m_titles.size(); ++i) {
            if (m_titles[i].active) group = static_cast<int>(i);
        }
    }
    select(group);
}

void MainMenu::refresh(const std::vector<NavItem>& items) {
    if (!m_open || items.empty()) return;
    m_items = items;
    m_titles = titlesOf(items);
    m_group = std::min(m_group, static_cast<int>(m_titles.size()) - 1);
    m_selected = std::min(m_selected, static_cast<int>(members().size()) - 1);
}

void MainMenu::close() {
    m_open = false;
    m_items.clear();
    m_titles.clear();
}

std::vector<size_t> MainMenu::members() const {
    std::vector<size_t> list;
    if (m_group < 0 || m_group >= static_cast<int>(m_titles.size())) return list;
    for (size_t i = 0; i < m_items.size(); ++i) {
        if (m_items[i].groupId == m_titles[static_cast<size_t>(m_group)].id) list.push_back(i);
    }
    return list;
}

// It starts on the open page, or on the first item that can be used.
void MainMenu::select(int group) {
    if (m_titles.empty()) return;
    m_group = std::max(0, std::min(group, static_cast<int>(m_titles.size()) - 1));
    m_first = 0;
    m_selected = 0;
    const auto list = members();
    int start = -1;
    for (size_t i = 0; i < list.size(); ++i) {
        const NavItem& item = m_items[list[i]];
        if (item.active || (start < 0 && !item.disabled)) start = static_cast<int>(i);
        if (item.active) break;
    }
    m_selected = std::max(0, start);
}

void MainMenu::turn(int direction) {
    const int count = static_cast<int>(m_titles.size());
    if (count > 0) select(((m_group + direction) % count + count) % count);
}

void MainMenu::step(int direction) {
    const int count = static_cast<int>(members().size());
    if (count > 0) m_selected = ((m_selected + direction) % count + count) % count;
}

void MainMenu::first() {
    m_selected = 0;
}

void MainMenu::last() {
    m_selected = std::max(0, static_cast<int>(members().size()) - 1);
}

const NavItem* MainMenu::selected() const {
    if (!m_open) return nullptr;
    const auto list = members();
    if (m_selected < 0 || m_selected >= static_cast<int>(list.size())) return nullptr;
    return &m_items[list[static_cast<size_t>(m_selected)]];
}

const NavItem* MainMenu::withKey(const std::string& key) const {
    for (const auto& item : m_items) {
        if (item.key == key) return &item;
    }
    for (const auto& item : m_items) {
        if (glia::util::toLower(item.key) == glia::util::toLower(key)) return &item;
    }
    return nullptr;
}

MainMenu::Box MainMenu::layout(int columns, int rows) {
    const auto list = members();
    int inner = 18;
    for (const size_t at : list) inner = std::max(inner, displayWidth(m_items[at].label) + 8);
    Box box;
    box.width = std::max(8, std::min(inner + 2, columns));
    const int count = static_cast<int>(list.size());
    box.height = std::max(1, std::min(count, rows - 2));
    m_first = std::max(m_selected - box.height + 1, std::min(m_first, m_selected));
    m_first = std::max(0, std::min(m_first, count - box.height));
    box.first = m_first;
    box.more = count > box.height;
    for (const size_t at : list) box.items.push_back(&m_items[at]);
    return box;
}

}

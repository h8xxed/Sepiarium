// SPDX-License-Identifier: GPL-3.0-or-later
#include "toolsearch.h"

#include <algorithm>

#include <glibmm/unicode.h>
#include <gtkmm/container.h>
#include <gtkmm/label.h>

namespace toolsearch
{

Glib::ustring normalize(const Glib::ustring& text)
{
    const Glib::ustring lower = text.lowercase();
    Glib::ustring result;
    bool pendingSpace = false;

    for (gunichar c : lower) {
        if (Glib::Unicode::isspace(c)) {
            pendingSpace = !result.empty();
            continue;
        }
        if (pendingSpace) {
            result += ' ';
            pendingSpace = false;
        }
        result += (c == 0x0451 ? gunichar(0x0435) : c);
    }

    return result;
}

bool matches(const std::vector<Glib::ustring>& normalizedWords, const Glib::ustring& normalizedQuery)
{
    if (normalizedQuery.empty()) {
        return true;
    }
    for (const auto& word : normalizedWords) {
        if (word.find(normalizedQuery) != Glib::ustring::npos) {
            return true;
        }
    }
    return false;
}

namespace
{

bool hasLetter(const Glib::ustring& text)
{
    for (gunichar c : text) {
        if (Glib::Unicode::isalpha(c)) {
            return true;
        }
    }
    return false;
}

}

void collectWords(Gtk::Widget& root, std::vector<Glib::ustring>& out)
{
    if (const auto label = dynamic_cast<Gtk::Label*>(&root)) {
        const Glib::ustring text = normalize(label->get_text());
        if (hasLetter(text) && std::find(out.begin(), out.end(), text) == out.end()) {
            out.push_back(text);
        }
    }

    if (const auto container = dynamic_cast<Gtk::Container*>(&root)) {
        for (Gtk::Widget* child : container->get_children()) {
            if (child) {
                collectWords(*child, out);
            }
        }
    }
}

}

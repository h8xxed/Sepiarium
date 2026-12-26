// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include <glibmm/ustring.h>

namespace Gtk
{
class Widget;
}

// Text helpers for the "Find tool" search of the develop panel.
namespace toolsearch
{

// Lower case, "ё" folded to "е", outer spaces trimmed, inner runs of spaces collapsed to one.
Glib::ustring normalize(const Glib::ustring& text);

// True when the query is empty or is a substring of at least one word.
// Both the words and the query must already be normalized.
bool matches(const std::vector<Glib::ustring>& normalizedWords, const Glib::ustring& normalizedQuery);

// Adds the normalized text of every Gtk::Label under root (hidden ones too) that contains a letter, without repeats.
void collectWords(Gtk::Widget& root, std::vector<Glib::ustring>& out);

}

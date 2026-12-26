// SPDX-License-Identifier: GPL-3.0-or-later
#include "librarypanel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <list>
#include <mutex>

#include "filecatalog.h"
#include "multilangmgr.h"
#include "rtimage.h"
#include "rtscalable.h"

#ifdef _WIN32
#include "rtengine/leanwindows.h"
#include <shellapi.h>
#endif

struct LibraryPanel::WorkerState {
    std::mutex mutex;
    std::condition_variable jobReady;
    std::condition_variable finished;    // a thread has returned
    std::deque<Job> jobs;
    std::list<Job> running;              // the jobs the threads are busy with
    unsigned idle = 0;                   // threads waiting for a job
    unsigned alive = 0;                  // threads that have not returned yet
    std::atomic<bool> stopping{false};
    LibraryPanel* owner = nullptr;       // nullptr once the panel is gone: results are dropped
};

namespace
{

constexpr std::size_t MAX_WORKERS = 4;
constexpr gint64 SLOW_CHECK = 2 * G_TIME_SPAN_SECOND;   // a probe that took longer is not repeated every 5 s
constexpr gint64 CHECK_BACKOFF = 30 * G_TIME_SPAN_SECOND;
constexpr guint FIRST_CHECK_WAIT_MS = 2000;

bool samePath(const Glib::ustring& a, const Glib::ustring& b)
{
    return LibrarySources::normalize(a).casefold() == LibrarySources::normalize(b).casefold();
}

void setText(Gtk::Label& label, const Glib::ustring& text)
{
    // The checks repeat every few seconds; an unchanged label must not ask for a new layout.
    if (label.get_text() != text) {
        label.set_text(text);
    }
}

}

LibraryPanel::LibraryPanel() :
    Gtk::Box(Gtk::ORIENTATION_VERTICAL),
    showItem(nullptr),
    removeItem(nullptr),
    workerState(std::make_shared<WorkerState>())
{
    workerState->owner = this;
    set_name("LibraryPanel");
    installFontSizes();

    libraryPage = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    libraryPage->set_margin_top(RTScalable::scalePixelSize(8));
    libraryPage->set_margin_start(RTScalable::scalePixelSize(4));
    libraryPage->set_margin_end(RTScalable::scalePixelSize(4));

    addButton = Gtk::manage(new Gtk::Button());
    addButton->set_name("LibraryAddButton");
    addButton->get_style_context()->add_class("suggested-action");
    auto* const addBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(8)));
    addBox->set_halign(Gtk::ALIGN_CENTER);
    addBox->pack_start(*Gtk::manage(new RTImage("pe-library-add", Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_SHRINK);
    addBox->pack_start(*Gtk::manage(new Gtk::Label(M("LIBRARY_ADD_PHOTOS"))), Gtk::PACK_SHRINK);
    addButton->add(*addBox);
    addButton->set_size_request(-1, RTScalable::scalePixelSize(36));
    addButton->set_margin_start(RTScalable::scalePixelSize(2));
    addButton->set_margin_end(RTScalable::scalePixelSize(2));
    addButton->set_margin_bottom(RTScalable::scalePixelSize(14));
    addButton->signal_clicked().connect([this]() { addPhotos.emit(*addButton); });
    libraryPage->pack_start(*addButton, Gtk::PACK_SHRINK);

    addHeading(*libraryPage, M("LIBRARY_HEADING"));
    sectionList = Gtk::manage(new Gtk::ListBox());
    sectionList->set_selection_mode(Gtk::SELECTION_SINGLE);
    sectionList->set_activate_on_single_click(true);
    allRow = addSectionRow("pe-library-all", M("LIBRARY_ALL_PHOTOS"), allCount);
    importRow = addSectionRow("pe-library-import", M("LIBRARY_LAST_IMPORT"), importCount);
    markedRow = addSectionRow("pe-library-marked", M("LIBRARY_MARKED"), markedCount);
    sectionList->signal_row_activated().connect(sigc::mem_fun(*this, &LibraryPanel::onSectionActivated));
    libraryPage->pack_start(*sectionList, Gtk::PACK_SHRINK);

    addHeading(*libraryPage, M("LIBRARY_FOLDERS"));
    buildFolderView();
    auto* const folderScroll = Gtk::manage(new Gtk::ScrolledWindow());
    folderScroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
    folderScroll->set_shadow_type(Gtk::SHADOW_NONE);
    folderScroll->add(*folderView);
    libraryPage->pack_start(*folderScroll, Gtk::PACK_EXPAND_WIDGET);

    auto* const browseButton = Gtk::manage(new Gtk::Button(M("LIBRARY_BROWSE_DISKS")));
    browseButton->set_name("LibraryBrowseButton");
    browseButton->set_relief(Gtk::RELIEF_NONE);
    browseButton->set_halign(Gtk::ALIGN_START);
    browseButton->set_margin_top(RTScalable::scalePixelSize(4));
    browseButton->signal_clicked().connect(sigc::mem_fun(*this, &LibraryPanel::showBrowsePage));
    libraryPage->pack_start(*browseButton, Gtk::PACK_SHRINK);

    browseBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    auto* const backButton = Gtk::manage(new Gtk::Button(M("LIBRARY_BACK")));
    backButton->set_name("LibraryBackButton");
    backButton->set_relief(Gtk::RELIEF_NONE);
    backButton->set_halign(Gtk::ALIGN_START);
    backButton->signal_clicked().connect(sigc::mem_fun(*this, &LibraryPanel::onBackClicked));
    browseBox->pack_start(*backButton, Gtk::PACK_SHRINK);
    browseContent = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    browseBox->pack_start(*browseContent, Gtk::PACK_EXPAND_WIDGET);

    stack = Gtk::manage(new Gtk::Stack());
    stack->add(*libraryPage, "library");
    stack->add(*browseBox, "browse");
    pack_start(*stack, Gtk::PACK_EXPAND_WIDGET);

    showItem = Gtk::manage(new Gtk::MenuItem(M("LIBRARY_SHOW_IN_EXPLORER")));
    showItem->signal_activate().connect([this]() { showInExplorer(menuFolder); });
    removeItem = Gtk::manage(new Gtk::MenuItem(M("LIBRARY_REMOVE_FOLDER")));
    removeItem->signal_activate().connect([this]() {
        const Glib::ustring folder = menuFolder;
        removeFolder.emit(folder);
    });
    folderMenu.append(*showItem);
    folderMenu.append(*removeItem);
    folderMenu.show_all();
    folderMenu.attach_to_widget(*folderView);

    // A stack only shows a child that is visible itself.
    show_all_children();
    stack->set_visible_child(*libraryPage);
    updateSectionCounts();
}

LibraryPanel::~LibraryPanel()
{
    checkedTimeout.disconnect();

    // Glib::file_test and the folder walk cannot be cancelled, and a network folder that does not answer keeps
    // them busy for the system's timeout (tens of seconds). Closing the program must not wait for that: the
    // threads get a second to return and are joined; a thread still busy after that is left to finish alone.
    // It only touches the shared state (kept alive by its own pointer) and posts nothing once owner is null.
    bool returned = false;
    {
        std::unique_lock<std::mutex> lock(workerState->mutex);
        workerState->stopping = true;
        workerState->owner = nullptr;
        workerState->jobs.clear();
        workerState->jobReady.notify_all();
        const std::shared_ptr<WorkerState> state = workerState;
        returned = state->finished.wait_for(lock, std::chrono::seconds(1), [&state]() { return state->alive == 0; });
    }
    for (std::thread& thread : workers) {
        if (returned) {
            thread.join();
        } else {
            thread.detach();
        }
    }
    idleRegister.destroy();
}

void LibraryPanel::installFontSizes()
{
    static bool installed = false;
    const Glib::RefPtr<Gdk::Screen> screen = Gdk::Screen::get_default();
    if (installed || !screen) {
        return;
    }
    installed = true;

    // RTWindow forces "* { font-size }" after the theme is loaded, so the sizes are set one level above:
    // the 11 px headings of the sidebar and the 22 px titles of the catalog (the section and the empty library),
    // in Inter Display SemiBold (bundled; the system font without it) whatever the theme.
    const Glib::RefPtr<Gtk::CssProvider> provider = Gtk::CssProvider::create();
    try {
        provider->load_from_data(
            "#LibraryHeading { font-size: 0.916666em; }\n"
            "#LibraryTitle, #LibraryEmptyTitle { font-size: 1.833333em; font-weight: 600;"
            " font-family: \"Inter Display\", \"Segoe UI Variable Display\", \"Segoe UI\"; }\n");
    } catch (const Glib::Error& error) {
        std::cerr << "Library panel CSS: " << error.what() << std::endl;
        return;
    }
    Gtk::StyleContext::add_provider_for_screen(screen, provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

Gtk::Label* LibraryPanel::addHeading(Gtk::Box& box, const Glib::ustring& text)
{
    auto* const heading = Gtk::manage(new Gtk::Label(text));
    heading->set_name("LibraryHeading");
    heading->set_xalign(0);
    heading->set_margin_start(RTScalable::scalePixelSize(10));
    heading->set_margin_top(RTScalable::scalePixelSize(10));
    heading->set_margin_bottom(RTScalable::scalePixelSize(6));
    box.pack_start(*heading, Gtk::PACK_SHRINK);
    return heading;
}

Gtk::ListBoxRow* LibraryPanel::addSectionRow(const Glib::ustring& iconName, const Glib::ustring& text, Gtk::Label*& count)
{
    auto* const box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(10)));
    box->set_margin_start(RTScalable::scalePixelSize(10));
    box->set_margin_end(RTScalable::scalePixelSize(10));
    box->pack_start(*Gtk::manage(new RTImage(iconName, Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_SHRINK);
    auto* const label = Gtk::manage(new Gtk::Label(text));
    label->set_xalign(0);
    label->set_ellipsize(Pango::ELLIPSIZE_END);
    box->pack_start(*label, Gtk::PACK_EXPAND_WIDGET);
    count = Gtk::manage(new Gtk::Label());
    count->get_style_context()->add_class("library-count");
    box->pack_end(*count, Gtk::PACK_SHRINK);

    auto* const row = Gtk::manage(new Gtk::ListBoxRow());
    row->set_size_request(-1, RTScalable::scalePixelSize(32));
    row->add(*box);
    sectionList->add(*row);
    return row;
}

void LibraryPanel::buildFolderView()
{
    folderModel = Gtk::TreeStore::create(columns);
    folderView = Gtk::manage(new Gtk::TreeView(folderModel));
    folderView->set_headers_visible(false);
    folderView->set_enable_search(false);
    folderView->set_activate_on_single_click(true);
    folderView->set_tooltip_column(columns.path.index());

    iconRenderer.property_stock_size() = static_cast<guint>(Gtk::ICON_SIZE_SMALL_TOOLBAR);
    iconRenderer.set_fixed_size(-1, RTScalable::scalePixelSize(32));
    nameRenderer.property_ellipsize() = Pango::ELLIPSIZE_END;
    nameRenderer.property_xalign() = 0.f;
    countRenderer.property_xalign() = 1.f;
    countRenderer.property_xpad() = RTScalable::scalePixelSize(10);

    folderColumn.pack_start(iconRenderer, false);
    folderColumn.pack_start(nameRenderer, true);
    folderColumn.pack_end(countRenderer, false);
    folderColumn.set_cell_data_func(iconRenderer, sigc::mem_fun(*this, &LibraryPanel::folderIconData));
    folderColumn.set_cell_data_func(nameRenderer, sigc::mem_fun(*this, &LibraryPanel::folderNameData));
    folderColumn.set_cell_data_func(countRenderer, sigc::mem_fun(*this, &LibraryPanel::folderCountData));
    folderColumn.set_spacing(RTScalable::scalePixelSize(8));
    folderColumn.set_expand(true);
    folderView->append_column(folderColumn);

    folderView->signal_row_activated().connect(sigc::mem_fun(*this, &LibraryPanel::onFolderActivated));
    folderView->signal_test_expand_row().connect(sigc::mem_fun(*this, &LibraryPanel::onFolderTestExpand), false);
    folderView->signal_button_press_event().connect(sigc::mem_fun(*this, &LibraryPanel::onFolderButtonPress), false);
}

void LibraryPanel::folderIconData(Gtk::CellRenderer* renderer, const Gtk::TreeModel::iterator& iter)
{
    auto* const icon = static_cast<Gtk::CellRendererPixbuf*>(renderer);
    const Gtk::TreeModel::Row row = *iter;
    icon->property_icon_name() = row[columns.placeholder] ? Glib::ustring() : Glib::ustring("pe-library-folder");
    icon->property_sensitive() = static_cast<bool>(row[columns.available]);
}

void LibraryPanel::folderNameData(Gtk::CellRenderer* renderer, const Gtk::TreeModel::iterator& iter)
{
    auto* const text = static_cast<Gtk::CellRendererText*>(renderer);
    const Gtk::TreeModel::Row row = *iter;
    text->property_text() = static_cast<Glib::ustring>(row[columns.name]);
    // A folder that is not there is pale: the theme's colour for disabled text.
    text->property_sensitive() = static_cast<bool>(row[columns.available]);
}

void LibraryPanel::folderCountData(Gtk::CellRenderer* renderer, const Gtk::TreeModel::iterator& iter)
{
    auto* const text = static_cast<Gtk::CellRendererText*>(renderer);
    const Gtk::TreeModel::Row row = *iter;
    if (row[columns.placeholder]) {
        text->property_text() = Glib::ustring();
        return;
    }
    if (!row[columns.available]) {
        text->property_text() = M("LIBRARY_UNAVAILABLE");
        text->property_foreground_set() = false;
        text->property_sensitive() = false;
        return;
    }
    const int count = row[columns.count];
    text->property_text() = count >= 0 ? Glib::ustring::format(count) : Glib::ustring();
    // The same muted colour as the counts of the sections (.library-count in the theme).
    const Glib::RefPtr<Gtk::StyleContext> countStyle = allCount->get_style_context();
    text->property_foreground_rgba() = countStyle->get_color(countStyle->get_state());
    text->property_foreground_set() = true;
    text->property_sensitive() = true;
}

Gtk::Box* LibraryPanel::browsePage()
{
    return browseContent;
}

sigc::signal<void, LibrarySection>& LibraryPanel::signalSectionSelected()
{
    return sectionSelected;
}

sigc::signal<void, Gtk::Widget&>& LibraryPanel::signalAddPhotos()
{
    return addPhotos;
}

sigc::signal<void, Glib::ustring>& LibraryPanel::signalRemoveFolder()
{
    return removeFolder;
}

sigc::signal<void, Glib::ustring, bool>& LibraryPanel::signalAvailabilityChanged()
{
    return availabilityChanged;
}

Glib::ustring LibraryPanel::folderName(const Glib::ustring& folder)
{
    const Glib::ustring normalized = LibrarySources::normalize(folder);
    const Glib::ustring base = Glib::path_get_basename(normalized);
    if (base.empty() || base == "\\" || base == "/" || base == "." || base.substr(base.size() - 1) == ":") {
        return normalized;
    }
    return base;
}

void LibraryPanel::setSources(const LibrarySources& sources, const Glib::ustring& newLastImport)
{
    const std::vector<Glib::ustring>& folders = sources.folders();

    // Rows of folders that left the library go; the other rows keep their counts and subfolders.
    for (auto iter = folderModel->children().begin(); iter != folderModel->children().end();) {
        const Glib::ustring path = (*iter)[columns.path];
        const bool kept = std::any_of(folders.begin(), folders.end(), [&path](const Glib::ustring& folder) {
            return samePath(folder, path);
        });
        iter = kept ? std::next(iter) : folderModel->erase(iter);
    }
    // New folders come at the end, as LibrarySources adds them.
    for (const auto& folder : folders) {
        if (!findTopRow(folder)) {
            appendFolderRow(Gtk::TreeModel::iterator(), folder);
        }
    }

    if (newLastImport != lastImport) {
        lastImport = newLastImport;
        lastImportId = nextId++;
        lastImportAvailable = true;
        lastImportChecked = false;
        lastImportNextCheck = 0;
        lastImportCount = -1;
    }

    if (folders.empty()) {
        setMarkedCount(-1); // an empty library has no marked photos
    }

    updateSectionCounts();
    refreshAvailability();
}

void LibraryPanel::selectSection(const LibrarySection& section)
{
    current = section;
    pendingOpenId = 0; // another section was chosen: a pale folder that was clicked does not open by itself
    pendingOpen.clear();
    folderView->get_selection()->unselect_all();
    sectionList->unselect_all();

    if (section.kind == LibrarySection::Browse) {
        stack->set_visible_child(*browseBox);
        return;
    }

    lastLibrarySection = section;
    stack->set_visible_child(*libraryPage);
    switch (section.kind) {
        case LibrarySection::All:
            sectionList->select_row(*allRow);
            break;

        case LibrarySection::LastImport:
            sectionList->select_row(*importRow);
            break;

        case LibrarySection::Marked:
            sectionList->select_row(*markedRow);
            break;

        case LibrarySection::Folder: {
            const Gtk::TreeModel::iterator iter = findRow(section.folder, 0);
            if (iter) {
                const Gtk::TreeModel::Path path = folderModel->get_path(iter);
                Gtk::TreeModel::Path parent = path;
                if (parent.up() && !parent.empty()) {
                    folderView->expand_to_path(parent);
                }
                folderView->get_selection()->select(iter);
                folderView->scroll_to_row(path);
            }
            break;
        }

        case LibrarySection::Browse:
            break;
    }
}

void LibraryPanel::setMarkedCount(int count)
{
    setText(*markedCount, count >= 0 ? Glib::ustring::format(count) : Glib::ustring());
}

void LibraryPanel::recount(const Glib::ustring& folder)
{
    const ScanOptions scan = libraryScanOptions();
    // Only the folders of the library itself: a subfolder row is made again when its parent lists its subfolders.
    for (const Gtk::TreeModel::iterator& iter : folderModel->children()) {
        Gtk::TreeModel::Row row = *iter;
        const Glib::ustring path = row[columns.path];
        if (!row[columns.available] || !LibrarySources::isInside(folder, path)) {
            continue;
        }
        const unsigned id = row[columns.id];
        row[columns.count] = -1;
        enqueue(Job{Job::Count, path, id, scan});
        if (row[columns.listing]) {
            enqueue(Job{Job::Subfolders, path, id, scan});
        }
    }
    if (!lastImport.empty() && lastImportAvailable && LibrarySources::isInside(lastImport, folder)) {
        lastImportCount = -1;
        enqueue(Job{Job::Count, lastImport, lastImportId, scan});
    }
    updateSectionCounts();
}

void LibraryPanel::refreshCounts(const std::vector<Glib::ustring>& roots)
{
    const auto related = [&roots](const Glib::ustring& folder) {
        for (const auto& root : roots) {
            if (LibrarySources::isInside(root, folder) || LibrarySources::isInside(folder, root)) {
                return true;
            }
        }
        return false;
    };

    const ScanOptions scan = libraryScanOptions();
    std::vector<Gtk::TreeModel::Children> levels{folderModel->children()};
    while (!levels.empty()) {
        const Gtk::TreeModel::Children rows = levels.back();
        levels.pop_back();
        for (const Gtk::TreeModel::iterator& iter : rows) {
            const Gtk::TreeModel::Row row = *iter;
            if (row[columns.placeholder] || !row[columns.available]) {
                continue;
            }
            const Glib::ustring path = row[columns.path];
            if (!related(path)) {
                continue; // nor is anything below it
            }
            enqueue(Job{Job::Count, path, static_cast<unsigned>(row[columns.id]), scan});
            if (!row.children().empty()) {
                levels.push_back(row.children());
            }
        }
    }
    if (!lastImport.empty() && lastImportAvailable && related(lastImport)) {
        enqueue(Job{Job::Count, lastImport, lastImportId, scan});
    }
}

void LibraryPanel::setAddEnabled(bool enabled)
{
    addButton->set_sensitive(enabled);
}

void LibraryPanel::showBrowsePage()
{
    stack->set_visible_child(*browseBox);
}

bool LibraryPanel::isAvailable(const Glib::ustring& folder) const
{
    for (const Gtk::TreeModel::Row& row : folderModel->children()) {
        if (!row[columns.available] && LibrarySources::isInside(folder, row[columns.path])) {
            return false;
        }
    }
    const Gtk::TreeModel::iterator iter = findRow(folder, 0);
    if (iter) {
        return (*iter)[columns.available];
    }
    if (!lastImport.empty() && samePath(folder, lastImport)) {
        return lastImportAvailable;
    }
    return true;
}

void LibraryPanel::refreshAvailability()
{
    const ScanOptions scan = libraryScanOptions();
    const gint64 now = g_get_monotonic_time();
    for (const Gtk::TreeModel::Row& row : folderModel->children()) {
        if (now >= row[columns.nextCheck]) {
            enqueue(Job{Job::Probe, row[columns.path], row[columns.id], scan});
        }
    }
    if (!lastImport.empty() && now >= lastImportNextCheck) {
        enqueue(Job{Job::Probe, lastImport, lastImportId, scan});
    }
}

void LibraryPanel::whenChecked(const std::function<void()>& ready)
{
    checkedTimeout.disconnect();
    if (allChecked()) {
        checkedReady = nullptr;
        ready();
        return;
    }
    checkedReady = ready;
    // The answers come as idle callbacks (G_PRIORITY_DEFAULT_IDLE). The cut-off runs below them, so an answer
    // that has already arrived is applied before it, even when the GUI thread is busy at startup.
    checkedTimeout = Glib::signal_timeout().connect([this]() -> bool {
        finishFirstCheck();
        return false;
    }, FIRST_CHECK_WAIT_MS, Glib::PRIORITY_LOW);
}

bool LibraryPanel::allChecked() const
{
    for (const Gtk::TreeModel::Row& row : folderModel->children()) {
        if (!row[columns.checked]) {
            return false;
        }
    }
    return lastImport.empty() || lastImportChecked;
}

void LibraryPanel::finishFirstCheck()
{
    // A folder that has not answered yet is treated as not there, so the section that opens now does not walk
    // it in the GUI thread. Its check goes on; when it says the folder is there, the row comes back.
    for (const Gtk::TreeModel::iterator& iter : folderModel->children()) {
        Gtk::TreeModel::Row row = *iter;
        if (!row[columns.checked] && row[columns.available]) {
            row[columns.available] = false;
            resetSubfolders(iter);
        }
    }
    if (!lastImport.empty() && !lastImportChecked) {
        lastImportAvailable = false;
    }
    updateSectionCounts();

    std::function<void()> ready;
    std::swap(ready, checkedReady);
    if (ready) {
        ready();
    }
}

void LibraryPanel::onSectionActivated(Gtk::ListBoxRow* row)
{
    folderView->get_selection()->unselect_all();
    LibrarySection section{LibrarySection::All, Glib::ustring()};
    if (row == importRow) {
        section.kind = LibrarySection::LastImport;
    } else if (row == markedRow) {
        section.kind = LibrarySection::Marked;
    }
    sectionSelected.emit(section);
}

void LibraryPanel::onFolderActivated(const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn* column)
{
    const Gtk::TreeModel::iterator iter = folderModel->get_iter(path);
    if (!iter || (*iter)[columns.placeholder]) {
        return;
    }
    const Glib::ustring folder = (*iter)[columns.path];
    if (!(*iter)[columns.available]) {
        // A pale folder is not walked here: the worker asks again, and it opens only if it is there now.
        // Meanwhile the open section stays highlighted.
        const unsigned id = (*iter)[columns.id];
        if (current.kind != LibrarySection::Browse) {
            selectSection(current);
        }
        pendingOpen = folder;
        pendingOpenId = id;
        enqueue(Job{Job::Probe, folder, id, libraryScanOptions()}, true);
        return;
    }
    sectionList->unselect_all();
    sectionSelected.emit(LibrarySection{LibrarySection::Folder, folder});
}

bool LibraryPanel::onFolderTestExpand(const Gtk::TreeModel::iterator& iter, const Gtk::TreeModel::Path& path)
{
    Gtk::TreeModel::Row row = *iter;
    if (!row[columns.available]) {
        return true; // a folder that is not there has nothing to show
    }
    if (!row[columns.listing]) {
        row[columns.listing] = true;
        // The placeholder stays under the row until the worker has read the subfolders.
        enqueue(Job{Job::Subfolders, row[columns.path], row[columns.id], libraryScanOptions()}, true);
    }
    return false;
}

bool LibraryPanel::onFolderButtonPress(GdkEventButton* event)
{
    if (event->type != GDK_BUTTON_PRESS || event->button != 3) {
        return false;
    }

    Gtk::TreeModel::Path path;
    Gtk::TreeViewColumn* column = nullptr;
    int cellX = 0;
    int cellY = 0;
    if (!folderView->get_path_at_pos(static_cast<int>(event->x), static_cast<int>(event->y), path, column, cellX, cellY)) {
        return true;
    }
    const Gtk::TreeModel::iterator iter = folderModel->get_iter(path);
    if (!iter || (*iter)[columns.placeholder]) {
        return true;
    }

    menuFolder = (*iter)[columns.path];
    // Explorer would touch a folder that is not there in the GUI thread and could hang on a network path.
    showItem->set_sensitive((*iter)[columns.available]);
    // Only the folders of the library itself can leave it; a subfolder belongs to its folder.
    removeItem->set_visible(path.size() == 1);
    folderMenu.popup_at_pointer(reinterpret_cast<GdkEvent*>(event));
    return true;
}

void LibraryPanel::onBackClicked()
{
    if (current.kind == LibrarySection::Browse) {
        // The grid shows a folder of «Browse disks»: going back opens the library section again.
        sectionSelected.emit(lastLibrarySection);
    } else {
        stack->set_visible_child(*libraryPage);
    }
}

void LibraryPanel::showInExplorer(const Glib::ustring& folder)
{
    try {
        if (Gio::AppInfo::launch_default_for_uri(Gio::File::create_for_path(folder)->get_uri())) {
            return;
        }
    } catch (const Glib::Error& error) {
#ifndef _WIN32
        std::cerr << "Show in file manager: " << error.what() << std::endl;
#endif
    }
#ifdef _WIN32
    // GLib on Windows has no default handler for folders (inode/directory): the shell opens them.
    wchar_t* const wideFolder = reinterpret_cast<wchar_t*>(g_utf8_to_utf16(folder.c_str(), -1, nullptr, nullptr, nullptr));
    if (wideFolder) {
        ShellExecuteW(nullptr, L"open", wideFolder, nullptr, nullptr, SW_SHOWNORMAL);
        g_free(wideFolder);
    }
#endif
}

Gtk::TreeModel::iterator LibraryPanel::findTopRow(const Glib::ustring& folder) const
{
    for (const Gtk::TreeModel::iterator& iter : folderModel->children()) {
        if (samePath(static_cast<Glib::ustring>((*iter)[columns.path]), folder)) {
            return iter;
        }
    }
    return Gtk::TreeModel::iterator();
}

Gtk::TreeModel::iterator LibraryPanel::findRow(const Glib::ustring& folder, unsigned id) const
{
    // id 0: any row showing the folder; otherwise exactly the row the result was asked for.
    std::vector<Gtk::TreeModel::Children> levels{folderModel->children()};
    while (!levels.empty()) {
        const Gtk::TreeModel::Children rows = levels.back();
        levels.pop_back();
        for (const Gtk::TreeModel::iterator& iter : rows) {
            const Gtk::TreeModel::Row row = *iter;
            if (row[columns.placeholder]) {
                continue;
            }
            const Glib::ustring path = row[columns.path];
            if (id == 0 ? samePath(path, folder) : (row[columns.id] == id && path == folder)) {
                return iter;
            }
            if (!row.children().empty()) {
                levels.push_back(row.children());
            }
        }
    }
    return Gtk::TreeModel::iterator();
}

Gtk::TreeModel::iterator LibraryPanel::appendFolderRow(const Gtk::TreeModel::iterator& parent, const Glib::ustring& folder)
{
    const Gtk::TreeModel::iterator iter = parent ? folderModel->append(parent->children()) : folderModel->append();
    Gtk::TreeModel::Row row = *iter;
    row[columns.name] = folderName(folder);
    row[columns.path] = folder;
    row[columns.count] = -1;
    row[columns.available] = true;
    row[columns.checked] = false;
    row[columns.nextCheck] = 0;
    row[columns.placeholder] = false;
    row[columns.listing] = false;
    row[columns.id] = nextId++;
    appendPlaceholder(iter);
    return iter;
}

void LibraryPanel::appendPlaceholder(const Gtk::TreeModel::iterator& parent)
{
    Gtk::TreeModel::Row placeholder = *folderModel->append(parent->children());
    placeholder[columns.count] = -1;
    placeholder[columns.available] = true;
    placeholder[columns.checked] = true;
    placeholder[columns.nextCheck] = 0;
    placeholder[columns.placeholder] = true;
    placeholder[columns.listing] = true;
    placeholder[columns.id] = 0;
}

void LibraryPanel::resetSubfolders(const Gtk::TreeModel::iterator& iter)
{
    Gtk::TreeModel::Row row = *iter;
    if (!row[columns.listing]) {
        return;
    }
    // The subfolders are read again the next time the row is opened.
    folderView->collapse_row(folderModel->get_path(iter));
    while (!row.children().empty()) {
        folderModel->erase(row.children().begin());
    }
    appendPlaceholder(iter);
    row[columns.listing] = false;
}

void LibraryPanel::updateSectionCounts()
{
    // All photos: the sum over the folders that are there, once each of them is counted.
    int total = 0;
    bool known = !folderModel->children().empty();
    for (const Gtk::TreeModel::Row& row : folderModel->children()) {
        if (row[columns.available]) {
            const int count = row[columns.count];
            if (count < 0) {
                known = false;
            } else {
                total += count;
            }
        }
    }
    setText(*allCount, known ? Glib::ustring::format(total) : Glib::ustring());

    // Without folders there is no last import to count, even if its folder is still on the disk
    const bool importMissing = !folderModel->children().empty() && !lastImport.empty() && !lastImportAvailable;
    if (importMissing) {
        importRow->get_style_context()->add_class("library-unavailable");
        setText(*importCount, M("LIBRARY_UNAVAILABLE"));
    } else {
        importRow->get_style_context()->remove_class("library-unavailable");
        setText(*importCount, !folderModel->children().empty() && !lastImport.empty() && lastImportCount >= 0 ? Glib::ustring::format(lastImportCount) : Glib::ustring());
    }
}

void LibraryPanel::enqueue(Job job, bool urgent)
{
    WorkerState& state = *workerState;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.stopping) {
            return;
        }
        const auto sameJob = [&job](const Job& other) {
            return other.kind == job.kind && other.id == job.id && other.folder == job.folder;
        };
        for (const Job& running : state.running) {
            if (sameJob(running)) {
                return; // its answer is on the way
            }
        }
        for (auto queued = state.jobs.begin(); queued != state.jobs.end(); ++queued) {
            if (sameJob(*queued)) {
                if (urgent && queued != state.jobs.begin()) {
                    Job moved = *queued;
                    state.jobs.erase(queued);
                    state.jobs.push_front(std::move(moved));
                }
                return;
            }
        }
        if (urgent) {
            state.jobs.push_front(std::move(job));
        } else if (job.kind == Job::Count) {
            state.jobs.push_back(std::move(job));
        } else {
            // Before the first count: probes and listings are quick, a count can walk a big folder.
            const auto firstCount = std::find_if(state.jobs.begin(), state.jobs.end(), [](const Job& queued) {
                return queued.kind == Job::Count;
            });
            state.jobs.insert(firstCount, std::move(job));
        }
        if (state.jobs.size() > state.idle && workers.size() < MAX_WORKERS) {
            ++state.alive;
            workers.emplace_back(&LibraryPanel::work, workerState);
        }
    }
    state.jobReady.notify_one();
}

void LibraryPanel::work(std::shared_ptr<WorkerState> state)
{
    // Worker thread: Glib and Gio only, and the shared state. Results go to the GUI thread through the owner's
    // idleRegister, posted under the state's lock so that the destructor (which clears owner) never races them.
    const auto post = [&state](const std::function<void(LibraryPanel*)>& apply) {
        // Called with the lock held.
        LibraryPanel* const owner = state->owner;
        if (!state->stopping && owner) {
            owner->idleRegister.add([owner, apply]() -> bool {
                apply(owner);
                return false;
            });
        }
    };

    std::unique_lock<std::mutex> lock(state->mutex);
    for (;;) {
        ++state->idle;
        state->jobReady.wait(lock, [&state]() { return state->stopping || !state->jobs.empty(); });
        --state->idle;
        if (state->stopping) {
            break;
        }
        const Job job = state->jobs.front();
        state->jobs.pop_front();
        const auto runningJob = state->running.insert(state->running.end(), job);
        lock.unlock();

        std::function<void(LibraryPanel*)> apply;
        const Glib::ustring folder = job.folder;
        const unsigned id = job.id;
        if (job.kind == Job::Probe) {
            // A network folder that does not answer blocks here for the system's timeout; the other threads go on.
            const gint64 start = g_get_monotonic_time();
            const bool available = Glib::file_test(folder, Glib::FILE_TEST_IS_DIR);
            const bool slow = g_get_monotonic_time() - start > SLOW_CHECK;
            apply = [folder, id, available, slow](LibraryPanel* panel) {
                panel->applyCheck(folder, id, available, slow);
            };
        } else if (job.kind == Job::Count) {
            int count = -1;
            if (!state->stopping && Glib::file_test(folder, Glib::FILE_TEST_IS_DIR)) {
                std::vector<Glib::ustring> files;
                listImageFiles(folder, job.scan, files, nullptr);
                count = static_cast<int>(files.size());
            }
            apply = [folder, id, count](LibraryPanel* panel) {
                panel->applyCount(folder, id, count);
            };
        } else {
            // Without the export folders, which the counts leave out too
            const std::vector<Glib::ustring> names = listSubfolders(folder, job.scan);
            apply = [folder, id, names](LibraryPanel* panel) {
                panel->applySubfolders(folder, id, names);
            };
        }

        lock.lock();
        state->running.erase(runningJob);
        if (state->stopping) {
            break;
        }
        post(apply);
    }
    --state->alive;
    state->finished.notify_all();
}

void LibraryPanel::applyCheck(const Glib::ustring& folder, unsigned id, bool available, bool slow)
{
    // A folder that answered slowly (a network path that is gone) is not asked every 5 s. A quick "not there"
    // keeps the 5 s rhythm, so a card that is put back shows up soon.
    const gint64 nextCheck = slow ? g_get_monotonic_time() + CHECK_BACKOFF : 0;
    bool changed = false;
    bool uncounted = false;
    if (id == lastImportId && folder == lastImport) {
        changed = available != lastImportAvailable;
        lastImportAvailable = available;
        lastImportChecked = true;
        lastImportNextCheck = nextCheck;
        if (!available) {
            lastImportCount = -1;
        }
        uncounted = lastImportCount < 0;
    } else {
        const Gtk::TreeModel::iterator iter = findRow(folder, id);
        if (!iter) {
            return; // the row is gone or was made again: the result is stale
        }
        Gtk::TreeModel::Row row = *iter;
        changed = row[columns.available] != available;
        if (changed) {
            row[columns.available] = available;
        }
        if (!row[columns.checked]) {
            row[columns.checked] = true;
        }
        if (row[columns.nextCheck] != nextCheck) {
            row[columns.nextCheck] = nextCheck;
        }
        if (!available) {
            if (row[columns.count] != -1) {
                row[columns.count] = -1;
            }
            resetSubfolders(iter);
        }
        uncounted = row[columns.count] < 0;
    }

    updateSectionCounts();
    if (available && uncounted) {
        // At the back of the queue: the probes of the other folders go first.
        enqueue(Job{Job::Count, folder, id, libraryScanOptions()});
    }
    if (changed) {
        availabilityChanged.emit(folder, available);
    }

    if (pendingOpenId == id && pendingOpen == folder) {
        pendingOpenId = 0;
        pendingOpen.clear();
        if (available) {
            sectionList->unselect_all();
            sectionSelected.emit(LibrarySection{LibrarySection::Folder, folder});
        }
    }
    if (checkedReady && allChecked()) {
        checkedTimeout.disconnect();
        finishFirstCheck();
    }
}

void LibraryPanel::applyCount(const Glib::ustring& folder, unsigned id, int count)
{
    if (count < 0) {
        return; // the folder could not be read: its probe says whether it is there
    }
    if (id == lastImportId && folder == lastImport) {
        if (!lastImportAvailable || lastImportCount == count) {
            return;
        }
        lastImportCount = count;
    } else {
        const Gtk::TreeModel::iterator iter = findRow(folder, id);
        if (!iter || !(*iter)[columns.available] || (*iter)[columns.count] == count) {
            return; // stale, not there, or unchanged
        }
        (*iter)[columns.count] = count;
    }
    updateSectionCounts();
}

void LibraryPanel::applySubfolders(const Glib::ustring& folder, unsigned id, const std::vector<Glib::ustring>& names)
{
    const Gtk::TreeModel::iterator iter = findRow(folder, id);
    if (!iter || !(*iter)[columns.listing]) {
        return;
    }

    // New rows go in before the placeholder leaves, so an open row stays open.
    std::vector<Gtk::TreeModel::iterator> old;
    for (const Gtk::TreeModel::iterator& child : iter->children()) {
        old.push_back(child);
    }
    const ScanOptions scan = libraryScanOptions();
    for (const auto& name : names) {
        // The subfolder was just listed, so it is there: it only needs its count.
        const Glib::ustring path = Glib::build_filename(folder, name);
        const Gtk::TreeModel::iterator child = appendFolderRow(iter, path);
        enqueue(Job{Job::Count, path, static_cast<unsigned>((*child)[columns.id]), scan});
    }
    for (const auto& child : old) {
        folderModel->erase(child);
    }
}

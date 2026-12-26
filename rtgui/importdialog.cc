// SPDX-License-Identifier: GPL-3.0-or-later
#include "importdialog.h"
#include "appname.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <set>

#include "cachemanager.h"
#include "filecatalog.h"
#include "librarypanel.h"
#include "librarysources.h"
#include "multilangmgr.h"
#include "placesbrowser.h"
#include "rtimage.h"
#include "rtscalable.h"
#include "sourcepicker.h"
#include "thumbnail.h"

#include "rtengine/iimage.h"
#include "rtengine/procparams.h"
#include "rtengine/rt_math.h"

namespace
{

constexpr int PREVIEW_COUNT = 6;
constexpr int TILE_WIDTH = 96;
constexpr int TILE_HEIGHT = 64;   // 3:2, as in the mockup
constexpr int TILE_RADIUS = 6;
constexpr int PREVIEW_HEIGHT = 96; // asked of processThumbImage: a 3:2 landscape covers a tile without enlarging

void installFontSizes()
{
    static bool installed = false;
    const Glib::RefPtr<Gdk::Screen> screen = Gdk::Screen::get_default();
    if (installed || !screen) {
        return;
    }
    installed = true;

    // RTWindow forces "* { font-size }" after the theme is loaded, so the size is set one level above.
    const Glib::RefPtr<Gtk::CssProvider> provider = Gtk::CssProvider::create();
    try {
        provider->load_from_data("#ImportDialog .import-small { font-size: 0.916666em; }\n");
    } catch (const Glib::Error& error) {
        std::cerr << "Import window CSS: " << error.what() << std::endl;
        return;
    }
    Gtk::StyleContext::add_provider_for_screen(screen, provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

Gtk::Label* smallLabel(const Glib::ustring& text)
{
    auto* const label = Gtk::manage(new Gtk::Label(text));
    label->get_style_context()->add_class("import-small");
    label->set_xalign(0);
    return label;
}

Gtk::Button* linkButton(const Glib::ustring& text)
{
    auto* const button = Gtk::manage(new Gtk::Button(text));
    button->set_relief(Gtk::RELIEF_NONE);
    button->get_style_context()->add_class("import-link");
    button->set_valign(Gtk::ALIGN_CENTER);
    return button;
}

// A label that takes the width it is given instead of asking for the width of its whole text.
void letShrink(Gtk::Label& label, Pango::EllipsizeMode mode)
{
    label.set_ellipsize(mode);
    label.set_max_width_chars(1);
    label.set_hexpand(true);
    label.set_xalign(0);
}

// The folder that holds all the files (the folder of the first one if they are on different drives).
Glib::ustring commonFolderOf(const std::vector<Glib::ustring>& files)
{
    if (files.empty()) {
        return Glib::ustring();
    }
    Glib::ustring common = Glib::path_get_dirname(files.front());
    for (const auto& file : files) {
        Glib::ustring candidate = common;
        while (!LibrarySources::isInside(file, candidate)) {
            const Glib::ustring parent = Glib::path_get_dirname(candidate);
            if (parent == candidate) {
                return Glib::path_get_dirname(files.front());
            }
            candidate = parent;
        }
        common = candidate;
    }
    return common;
}

// "D:\Photos\2026\Trip" -> "D: › Photos › 2026 › Trip"
Glib::ustring arrowPath(const Glib::ustring& folder)
{
    const std::string path = LibrarySources::normalize(folder).raw();
    std::string shown;
    std::string::size_type start = 0;
    while (start <= path.size()) {
        std::string::size_type end = path.find_first_of("\\/", start);
        if (end == std::string::npos) {
            end = path.size();
        }
        if (end > start) {
            if (!shown.empty()) {
                shown += " \u203a ";
            }
            shown += path.substr(start, end - start);
        }
        start = end + 1;
    }
    return Glib::ustring(shown);
}

// The photos given by path: sizes and folders, as summarize() gives them for a folder. Worker thread.
libraryimport::SourceSummary summarizeFiles(const std::vector<Glib::ustring>& files, const Glib::ustring& folder,
                                            const std::atomic<bool>& cancel,
                                            const std::vector<Glib::ustring>& others = std::vector<Glib::ustring>())
{
    libraryimport::SourceSummary summary;
    summary.files = files;
    summary.bytes = 0;
    std::sort(summary.files.begin(), summary.files.end(), [](const Glib::ustring& a, const Glib::ustring& b) {
        return a.raw() < b.raw();
    });
    std::set<std::string> folders;
    const Glib::ustring root = LibrarySources::normalize(folder).casefold();
    for (const auto& file : summary.files) {
        if (cancel) {
            break;
        }
        try {
            summary.bytes += Gio::File::create_for_path(file)->query_info(G_FILE_ATTRIBUTE_STANDARD_SIZE)->get_size();
        } catch (const Glib::Error&) {
        }
        const Glib::ustring dir = LibrarySources::normalize(Glib::path_get_dirname(file)).casefold();
        if (dir != root) {
            folders.insert(dir.raw());
        }
    }
    summary.subfolders = static_cast<int>(folders.size());
    // Dropped files that are no photos stay behind, except the sidecars of the dropped photos: they travel with them.
    summary.leftOut = libraryimport::leftOutFiles(summary.files, others);
    return summary;
}

// The files that are not inside folder: a copy leaves out what an earlier import put into its root.
std::vector<Glib::ustring> filesOutside(const std::vector<Glib::ustring>& files, const Glib::ustring& folder)
{
    std::vector<Glib::ustring> outside;
    outside.reserve(files.size());
    for (const auto& file : files) {
        if (!LibrarySources::isInside(file, folder)) {
            outside.push_back(file);
        }
    }
    return outside;
}

// A preview the way the catalog builds it (PreviewLoader, ThumbImageUpdater). Worker thread: no widgets.
bool buildPreview(const Glib::ustring& file, int height, std::vector<guint8>& rgb, int& width, int& rows)
{
    // As in PreviewLoader, whatever making the thumbnail throws stays here; the reference taken by getEntry is
    // given back on every path.
    Thumbnail* thumbnail = nullptr;
    bool built = false;
    try {
        thumbnail = cacheMgr->getEntry(file);
        if (thumbnail) {
            double scale = 1.0;
            const std::unique_ptr<rtengine::IImage8> image(thumbnail->processThumbImage(thumbnail->getProcParams(), height, scale));
            if (image && image->getWidth() > 0 && image->getHeight() > 0 && image->getData()) {
                width = image->getWidth();
                rows = image->getHeight();
                rgb.assign(image->getData(), image->getData() + static_cast<std::size_t>(width) * rows * 3);
                built = true;
            }
        }
    } catch (...) {
        built = false;
    }
    if (thumbnail) {
        thumbnail->decreaseRef();
    }
    return built;
}

}

// A rounded tile: grey (the theme's background colour) until its preview comes; "+N" on the last one.
class ImportDialog::PreviewTile final : public Gtk::DrawingArea
{
public:
    PreviewTile()
    {
        get_style_context()->add_class("import-preview");
        set_size_request(RTScalable::scalePixelSize(TILE_WIDTH), RTScalable::scalePixelSize(TILE_HEIGHT));
    }

    void setImage(const Glib::RefPtr<Gdk::Pixbuf>& newImage)
    {
        image = newImage;
        queue_draw();
    }

    void setMore(int count)
    {
        if (more != count) {
            more = count;
            queue_draw();
        }
    }

protected:
    bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override
    {
        const double w = get_allocated_width();
        const double h = get_allocated_height();
        const double r = std::min(static_cast<double>(RTScalable::scalePixelSize(TILE_RADIUS)), std::min(w, h) / 2.0);

        cr->save();
        cr->begin_new_sub_path();
        cr->arc(w - r, r, r, -rtengine::RT_PI / 2.0, 0.0);
        cr->arc(w - r, h - r, r, 0.0, rtengine::RT_PI / 2.0);
        cr->arc(r, h - r, r, rtengine::RT_PI / 2.0, rtengine::RT_PI);
        cr->arc(r, r, r, rtengine::RT_PI, 3.0 * rtengine::RT_PI / 2.0);
        cr->close_path();
        cr->clip();

        const Glib::RefPtr<Gtk::StyleContext> style = get_style_context();
        style->render_background(cr, 0, 0, w, h);
        if (image) {
            // Centred and cut to the tile, as object-fit: cover.
            Gdk::Cairo::set_source_pixbuf(cr, image, (w - image->get_width()) / 2.0, (h - image->get_height()) / 2.0);
            cr->paint();
        }
        if (more > 0) {
            cr->set_source_rgba(0.0, 0.0, 0.0, 0.55);
            cr->paint();
            const Glib::RefPtr<Pango::Layout> layout = create_pango_layout("+" + Glib::ustring::format(more));
            Pango::FontDescription font = style->get_font(style->get_state());
            font.set_weight(Pango::WEIGHT_SEMIBOLD);
            layout->set_font_description(font);
            int textW = 0;
            int textH = 0;
            layout->get_pixel_size(textW, textH);
            style->render_layout(cr, (w - textW) / 2.0, (h - textH) / 2.0, layout);
        }
        cr->restore();
        return true;
    }

private:
    Glib::RefPtr<Gdk::Pixbuf> image;
    int more = 0;
};

ImportDialog::ImportDialog(Gtk::Window& parent, const Request& initial, const Glib::ustring& importRoot) :
    Gtk::Dialog(M("LIBRARY_ADD_PHOTOS"), parent, true),
    root(importRoot.empty() ? Glib::ustring(Glib::build_filename(PlacesBrowser::userPicturesDir(), APP_NAME)) : importRoot),
    scan(libraryScanOptions())
{
    set_name("ImportDialog");
    set_resizable(false);
    installFontSizes();
    const auto px = [](int size) { return RTScalable::scalePixelSize(size); };

    auto* const sheet = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    sheet->set_margin_start(px(22));
    sheet->set_margin_end(px(22));
    sheet->set_margin_top(px(20));
    sheet->set_margin_bottom(px(18));
    get_content_area()->pack_start(*sheet, Gtk::PACK_EXPAND_WIDGET);

    // The source: folder icon, path, summary, «Change…».
    auto* const source = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, px(12)));
    source->set_name("ImportSource");
    auto* const icon = Gtk::manage(new Gtk::Box());
    icon->set_name("ImportSourceIcon");
    icon->set_size_request(px(36), px(36));
    icon->set_valign(Gtk::ALIGN_CENTER);
    icon->set_margin_start(px(14));
    icon->set_margin_top(px(12));
    icon->set_margin_bottom(px(12));
    icon->pack_start(*Gtk::manage(new RTImage("pe-library-folder", Gtk::ICON_SIZE_LARGE_TOOLBAR)), Gtk::PACK_EXPAND_WIDGET);
    source->pack_start(*icon, Gtk::PACK_SHRINK);
    auto* const sourceText = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, px(2)));
    sourceText->set_valign(Gtk::ALIGN_CENTER);
    pathLabel = Gtk::manage(new Gtk::Label());
    pathLabel->set_name("ImportPath");
    letShrink(*pathLabel, Pango::ELLIPSIZE_MIDDLE);
    sourceText->pack_start(*pathLabel, Gtk::PACK_SHRINK);
    summaryLabel = smallLabel("");
    letShrink(*summaryLabel, Pango::ELLIPSIZE_END);
    sourceText->pack_start(*summaryLabel, Gtk::PACK_SHRINK);
    // What a copy will not bring, shown under the summary when there is any.
    heldLabel = smallLabel("");
    letShrink(*heldLabel, Pango::ELLIPSIZE_END);
    heldLabel->set_no_show_all(true);
    sourceText->pack_start(*heldLabel, Gtk::PACK_SHRINK);
    leftOutLabel = smallLabel("");
    letShrink(*leftOutLabel, Pango::ELLIPSIZE_END);
    leftOutLabel->set_no_show_all(true);
    sourceText->pack_start(*leftOutLabel, Gtk::PACK_SHRINK);
    source->pack_start(*sourceText, Gtk::PACK_EXPAND_WIDGET);
    auto* const changeSource = linkButton(M("LIBRARY_IMPORT_CHANGE"));
    changeSource->set_margin_end(px(8));
    sourcepicker::fillMenu(sourceMenu, [this]() { chooseSourcePhotos(); }, [this]() { chooseSourceFolder(); });
    changeSource->signal_clicked().connect([this, changeSource]() { sourcepicker::popupMenu(sourceMenu, *changeSource); });
    source->pack_start(*changeSource, Gtk::PACK_SHRINK);
    sheet->pack_start(*source, Gtk::PACK_SHRINK);

    // Six previews of the first photos.
    auto* const strip = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, px(4)));
    strip->set_margin_top(px(12));
    strip->set_margin_bottom(px(6));
    for (int i = 0; i < PREVIEW_COUNT; ++i) {
        PreviewTile* const tile = Gtk::manage(new PreviewTile());
        tiles.push_back(tile);
        strip->pack_start(*tile, Gtk::PACK_SHRINK);
    }
    sheet->pack_start(*strip, Gtk::PACK_SHRINK);

    // Include subfolders.
    subfoldersSwitch = Gtk::manage(new Gtk::Switch());
    subfoldersSwitch->set_active(true);
    Gtk::Label* subfoldersHint = nullptr;
    subfoldersRow = addRow(*sheet, M("LIBRARY_IMPORT_SUBFOLDERS"), subfoldersHint, *subfoldersSwitch);
    subfoldersHint->set_text(M("LIBRARY_IMPORT_SUBFOLDERS_HINT"));

    // Files: keep in place or copy.
    auto* const mode = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL));
    mode->set_name("ImportMode");
    mode->get_style_context()->add_class("linked");
    keepButton = Gtk::manage(new Gtk::RadioButton(M("LIBRARY_IMPORT_KEEP")));
    copyButton = Gtk::manage(new Gtk::RadioButton(M("LIBRARY_IMPORT_COPY")));
    Gtk::RadioButton::Group group = keepButton->get_group();
    copyButton->set_group(group);
    keepButton->set_mode(false);
    copyButton->set_mode(false);
    // The two halves sit 2 px inside the field that #ImportMode draws around them.
    for (Gtk::RadioButton* half : {keepButton, copyButton}) {
        half->set_margin_top(px(2));
        half->set_margin_bottom(px(2));
    }
    keepButton->set_margin_start(px(2));
    copyButton->set_margin_end(px(2));
    mode->pack_start(*keepButton, Gtk::PACK_SHRINK);
    mode->pack_start(*copyButton, Gtk::PACK_SHRINK);
    addRow(*sheet, M("LIBRARY_IMPORT_FILES"), cardHint, *mode);
    cardHint->set_text(M("LIBRARY_IMPORT_CARD_HINT"));
    cardHint->set_line_wrap(true);
    cardHint->set_max_width_chars(44);
    cardHint->set_no_show_all(true);

    // To: the dated folder of the copy.
    destinationRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, px(6)));
    destinationRow->set_margin_start(px(2));
    destinationRow->set_margin_end(px(2));
    destinationRow->set_margin_top(px(10));
    auto* const destinationTitle = Gtk::manage(new Gtk::Label(M("LIBRARY_IMPORT_DESTINATION")));
    destinationTitle->set_name("ImportDestinationTitle");
    destinationRow->pack_start(*destinationTitle, Gtk::PACK_SHRINK);
    destinationLabel = Gtk::manage(new Gtk::Label());
    destinationLabel->set_name("ImportDestinationPath");
    letShrink(*destinationLabel, Pango::ELLIPSIZE_START);
    destinationRow->pack_start(*destinationLabel, Gtk::PACK_EXPAND_WIDGET);
    auto* const changeRoot = linkButton(M("LIBRARY_IMPORT_CHANGE"));
    changeRoot->signal_clicked().connect(sigc::mem_fun(*this, &ImportDialog::chooseRoot));
    destinationRow->pack_start(*changeRoot, Gtk::PACK_SHRINK);
    sheet->pack_start(*destinationRow, Gtk::PACK_SHRINK);

    // Dropped photos kept in place: their whole folder joins the library.
    folderNote = Gtk::manage(new Gtk::Label());
    folderNote->set_name("ImportFolderNote");
    folderNote->set_xalign(0);
    folderNote->set_line_wrap(true);
    folderNote->set_max_width_chars(60);
    folderNote->set_margin_start(px(2));
    folderNote->set_margin_top(px(10));
    folderNote->set_no_show_all(true);
    sheet->pack_start(*folderNote, Gtk::PACK_SHRINK);

    auto* const footer = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, px(8)));
    footer->set_halign(Gtk::ALIGN_END);
    footer->set_margin_top(px(14));
    auto* const cancelButton = Gtk::manage(new Gtk::Button(M("GENERAL_CANCEL")));
    cancelButton->set_size_request(-1, px(34));
    cancelButton->signal_clicked().connect([this]() { response(Gtk::RESPONSE_CANCEL); });
    footer->pack_start(*cancelButton, Gtk::PACK_SHRINK);
    addButton = Gtk::manage(new Gtk::Button(M("LIBRARY_ADD_PHOTOS")));
    addButton->set_name("ImportAddButton");
    addButton->get_style_context()->add_class("suggested-action");
    addButton->set_size_request(-1, px(34));
    addButton->signal_clicked().connect([this]() { response(Gtk::RESPONSE_OK); });
    footer->pack_start(*addButton, Gtk::PACK_SHRINK);
    sheet->pack_start(*footer, Gtk::PACK_SHRINK);

    copyButton->signal_toggled().connect(sigc::mem_fun(*this, &ImportDialog::onModeChanged));
    subfoldersSwitch->property_active().signal_changed().connect(sigc::mem_fun(*this, &ImportDialog::onSubfoldersChanged));

    // Rows with children are shown here and hidden by setSource as the source needs: no_show_all on a row
    // would keep its children hidden when the row itself is shown later.
    show_all_children();
    worker = std::thread(&ImportDialog::work, this);
    setSource(initial);
}

ImportDialog::~ImportDialog()
{
    // The walk stops at its next entry and a preview at the end of its file, so closing does not wait for a big tree.
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
        summaryCancel = true;
    }
    wake.notify_all();
    if (worker.joinable()) {
        worker.join();
    }
    idleRegister.destroy();
}

Gtk::Box* ImportDialog::addRow(Gtk::Box& sheet, const Glib::ustring& title, Gtk::Label*& hint, Gtk::Widget& control)
{
    auto* const row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    auto* const line = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(16)));
    line->set_margin_start(RTScalable::scalePixelSize(2));
    line->set_margin_end(RTScalable::scalePixelSize(2));
    line->set_margin_top(RTScalable::scalePixelSize(12));
    line->set_margin_bottom(RTScalable::scalePixelSize(12));
    auto* const labels = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, RTScalable::scalePixelSize(2)));
    labels->set_valign(Gtk::ALIGN_CENTER);
    auto* const titleLabel = Gtk::manage(new Gtk::Label(title));
    titleLabel->set_xalign(0);
    labels->pack_start(*titleLabel, Gtk::PACK_SHRINK);
    hint = smallLabel("");
    labels->pack_start(*hint, Gtk::PACK_SHRINK);
    line->pack_start(*labels, Gtk::PACK_EXPAND_WIDGET);
    control.set_valign(Gtk::ALIGN_CENTER);
    line->pack_end(control, Gtk::PACK_SHRINK);
    row->pack_start(*line, Gtk::PACK_SHRINK);
    row->pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_HORIZONTAL)), Gtk::PACK_SHRINK);
    sheet.pack_start(*row, Gtk::PACK_SHRINK);
    return row;
}

bool ImportDialog::run(Choice& choice)
{
    const int answer = Gtk::Dialog::run();
    hide();
    const Summary& summary = currentSummary();
    if (answer != Gtk::RESPONSE_OK || !summary.ready || summary.data.files.empty()) {
        return false;
    }
    choice.copy = copying();
    choice.recursive = effectiveRecursive();
    choice.source = commonFolder;
    choice.card = card;
    choice.root = copying() ? root : Glib::ustring();
    choice.destination = copying() ? destinationFolder() : Glib::ustring();
    choice.files = copying() ? summary.data.files : std::vector<Glib::ustring>();
    return true;
}

void ImportDialog::setSource(const Request& newRequest)
{
    request = newRequest;
    std::sort(request.files.begin(), request.files.end(), [](const Glib::ustring& a, const Glib::ustring& b) {
        return a.raw() < b.raw();
    });
    commonFolder = request.files.empty() ? request.folder : commonFolderOf(request.files);
    removable = libraryimport::isRemovable(commonFolder); // GetDriveType: no disk access
    // The DCIM look-up reads the disk, so the worker does it and applyCard follows.
    card = removable;
    cardPending = true;
    ++sourceGeneration;
    modeTouched = false;

    // A memory card and dropped photos are copied by default; a folder on a fixed disk stays where it is.
    ignoreSignals = true;
    if (!request.files.empty() || removable) {
        copyButton->set_active(true);
    } else {
        keepButton->set_active(true);
    }
    ignoreSignals = false;
    syncSwitch();

    pathLabel->set_text(commonFolder);
    pathLabel->set_tooltip_text(commonFolder);
    subfoldersRow->set_visible(request.files.empty());
    cardHint->set_visible(removable);

    previewFiles.clear();
    ++previewGeneration;
    for (PreviewTile* tile : tiles) {
        tile->setImage(Glib::RefPtr<Gdk::Pixbuf>());
        tile->setMore(0);
    }
    requestSummary();
    updateTexts();
}

void ImportDialog::chooseSourcePhotos()
{
    Request chosen;
    // Files that are not photos only: the source stays as it was.
    if (sourcepicker::choosePhotos(*this, commonFolder, chosen) && !chosen.files.empty()) {
        setSource(chosen);
    }
}

void ImportDialog::chooseSourceFolder()
{
    const Glib::ustring folder = sourcepicker::chooseFolder(*this, commonFolder);
    if (!folder.empty()) {
        setSource(Request{folder, {}});
    }
}

void ImportDialog::chooseRoot()
{
    const Glib::RefPtr<Gtk::FileChooserNative> chooser = Gtk::FileChooserNative::create(
        M("LIBRARY_ADD_PHOTOS"), *this, Gtk::FILE_CHOOSER_ACTION_SELECT_FOLDER);
    if (Glib::file_test(root, Glib::FILE_TEST_IS_DIR)) {
        chooser->set_current_folder(root);
    }
    if (chooser->run() == Gtk::RESPONSE_ACCEPT) {
        root = Glib::filename_to_utf8(chooser->get_filename());
        // Another root leaves out other photos of the source.
        requestSummary();
        updateTexts();
    }
}

void ImportDialog::onModeChanged()
{
    if (ignoreSignals) {
        return;
    }
    if (!applyingDefault) {
        modeTouched = true;
    }
    syncSwitch();
    // A folder is walked again when its depth changes; for dropped photos their folder is walked once "keep" is chosen.
    const bool walkAgain = request.files.empty()
        ? effectiveRecursive() != summaryRecursive
        : !copying() && !folderWalkRequested;
    if (walkAgain) {
        requestSummary();
    }
    updateTexts();
    requestPreviews();
    requestHeld();
}

void ImportDialog::onSubfoldersChanged()
{
    if (ignoreSignals || !copying()) {
        return;
    }
    userRecursive = subfoldersSwitch->get_active();
    if (request.files.empty() && effectiveRecursive() != summaryRecursive) {
        requestSummary();
    }
    updateTexts();
}

void ImportDialog::syncSwitch()
{
    ignoreSignals = true;
    subfoldersSwitch->set_active(effectiveRecursive());
    subfoldersSwitch->set_sensitive(copying());
    ignoreSignals = false;
}

bool ImportDialog::copying() const
{
    return copyButton->get_active();
}

bool ImportDialog::effectiveRecursive() const
{
    return !copying() || userRecursive;
}

const ImportDialog::Summary& ImportDialog::currentSummary() const
{
    return copying() ? copySummary : folderSummary;
}

void ImportDialog::requestSummary()
{
    folderSummary = Summary();
    copySummary = Summary();
    heldCount = -1;
    // Dropped photos: the copy takes them alone, keeping in place takes their folder with its subfolders.
    summaryRecursive = request.files.empty() ? effectiveRecursive() : true;
    folderWalkRequested = request.files.empty() || !copying();
    ++summaryGeneration;
    {
        std::lock_guard<std::mutex> lock(mutex);
        summaryJob = SummaryJob{summaryGeneration, commonFolder, summaryRecursive, request.files, request.otherFiles,
                                cardPending, sourceGeneration, folderWalkRequested, LibrarySources::normalize(root), scan};
        summaryWanted = true;
        summaryCancel = true; // the walk of an older request stops
        heldWanted = false;   // a count for the older summary is no longer wanted
    }
    wake.notify_one();
}

void ImportDialog::requestPreviews()
{
    // The tiles keep their pictures while a new summary is on its way, so a switch does not make them flicker.
    const Summary& summary = currentSummary();
    if (!summary.ready) {
        return;
    }
    const std::vector<Glib::ustring>& files = summary.data.files;
    const int count = static_cast<int>(files.size());
    tiles.back()->setMore(count > PREVIEW_COUNT ? count - PREVIEW_COUNT : 0);

    const std::vector<Glib::ustring> first(files.begin(), files.begin() + std::min(count, PREVIEW_COUNT));
    if (first == previewFiles) {
        return;
    }
    previewFiles = first;
    ++previewGeneration;
    for (PreviewTile* tile : tiles) {
        tile->setImage(Glib::RefPtr<Gdk::Pixbuf>());
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        previewJob = PreviewJob{previewGeneration, first, RTScalable::scalePixelSize(PREVIEW_HEIGHT)};
        previewsWanted = !first.empty();
    }
    wake.notify_one();
}

void ImportDialog::requestHeld()
{
    // Only a copy can bring a photo twice; the count waits for the summary and comes after the previews.
    if (!copying() || !copySummary.ready || copySummary.data.files.empty() || heldRequested == summaryGeneration) {
        return;
    }
    heldRequested = summaryGeneration;
    {
        std::lock_guard<std::mutex> lock(mutex);
        heldJob = HeldJob{summaryGeneration, copySummary.data.files, LibrarySources::normalize(root), scan};
        heldWanted = true;
    }
    wake.notify_one();
}

void ImportDialog::updateTexts()
{
    const bool copy = copying();
    const Glib::ustring destination = destinationFolder();
    destinationRow->set_visible(copy);
    destinationLabel->set_text(arrowPath(destination));
    destinationLabel->set_tooltip_text(destination);

    const bool keepDropped = !request.files.empty() && !copy;
    folderNote->set_visible(keepDropped && folderSummary.ready);
    if (keepDropped && folderSummary.ready) {
        folderNote->set_text(Glib::ustring::compose(M("LIBRARY_IMPORT_FOLDER_OF_FILES"),
            LibraryPanel::folderName(commonFolder), folderSummary.data.files.size()));
    }

    const Summary& summary = currentSummary();
    const int count = static_cast<int>(summary.data.files.size());
    if (!summary.ready) {
        summaryLabel->set_text("\u2026");
        addButton->set_label(M("LIBRARY_ADD_PHOTOS"));
    } else if (count == 0) {
        summaryLabel->set_text(M("LIBRARY_IMPORT_NO_PHOTOS"));
        addButton->set_label(M("LIBRARY_ADD_PHOTOS"));
    } else {
        const Glib::ustring size = libraryimport::formatSize(summary.data.bytes,
            M("LIBRARY_SIZE_MB"), M("LIBRARY_SIZE_GB"), M("LIBRARY_DECIMAL_SEPARATOR"));
        summaryLabel->set_text(Glib::ustring::compose(M("LIBRARY_IMPORT_SUMMARY"), count, size, summary.data.subfolders));
        addButton->set_label(Glib::ustring::compose(M("LIBRARY_IMPORT_ADD"), count));
    }
    addButton->set_sensitive(summary.ready && count > 0);

    // Before a card is formatted: the photos the library has already, and the files a copy does not take.
    const bool showHeld = copy && copySummary.ready && heldCount > 0;
    heldLabel->set_visible(showHeld);
    if (showHeld) {
        heldLabel->set_text(Glib::ustring::compose(M("LIBRARY_IMPORT_ALREADY"), heldCount));
    }
    const std::vector<Glib::ustring>& leftOut = copySummary.data.leftOut;
    const bool showLeftOut = copy && copySummary.ready && !leftOut.empty();
    leftOutLabel->set_visible(showLeftOut);
    if (showLeftOut) {
        leftOutLabel->set_text(Glib::ustring::compose(M("LIBRARY_IMPORT_LEFT_OUT"), leftOut.size()));
        constexpr std::size_t NAMES_SHOWN = 10;
        Glib::ustring names;
        for (std::size_t i = 0; i < leftOut.size() && i < NAMES_SHOWN; ++i) {
            names += (i ? "\n" : "") + Glib::path_get_basename(leftOut[i]);
        }
        if (leftOut.size() > NAMES_SHOWN) {
            names += "\n\u2026";
        }
        leftOutLabel->set_tooltip_text(names);
    }
}

Glib::ustring ImportDialog::destinationFolder() const
{
    // The date in the name is the day of the import.
    const Glib::DateTime now = Glib::DateTime::create_now_local();
    return libraryimport::destinationFolder(root, now.get_year(), now.get_month(), now.get_day_of_month(),
        commonFolder, M("LIBRARY_IMPORT_DEFAULT_NAME"));
}

void ImportDialog::work()
{
    // Worker thread: Gio, the cache manager and Thumbnail only, no widgets and no options (scan was taken in the
    // GUI thread). Results go to the GUI thread through idleRegister; the destructor joins this thread first.
    std::unique_lock<std::mutex> lock(mutex);
    for (;;) {
        wake.wait(lock, [this]() { return stopping || summaryWanted || previewsWanted || heldWanted; });
        if (stopping) {
            return;
        }

        if (summaryWanted) {
            const SummaryJob job = summaryJob;
            summaryWanted = false;
            summaryCancel = false;
            lock.unlock();
            // Posted only while no newer request and no close has cancelled this one.
            const auto post = [this, &job](bool keepReady, const libraryimport::SourceSummary& keep,
                                           bool copyReady, const libraryimport::SourceSummary& copy) {
                std::lock_guard<std::mutex> postLock(mutex);
                if (summaryCancel) {
                    return;
                }
                const unsigned generation = job.generation;
                idleRegister.add([this, generation, keepReady, keep, copyReady, copy]() -> bool {
                    applySummary(generation, keepReady, keep, copyReady, copy);
                    return false;
                });
            };
            libraryimport::SourceSummary none;
            none.bytes = 0;
            none.subfolders = 0;

            // Is the source a card? The DCIM folder is looked up on the disk, which may take a while to answer.
            if (job.checkCard) {
                const bool cardFound = libraryimport::looksLikeCard(job.folder);
                std::lock_guard<std::mutex> postLock(mutex);
                if (!summaryCancel) {
                    const unsigned source = job.sourceGeneration;
                    idleRegister.add([this, source, cardFound]() -> bool {
                        applyCard(source, cardFound);
                        return false;
                    });
                }
            }

            // Dropped photos first: the copy needs them only, and their folder may be a long walk.
            if (!job.files.empty()) {
                post(false, none, true, summarizeFiles(filesOutside(job.files, job.exclude), job.folder, summaryCancel, job.others));
            }
            if (job.walkFolder && !summaryCancel) {
                const libraryimport::SourceSummary keep = libraryimport::summarize(job.folder, job.recursive, job.scan, &summaryCancel);
                if (!job.files.empty()) {
                    post(true, keep, false, none);
                } else {
                    libraryimport::SourceSummary copy = keep;
                    const std::vector<Glib::ustring> outside = filesOutside(keep.files, job.exclude);
                    if (outside.size() != keep.files.size()) {
                        copy = summarizeFiles(outside, job.folder, summaryCancel);
                        copy.leftOut = filesOutside(keep.leftOut, job.exclude);
                    }
                    post(true, keep, true, copy);
                }
            }
            lock.lock();
            continue;
        }

        if (!previewsWanted) {
            // The photos of the copy that the library has already: the root is walked once per summary.
            const HeldJob job = heldJob;
            heldWanted = false;
            lock.unlock();
            libraryimport::LibraryIndex index;
            index.build(job.root, job.scan, &summaryCancel);
            const int count = libraryimport::countHeld(index, job.files, &summaryCancel);
            {
                std::lock_guard<std::mutex> post(mutex);
                if (!stopping && !summaryCancel) {
                    const unsigned generation = job.generation;
                    idleRegister.add([this, generation, count]() -> bool {
                        applyHeld(generation, count);
                        return false;
                    });
                }
            }
            lock.lock();
            continue;
        }

        const PreviewJob job = previewJob;
        previewsWanted = false;
        lock.unlock();
        for (std::size_t i = 0; i < job.files.size(); ++i) {
            {
                std::lock_guard<std::mutex> check(mutex);
                if (stopping || summaryWanted || previewsWanted) {
                    break; // a newer request: these previews are no longer wanted
                }
            }
            std::vector<guint8> rgb;
            int width = 0;
            int height = 0;
            if (!buildPreview(job.files[i], job.height, rgb, width, height)) {
                continue;
            }
            std::lock_guard<std::mutex> post(mutex);
            if (stopping) {
                break;
            }
            const unsigned generation = job.generation;
            const int index = static_cast<int>(i);
            idleRegister.add([this, generation, index, rgb, width, height]() -> bool {
                applyPreview(generation, index, rgb, width, height);
                return false;
            });
        }
        lock.lock();
    }
}

void ImportDialog::applySummary(unsigned generation, bool keepReady, const libraryimport::SourceSummary& keep,
                                bool copyReady, const libraryimport::SourceSummary& copy)
{
    if (generation != summaryGeneration) {
        return; // the source, the switch or the root changed since
    }
    if (keepReady) {
        folderSummary.ready = true;
        folderSummary.data = keep;
    }
    if (copyReady) {
        copySummary.ready = true;
        copySummary.data = copy;
    }
    updateTexts();
    requestPreviews();
    requestHeld();
}

void ImportDialog::applyCard(unsigned generation, bool isCard)
{
    if (generation != sourceGeneration) {
        return; // another source since
    }
    cardPending = false;
    card = card || isCard;
    cardHint->set_visible(card);
    if (card && !modeTouched && !copying()) {
        applyingDefault = true;
        copyButton->set_active(true); // onModeChanged follows: the summary, the previews, the held count
        applyingDefault = false;
    }
}

void ImportDialog::applyHeld(unsigned generation, int count)
{
    if (generation != summaryGeneration) {
        return;
    }
    heldCount = count;
    updateTexts();
}

void ImportDialog::applyPreview(unsigned generation, int index, const std::vector<guint8>& rgb, int width, int height)
{
    if (generation != previewGeneration || index < 0 || index >= static_cast<int>(tiles.size())) {
        return;
    }
    const Glib::RefPtr<Gdk::Pixbuf> image = Gdk::Pixbuf::create(Gdk::COLORSPACE_RGB, false, 8, width, height);
    guint8* const pixels = image->get_pixels();
    const int stride = image->get_rowstride();
    for (int y = 0; y < height; ++y) {
        std::memcpy(pixels + static_cast<std::size_t>(y) * stride, rgb.data() + static_cast<std::size_t>(y) * width * 3, static_cast<std::size_t>(width) * 3);
    }
    // Scaled once to cover the tile; the tile cuts what is outside.
    const double tileW = RTScalable::scalePixelSize(TILE_WIDTH);
    const double tileH = RTScalable::scalePixelSize(TILE_HEIGHT);
    const double scale = std::max(tileW / width, tileH / height);
    const int scaledW = std::max(1, static_cast<int>(std::ceil(width * scale)));
    const int scaledH = std::max(1, static_cast<int>(std::ceil(height * scale)));
    tiles[index]->setImage(image->scale_simple(scaledW, scaledH, Gdk::INTERP_BILINEAR));
}

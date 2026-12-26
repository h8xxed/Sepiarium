// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <memory>
#include <thread>

#include <gdkmm/pixbuf.h>
#include <glibmm/ustring.h>

#include "guiutils.h"
#include "latestjob.h"

class CacheImageData;

namespace rtengine
{
class Thumbnail;
namespace procparams
{
class ProcParams;
}
}

// What the open photo would look like with a preset, for the navigator while a preset row is
// under the pointer. A worker thread keeps its own small thumbnail of the photo (480 px high, the
// thumbnail cache is not touched) and processes it with the merged parameters; only the newest
// request is worked on, and a result is shown only if no newer request or another photo came since.
// All public methods are called from the GUI thread; show and clear are called there too.
class PresetPreview final
{
public:
    using Show = std::function<void(const Glib::RefPtr<Gdk::Pixbuf>& image, const Glib::ustring& caption)>;

    PresetPreview(Show show, std::function<void()> clear);
    ~PresetPreview();

    PresetPreview(const PresetPreview&) = delete;
    PresetPreview& operator=(const PresetPreview&) = delete;

    // Builds the thumbnail of a newly opened photo; loadParams give its white balance and raw settings.
    // A request made since closeImage() is kept and shown once the thumbnail is ready.
    void setImage(const Glib::ustring& fileName, bool raw, const CacheImageData& meta, const rtengine::procparams::ProcParams& loadParams);
    void closeImage();
    // Until the thumbnail is ready this shows the caption "Preparing preview…" and waits for it.
    void request(const rtengine::procparams::ProcParams& params, const Glib::ustring& caption, int height);
    // Drops the request being waited for or worked on; its result will not be shown.
    void cancel();

private:
    struct Job {
        enum Kind { NONE, LOAD, CLOSE, PROCESS } kind = NONE;
        unsigned long image = 0;
        Glib::ustring fileName;
        bool raw = false;
        std::shared_ptr<const CacheImageData> meta;
        std::shared_ptr<const rtengine::procparams::ProcParams> params;
        Glib::ustring caption;
        int height = 0;
    };

    void run();
    void loaded(unsigned long image, bool ok);
    void post(const Job& job);

    Show show;
    std::function<void()> clear;

    // GUI thread only.
    unsigned long imageSerial = 0;
    bool thumbReady = false;
    bool thumbFailed = false;
    bool hasPending = false;
    Job pending;

    LatestJob<Job> jobs;
    IdleRegister idle_register;
    std::thread worker;
};

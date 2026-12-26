// SPDX-License-Identifier: GPL-3.0-or-later
#include "presetpreview.h"

#include <algorithm>
#include <cstring>

#include "cacheimagedata.h"
#include "multilangmgr.h"

#include "rtengine/iimage.h"
#include "rtengine/procparams.h"
#include "rtengine/rtthumbnail.h"

namespace
{
constexpr int THUMB_HEIGHT = 480;
}

PresetPreview::PresetPreview(Show show, std::function<void()> clear) :
    show(std::move(show)),
    clear(std::move(clear))
{
    worker = std::thread([this]() { run(); });
}

PresetPreview::~PresetPreview()
{
    jobs.stop();
    if (worker.joinable()) {
        worker.join();
    }
    idle_register.destroy();
}

void PresetPreview::post(const Job& job)
{
    jobs.post(job);
}

void PresetPreview::setImage(const Glib::ustring& fileName, bool raw, const CacheImageData& meta, const rtengine::procparams::ProcParams& loadParams)
{
    // A request waiting here was made for this photo (closeImage() dropped the ones made for the
    // one before), so it stays and is worked on once the thumbnail is ready. Posting the thumbnail
    // job makes every earlier ticket stale.
    ++imageSerial;
    thumbReady = false;
    thumbFailed = false;

    Job job;
    job.kind = Job::LOAD;
    job.image = imageSerial;
    job.fileName = fileName;
    job.raw = raw;
    job.meta = std::make_shared<const CacheImageData>(meta);
    job.params = std::make_shared<const rtengine::procparams::ProcParams>(loadParams);
    post(job);
}

void PresetPreview::closeImage()
{
    cancel();
    ++imageSerial;
    thumbReady = false;
    thumbFailed = false;

    Job job;
    job.kind = Job::CLOSE;
    job.image = imageSerial;
    post(job);
}

void PresetPreview::request(const rtengine::procparams::ProcParams& params, const Glib::ustring& caption, int height)
{
    if (thumbFailed) {
        hasPending = false;
        clear();
        return;
    }

    Job job;
    job.kind = Job::PROCESS;
    job.image = imageSerial;
    job.params = std::make_shared<const rtengine::procparams::ProcParams>(params);
    job.caption = caption;
    job.height = std::max(1, std::min(height, THUMB_HEIGHT));

    if (!thumbReady) {
        // Posting now would replace the thumbnail job that is still waiting.
        pending = job;
        hasPending = true;
        show(Glib::RefPtr<Gdk::Pixbuf>(), M("PRESETS_PREVIEW_PREPARING"));
        return;
    }

    hasPending = false;
    post(job);
}

void PresetPreview::cancel()
{
    hasPending = false;
    pending = Job();

    if (thumbReady) {
        // Only processing can be waiting; a thumbnail job must not be dropped.
        jobs.cancel();
    }
}

void PresetPreview::loaded(unsigned long image, bool ok)
{
    if (image != imageSerial) {
        return;
    }

    if (!ok) {
        thumbFailed = true;
        if (hasPending) {
            hasPending = false;
            pending = Job();
            clear();
        }
        return;
    }

    thumbReady = true;

    if (hasPending) {
        hasPending = false;
        Job job = pending;
        pending = Job();
        // Requested before setImage() numbered this photo.
        job.image = imageSerial;
        post(job);
    }
}

void PresetPreview::run()
{
    std::unique_ptr<rtengine::Thumbnail> thumb;
    std::shared_ptr<const CacheImageData> meta;
    rtengine::eSensorType sensorType = rtengine::ST_NONE;

    Job job;
    unsigned long ticket = 0;

    while (jobs.wait(job, ticket)) {
        switch (job.kind) {
            case Job::LOAD: {
                thumb.reset();
                meta = job.meta;
                sensorType = rtengine::ST_NONE;
                int w = 0;
                int h = THUMB_HEIGHT;
                const auto& p = *job.params;

                if (job.raw) {
                    thumb.reset(rtengine::Thumbnail::loadFromRaw(job.fileName, sensorType, w, h, 1, p.wb.equal, p.wb.observer, true, &p.raw));
                } else {
                    thumb.reset(rtengine::Thumbnail::loadFromImage(job.fileName, w, h, 1, p.wb.equal, p.wb.observer));
                }

                const bool ok = static_cast<bool>(thumb);
                const unsigned long image = job.image;
                idle_register.add([this, image, ok]() {
                    loaded(image, ok);
                    return false;
                });
                break;
            }

            case Job::CLOSE:
                thumb.reset();
                meta.reset();
                break;

            case Job::PROCESS: {
                if (!thumb) {
                    break;
                }

                double scale = 1.0;
                std::unique_ptr<rtengine::IImage8> img(thumb->processImage(*job.params, sensorType, job.height, rtengine::TI_Bilinear, meta.get(), scale));

                if (!jobs.current(ticket)) {
                    break;
                }

                Glib::RefPtr<Gdk::Pixbuf> pixbuf;

                if (img && img->getData() && img->getWidth() > 0 && img->getHeight() > 0) {
                    const int w = img->getWidth();
                    const int h = img->getHeight();
                    pixbuf = Gdk::Pixbuf::create(Gdk::COLORSPACE_RGB, false, 8, w, h);
                    const unsigned char* src = img->getData();
                    guint8* dst = pixbuf->get_pixels();
                    const int stride = pixbuf->get_rowstride();

                    for (int y = 0; y < h; ++y) {
                        std::memcpy(dst + y * stride, src + static_cast<size_t>(y) * w * 3, static_cast<size_t>(w) * 3);
                    }
                }

                const unsigned long image = job.image;
                const Glib::ustring caption = job.caption;
                idle_register.add([this, image, ticket, pixbuf, caption]() {
                    if (image == imageSerial && jobs.current(ticket)) {
                        if (pixbuf) {
                            show(pixbuf, caption);
                        } else {
                            clear();
                        }
                    }
                    return false;
                });
                break;
            }

            case Job::NONE:
                break;
        }

        job = Job();
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
// "Export…" for one or more photos: where (the queue's folder or template), the format (the queue's
// format) and AI denoise. The choices are the queue's own settings; store() writes them back.
#pragma once

#include <gtkmm.h>

class SaveDestinationPanel;
class SaveFormatPanel;

class ExportDialog final : public Gtk::Dialog
{
public:
    // count: how many photos will be exported (shown in the title).
    ExportDialog(Gtk::Window& parent, int count);

    // Writes the destination, saveFormatBatch and exportAiDenoise into the options.
    void store();
    // AI denoise is available in this build and ticked.
    bool aiDenoise() const;

private:
    SaveDestinationPanel* destination;
    SaveFormatPanel* format;
    Gtk::CheckButton* ai = nullptr;
};

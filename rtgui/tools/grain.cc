/*
 *  This file is part of RawTherapee.
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 */
#include "grain.h"

#include "eventmapper.h"
#include "paramsedited.h"

#include "rtengine/procparams.h"
#include "rtengine/refreshmap.h"

using namespace rtengine;
using namespace rtengine::procparams;

const Glib::ustring Grain::TOOL_NAME = "grain";

Grain::Grain() : FoldableToolPanel(this, TOOL_NAME, M("TP_GRAIN_LABEL"), false, true)
{
    // The grain is the last step: redo the luminance end of the pipeline only.
    auto m = ProcEventMapper::getInstance();
    EvGrainEnabled = m->newEvent(SHARPENING, "HISTORY_MSG_GRAIN_ENABLED");
    EvGrainAmount = m->newEvent(SHARPENING, "HISTORY_MSG_GRAIN_AMOUNT");
    EvGrainSize = m->newEvent(SHARPENING, "HISTORY_MSG_GRAIN_SIZE");
    EvGrainRoughness = m->newEvent(SHARPENING, "HISTORY_MSG_GRAIN_ROUGHNESS");

    const GrainParams defaults;

    amount = Gtk::manage(new Adjuster(M("TP_GRAIN_AMOUNT"), 0, 100, 1, defaults.amount));
    amount->setAdjusterListener(this);

    size = Gtk::manage(new Adjuster(M("TP_GRAIN_SIZE"), 0, 100, 1, defaults.size));
    size->setAdjusterListener(this);

    roughness = Gtk::manage(new Adjuster(M("TP_GRAIN_ROUGHNESS"), 0, 100, 1, defaults.roughness));
    roughness->setAdjusterListener(this);

    pack_start(*amount);
    pack_start(*size);
    pack_start(*roughness);

    show_all();
}

void Grain::read(const ProcParams* pp, const ParamsEdited* pedited)
{
    disableListener();

    if (pedited) {
        amount->setEditedState(pedited->grain.amount ? Edited : UnEdited);
        size->setEditedState(pedited->grain.size ? Edited : UnEdited);
        roughness->setEditedState(pedited->grain.roughness ? Edited : UnEdited);
        set_inconsistent(multiImage && !pedited->grain.enabled);
    }

    setEnabled(pp->grain.enabled);
    amount->setValue(pp->grain.amount);
    size->setValue(pp->grain.size);
    roughness->setValue(pp->grain.roughness);

    enableListener();
}

void Grain::write(ProcParams* pp, ParamsEdited* pedited)
{
    pp->grain.enabled = getEnabled();
    pp->grain.amount = amount->getIntValue();
    pp->grain.size = size->getIntValue();
    pp->grain.roughness = roughness->getIntValue();

    if (pedited) {
        pedited->grain.enabled = !get_inconsistent();
        pedited->grain.amount = amount->getEditedState();
        pedited->grain.size = size->getEditedState();
        pedited->grain.roughness = roughness->getEditedState();
    }
}

void Grain::setDefaults(const ProcParams* defParams, const ParamsEdited* pedited)
{
    amount->setDefault(defParams->grain.amount);
    size->setDefault(defParams->grain.size);
    roughness->setDefault(defParams->grain.roughness);

    if (pedited) {
        amount->setDefaultEditedState(pedited->grain.amount ? Edited : UnEdited);
        size->setDefaultEditedState(pedited->grain.size ? Edited : UnEdited);
        roughness->setDefaultEditedState(pedited->grain.roughness ? Edited : UnEdited);
    } else {
        amount->setDefaultEditedState(Irrelevant);
        size->setDefaultEditedState(Irrelevant);
        roughness->setDefaultEditedState(Irrelevant);
    }
}

void Grain::adjusterChanged(Adjuster* a, double newval)
{
    if (!listener || !getEnabled()) {
        return;
    }

    if (a == amount) {
        listener->panelChanged(EvGrainAmount, amount->getTextValue());
    } else if (a == size) {
        listener->panelChanged(EvGrainSize, size->getTextValue());
    } else if (a == roughness) {
        listener->panelChanged(EvGrainRoughness, roughness->getTextValue());
    }
}

void Grain::enabledChanged()
{
    if (listener) {
        if (get_inconsistent()) {
            listener->panelChanged(EvGrainEnabled, M("GENERAL_UNCHANGED"));
        } else if (getEnabled()) {
            listener->panelChanged(EvGrainEnabled, M("GENERAL_ENABLED"));
        } else {
            listener->panelChanged(EvGrainEnabled, M("GENERAL_DISABLED"));
        }
    }
}

void Grain::trimValues(ProcParams* pp)
{
    amount->trimValue(pp->grain.amount);
    size->trimValue(pp->grain.size);
    roughness->trimValue(pp->grain.roughness);
}

void Grain::setBatchMode(bool batchMode)
{
    ToolPanel::setBatchMode(batchMode);
    amount->showEditedCB();
    size->showEditedCB();
    roughness->showEditedCB();
}

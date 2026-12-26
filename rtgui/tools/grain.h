/*
 *  This file is part of RawTherapee.
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 */
#pragma once

#include <gtkmm.h>

#include "toolpanel.h"
#include "widgets/basic/adjuster.h"

// Film grain (Amount, Size, Roughness, each 0..100), applied at the end of the pipeline.
class Grain final :
    public ToolParamBlock,
    public AdjusterListener,
    public FoldableToolPanel
{
    Adjuster* amount;
    Adjuster* size;
    Adjuster* roughness;

    rtengine::ProcEvent EvGrainEnabled;
    rtengine::ProcEvent EvGrainAmount;
    rtengine::ProcEvent EvGrainSize;
    rtengine::ProcEvent EvGrainRoughness;

public:
    static const Glib::ustring TOOL_NAME;

    Grain();

    void read(const rtengine::procparams::ProcParams* pp, const ParamsEdited* pedited = nullptr) override;
    void write(rtengine::procparams::ProcParams* pp, ParamsEdited* pedited = nullptr) override;
    void setDefaults(const rtengine::procparams::ProcParams* defParams, const ParamsEdited* pedited = nullptr) override;
    void setBatchMode(bool batchMode) override;
    void trimValues(rtengine::procparams::ProcParams* pp) override;

    void adjusterChanged(Adjuster* a, double newval) override;
    void enabledChanged() override;
};

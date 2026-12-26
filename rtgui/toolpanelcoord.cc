/*
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2004-2010 Gabor Horvath <hgabor@rawtherapee.com>
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <https://www.gnu.org/licenses/>.
 */
#include <algorithm>
#include <iostream>

#include "multilangmgr.h"
#include "toolpanelcoord.h"
#include "toolcolors.h"
#include "toolsearch.h"
#include "metadatapanel.h"
#include "options.h"
#include "rtimage.h"
#include "rtscalable.h"

#include "rtengine/imagesource.h"
#include "rtengine/dfmanager.h"
#include "rtengine/ffmanager.h"
#include "rtengine/improcfun.h"
#include "rtengine/perspectivecorrection.h"
#include "rtengine/procevents.h"
#include "rtengine/refreshmap.h"

using namespace rtengine::procparams;

using Tool = ToolPanelCoordinator::Tool;
using ToolTree = ToolPanelCoordinator::ToolTree;

// Stands between a develop tool and the coordinator and passes everything on; it notes the
// colour of the tool's category (toolcolors::historyDot) for each event the tool sends.
class ToolEventTag final : public ToolPanelListener
{
public:
    ToolEventTag(ToolPanelCoordinator& coordinator, const char* colour) :
        coordinator(coordinator),
        colour(colour)
    {
    }

    void refreshPreview(const rtengine::ProcEvent& event) override
    {
        coordinator.refreshPreview(event);
    }

    void panelChanged(const rtengine::ProcEvent& event, const Glib::ustring& descr) override
    {
        // Before passing it on: the history asks for the colour while it adds the step.
        coordinator.eventDots[int(event)] = colour;
        coordinator.panelChanged(event, descr);
    }

    void setTweakOperator(rtengine::TweakOperator* tOperator) override
    {
        coordinator.setTweakOperator(tOperator);
    }

    void unsetTweakOperator(rtengine::TweakOperator* tOperator) override
    {
        coordinator.unsetTweakOperator(tOperator);
    }

    void foldAllButOne(Gtk::Box* parent, FoldableToolPanel* openedSection) override
    {
        coordinator.foldAllButOne(parent, openedSection);
    }

private:
    ToolPanelCoordinator& coordinator;
    const char* const colour;
};

const std::vector<ToolTree> EXPOSURE_PANEL_TOOLS = {
    {
        .id = Tool::WHITE_BALANCE,
        .children = {},
    },
    {
        .id = Tool::TONE_CURVE,
        .children = {},
    },
    {
        .id = Tool::SHADOWS_HIGHLIGHTS,
        .children = {},
    },
    {
        .id = Tool::TONE_EQUALIZER,
        .children = {},
    },
    {
        .id = Tool::LOCAL_CONTRAST,
        .children = {},
    },
    {
        .id = Tool::DEHAZE,
        .children = {},
    },
    {
        .id = Tool::VIBRANCE,
        .children = {},
    },
};

const std::vector<ToolTree> DETAILS_PANEL_TOOLS = {
    {
        .id = Tool::SPOT,
        .children = {},
    },
    {
        .id = Tool::SHARPENING_TOOL,
        .children = {},
    },
    {
        .id = Tool::SHARPEN_EDGE,
        .children = {},
    },
    {
        .id = Tool::SHARPEN_MICRO,
        .children = {},
    },
    {
        .id = Tool::IMPULSE_DENOISE,
        .children = {},
    },
    {
        .id = Tool::DIR_PYR_DENOISE,
        .children = {},
    },
    {
        .id = Tool::DEFRINGE_TOOL,
        .children = {},
    },
    {
        .id = Tool::DIR_PYR_EQUALIZER,
        .children = {},
    },
};

const std::vector<ToolTree> COLOR_PANEL_TOOLS = {
    {
        .id = Tool::COMPRESSGAMUT_TOOL,
    },
    {
        .id = Tool::CH_MIXER,
        .children = {},
    },
    {
        .id = Tool::BLACK_WHITE,
        .children = {},
    },
    {
        .id = Tool::HSV_EQUALIZER,
        .children = {},
    },
    {
        .id = Tool::FILM_SIMULATION,
        .children = {},
    },
    {
        .id = Tool::FILM_NEGATIVE,
        .children = {},
    },
    {
        .id = Tool::SOFT_LIGHT,
        .children = {},
    },
    {
        .id = Tool::RGB_CURVES,
        .children = {},
    },
    {
        .id = Tool::COLOR_TONING,
        .children = {},
    },
    {
        .id = Tool::ICM,
        .children = {},
    },
};

const std::vector<ToolTree> ADVANCED_PANEL_TOOLS = {
    {
        .id = Tool::PC_VIGNETTE,
        .children = {},
    },
    {
        .id = Tool::GRAIN,
        .children = {},
    },
    {
        .id = Tool::GRADIENT,
        .children = {},
    },
    {
        .id = Tool::EPD,
        .children = {},
    },
    {
        .id = Tool::FATTAL,
        .children = {},
    },
    {
        .id = Tool::L_CURVE,
        .children = {},
    },
    {
        .id = Tool::RETINEX_TOOL,
        .children = {},
    },
    {
        .id = Tool::COLOR_APPEARANCE,
        .children = {},
    },
    {
        .id = Tool::WAVELET,
        .children = {},
    },
};

const std::vector<ToolTree> LOCALLAB_PANEL_TOOLS = {
    {
        .id = Tool::LOCALLAB,
        .children = {},
    },
};

const std::vector<ToolTree> TRANSFORM_PANEL_TOOLS = {
    {
        .id = Tool::CROP_TOOL,
        .children = {
            {
                .id = Tool::CROP_GUIDE,
                .children = {},
            },
        },
    },
    {
        .id = Tool::RESIZE_TOOL,
        .children = {
            {
                .id = Tool::PR_SHARPENING,
                .children = {},
            },
            {
                .id = Tool::FRAMING,
                .children = {},
            },
        },
    },
    {
        .id = Tool::LENS_GEOM,
        .children = {
            {
                .id = Tool::ROTATE,
                .children = {},
            },
            {
                .id = Tool::PERSPECTIVE,
                .children = {},
            },
            {
                .id = Tool::LENS_PROF,
                .children = {},
            },
            {
                .id = Tool::DISTORTION,
                .children = {},
            },
            {
                .id = Tool::CA_CORRECTION,
                .children = {},
            },
            {
                .id = Tool::VIGNETTING,
                .children = {},
            },
        },
    },
};

const std::vector<ToolTree> RAW_PANEL_TOOLS = {
    {
        .id = Tool::PD_SHARPENING,
        .children = {},
    },

    {
        .id = Tool::SENSOR_BAYER,
        .children = {
            {
                {
                    .id = Tool::BAYER_PROCESS,
                    .children = {},
                },
                {
                    .id = Tool::BAYER_RAW_EXPOSURE,
                    .children = {},
                },
                {
                    .id = Tool::BAYER_PREPROCESS,
                    .children = {},
                },
                {
                    .id = Tool::RAW_CA_CORRECTION,
                    .children = {},
                },
            },
        },
    },
    {
        .id = Tool::SENSOR_XTRANS,
        .children = {
            {
                {
                    .id = Tool::XTRANS_PROCESS,
                    .children = {},
                },
                {
                    .id = Tool::XTRANS_RAW_EXPOSURE,
                    .children = {},
                },
            },
        },
    },
    {
        .id = Tool::RAW_EXPOSURE,
        .children = {},
    },
    {
        .id = Tool::PREPROCESS_WB,
        .children = {},
    },
    {
        .id = Tool::PREPROCESS,
        .children = {},
    },
    {
        .id = Tool::DARKFRAME_TOOL,
        .children = {},
    },
    {
        .id = Tool::FLATFIELD_TOOL,
        .children = {},
    },
};

const ToolPanelCoordinator::ToolLayout PANEL_TOOLS = {
    {
        ToolPanelCoordinator::Panel::EXPOSURE,
        EXPOSURE_PANEL_TOOLS
    },
    {
        ToolPanelCoordinator::Panel::DETAILS,
        DETAILS_PANEL_TOOLS
    },
    {
        ToolPanelCoordinator::Panel::COLOR,
        COLOR_PANEL_TOOLS
    },
    {
        ToolPanelCoordinator::Panel::ADVANCED,
        ADVANCED_PANEL_TOOLS
    },
    {
        ToolPanelCoordinator::Panel::LOCALLAB,
        LOCALLAB_PANEL_TOOLS
    },
    {
        ToolPanelCoordinator::Panel::TRANSFORM_PANEL,
        TRANSFORM_PANEL_TOOLS
    },
    {
        ToolPanelCoordinator::Panel::RAW,
        RAW_PANEL_TOOLS
    },
};

std::unordered_map<std::string, Tool> ToolPanelCoordinator::toolNamesReverseMap;

namespace
{

// Line icons of the develop panel (rtdata/icons/rawtherapee/scalable/apps/pe-*.svg).
Glib::ustring toolIconName(Tool tool)
{
    switch (tool) {
        case Tool::WHITE_BALANCE: return "pe-tool-white-balance";
        case Tool::TONE_CURVE: return "pe-tool-tone";
        case Tool::SHADOWS_HIGHLIGHTS: return "pe-tool-shadows-highlights";
        case Tool::TONE_EQUALIZER: return "pe-tool-tone-equalizer";
        case Tool::LOCAL_CONTRAST: return "pe-tool-local-contrast";
        case Tool::DEHAZE: return "pe-tool-dehaze";
        case Tool::VIBRANCE: return "pe-tool-vibrance";
        case Tool::SPOT: return "pe-tool-spot";
        case Tool::SHARPENING_TOOL: return "pe-tool-sharpening";
        case Tool::SHARPEN_EDGE: return "pe-tool-sharpen-edge";
        case Tool::SHARPEN_MICRO: return "pe-tool-sharpen-micro";
        case Tool::IMPULSE_DENOISE: return "pe-tool-impulse-denoise";
        case Tool::DIR_PYR_DENOISE: return "pe-tool-noise";
        case Tool::DEFRINGE_TOOL: return "pe-tool-defringe";
        case Tool::DIR_PYR_EQUALIZER: return "pe-tool-contrast-levels";
        case Tool::COMPRESSGAMUT_TOOL: return "pe-tool-gamut";
        case Tool::CH_MIXER: return "pe-tool-channel-mixer";
        case Tool::BLACK_WHITE: return "pe-tool-black-white";
        case Tool::HSV_EQUALIZER: return "pe-tool-hsv";
        case Tool::FILM_SIMULATION: return "pe-tool-film";
        case Tool::FILM_NEGATIVE: return "pe-tool-negative";
        case Tool::SOFT_LIGHT: return "pe-tool-soft-light";
        case Tool::RGB_CURVES: return "pe-tool-rgb-curves";
        case Tool::COLOR_TONING: return "pe-tool-color-toning";
        case Tool::ICM: return "pe-tool-color-profile";
        case Tool::PC_VIGNETTE: return "pe-tool-vignette";
        case Tool::GRADIENT: return "pe-tool-gradient";
        case Tool::EPD: return "pe-tool-tone-mapping";
        case Tool::FATTAL: return "pe-tool-dynamic-range";
        case Tool::L_CURVE: return "pe-tool-lab";
        case Tool::RETINEX_TOOL: return "pe-tool-retinex";
        case Tool::COLOR_APPEARANCE: return "pe-tool-color-appearance";
        case Tool::WAVELET: return "pe-tool-wavelet";
        case Tool::LOCALLAB: return "pe-tool-local";
        case Tool::CROP_TOOL: return "pe-tool-crop";
        case Tool::RESIZE_TOOL: return "pe-tool-resize";
        case Tool::LENS_GEOM: return "pe-tool-lens";
        case Tool::PD_SHARPENING: return "pe-tool-capture-sharpening";
        case Tool::GRAIN: return "pe-tool-grain";
        case Tool::SENSOR_BAYER: return "pe-tool-bayer";
        case Tool::SENSOR_XTRANS: return "pe-tool-xtrans";
        case Tool::RAW_EXPOSURE: return "pe-tool-raw-exposure";
        case Tool::PREPROCESS_WB: return "pe-tool-raw-white-balance";
        case Tool::PREPROCESS: return "pe-tool-preprocess";
        case Tool::DARKFRAME_TOOL: return "pe-tool-dark-frame";
        case Tool::FLATFIELD_TOOL: return "pe-tool-flat-field";
        default: return "";
    }
}

Glib::ustring panelIconName(ToolPanelCoordinator::Panel panel)
{
    switch (panel) {
        case ToolPanelCoordinator::Panel::EXPOSURE: return "pe-cat-light";
        case ToolPanelCoordinator::Panel::DETAILS: return "pe-cat-detail";
        case ToolPanelCoordinator::Panel::COLOR: return "pe-cat-color";
        case ToolPanelCoordinator::Panel::ADVANCED: return "pe-cat-effects";
        case ToolPanelCoordinator::Panel::LOCALLAB: return "pe-cat-masks";
        case ToolPanelCoordinator::Panel::TRANSFORM_PANEL: return "pe-cat-optics";
        case ToolPanelCoordinator::Panel::RAW: return "pe-cat-raw";
        default: return "pe-cat-light";
    }
}

}

ToolPanelCoordinator::ToolPanelCoordinator (bool batch) : ipc (nullptr), favoritePage(nullptr), hasChanged (false), batch(batch), editDataProvider (nullptr), photoLoadedOnce(false), ornamentSurface(new RTSurface("ornament1.svg"))
{

    favoritePanel   = Gtk::manage (new ToolVBox ());
    exposurePanel   = Gtk::manage (new ToolVBox ());
    detailsPanel    = Gtk::manage (new ToolVBox ());
    colorPanel      = Gtk::manage (new ToolVBox ());
    transformPanel  = Gtk::manage (new ToolVBox ());
    rawPanel        = Gtk::manage (new ToolVBox ());
    advancedPanel    = Gtk::manage (new ToolVBox ());
    locallabPanel    = Gtk::manage(new ToolVBox());

    coarse              = Gtk::manage (new CoarsePanel ());
    const auto basicLabels = batch ? Glib::RefPtr<Gtk::SizeGroup>{} : Gtk::SizeGroup::create(Gtk::SIZE_GROUP_HORIZONTAL);
    toneCurve           = Gtk::manage(new ToneCurve(batch, basicLabels));
    shadowshighlights   = Gtk::manage (new ShadowsHighlights ());
    toneEqualizer       = Gtk::manage (new ToneEqualizer ());
    impulsedenoise      = Gtk::manage (new ImpulseDenoise ());
    defringe            = Gtk::manage (new Defringe ());
    spot                = Gtk::manage (new Spot ());
    dirpyrdenoise       = Gtk::manage (new DirPyrDenoise ());
    epd                 = Gtk::manage (new EdgePreservingDecompositionUI ());
    sharpening          = Gtk::manage (new Sharpening ());
    localContrast       = Gtk::manage(new LocalContrast());
    sharpenEdge         = Gtk::manage(new SharpenEdge());
    sharpenMicro        = Gtk::manage(new SharpenMicro());
    lcurve              = Gtk::manage(new LCurve());
    rgbcurves           = Gtk::manage(new RGBCurves());
    colortoning         = Gtk::manage(new ColorToning());
    lensgeom            = Gtk::manage(new LensGeometry());
    lensProf            = Gtk::manage(new LensProfilePanel());
    distortion          = Gtk::manage(new Distortion());
    rotate              = Gtk::manage(new Rotate());
    vibrance            = Gtk::manage(new Vibrance());
    colorappearance     = Gtk::manage(new ColorAppearance());
    whitebalance        = Gtk::manage(new WhiteBalance(batch, basicLabels));
    compressgamut       = Gtk::manage (new Compressgamut ());
    vignetting          = Gtk::manage(new Vignetting());
    retinex             = Gtk::manage(new Retinex());
    gradient            = Gtk::manage(new Gradient());
    locallab            = Gtk::manage(new Locallab());
    pcvignette          = Gtk::manage(new PCVignette());
    grain               = Gtk::manage(new Grain());
    perspective         = Gtk::manage(new PerspCorrection());
    cacorrection        = Gtk::manage(new CACorrection());
    chmixer             = Gtk::manage(new ChMixer());
    blackwhite          = Gtk::manage(new BlackWhite());
    resize              = Gtk::manage(new Resize());
    prsharpening        = Gtk::manage(new PrSharpening());
    framing             = Gtk::manage(new Framing());
    cropGuide           = Gtk::manage(new CropGuide());
    crop                = Gtk::manage(new Crop());
    icm                 = Gtk::manage(new ICMPanel());
    metadata            = Gtk::manage(new MetaDataPanel());
    wavelet             = Gtk::manage(new Wavelet());
    dirpyrequalizer     = Gtk::manage(new DirPyrEqualizer());
    hsvequalizer        = Gtk::manage(new HSVEqualizer());
    filmSimulation      = Gtk::manage(new FilmSimulation());
    softlight           = Gtk::manage(new SoftLight());
    dehaze              = Gtk::manage(new Dehaze());
    sensorbayer         = Gtk::manage(new SensorBayer());
    sensorxtrans        = Gtk::manage(new SensorXTrans());
    bayerprocess        = Gtk::manage(new BayerProcess());
    xtransprocess       = Gtk::manage(new XTransProcess());
    bayerpreprocess     = Gtk::manage(new BayerPreProcess());
    preprocess          = Gtk::manage(new PreProcess());
    darkframe           = Gtk::manage(new DarkFrame());
    flatfield           = Gtk::manage(new FlatField());
    rawcacorrection     = Gtk::manage(new RAWCACorr());
    rawexposure         = Gtk::manage(new RAWExposure());
    preprocessWB        = Gtk::manage (new PreprocessWB ());
    bayerrawexposure    = Gtk::manage(new BayerRAWExposure());
    xtransrawexposure   = Gtk::manage(new XTransRAWExposure());
    fattal              = Gtk::manage(new FattalToneMapping());
    filmNegative        = Gtk::manage (new FilmNegative());
    pdSharpening        = Gtk::manage (new PdSharpening());
    // So Demosaic, Line noise filter, Green Equilibration, Ca-Correction (garder le nom de section identique!) and Black-Level will be moved in a "Bayer sensor" tool,
    // and a separate Demosaic and Black Level tool will be created in an "X-Trans sensor" tool

    // X-Trans demozaic methods: "3-pass (best), 1-pass (medium), fast"
    // Mettre  jour les profils fournis pour inclure les nouvelles section Raw, notamment pour "Default High ISO"
    // Valeurs par dfaut:
    //     Best -> low ISO
    //     Medium -> High ISO

    for (const auto &panel_tool_layout : getDefaultToolLayout()) {
        const auto &panel_tools = panel_tool_layout.second;
        std::vector<const ToolTree *> unprocessed_tools(panel_tools.size());

        // Start with the root tools for every panel.
        std::transform(
            panel_tools.begin(),
            panel_tools.end(),
            unprocessed_tools.begin(),
            [](const ToolTree &tool_tree) { return &tool_tree; });

        // Process each tool.
        while (!unprocessed_tools.empty()) {
            // Pop from stack of unprocessed.
            const ToolTree *cur_tool = unprocessed_tools.back();
            unprocessed_tools.pop_back();
            // Add tool to list of expanders and tool panels.
            FoldableToolPanel *const tool_panel = getFoldableToolPanel(*cur_tool);
            expList.push_back(tool_panel->getExpander());
            toolPanels.push_back(tool_panel);
            expanderToToolPanelMap[tool_panel->getExpander()] = tool_panel;
            toolToDefaultToolTreeMap[cur_tool->id] = cur_tool;
            // Show all now, since they won't be attached to a parent.
            tool_panel->getExpander()->show_all();
            // Add children to unprocessed.
            for (const auto &child_tool : cur_tool->children) {
                unprocessed_tools.push_back(&child_tool);
            }
        }
    }

    if (!batch) {
        // Top-level tools of the develop panel are cards with an icon; nested tools stay plain.
        for (const auto &panel_tool_layout : getDefaultToolLayout()) {
            const Glib::ustring categoryIcon = panelIconName(panel_tool_layout.first);
            const char* const dot = toolcolors::historyDot(categoryIcon);
            const auto tag = [this, dot](const ToolTree& tool) {
                eventTags.emplace_back(new ToolEventTag(*this, dot));
                toolListeners[getFoldableToolPanel(tool)] = eventTags.back().get();
            };
            for (const auto &tool_tree : panel_tool_layout.second) {
                tag(tool_tree);
                toolcolors::forEachNested(tool_tree, tag);
                const Glib::ustring icon = toolIconName(tool_tree.id);
                const Glib::ustring cardIcon = icon.empty() ? categoryIcon : icon;
                // The tile has the colour of the tool, the sliders the colour of its category.
                const Glib::ustring fill = toolcolors::sliderFill(categoryIcon);
                getFoldableToolPanel(tool_tree)->getExpander()->setCard(cardIcon, toolcolors::tileTint(cardIcon), fill);
                // A nested tool shown in Favourites leaves its card, so it carries the fill itself.
                if (!fill.empty()) {
                    toolcolors::forEachNested(tool_tree, [this, &fill](const ToolTree& nested) {
                        getFoldableToolPanel(nested)->getExpander()->get_style_context()->add_class("fill-" + fill);
                    });
                }
            }
        }
    }

    toolPanels.push_back (coarse);
    toolPanels.push_back(metadata);
    if (!batch) {
        basicAdjustments.reset(new BasicAdjustments(basicLabels, *toneEqualizer, *sharpenMicro, *localContrast, *dehaze, *vibrance));
        toneCurve->addBasicRows(basicAdjustments->getToneRows(), basicAdjustments->getPresenceRows());
        toolPanels.push_back(basicAdjustments.get());
        // The Basic rows live in the Tone card: their history steps take its colour.
        const auto toneListener = toolListeners.find(toneCurve);
        if (toneListener != toolListeners.end()) {
            toolListeners[basicAdjustments.get()] = toneListener->second;
        }

        // Mask sliders: a card above the local adjustments card, with its colours and its history dot.
        maskAdjustments.reset(new MaskAdjustments(*locallab));
        toolPanels.push_back(maskAdjustments.get());
        const auto localListener = toolListeners.find(locallab);
        if (localListener != toolListeners.end()) {
            toolListeners[maskAdjustments.get()] = localListener->second;
        }
        const Glib::ustring maskIcon = toolIconName(Tool::LOCALLAB);
        maskAdjustments->getExpander()->setCard(maskIcon, toolcolors::tileTint(maskIcon), toolcolors::sliderFill(panelIconName(Panel::LOCALLAB)));
    }

    toolPanelNotebook = batch ? new Gtk::Notebook() : nullptr;
    if (batch) {
        toolPanelNotebook->set_name("ToolPanelNotebook");
        isolateNotebookPages(*toolPanelNotebook);
    } else {
        editorSidebar = new MyScrolledWindow();
        editorSidebar->set_name("DevelopSections");
        editorSections = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0));
        editorSections->set_name("DevelopPages");
        editorSidebar->add(*editorSections);
    }
    const auto makePage = [this, batch](ToolVBox& tools) -> Gtk::Widget* {
        auto* group = new Gtk::Box(Gtk::ORIENTATION_VERTICAL);
        group->pack_start(tools, Gtk::PACK_SHRINK);
        if (!batch) {
            return group;
        }

        auto* ending = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
        auto* ornament = Gtk::manage(new Gtk::Image(ornamentSurface->get()));
        ending->get_style_context()->add_class("PanelEnding");
        ending->pack_start(*ornament, Gtk::PACK_SHRINK);
        group->pack_start(*ending, Gtk::PACK_SHRINK);
        auto* scroll = new MyScrolledWindow();
        scroll->add(*Gtk::manage(group));
        return scroll;
    };
    favoritePage.reset(makePage(*favoritePanel));
    exposurePage = Gtk::manage(makePage(*exposurePanel));
    detailsPage = Gtk::manage(makePage(*detailsPanel));
    colorPage = Gtk::manage(makePage(*colorPanel));
    transformPage = Gtk::manage(makePage(*transformPanel));
    rawPage = Gtk::manage(makePage(*rawPanel));
    advancedPage = Gtk::manage(makePage(*advancedPanel));
    locallabPage = batch ? nullptr : Gtk::manage(makePage(*locallabPanel));
    if (maskAdjustments) {
        // Not in locallabPanel: updateToolPanel owns that box's children (tool cards only).
        auto* const page = static_cast<Gtk::Box*>(locallabPage);
        page->pack_start(*maskAdjustments->getExpander(), Gtk::PACK_SHRINK);
        page->reorder_child(*maskAdjustments->getExpander(), 0);
    }

    const auto& options = App::get().options();
    updateVScrollbars(options.hideTPVScrollbar);

    if (batch) {
        toiF.reset(new TextOrIcon("star", M("MAIN_TAB_FAVORITES"), M("MAIN_TAB_FAVORITES_TOOLTIP")));
        toiF->show_all();
        if (!options.favorites.empty()) {
            toolPanelNotebook->append_page(*favoritePage, *toiF);
        }
        const auto appendPage = [this](Gtk::Widget& page, const char* icon, const char* label, const char* tooltip) {
            auto* tab = Gtk::manage(new TextOrIcon(icon, M(label), M(tooltip)));
            toolPanelNotebook->append_page(page, *tab);
        };
        appendPage(*exposurePage, "exposure", "MAIN_TAB_EXPOSURE", "MAIN_TAB_EXPOSURE_TOOLTIP");
        appendPage(*detailsPage, "detail", "MAIN_TAB_DETAIL", "MAIN_TAB_DETAIL_TOOLTIP");
        appendPage(*colorPage, "color-circles", "MAIN_TAB_COLOR", "MAIN_TAB_COLOR_TOOLTIP");
        appendPage(*advancedPage, "atom", "MAIN_TAB_ADVANCED", "MAIN_TAB_ADVANCED_TOOLTIP");
        appendPage(*transformPage, "transform", "MAIN_TAB_TRANSFORM", "MAIN_TAB_TRANSFORM_TOOLTIP");
        appendPage(*rawPage, "bayer", "MAIN_TAB_RAW", "MAIN_TAB_RAW_TOOLTIP");
        appendPage(*metadata, "metadata", "MAIN_TAB_METADATA", "MAIN_TAB_METADATA_TOOLTIP");
        toolPanelNotebook->set_scrollable();
        toolPanelNotebook->show_all();
        notebookconn = toolPanelNotebook->signal_switch_page().connect(
            sigc::mem_fun(*this, &ToolPanelCoordinator::notebookPageChanged));
        notebookconn.block(true);
    } else {
        buildEditorHeader();

        // "Curves" is one always-open card around the tone curve controls.
        curvesCard = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
        curvesCard->set_name("CurvesCard");
        curvesCard->get_style_context()->add_class(Glib::ustring("fill-") + toolcolors::sliderFill("pe-cat-curves"));
        auto* curvesHeader = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL));
        curvesHeader->set_name("CurvesCardHeader");
        auto* curvesTile = Gtk::manage(new Gtk::Box());
        curvesTile->set_name("ToolCardIcon");
        curvesTile->get_style_context()->add_class(Glib::ustring("tint-") + toolcolors::tileTint("pe-cat-curves"));
        curvesTile->set_valign(Gtk::ALIGN_CENTER);
        curvesTile->pack_start(*Gtk::manage(new RTImage("pe-cat-curves", Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_EXPAND_WIDGET);
        curvesHeader->pack_start(*curvesTile, Gtk::PACK_SHRINK);
        auto* curvesTitle = Gtk::manage(new Gtk::Label(M("EDITOR_CURVES_CARD")));
        curvesTitle->set_name("CurvesCardTitle");
        curvesTitle->set_halign(Gtk::ALIGN_START);
        curvesHeader->pack_start(*curvesTitle, Gtk::PACK_EXPAND_WIDGET);
        curvesCard->pack_start(*curvesHeader, Gtk::PACK_SHRINK);
        curvesCard->pack_start(toneCurve->getCurveControls(), Gtk::PACK_SHRINK);

        addEditorCategory(*favoritePage, "pe-cat-favorites", M("EDITOR_CATEGORY_FAVORITES"), "", Panel::FAVORITE, true);
        addEditorCategory(*exposurePage, "pe-cat-light", M("EDITOR_CATEGORY_LIGHT"), "", Panel::EXPOSURE, true);
        addEditorCategory(*curvesCard, "pe-cat-curves", M("EDITOR_CATEGORY_CURVES"), "", Panel::EXPOSURE, false);
        addEditorCategory(*colorPage, "pe-cat-color", M("EDITOR_CATEGORY_COLOR"), "", Panel::COLOR, true);
        addEditorCategory(*detailsPage, "pe-cat-detail", M("EDITOR_CATEGORY_DETAIL"), "", Panel::DETAILS, true);
        addEditorCategory(*transformPage, "pe-cat-optics", M("EDITOR_CATEGORY_OPTICS"), "", Panel::TRANSFORM_PANEL, true);
        addEditorCategory(*advancedPage, "pe-cat-effects", M("EDITOR_CATEGORY_EFFECTS"), "", Panel::ADVANCED, true);
        addEditorCategory(*locallabPage, "pe-cat-masks", M("EDITOR_CATEGORY_MASKS"), M("EDITOR_SECTION_LOCAL"), Panel::LOCALLAB, true);
        addEditorCategory(*rawPage, "pe-cat-raw", M("EDITOR_CATEGORY_RAW"), "", Panel::RAW, true);
        // Metadata has no icon in the bar; the button next to the search opens it.
        addEditorCategory(*metadata, "", M("MAIN_TAB_METADATA"), "", Panel::FAVORITE, false);
        // The metadata tree has no natural height of its own, so its page fills the sidebar.
        Gtk::Box* metadataSlot = editorCategories.back().slot;
        metadataSlot->set_vexpand(true);
        metadataSlot->set_valign(Gtk::ALIGN_FILL);
        metadataSlot->child_property_expand(*metadata) = true;
        metadataSlot->child_property_fill(*metadata) = true;
        editorSections->child_property_expand(*metadataSlot) = true;
        editorSections->child_property_fill(*metadataSlot) = true;
        categoryBar->setCategoryVisible(favoritePage.get(), false);

        toolSearchEmpty = Gtk::manage(new Gtk::Label(M("EDITOR_TOOL_SEARCH_EMPTY")));
        toolSearchEmpty->set_name("DevelopSearchEmpty");
        toolSearchEmpty->set_line_wrap(true);
        toolSearchEmpty->set_justify(Gtk::JUSTIFY_CENTER);
        toolSearchEmpty->set_no_show_all(true);
        editorSections->pack_start(*toolSearchEmpty, Gtk::PACK_SHRINK);

        editorSidebar->signal_size_allocate().connect([this, curvesHeader](Gtk::Allocation& allocation) {
            const auto height = allocation.get_height();
            if (height == curveViewportHeight) {
                return;
            }
            curveViewportHeight = height;
            // Curve requests must be updated after the current GTK allocation.
            idle_register.add([this, curvesHeader, height]() -> bool {
                if (height == curveViewportHeight) {
                    int minimum;
                    int natural;
                    curvesHeader->get_preferred_height(minimum, natural);
                    toneCurve->fitCurveGraphs(height - natural - RTScalable::scalePixelSize(30));
                }
                return false;
            });
        });
        editorSidebar->show_all();
        for (auto& category : editorCategories) {
            // Ancestors' show_all() must not bring hidden pages back.
            category.slot->set_no_show_all(true);
            category.slot->set_visible(false);
        }
        selectToolPage(*exposurePage, false);
    }
    updateToolLocations(options.favorites, options.cloneFavoriteTools);

    for (auto toolPanel : toolPanels) {
        const auto tagged = toolListeners.find(toolPanel);
        toolPanel->setListener(tagged != toolListeners.end() ? tagged->second : this);
    }

    whitebalance->setWBProvider(this);
    whitebalance->setSpotWBListener(this);
    darkframe->setDFProvider(this);
    flatfield->setFFProvider(this);
    lensgeom->setLensGeomListener(this);
    rotate->setLensGeomListener(this);
    perspective->setLensGeomListener(this);
    perspective->setPerspCorrectionPanelListener(this);
    distortion->setLensGeomListener(this);
    crop->setCropPanelListener(this);
    icm->setICMPanelListener(this);
    filmNegative->setFilmNegProvider(this);

    toolBar = new ToolBar();
    toolBar->setToolBarListener(this);

    prevPage = currentToolPage();
}

const ToolPanelCoordinator::ToolLayout &ToolPanelCoordinator::getDefaultToolLayout()
{
    return PANEL_TOOLS;
}

Tool ToolPanelCoordinator::getToolFromName(const std::string &name)
{
    if (toolNamesReverseMap.empty()) {
        // Create the name to tool mapping.

        const auto panels = ToolPanelCoordinator::getDefaultToolLayout();
        std::vector<const ToolPanelCoordinator::ToolTree *> unprocessed_tool_trees;

        // Get the root tools from each panel.
        for (const auto &panel_tools : panels) {
            for (const auto &tool : panel_tools.second) {
                unprocessed_tool_trees.push_back(&tool);
            }
        }

        // Process all the tools, including their children.
        while (unprocessed_tool_trees.size() > 0) {
            const ToolPanelCoordinator::ToolTree *tool_tree =
                unprocessed_tool_trees.back();
            unprocessed_tool_trees.pop_back();
            toolNamesReverseMap[getToolName(tool_tree->id)] = tool_tree->id;
            for (const auto &child_tree : tool_tree->children) {
                unprocessed_tool_trees.push_back(&child_tree);
            }
        }
    }

    return toolNamesReverseMap.at(name);
}

std::string ToolPanelCoordinator::getToolName(Tool tool)
{
    switch (tool) {
        case Tool::TONE_CURVE:
            return ToneCurve::TOOL_NAME;
        case Tool::SHADOWS_HIGHLIGHTS:
            return ShadowsHighlights::TOOL_NAME;
        case Tool::TONE_EQUALIZER:
            return ToneEqualizer::TOOL_NAME;
        case Tool::IMPULSE_DENOISE:
            return ImpulseDenoise::TOOL_NAME;
        case Tool::DEFRINGE_TOOL:
            return Defringe::TOOL_NAME;
        case Tool::COMPRESSGAMUT_TOOL:
            return Compressgamut::TOOL_NAME;
        case Tool::SPOT:
            return Spot::TOOL_NAME;
        case Tool::DIR_PYR_DENOISE:
            return DirPyrDenoise::TOOL_NAME;
        case Tool::EPD:
            return EdgePreservingDecompositionUI::TOOL_NAME;
        case Tool::SHARPENING_TOOL:
            return Sharpening::TOOL_NAME;
        case Tool::LOCAL_CONTRAST:
            return LocalContrast::TOOL_NAME;
        case Tool::SHARPEN_EDGE:
            return SharpenEdge::TOOL_NAME;
        case Tool::SHARPEN_MICRO:
            return SharpenMicro::TOOL_NAME;
        case Tool::L_CURVE:
            return LCurve::TOOL_NAME;
        case Tool::RGB_CURVES:
            return RGBCurves::TOOL_NAME;
        case Tool::COLOR_TONING:
            return ColorToning::TOOL_NAME;
        case Tool::LENS_GEOM:
            return LensGeometry::TOOL_NAME;
        case Tool::LENS_PROF:
            return LensProfilePanel::TOOL_NAME;
        case Tool::DISTORTION:
            return Distortion::TOOL_NAME;
        case Tool::ROTATE:
            return Rotate::TOOL_NAME;
        case Tool::VIBRANCE:
            return Vibrance::TOOL_NAME;
        case Tool::COLOR_APPEARANCE:
            return ColorAppearance::TOOL_NAME;
        case Tool::WHITE_BALANCE:
            return WhiteBalance::TOOL_NAME;
        case Tool::VIGNETTING:
            return Vignetting::TOOL_NAME;
        case Tool::RETINEX_TOOL:
            return Retinex::TOOL_NAME;
        case Tool::GRADIENT:
            return Gradient::TOOL_NAME;
        case Tool::LOCALLAB:
            return Locallab::TOOL_NAME;
        case Tool::PC_VIGNETTE:
            return PCVignette::TOOL_NAME;
        case Tool::PERSPECTIVE:
            return PerspCorrection::TOOL_NAME;
        case Tool::CA_CORRECTION:
            return CACorrection::TOOL_NAME;
        case Tool::CH_MIXER:
            return ChMixer::TOOL_NAME;
        case Tool::BLACK_WHITE:
            return BlackWhite::TOOL_NAME;
        case Tool::RESIZE_TOOL:
            return Resize::TOOL_NAME;
        case Tool::PR_SHARPENING:
            return PrSharpening::TOOL_NAME;
        case Tool::FRAMING:
            return Framing::TOOL_NAME;
        case Tool::CROP_GUIDE:
            return CropGuide::TOOL_NAME;
        case Tool::CROP_TOOL:
            return Crop::TOOL_NAME;
        case Tool::ICM:
            return ICMPanel::TOOL_NAME;
        case Tool::WAVELET:
            return Wavelet::TOOL_NAME;
        case Tool::DIR_PYR_EQUALIZER:
            return DirPyrEqualizer::TOOL_NAME;
        case Tool::HSV_EQUALIZER:
            return HSVEqualizer::TOOL_NAME;
        case Tool::FILM_SIMULATION:
            return FilmSimulation::TOOL_NAME;
        case Tool::SOFT_LIGHT:
            return SoftLight::TOOL_NAME;
        case Tool::DEHAZE:
            return Dehaze::TOOL_NAME;
        case Tool::SENSOR_BAYER:
            return SensorBayer::TOOL_NAME;
        case Tool::SENSOR_XTRANS:
            return SensorXTrans::TOOL_NAME;
        case Tool::BAYER_PROCESS:
            return BayerProcess::TOOL_NAME;
        case Tool::XTRANS_PROCESS:
            return XTransProcess::TOOL_NAME;
        case Tool::BAYER_PREPROCESS:
            return BayerPreProcess::TOOL_NAME;
        case Tool::PREPROCESS:
            return PreProcess::TOOL_NAME;
        case Tool::DARKFRAME_TOOL:
            return DarkFrame::TOOL_NAME;
        case Tool::FLATFIELD_TOOL:
            return FlatField::TOOL_NAME;
        case Tool::RAW_CA_CORRECTION:
            return RAWCACorr::TOOL_NAME;
        case Tool::RAW_EXPOSURE:
            return RAWExposure::TOOL_NAME;
        case Tool::PREPROCESS_WB:
            return PreprocessWB::TOOL_NAME;
        case Tool::BAYER_RAW_EXPOSURE:
            return BayerRAWExposure::TOOL_NAME;
        case Tool::XTRANS_RAW_EXPOSURE:
            return XTransRAWExposure::TOOL_NAME;
        case Tool::FATTAL:
            return FattalToneMapping::TOOL_NAME;
        case Tool::FILM_NEGATIVE:
            return FilmNegative::TOOL_NAME;
        case Tool::PD_SHARPENING:
            return PdSharpening::TOOL_NAME;
        case Tool::GRAIN:
            return Grain::TOOL_NAME;
    };
    assert(false);
    return "";
};

bool ToolPanelCoordinator::isFavoritable(Tool tool)
{
    switch (tool) {
        case Tool::PR_SHARPENING:
            return false;
        default:
            return true;
    }
}

namespace
{

// RTWindow forces "* { font-size }" at application priority after the theme is loaded, so font sizes
// written in a theme never apply. The develop panel sets its few sizes one level above (like the capsules).
void installDevelopPanelFontSizes()
{
    static bool installed = false;
    if (installed) {
        return;
    }
    installed = true;

    auto provider = Gtk::CssProvider::create();
    try {
        provider->load_from_data(
            "#DevelopCategoryTitle { font-size: 1.833333em; }\n"
            "#DevelopSearchHeading { font-size: 1.166666em; }\n"
            "#CurvesCardTitle { font-size: 1.166666em; }\n"
            "#MyExpander.ToolCard > #MyExpanderTitle label { font-size: 1.166666em; }\n");
    } catch (const Glib::Error& error) {
        std::cerr << "Develop panel CSS: " << error.what() << std::endl;
        return;
    }
    Gtk::StyleContext::add_provider_for_screen(Gdk::Screen::get_default(), provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

}

void ToolPanelCoordinator::buildEditorHeader()
{
    installDevelopPanelFontSizes();

    editorHeader = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0));
    editorHeader->set_name("DevelopHeader");

    categoryBar = Gtk::manage(new DevelopCategoryBar());
    categoryBar->signal_selected().connect([this](Gtk::Widget* page) {
        if (page) {
            selectToolPage(*page, true);
        }
    });
    editorHeader->pack_start(*categoryBar, Gtk::PACK_SHRINK);

    editorSearchRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
    editorSearchRow->set_name("DevelopSearchRow");
    editorHeader->pack_start(*editorSearchRow, Gtk::PACK_SHRINK);

    toolSearch = Gtk::manage(new Gtk::SearchEntry());
    toolSearch->set_name("DevelopToolSearch");
    toolSearch->set_placeholder_text(M("EDITOR_TOOL_SEARCH"));
    toolSearch->get_accessible()->set_name(M("EDITOR_TOOL_SEARCH"));
    toolSearch->set_hexpand(true);
    toolSearch->signal_search_changed().connect(sigc::mem_fun(*this, &ToolPanelCoordinator::onToolSearchChanged));
    // Esc in the field: back to the category chosen before the search.
    toolSearch->signal_stop_search().connect([this] {
        endToolSearch(true);
    });
    editorSearchRow->pack_start(*toolSearch, Gtk::PACK_EXPAND_WIDGET);

    auto* metadataButton = Gtk::manage(new Gtk::Button());
    metadataButton->set_name("DevelopMetadataButton");
    metadataButton->set_image(*Gtk::manage(new RTImage("pe-ui-metadata", Gtk::ICON_SIZE_SMALL_TOOLBAR)));
    metadataButton->set_tooltip_text(M("EDITOR_METADATA_BUTTON"));
    metadataButton->get_accessible()->set_name(M("EDITOR_METADATA_BUTTON"));
    metadataButton->signal_clicked().connect([this] {
        if (editorPage == metadata && lastCategoryPage) {
            selectToolPage(*lastCategoryPage, true);
        } else {
            selectToolPage(*metadata, true);
        }
    });
    addEditorHeaderButton(*metadataButton);

    auto* titleBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0));
    categoryHeading = titleBox;
    titleBox->set_name("DevelopCategoryHeading");
    categoryTitle = Gtk::manage(new Gtk::Label());
    categoryTitle->set_name("DevelopCategoryTitle");
    categoryTitle->set_halign(Gtk::ALIGN_START);
    categoryCount = Gtk::manage(new Gtk::Label());
    categoryCount->set_name("DevelopCategoryCount");
    categoryCount->set_halign(Gtk::ALIGN_START);
    categoryCount->set_no_show_all(true);
    // A dot in the colour of the shown category stands before its title.
    auto* titleRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
    categoryTitleDot = Gtk::manage(new Gtk::Box());
    categoryTitleDot->set_name("DevelopCategoryTitleDot");
    categoryTitleDot->set_valign(Gtk::ALIGN_CENTER);
    categoryTitleDot->set_no_show_all(true);
    titleRow->pack_start(*categoryTitleDot, Gtk::PACK_SHRINK);
    titleRow->pack_start(*categoryTitle, Gtk::PACK_SHRINK);
    titleBox->pack_start(*titleRow, Gtk::PACK_SHRINK);
    titleBox->pack_start(*categoryCount, Gtk::PACK_SHRINK);
    editorHeader->pack_start(*titleBox, Gtk::PACK_SHRINK);
    editorHeader->show_all();
}

void ToolPanelCoordinator::addEditorHeaderButton(Gtk::Widget& button)
{
    if (editorSearchRow) {
        editorSearchRow->pack_end(button, Gtk::PACK_SHRINK);
    }
}

void ToolPanelCoordinator::addEditorCategory(Gtk::Widget& page, const Glib::ustring& iconName, const Glib::ustring& title, const Glib::ustring& tooltip, Panel panel, bool counted)
{
    auto* slot = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0));
    slot->set_name("DevelopPage");
    // The curve graph asks to expand; the page must still start at the top instead of being centered.
    slot->set_vexpand(false);
    slot->set_valign(Gtk::ALIGN_START);
    auto* heading = Gtk::manage(new Gtk::Label(title));
    heading->set_name("DevelopSearchHeading");
    heading->set_halign(Gtk::ALIGN_START);
    heading->set_no_show_all(true);
    slot->pack_start(*heading, Gtk::PACK_SHRINK);
    slot->pack_start(page, Gtk::PACK_SHRINK);
    editorSections->pack_start(*slot, Gtk::PACK_SHRINK);
    editorCategories.push_back({&page, slot, heading, title, iconName, panel, counted});
    if (!iconName.empty()) {
        categoryBar->addCategory(&page, iconName, title, tooltip.empty() ? title : tooltip);
    }
}

ToolPanelCoordinator::EditorCategory* ToolPanelCoordinator::findEditorCategory(Gtk::Widget* page)
{
    for (auto& category : editorCategories) {
        if (category.page == page) {
            return &category;
        }
    }
    return nullptr;
}

std::vector<FoldableToolPanel*> ToolPanelCoordinator::categoryTools(const EditorCategory& category) const
{
    std::vector<FoldableToolPanel*> result;
    if (!category.counted) {
        return result;
    }
    if (category.panel == Panel::FAVORITE) {
        return favoritesToolPanels;
    }
    for (const auto &tool_tree : getDefaultToolLayout().at(category.panel)) {
        result.push_back(getFoldableToolPanel(tool_tree));
    }
    return result;
}

void ToolPanelCoordinator::updateCategoryState()
{
    if (batch || !categoryBar) {
        return;
    }

    const EditorCategory* current = nullptr;
    int currentOn = 0;
    int currentTotal = 0;
    for (const auto& category : editorCategories) {
        int on = 0;
        int total = 0;
        for (auto* tool : categoryTools(category)) {
            MyExpander* const expander = tool->getExpander();
            // Only tools the user can switch count; tools the program hides (RAW tools of a JPEG) do not.
            if (!expander || !expander->getUseEnabled() || !expander->isProgramVisible()) {
                continue;
            }
            ++total;
            if (expander->getEnabled() && !expander->get_inconsistent()) {
                ++on;
            }
        }
        categoryBar->setHasActive(category.page, on > 0);
        if (category.page == editorPage) {
            current = &category;
            currentOn = on;
            currentTotal = total;
        }
    }

    categoryTitle->set_text(current ? current->title : Glib::ustring());
    auto dotStyle = categoryTitleDot->get_style_context();
    for (const auto& name : dotStyle->list_classes()) {
        if (name.compare(0, 5, "tint-") == 0) {
            dotStyle->remove_class(name);
        }
    }
    const bool dotShown = current && !current->iconName.empty();
    if (dotShown) {
        dotStyle->add_class(Glib::ustring("tint-") + toolcolors::tileTint(current->iconName));
    }
    categoryTitleDot->set_visible(dotShown);
    categoryCount->set_visible(current && current->counted && currentTotal > 0);
    if (current && currentTotal > 0) {
        categoryCount->set_text(Glib::ustring::compose(M("EDITOR_TOOLS_ENABLED_COUNT"), currentOn, currentTotal));
    }
}

void ToolPanelCoordinator::buildSearchIndex()
{
    searchIndex.clear();
    for (const auto& panel : getDefaultToolLayout()) {
        // Spot sliders of local adjustments exist only once a spot is added; that card is found by its title.
        const bool titleOnly = panel.first == Panel::LOCALLAB;
        for (const auto& tool_tree : panel.second) {
            indexSearchCard(tool_tree, nullptr, titleOnly);
        }
    }

    // The curves card is also found by the name of its category ("Curves").
    SearchCard curves {curvesCard, nullptr, nullptr, {}};
    toolsearch::collectWords(*curvesCard, curves.words);
    curves.words.push_back(toolsearch::normalize(M("EDITOR_CATEGORY_CURVES")));
    searchIndex.push_back(std::move(curves));
}

std::vector<Glib::ustring> ToolPanelCoordinator::indexSearchCard(const ToolTree& tree, MyExpander* parent, bool titleOnly)
{
    std::vector<Glib::ustring> words;
    FoldableToolPanel* const tool = getFoldableToolPanel(tree);
    MyExpander* const expander = tool ? tool->getExpander() : nullptr;
    if (!expander) {
        return words;
    }

    if (titleOnly) {
        if (Gtk::Widget* const title = expander->getLabelWidget()) {
            toolsearch::collectWords(*title, words);
        }
    } else {
        toolsearch::collectWords(*expander, words);
    }

    // Nested tools get a card of their own (used when they stand alone in Favorites),
    // and their words also find the tool that holds them.
    const std::size_t index = searchIndex.size();
    searchIndex.push_back({expander, expander, parent, {}});
    for (const auto& child : tree.children) {
        for (const auto& word : indexSearchCard(child, expander, titleOnly)) {
            if (std::find(words.begin(), words.end(), word) == words.end()) {
                words.push_back(word);
            }
        }
    }
    searchIndex[index].words = words;
    return words;
}

void ToolPanelCoordinator::setCardSearchHidden(SearchCard& entry, bool hidden)
{
    if (entry.expander) {
        entry.expander->setSearchHidden(hidden);
    } else {
        entry.card->set_visible(!hidden);
    }
}

void ToolPanelCoordinator::onToolSearchChanged()
{
    if (toolSearchClearing) {
        return;
    }
    const Glib::ustring query = toolsearch::normalize(toolSearch->get_text());
    if (query.empty()) {
        endToolSearch(true);
    } else {
        applyToolSearch(query);
    }
}

void ToolPanelCoordinator::applyToolSearch(const Glib::ustring& query)
{
    if (searchIndex.empty()) {
        buildSearchIndex();
    }

    const bool newQuery = !toolSearchActive || query != toolSearchQuery;
    if (!toolSearchActive) {
        toolSearchActive = true;
        pageBeforeSearch = editorPage == metadata ? lastCategoryPage : editorPage;
        pageFade.stop();
        editorSections->set_opacity(1.);
        categoryBar->setSelected(nullptr);
        categoryHeading->hide();
        // No category is shown: local adjustment spots leave the preview.
        notebookPageChanged(nullptr, 0);
        editorPage = nullptr;

        // Tools are put on a page only when it is shown; every page is shown while searching.
        // Favorites go first so that a cloned favorite is found on its own page.
        const auto& options = App::get().options();
        if (hasFavorites) {
            updatePanelTools(favoritePage.get(), options.favorites, options.cloneFavoriteTools);
        }
        for (const auto& category : editorCategories) {
            if (category.page != favoritePage.get()) {
                updatePanelTools(category.page, options.favorites, options.cloneFavoriteTools);
            }
        }
    }
    toolSearchQuery = query;

    bool found = false;
    for (auto& category : editorCategories) {
        bool pageFound = false;
        const bool searchable = category.page != metadata && (category.page != favoritePage.get() || hasFavorites);
        if (searchable) {
            for (auto& entry : searchIndex) {
                // A nested tool is a card only where it stands alone; inside its parent it goes with the parent.
                const bool standsAlone = !entry.parent || !entry.card->is_ancestor(*entry.parent);
                if (!standsAlone || !entry.card->is_ancestor(*category.slot)) {
                    continue;
                }
                // Cards the program hides (RAW tools of a JPEG) neither match nor come back with the search.
                const bool available = !entry.expander || entry.expander->isProgramVisible();
                const bool match = available && toolsearch::matches(entry.words, query);
                setCardSearchHidden(entry, !match);
                pageFound = pageFound || match;
            }
        }
        category.heading->set_visible(pageFound);
        category.slot->set_visible(pageFound);
        found = found || pageFound;
    }
    toolSearchEmpty->set_visible(!found);
    if (newQuery) {
        editorSidebar->get_vadjustment()->set_value(0.);
    }
}

void ToolPanelCoordinator::endToolSearch(bool restorePage)
{
    if (!toolSearchActive) {
        return;
    }
    toolSearchActive = false;
    toolSearchQuery.clear();

    for (auto& entry : searchIndex) {
        const bool hiddenBySearch = entry.expander ? entry.expander->isSearchHidden() : !entry.card->get_visible();
        if (hiddenBySearch) {
            setCardSearchHidden(entry, false);
        }
    }
    for (auto& category : editorCategories) {
        category.heading->hide();
        category.slot->hide();
    }
    toolSearchEmpty->hide();
    categoryHeading->show();

    if (!toolSearch->get_text().empty()) {
        toolSearchClearing = true;
        toolSearch->set_text("");
        toolSearchClearing = false;
    }

    if (restorePage) {
        Gtk::Widget* page = pageBeforeSearch;
        // Favorites may have been emptied meanwhile.
        if (!page || (page == favoritePage.get() && !hasFavorites)) {
            page = exposurePage;
        }
        selectToolPage(*page, true);
    }
}

void ToolPanelCoordinator::focusToolSearch()
{
    if (toolSearch) {
        toolSearch->grab_focus();
        toolSearch->select_region(0, -1);
    }
}

Gtk::Widget* ToolPanelCoordinator::currentToolPage()
{
    return batch ? toolPanelNotebook->get_nth_page(toolPanelNotebook->get_current_page()) : editorPage;
}

void ToolPanelCoordinator::selectToolPage(Gtk::Widget& page, bool notify)
{
    if (batch) {
        const auto index = toolPanelNotebook->page_num(page);
        if (index >= 0) {
            toolPanelNotebook->set_current_page(index);
        }
        return;
    }

    EditorCategory* const category = findEditorCategory(&page);
    if (!category) {
        return;
    }
    // The favorites category exists only while there are favorites.
    if (&page == favoritePage.get() && !hasFavorites) {
        return;
    }
    // Picking a category (bar, shortcut, metadata button) leaves the search.
    if (toolSearchActive) {
        endToolSearch(false);
    } else if (toolSearch && !toolSearch->get_text().empty()) {
        // Typed less than the entry's search delay ago: drop the text so the delayed search does not start.
        toolSearchClearing = true;
        toolSearch->set_text("");
        toolSearchClearing = false;
    }

    Gtk::Widget* const oldPage = editorPage;
    editorPage = &page;
    if (&page != metadata) {
        lastCategoryPage = &page;
    }
    for (auto& other : editorCategories) {
        other.slot->set_visible(other.page == &page);
    }
    categoryBar->setSelected(&page == metadata ? nullptr : &page);
    editorSidebar->get_vadjustment()->set_value(0.);
    if (oldPage != editorPage) {
        pageFade.start(*editorSections, 0., 1., 150, [this](double value) {
            editorSections->set_opacity(value);
        });
    }
    updateCategoryState();

    if (notify && oldPage != editorPage) {
        notebookPageChanged(editorPage, 0);
    } else if (!notify) {
        prevPage = editorPage;
    }
}

void ToolPanelCoordinator::notebookPageChanged(Gtk::Widget* page, guint page_num)
{
    const auto& options = App::get().options();
    updatePanelTools(page, options.favorites, options.cloneFavoriteTools);

    // Locallab spot curves are set visible if at least one photo has been loaded (to avoid
    // segfault) and locallab panel is active
    if (photoLoadedOnce) {
        if (page == locallabPage) {
            toolBar->blockEditDeactivation(); // Avoid edit tool deactivation when Locallab page is active (except if pressing other tools button)
            locallab->subscribe();
        }

        if (prevPage == locallabPage && page != prevPage) {
            toolBar->blockEditDeactivation(false);
            locallab->unsubscribe();
        }

        prevPage = page;
    }

    // The mask list floats over the photo while the Masks category is open.
    if (maskAdjustments) {
        maskAdjustments->setActive(photoLoadedOnce && page == locallabPage);
    }
}

void ToolPanelCoordinator::updateFavoritesPanel(
    const std::vector<Glib::ustring> &favoritesNames,
    bool cloneFavoriteTools)
{
    std::unordered_set<Tool, ScopedEnumHash> favorites_set;
    std::vector<std::reference_wrapper<const ToolTree>> favorites_tool_tree;

    for (const auto &tool_name : favoritesNames) {
        Tool tool;
        try {
            tool = getToolFromName(tool_name.raw());
        } catch (const std::out_of_range &e) {
            if (rtengine::settings->verbose) {
                std::cerr
                    << "Unrecognized favorite tool \"" << tool_name << "\""
                    << std::endl;
            }
            continue;
        }
        if (isFavoritable(tool)) {
        favorites_set.insert(tool);
        favorites_tool_tree.push_back(
            std::ref(*(toolToDefaultToolTreeMap.at(tool))));
        }
    }

    updateToolPanel(
        favoritePanel, favorites_tool_tree, 1, favorites_set, cloneFavoriteTools);
}

void ToolPanelCoordinator::updatePanelTools(
    Gtk::Widget *page,
    const std::vector<Glib::ustring> &favorites,
    bool cloneFavoriteTools)
{
    if (page == favoritePage.get()) {
        updateFavoritesPanel(favorites, cloneFavoriteTools);
        return;
    }

    ToolVBox *panel = nullptr;
    const std::vector<ToolTree> *default_panel_tools = nullptr;
    if (page == exposurePage) {
        panel = exposurePanel;
        default_panel_tools = &EXPOSURE_PANEL_TOOLS;
    } else if (page == detailsPage) {
        panel = detailsPanel;
        default_panel_tools = &DETAILS_PANEL_TOOLS;
    } else if (page == colorPage) {
        panel = colorPanel;
        default_panel_tools = &COLOR_PANEL_TOOLS;
    } else if (page == transformPage) {
        panel = transformPanel;
        default_panel_tools = &TRANSFORM_PANEL_TOOLS;
    } else if (page == rawPage) {
        panel = rawPanel;
        default_panel_tools = &RAW_PANEL_TOOLS;
    } else if (page == advancedPage) {
        panel = advancedPanel;
        default_panel_tools = &ADVANCED_PANEL_TOOLS;
    } else if (page == locallabPage) {
        panel = locallabPanel;
        default_panel_tools = &LOCALLAB_PANEL_TOOLS;
    } else {
        return;
    }
    assert(panel && default_panel_tools);

    std::unordered_set<Tool, ScopedEnumHash> favoriteTools;
    for (const auto &tool_name : favorites) {
        Tool tool;
        try {
            tool = getToolFromName(tool_name.raw());
        } catch (const std::out_of_range &e) {
            if (rtengine::settings->verbose) {
                std::cerr
                    << "Unrecognized favorite tool \"" << tool_name << "\""
                    << std::endl;
            }
            continue;
        }
        if (isFavoritable(tool)) {
            favoriteTools.insert(tool);
        }
    }

    updateToolPanel(panel, *default_panel_tools, 1, favoriteTools, cloneFavoriteTools);
}

template <typename T>
typename std::enable_if<std::is_convertible<T, const ToolTree>::value, void>::type
ToolPanelCoordinator::updateToolPanel(
    Gtk::Box *panelBox,
    const std::vector<T> &children,
    int level,
    const std::unordered_set<Tool, ScopedEnumHash> &favorites,
    bool cloneFavoriteTools)
{
    const bool is_favorite_panel = panelBox == favoritePanel;
    const bool skip_favorites = !cloneFavoriteTools && !is_favorite_panel;
    const std::vector<Gtk::Widget *> old_tool_panels = panelBox->get_children();
    auto old_widgets_iter = old_tool_panels.begin();
    auto new_tool_trees_iter = children.begin();

    // Indicates if this tool should not be added. Favorite tools are skipped
    // if they are sub-tools within the favorites panel, or if tool cloning is
    // off and they are not within the favorites panel.
    const auto should_skip_tool =
        [this, skip_favorites, &favorites](const ToolTree &tool_tree) {
            return (skip_favorites && favorites.count(tool_tree.id)) ||
                   (batch && tool_tree.id == Tool::LOCALLAB);
        };

    // Keep tools that are already correct.
    while (
        old_widgets_iter != old_tool_panels.end() &&
        new_tool_trees_iter != children.end()) {
        if (should_skip_tool(*new_tool_trees_iter)) {
            ++new_tool_trees_iter;
            continue;
        }
        if (*old_widgets_iter !=
            getFoldableToolPanel(*new_tool_trees_iter)->getExpander()) {
            break;
        }
        ++new_tool_trees_iter;
        ++old_widgets_iter;
    }

    // Remove incorrect tools.
    for (auto iter = old_tool_panels.end(); iter != old_widgets_iter;) {
        --iter;
        FoldableToolPanel *old_tool_panel = expanderToToolPanelMap.at(*iter);
        assert(*iter == old_tool_panel->getExpander());
        panelBox->remove(**iter);
        old_tool_panel->setParent(nullptr);
    }

    // Add correct tools.
    for (; new_tool_trees_iter != children.end(); new_tool_trees_iter++) {
        if (should_skip_tool(*new_tool_trees_iter)) {
            continue;
        }
        FoldableToolPanel *tool_panel =
            getFoldableToolPanel(*new_tool_trees_iter);
        const bool reparent = tool_panel->getParent();
        if (reparent) {
            tool_panel->getParent()->remove(*tool_panel->getExpander());
        }
        addPanel(panelBox, tool_panel, level);
        if (!reparent) {
            // If attaching for the first time, update the widget sizes.
            tool_panel->getExpander()->check_resize();
        }
    }

    // Update the child tools.
    for (const ToolTree &tool_tree : children) {
        const FoldableToolPanel *tool_panel = getFoldableToolPanel(tool_tree);
        updateToolPanel(
            tool_panel->getSubToolsContainer(),
            tool_tree.children,
            level + 1,
            favorites,
            cloneFavoriteTools && !is_favorite_panel);
    }
}

void ToolPanelCoordinator::addPanel(Gtk::Box* where, FoldableToolPanel* panel, int level)
{

    panel->setParent(where);
    panel->setLevel(level);
    where->pack_start(*panel->getExpander(), false, false);
}

ToolPanelCoordinator::~ToolPanelCoordinator ()
{
    idle_register.destroy();

    closeImage();

    // When deleting toolPanelNotebook, pages removal activates notebookPageChanged function
    // which is responsible of segfault if listener isn't deactivated before
    notebookconn.block(true);

    // Foldable tool panels manage (Gtk::manage) their expanders. Each expander
    // will only be automatically deleted if attached to a parent and the parent
    // is deleted.  This is a hack in lieu of a potentially tedious refactoring
    // of FoldableToolPanel.
    std::unique_ptr<Gtk::Box> hidden_tool_panel_parent(new Gtk::Box());
    for (const auto expander : expList) {
        if (!expander->get_parent()) {
            hidden_tool_panel_parent->add(*expander);
        }
    }

    delete toolPanelNotebook;
    pageFade.stop();
    delete editorSidebar;
    delete toolBar;
}

void ToolPanelCoordinator::imageTypeChanged(bool isRaw, bool isBayer, bool isXtrans, bool isMono, bool isGainMapSupported)
{
    if (isRaw) {
        if (isBayer) {
            idle_register.add(
                [this, isGainMapSupported]() -> bool
                {
                    rawPage->set_sensitive(true);
                    sensorxtrans->FoldableToolPanel::hide();
                    xtransprocess->FoldableToolPanel::hide();
                    bayerrawexposure->FoldableToolPanel::show();
                    xtransrawexposure->FoldableToolPanel::hide();
                    sensorbayer->FoldableToolPanel::show();
                    bayerprocess->FoldableToolPanel::show();
                    bayerpreprocess->FoldableToolPanel::show();
                    rawcacorrection->FoldableToolPanel::show();
                    preprocessWB->FoldableToolPanel::show();
                    preprocess->FoldableToolPanel::show();
                    flatfield->FoldableToolPanel::show();
                    flatfield->setGainMap(isGainMapSupported);
                    pdSharpening->FoldableToolPanel::show();
                    retinex->FoldableToolPanel::setGrayedOut(false);
                    return false;
                }
            );
        } else if (isXtrans) {
            idle_register.add(
                [this, isGainMapSupported]() -> bool
                {
                    rawPage->set_sensitive(true);
                    sensorxtrans->FoldableToolPanel::show();
                    xtransprocess->FoldableToolPanel::show();
                    xtransrawexposure->FoldableToolPanel::show();
                    bayerrawexposure->FoldableToolPanel::hide();
                    sensorbayer->FoldableToolPanel::hide();
                    bayerprocess->FoldableToolPanel::hide();
                    bayerpreprocess->FoldableToolPanel::hide();
                    rawcacorrection->FoldableToolPanel::hide();
                    preprocessWB->FoldableToolPanel::show();
                    preprocess->FoldableToolPanel::show();
                    flatfield->FoldableToolPanel::show();
                    flatfield->setGainMap(isGainMapSupported);
                    pdSharpening->FoldableToolPanel::show();
                    retinex->FoldableToolPanel::setGrayedOut(false);
                    return false;
                }
            );
        } else if (isMono) {
            idle_register.add(
                [this, isGainMapSupported]() -> bool
                {
                    rawPage->set_sensitive(true);
                    sensorbayer->FoldableToolPanel::hide();
                    bayerprocess->FoldableToolPanel::hide();
                    bayerpreprocess->FoldableToolPanel::hide();
                    rawcacorrection->FoldableToolPanel::hide();
                    sensorxtrans->FoldableToolPanel::hide();
                    xtransprocess->FoldableToolPanel::hide();
                    xtransrawexposure->FoldableToolPanel::hide();
                    preprocessWB->FoldableToolPanel::hide();
                    preprocess->FoldableToolPanel::hide();
                    flatfield->FoldableToolPanel::show();
                    flatfield->setGainMap(isGainMapSupported);
                    pdSharpening->FoldableToolPanel::show();
                    retinex->FoldableToolPanel::setGrayedOut(false);
                    return false;
                }
            );
        } else {
            idle_register.add(
                [this]() -> bool
                {
                    rawPage->set_sensitive(true);
                    sensorbayer->FoldableToolPanel::hide();
                    bayerprocess->FoldableToolPanel::hide();
                    bayerpreprocess->FoldableToolPanel::hide();
                    rawcacorrection->FoldableToolPanel::hide();
                    sensorxtrans->FoldableToolPanel::hide();
                    xtransprocess->FoldableToolPanel::hide();
                    xtransrawexposure->FoldableToolPanel::hide();
                    preprocessWB->FoldableToolPanel::hide();
                    preprocess->FoldableToolPanel::hide();
                    flatfield->FoldableToolPanel::hide();
                    pdSharpening->FoldableToolPanel::hide();
                    retinex->FoldableToolPanel::setGrayedOut(false);
                    return false;
                }
            );
        }
    } else {
        idle_register.add(
            [this]() -> bool
            {
                rawPage->set_sensitive(false);
                sensorbayer->FoldableToolPanel::hide();
                bayerprocess->FoldableToolPanel::hide();
                bayerpreprocess->FoldableToolPanel::hide();
                rawcacorrection->FoldableToolPanel::hide();
                sensorxtrans->FoldableToolPanel::hide();
                xtransprocess->FoldableToolPanel::hide();
                xtransrawexposure->FoldableToolPanel::hide();
                preprocessWB->FoldableToolPanel::hide();
                preprocess->FoldableToolPanel::hide();
                flatfield->FoldableToolPanel::hide();
                pdSharpening->FoldableToolPanel::hide();
                retinex->FoldableToolPanel::setGrayedOut(true);
                return false;
            }
        );
    }

    // Runs after the callback above (same idle queue), so the RAW counts and a running search see the new visibility.
    idle_register.add(
        [this]() -> bool
        {
            if (toolSearchActive) {
                applyToolSearch(toolSearchQuery);
            }
            updateCategoryState();
            return false;
        }
    );
}

void ToolPanelCoordinator::setTweakOperator (rtengine::TweakOperator *tOperator)
{
    if (ipc && tOperator) {
        ipc->setTweakOperator(tOperator);
    }
}

void ToolPanelCoordinator::unsetTweakOperator (rtengine::TweakOperator *tOperator)
{
    if (ipc && tOperator) {
        ipc->unsetTweakOperator(tOperator);
    }
}

void ToolPanelCoordinator::refreshPreview (const rtengine::ProcEvent& event)
{
    if (!ipc) {
        return;
    }

    ProcParams* params = ipc->beginUpdateParams ();
    for (auto toolPanel : toolPanels) {
        toolPanel->write (params);
    }

    ipc->endUpdateParams (event);   // starts the IPC processing
}

void ToolPanelCoordinator::panelChanged(const rtengine::ProcEvent& event, const Glib::ustring& descr)
{
    if (!ipc) {
        return;
    }

    int changeFlags = rtengine::RefreshMapper::getInstance()->getAction(event);

    ProcParams* params = ipc->beginUpdateParams();

    for (auto toolPanel : toolPanels) {
        toolPanel->write(params);
    }

    // The Basic sliders mirror parameters owned by other tools.
    if (basicAdjustments) {
        basicAdjustments->read(params);
    }

    // The mask sliders mirror the selected spot of the local adjustments.
    if (maskAdjustments) {
        maskAdjustments->read(params);
    }

    // Compensate rotation on flip
    if (event == rtengine::EvCTHFlip || event == rtengine::EvCTVFlip) {
        if (fabs(params->rotate.degree) > 0.001) {
            params->rotate.degree *= -1;
            changeFlags |= rtengine::RefreshMapper::getInstance()->getAction(rtengine::EvROTDegree);
            rotate->read(params);
        }
    }

    int tr = TR_NONE;

    if (params->coarse.rotate == 90) {
        tr = TR_R90;
    } else if (params->coarse.rotate == 180) {
        tr = TR_R180;
    } else if (params->coarse.rotate == 270) {
        tr = TR_R270;
    }

    // Update "on preview" geometry
    if (event == rtengine::EvPhotoLoaded || event == rtengine::EvProfileChanged || event == rtengine::EvHistoryBrowsed || event == rtengine::EvCTRotate) {
        // updating the "on preview" geometry
        int fw, fh;
        ipc->getInitialImage()->getImageSource()->getFullSize(fw, fh, tr);
        gradient->updateGeometry(params->gradient.centerX, params->gradient.centerY, params->gradient.feather, params->gradient.degree, fw, fh);
    }

    // some transformations make the crop change for convenience
    if (event == rtengine::EvCTHFlip) {
        crop->hFlipCrop();
        crop->write(params);
    } else if (event == rtengine::EvCTVFlip) {
        crop->vFlipCrop();
        crop->write(params);
    } else if (event == rtengine::EvCTRotate) {
        crop->rotateCrop(params->coarse.rotate, params->coarse.hflip, params->coarse.vflip);
        crop->write(params);
        resize->update(params->crop.enabled, params->crop.w, params->crop.h, ipc->getFullWidth(), ipc->getFullHeight());
        resize->write(params);
        framing->update(ipc->getFullWidth(), ipc->getFullHeight());
        framing->write(params);
    } else if (event == rtengine::EvCrop) {
        resize->update(params->crop.enabled, params->crop.w, params->crop.h);
        resize->write(params);
        framing->update(ipc->getFullWidth(), ipc->getFullHeight());
        framing->write(params);
    }

    /*
     * Manage Locallab mask visibility:
     * - Mask preview is updated when choosing a mask preview method
     * - Mask preview is also updated when modifying (to avoid hiding a potentially visible mask combobox):
     *   - Color&Light invers
     *   - Exposure inversex
     *   - Shadow Highlight inverssh
     *   - Soft Light softMethod
     * - Mask preview is stopped when creating, deleting or selecting a spot
     * - Mask preview is also stopped when removing a spot or resetting all mask visibility
     */
    if (event == rtengine::EvlocallabshowmaskMethod) {
        const Locallab::llMaskVisibility maskStruc = locallab->getMaskVisibility();
        ipc->setLocallabMaskVisibility(maskStruc.previewDeltaE, maskStruc.colorMask, maskStruc.colorMaskinv, maskStruc.expMask, maskStruc.expMaskinv,
                maskStruc.SHMask, maskStruc.SHMaskinv, maskStruc.vibMask, maskStruc.softMask,
                maskStruc.blMask, maskStruc.tmMask, maskStruc.retiMask, maskStruc.sharMask,
                maskStruc.lcMask, maskStruc.cbMask, maskStruc.logMask, maskStruc.maskMask, maskStruc.cieMask);
    } else if (event == rtengine::EvLocallabSpotCreated || event == rtengine::EvLocallabSpotSelectedWithMask ||
            event == rtengine::EvLocallabSpotDeleted /*|| event == rtengine::Evlocallabshowreset*/ ||
            event == rtengine::EvlocallabToolRemovedWithRefresh) {
        locallab->resetMaskVisibility();
        ipc->setLocallabMaskVisibility(false, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    }

    ipc->endUpdateParams(changeFlags);    // starts the IPC processing

    hasChanged = true;

    for (auto paramcListener : paramcListeners) {
        paramcListener->procParamsChanged(params, event, descr);
    }

    // Locallab spot curves are set visible if at least one photo has been loaded (to avoid
    // segfault) and locallab panel is active
    // When a new photo is loaded, Locallab spot curves need to be set visible again
const auto func =
    [this]() -> bool
    {
        if (!batch && photoLoadedOnce && currentToolPage() == locallabPage) {
            locallab->subscribe();
       }

        if (maskAdjustments) {
            maskAdjustments->setActive(photoLoadedOnce && currentToolPage() == locallabPage);
        }

        return false;
    };

if (event == rtengine::EvPhotoLoaded) {
    idle_register.add(func);
}

    photoLoadedOnce = true;
    updateCategoryState();
}

void ToolPanelCoordinator::profileChange(
    const PartialProfile* nparams,
    const rtengine::ProcEvent& event,
    const Glib::ustring& descr,
    const ParamsEdited* paramsEdited,
    bool fromLastSave
)
{
    int fw, fh, tr;

    if (!ipc) {
        return;
    }

    ProcParams *params = ipc->beginUpdateParams();
    ProcParams *mergedParams = new ProcParams();

    // Copy the current params as default values for the fusion
    *mergedParams = *params;

    // Reset IPTC values when switching procparams from the History
    if (event == rtengine::EvHistoryBrowsed) {
        mergedParams->metadata.iptc.clear();
        mergedParams->metadata.exif.clear();
    }

    // And apply the partial profile nparams to mergedParams
    nparams->applyTo(mergedParams, fromLastSave);

    // Derive the effective changes, if it's a profile change, to prevent slow RAW rerendering if not necessary
    bool filterRawRefresh = false;

    if (event != rtengine::EvPhotoLoaded) {
        ParamsEdited pe(true);
        std::vector<rtengine::procparams::ProcParams> lParams(2);
        lParams[0] = *params;
        lParams[1] = *mergedParams;
        pe.initFrom(lParams);

        filterRawRefresh = pe.raw.isUnchanged() && pe.lensProf.isUnchanged() && pe.retinex.isUnchanged() && pe.pdsharpening.isUnchanged();
    }

    *params = *mergedParams;
    delete mergedParams;

    tr = TR_NONE;

    if (params->coarse.rotate == 90) {
        tr = TR_R90;
    } else if (params->coarse.rotate == 180) {
        tr = TR_R180;
    } else if (params->coarse.rotate == 270) {
        tr = TR_R270;
    }

    // trimming overflowing cropped area
    ipc->getInitialImage()->getImageSource()->getFullSize(fw, fh, tr);
    crop->trim(params, fw, fh);

    // updating the GUI with updated values
    for (auto toolPanel : toolPanels) {
        toolPanel->read(params);

        if (event == rtengine::EvPhotoLoaded || event == rtengine::EvProfileChanged) {
            toolPanel->autoOpenCurve();

            // For Locallab, reset tool expanders visibility only when a photo or profile is loaded
            locallab->openAllTools();
        }
    }

    if (event == rtengine::EvPhotoLoaded || event == rtengine::EvProfileChanged || event == rtengine::EvHistoryBrowsed || event == rtengine::EvCTRotate) {
        // updating the "on preview" geometry
        gradient->updateGeometry(params->gradient.centerX, params->gradient.centerY, params->gradient.feather, params->gradient.degree, fw, fh);
    }

    // Reset Locallab mask visibility
    locallab->resetMaskVisibility();
    ipc->setLocallabMaskVisibility(false, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

    // start the IPC processing
    if (filterRawRefresh) {
        ipc->endUpdateParams(rtengine::RefreshMapper::getInstance()->getAction(event) & ALLNORAW);
    } else {
        ipc->endUpdateParams(event);
    }

    hasChanged = event != rtengine::EvProfileChangeNotification;

    for (auto paramcListener : paramcListeners) {
        paramcListener->procParamsChanged(params, event, descr);
    }

    // Locallab spot curves are set visible if at least one photo has been loaded (to avoid
    // segfault) and locallab panel is active
    // When a new photo is loaded, Locallab spot curves need to be set visible again
const auto func =
    [this]() -> bool
    {
        if (!batch && photoLoadedOnce && currentToolPage() == locallabPage) {
            locallab->subscribe();
        }

        if (maskAdjustments) {
            maskAdjustments->setActive(photoLoadedOnce && currentToolPage() == locallabPage);
        }

        return false;
    };

if (event == rtengine::EvPhotoLoaded) {
    idle_register.add(func);
}

    photoLoadedOnce = true;
    updateCategoryState();
}

void ToolPanelCoordinator::setDefaults(const ProcParams* defparams)
{
    if (defparams) {
        for (auto toolPanel : toolPanels) {
            toolPanel->setDefaults(defparams);
        }
    }
}

CropGUIListener* ToolPanelCoordinator::getCropGUIListener()
{

    return crop;
}

void ToolPanelCoordinator::initImage(rtengine::StagedImageProcessor* ipc_, bool raw)
{
    // A new image shows and hides RAW tools; the search must not keep cards it hid across that.
    if (toolSearchActive) {
        endToolSearch(true);
    }

    ipc = ipc_;
    toneCurve->disableListener();
    toneCurve->enableAll();
    toneCurve->enableListener();

    if (ipc) {
        const rtengine::FramesMetaData* pMetaData = ipc->getInitialImage()->getMetaData();
        metadata->setImageData(pMetaData);

        ipc->setAutoExpListener(toneCurve);
        ipc->setAutoCamListener(colorappearance);
        ipc->setAutoBlackListener(bayerrawexposure);
        ipc->setAutoBlackxListener(xtransrawexposure);
        ipc->setAutoBWListener(blackwhite);
        ipc->setFrameCountListener(bayerprocess);
        ipc->setFlatFieldAutoClipListener (flatfield);
        ipc->setBayerAutoContrastListener (bayerprocess);
        ipc->setXtransAutoContrastListener (xtransprocess);
        ipc->setpdSharpenAutoContrastListener (pdSharpening);
        ipc->setpdSharpenAutoRadiusListener (pdSharpening);
        ipc->setAutoWBListener(whitebalance);
        ipc->setAutoColorTonListener(colortoning);
        ipc->setAutoprimListener(icm);
        ipc->setAutoChromaListener(dirpyrdenoise);
        ipc->setWaveletListener(wavelet);
        ipc->setRetinexListener(retinex);
        ipc->setSizeListener(crop);
        ipc->setSizeListener(resize);
        ipc->setLocallabListener(locallab);
        ipc->setImageTypeListener(this);
        ipc->setFilmNegListener(filmNegative);
        ipc->setCompgamutListener(compressgamut);
        flatfield->setShortcutPath(Glib::path_get_dirname(ipc->getInitialImage()->getFileName()));

        icm->setRawMeta(raw, (const rtengine::FramesData*)pMetaData);
        lensProf->setRawMeta(raw, pMetaData);
        perspective->setMetadata(pMetaData);
    }


    toneCurve->setRaw(raw);
    hasChanged = true;
    updateCategoryState();
}


void ToolPanelCoordinator::closeImage()
{

    if (ipc) {
        ipc->stopProcessing();
        ipc = nullptr;
    }
}

void ToolPanelCoordinator::closeAllTools()
{
    const auto& options = App::get().options();
    for (size_t i = 0; i < options.tpOpen.size(); ++i) {
        if (i < expList.size()) {
            expList[i]->set_expanded(false);
        }
    }
}

void ToolPanelCoordinator::openAllTools()
{
    const auto& options = App::get().options();
    for (size_t i = 0; i < options.tpOpen.size(); ++i) {
        if (i < expList.size()) {
            expList[i]->set_expanded(true);
        }
    }
}

void ToolPanelCoordinator::updateToolState()
{
    const auto& options = App::get().options();
    if (options.tpOpen.empty()) {
        for (auto expander : expList) {
            expander->set_expanded(false);
        }
        if (!batch) {
            whitebalance->setExpanded(true);
            toneCurve->setExpanded(true);
        }

        wavelet->updateToolState({});
        retinex->updateToolState({});

        return;
    }

    for (size_t i = 0; i < options.tpOpen.size(); ++i) {
        if (i < expList.size()) {
            expList[i]->set_expanded(options.tpOpen[i]);
        }
    }

    if (options.tpOpen.size() > expList.size()) {
        const size_t sizeWavelet = options.tpOpen.size() - expList.size();

        std::vector<int> temp;

        for (size_t i = 0; i < sizeWavelet; ++i) {
            temp.push_back(options.tpOpen[i + expList.size()]);
        }

        wavelet->updateToolState(temp);
        retinex->updateToolState(temp);
    }
}

void ToolPanelCoordinator::readOptions()
{

    crop->readOptions();
}

void ToolPanelCoordinator::writeOptions()
{

    crop->writeOptions();

    auto& options = App::get().mut_options();
    if (options.autoSaveTpOpen) {
        writeToolExpandedStatus(options.tpOpen);
    }
}


void ToolPanelCoordinator::writeToolExpandedStatus(std::vector<int> &tpOpen)
{
    tpOpen.clear();

    for (size_t i = 0; i < expList.size(); i++) {
        tpOpen.push_back(expList.at(i)->get_expanded());
    }

    wavelet->writeOptions(tpOpen);
    retinex->writeOptions(tpOpen);

}


void ToolPanelCoordinator::updateShowtooltipVisibility (bool showtooltip)
{
    locallab->updateShowtooltipVisibility(showtooltip);
}


void ToolPanelCoordinator::spotWBselected(int x, int y, Thumbnail* thm)
{
    if (!ipc) {
        return;
    }

//    toolBar->setTool (TOOL_HAND);
    int rect = whitebalance->getSize();
    int ww = ipc->getFullWidth();
    int hh = ipc->getFullHeight();

    if (x - rect > 0 && y - rect > 0 && x + rect < ww && y + rect < hh) {
        double temp;
        double green;
        ipc->getSpotWB(x, y, rect, temp, green);
        whitebalance->setWB(temp, green);
    }
}

void ToolPanelCoordinator::sharpMaskSelected(bool sharpMask)
{
    if (!ipc) {
        return;
    }

    ipc->beginUpdateParams();
    ipc->endUpdateParams (ipc->setSharpMask(sharpMask));
}

int ToolPanelCoordinator::getSpotWBRectSize() const
{
    return whitebalance->getSize();
}

void ToolPanelCoordinator::cropSelectionReady()
{
    toolBar->setTool (TMHand);

    if (!ipc) {
        return;
    }
}

void ToolPanelCoordinator::rotateSelectionReady(double rotate_deg, Thumbnail* thm)
{
    toolBar->setTool (TMHand);

    if (!ipc) {
        return;
    }

    if (rotate_deg != 0.0) {
        rotate->straighten (rotate_deg);
    }
}

ToolBar* ToolPanelCoordinator::getToolBar() const
{
    return toolBar;
}

CropGUIListener* ToolPanelCoordinator::startCropEditing(Thumbnail* thm)
{
    return crop;
}

void ToolPanelCoordinator::autoCropRequested()
{

    if (!ipc) {
        return;
    }

    int x1, y1, x2, y2, w, h;
    ipc->getAutoCrop(crop->getRatio(), x1, y1, w, h);
    x2 = x1 + w - 1;
    y2 = y1 + h - 1;
    crop->cropInit(x1, y1, w, h);
    crop->cropResized(x1, y1, x2, y2);
    crop->cropManipReady();
}

const rtengine::RawImage* ToolPanelCoordinator::getDF()
{
    if (!ipc) {
        return nullptr;
    }

    const rtengine::FramesMetaData *imd = ipc->getInitialImage()->getMetaData();

    if (imd) {
        int iso = imd->getISOSpeed();
        double shutter = imd->getShutterSpeed();
        std::string maker(imd->getMake());
        std::string model(imd->getModel());
        time_t timestamp = imd->getDateTimeAsTS();

        return rtengine::DFManager::getInstance().searchDarkFrame(maker, model, iso, shutter, timestamp);
    }

    return nullptr;
}

rtengine::RawImage* ToolPanelCoordinator::getFF()
{
    if (!ipc) {
        return nullptr;
    }

    const rtengine::FramesMetaData *imd = ipc->getInitialImage()->getMetaData();

    if (imd) {
        // int iso = imd->getISOSpeed();              temporarily removed because unused
        // double shutter = imd->getShutterSpeed();   temporarily removed because unused
        double aperture = imd->getFNumber();
        double focallength = imd->getFocalLen();
        std::string maker(imd->getMake());
        std::string model(imd->getModel());
        std::string lens(imd->getLens());
        time_t timestamp = imd->getDateTimeAsTS();

        return rtengine::ffm.searchFlatField(maker, model, lens, focallength, aperture, timestamp);
    }

    return nullptr;
}

Glib::ustring ToolPanelCoordinator::GetCurrentImageFilePath()
{
    if (!ipc) {
        return "";
    }

    return ipc->getInitialImage()->getFileName();
}

void ToolPanelCoordinator::straightenRequested()
{

    if (!ipc) {
        return;
    }

    toolBar->setTool(TMStraighten);
}

void ToolPanelCoordinator::autoPerspRequested (bool corr_pitch, bool corr_yaw, double& rot, double& pitch, double& yaw, const std::vector<rtengine::ControlLine> *lines)
{
    if (!(ipc && (corr_pitch || corr_yaw))) {
        return;
    }

    rtengine::ImageSource *src = dynamic_cast<rtengine::ImageSource *>(ipc->getInitialImage());
    if (!src) {
        return;
    }

    rtengine::procparams::ProcParams params;
    ipc->getParams(&params);

    // If focal length or crop factor are undetermined, use the defaults.
    if (params.perspective.camera_focal_length <= 0) {
        params.perspective.camera_focal_length =
            PerspectiveParams::DEFAULT_CAMERA_FOCAL_LENGTH;
    }
    if (params.perspective.camera_crop_factor <= 0) {
        params.perspective.camera_crop_factor =
            PerspectiveParams::DEFAULT_CAMERA_CROP_FACTOR;
    }

    auto res = rtengine::PerspectiveCorrection::autocompute(src, corr_pitch, corr_yaw, &params, src->getMetaData(), lines);
    rot = res.angle;
    pitch = res.pitch;
    yaw = res.yaw;
}

double ToolPanelCoordinator::autoDistorRequested()
{
    if (!ipc) {
        return 0.0;
    }

    return rtengine::ImProcFunctions::getAutoDistor(ipc->getInitialImage()->getFileName(), 400);
}

void ToolPanelCoordinator::spotWBRequested(int size)
{

    if (!ipc) {
        return;
    }

    toolBar->setTool(TMSpotWB);
}

void ToolPanelCoordinator::cropSelectRequested()
{

    if (!ipc) {
        return;
    }

    toolBar->setTool(TMCropSelect);
}

void ToolPanelCoordinator::controlLineEditModeChanged(bool active)
{
    if (!ipc) {
        return;
    }

    if (active) {
        toolBar->setTool(TMPerspective);
    }
}

void ToolPanelCoordinator::saveInputICCReference(const Glib::ustring& fname, bool apply_wb)
{
    if (ipc) {
        ipc->saveInputICCReference(fname, apply_wb);
    }
}

void ToolPanelCoordinator::updateCurveBackgroundHistogram(
    const LUTu& histToneCurve,
    const LUTu& histLCurve,
    const LUTu& histCCurve,
    const LUTu& histLCAM,
    const LUTu& histCCAM,
    const LUTu& histRed,
    const LUTu& histGreen,
    const LUTu& histBlue,
    const LUTu& histLuma,
    const LUTu& histLRETI
)
{
    colorappearance->updateCurveBackgroundHistogram(histToneCurve, histLCurve, histCCurve, histLCAM,  histCCAM, histRed, histGreen, histBlue, histLuma, histLRETI);
    toneCurve->updateCurveBackgroundHistogram(histToneCurve, histLCurve, histCCurve,histLCAM,  histCCAM, histRed, histGreen, histBlue, histLuma, histLRETI);
    lcurve->updateCurveBackgroundHistogram(histToneCurve, histLCurve, histCCurve, histLCAM, histCCAM, histRed, histGreen, histBlue, histLuma, histLRETI);
    rgbcurves->updateCurveBackgroundHistogram(histToneCurve, histLCurve, histCCurve, histLCAM, histCCAM, histRed, histGreen, histBlue, histLuma, histLRETI);
    retinex->updateCurveBackgroundHistogram(histToneCurve, histLCurve, histCCurve, histLCAM, histCCAM, histRed, histGreen, histBlue, histLuma, histLRETI);
}

const char* ToolPanelCoordinator::historyDotOf(const rtengine::ProcEvent& event) const
{
    const auto dot = eventDots.find(int(event));
    return dot != eventDots.end() ? dot->second : "";
}

void ToolPanelCoordinator::foldAllButOne(Gtk::Box* parent, FoldableToolPanel* openedSection)
{

    for (auto toolPanel : toolPanels) {
        if (toolPanel->getParent() != nullptr) {
            ToolPanel* currentTP = toolPanel;

            if (currentTP->getParent() == parent) {
                // Section in the same tab, we unfold it if it's not the one that has been clicked
                if (currentTP != openedSection) {
                    currentTP->setExpanded(false);
                } else {
                    if (!currentTP->getExpanded()) {
                        currentTP->setExpanded(true);
                    }
                }
            }
        }
    }
}

void ToolPanelCoordinator::updateToolLocations(
    const std::vector<Glib::ustring> &favorites, bool cloneFavoriteTools)
{
    if (batch) {
        const int favPage = toolPanelNotebook->page_num(*favoritePage);
        if (favorites.empty() && favPage != -1) {
            toolPanelNotebook->remove_page(favPage);
        } else if (!favorites.empty() && favPage == -1) {
            toolPanelNotebook->prepend_page(*favoritePage, *toiF);
        }
    } else {
        // Favorites move cards between pages; the search shows them all again first. Picking a toolbar
        // tool calls this too, with the same favorites, and must not end the search.
        const bool favoritesChanged = !favoritesPlaced || favorites != placedFavorites || cloneFavoriteTools != placedCloneFavorites;
        favoritesPlaced = true;
        placedFavorites = favorites;
        placedCloneFavorites = cloneFavoriteTools;
        if (favoritesChanged) {
            endToolSearch(true);
        }
        hasFavorites = !favorites.empty();
        categoryBar->setCategoryVisible(favoritePage.get(), hasFavorites);
        if (!hasFavorites && editorPage == favoritePage.get()) {
            selectToolPage(*exposurePage);
        }
    }

    // Update favorite tool panels list.
    favoritesToolPanels.clear();
    for (const auto &favorite_name : favorites) {
        Tool tool;
        try {
            tool = getToolFromName(favorite_name.raw());
        } catch (const std::out_of_range &e) {
            if (rtengine::settings->verbose) {
                std::cerr
                    << "Unrecognized favorite tool \"" << favorite_name << "\""
                    << std::endl;
            }
            continue;
        }
        if (isFavoritable(tool)) {
            favoritesToolPanels.push_back(getFoldableToolPanel(tool));
        }
    }

    updatePanelTools(currentToolPage(), favorites, cloneFavoriteTools);
    updateCategoryState();
}

bool ToolPanelCoordinator::handleShortcutKey(GdkEventKey* event)
{

    //bool ctrl = event->state & GDK_CONTROL_MASK;  temporarily removed because unused
    //bool shift = event->state & GDK_SHIFT_MASK;   temporarily removed because unused
    bool alt = event->state & GDK_MOD1_MASK;

    // Esc leaves the drawing of a linear mask.
    if (event->keyval == GDK_KEY_Escape && maskAdjustments && maskAdjustments->cancelDraw()) {
        return true;
    }

    if (alt) {
        switch (event->keyval) {
            case GDK_KEY_u:
                selectToolPage(*favoritePage);
                return true;

            case GDK_KEY_e:
                selectToolPage(*exposurePage);
                return true;

            case GDK_KEY_d:
                selectToolPage(*detailsPage);
                return true;

            case GDK_KEY_c:
                selectToolPage(*colorPage);
                return true;

            case GDK_KEY_t:
                selectToolPage(*transformPage);
                return true;

            case GDK_KEY_r:
                selectToolPage(*rawPage);
                return true;

            case GDK_KEY_a:
                selectToolPage(*advancedPage);
                return true;

            case GDK_KEY_o:
                if (locallabPage) {
                    selectToolPage(*locallabPage);
                    return true;
                }
                break;

            case GDK_KEY_m:
                selectToolPage(*metadata);
                return true;
        }
    }

    return false;
}

void ToolPanelCoordinator::updateVScrollbars(bool hide)
{
    GThreadLock lock; // All GUI access from idle_add callbacks or separate thread HAVE to be protected
    Gtk::PolicyType policy = hide ? Gtk::POLICY_NEVER : Gtk::POLICY_AUTOMATIC;
    if (!batch) {
        editorSidebar->set_policy(Gtk::POLICY_AUTOMATIC, policy);
        return;
    }
    for (auto* page : {favoritePage.get(), exposurePage, detailsPage, colorPage,
                      transformPage, rawPage, advancedPage}) {
        static_cast<Gtk::ScrolledWindow*>(page)->set_policy(Gtk::POLICY_AUTOMATIC, policy);
    }

    for (auto currExp : expList) {
        currExp->updateVScrollbars(hide);
    }
}

void ToolPanelCoordinator::updateTPVScrollbar(bool hide)
{
    updateVScrollbars(hide);
}

void ToolPanelCoordinator::toolDeselected(ToolMode tool)
{
    if (tool == TMPerspective) {
        perspective->requestApplyControlLines();
    }
}

void ToolPanelCoordinator::toolSelected(ToolMode tool)
{
    GThreadLock lock; // All GUI access from idle_add callbacks or separate thread HAVE to be protected
    notebookconn.block(true); // "signal_switch_page" event is blocked to avoid unsubscribing Locallab (allows a correct behavior when switching to another tool using toolbar)

    auto checkFavorite = [this](FoldableToolPanel* tool) {
        for (auto fav : favoritesToolPanels) {
            if (fav == tool) {
                return true;
            }
        }
        return false;
    };

    switch (tool) {
        case TMCropSelect: {
            toolBar->blockEditDeactivation(false); // To allow deactivating Locallab when switching to another tool using toolbar
            crop->setExpanded(true);
            selectToolPage(checkFavorite(crop) ? *favoritePage : *transformPage, false);
            break;
        }

        case TMSpotWB: {
            toolBar->blockEditDeactivation(false); // To allow deactivating Locallab when switching to another tool using toolbar
            whitebalance->setExpanded(true);
            selectToolPage(checkFavorite(whitebalance) ? *favoritePage : *exposurePage, false);
            break;
        }

        case TMStraighten: {
            toolBar->blockEditDeactivation(false); // To allow deactivating Locallab when switching to another tool using toolbar
            rotate->setExpanded(true);
            bool isFavorite = checkFavorite(rotate);
            if (!isFavorite) {
                isFavorite = checkFavorite(lensgeom);
                lensgeom->setExpanded(true);
            }
            selectToolPage(isFavorite ? *favoritePage : *transformPage, false);
            break;
        }

        case TMPerspective: {
            toolBar->blockEditDeactivation(false); // To allow deactivating Locallab when switching to another tool using toolbar
            perspective->setControlLineEditMode(true);
            perspective->setExpanded(true);
            bool isFavorite = checkFavorite(perspective);
            if (!isFavorite) {
                isFavorite = checkFavorite(lensgeom);
                lensgeom->setExpanded(true);
            }
            selectToolPage(isFavorite ? *favoritePage : *transformPage, false);
            break;
        }

        default:
            break;
    }

    const auto& options = App::get().options();
    updateToolLocations(options.favorites, options.cloneFavoriteTools);

    notebookconn.block(false);
}

void ToolPanelCoordinator::editModeSwitchedOff()
{
    if (editDataProvider) {
        editDataProvider->switchOffEditMode();
    }
}

void ToolPanelCoordinator::dirSelected(const Glib::ustring& dirname, const Glib::ustring& openfile)
{

    flatfield->setShortcutPath(dirname);
}

void ToolPanelCoordinator::setEditProvider(EditDataProvider *provider)
{
    editDataProvider = provider;

    for (size_t i = 0; i < toolPanels.size(); i++) {
        toolPanels.at(i)->setEditProvider(provider);
    }
}

bool ToolPanelCoordinator::getFilmNegativeSpot(rtengine::Coord spot, int spotSize, RGB &refInput, RGB &refOutput)
{
    return ipc && ipc->getFilmNegativeSpot(spot.x, spot.y, spotSize, refInput, refOutput);
}


void ToolPanelCoordinator::setProgressListener(rtengine::ProgressListener *pl)
{
    metadata->setProgressListener(pl);
}

FoldableToolPanel *ToolPanelCoordinator::getFoldableToolPanel(Tool tool) const
{
    switch (tool) {
        case Tool::TONE_CURVE:
            return toneCurve;
        case Tool::SHADOWS_HIGHLIGHTS:
            return shadowshighlights;
        case Tool::TONE_EQUALIZER:
            return toneEqualizer;
        case Tool::IMPULSE_DENOISE:
            return impulsedenoise;
        case Tool::DEFRINGE_TOOL:
            return defringe;
        case Tool::COMPRESSGAMUT_TOOL:
            return compressgamut;
        case Tool::SPOT:
            return spot;
        case Tool::DIR_PYR_DENOISE:
            return dirpyrdenoise;
        case Tool::EPD:
            return epd;
        case Tool::SHARPENING_TOOL:
            return sharpening;
        case Tool::LOCAL_CONTRAST:
            return localContrast;
        case Tool::SHARPEN_EDGE:
            return sharpenEdge;
        case Tool::SHARPEN_MICRO:
            return sharpenMicro;
        case Tool::L_CURVE:
            return lcurve;
        case Tool::RGB_CURVES:
            return rgbcurves;
        case Tool::COLOR_TONING:
            return colortoning;
        case Tool::LENS_GEOM:
            return lensgeom;
        case Tool::LENS_PROF:
            return lensProf;
        case Tool::DISTORTION:
            return distortion;
        case Tool::ROTATE:
            return rotate;
        case Tool::VIBRANCE:
            return vibrance;
        case Tool::COLOR_APPEARANCE:
            return colorappearance;
        case Tool::WHITE_BALANCE:
            return whitebalance;
        case Tool::VIGNETTING:
            return vignetting;
        case Tool::RETINEX_TOOL:
            return retinex;
        case Tool::GRADIENT:
            return gradient;
        case Tool::LOCALLAB:
            return locallab;
        case Tool::PC_VIGNETTE:
            return pcvignette;
        case Tool::PERSPECTIVE:
            return perspective;
        case Tool::CA_CORRECTION:
            return cacorrection;
        case Tool::CH_MIXER:
            return chmixer;
        case Tool::BLACK_WHITE:
            return blackwhite;
        case Tool::RESIZE_TOOL:
            return resize;
        case Tool::PR_SHARPENING:
            return prsharpening;
        case Tool::FRAMING:
            return framing;
        case Tool::CROP_GUIDE:
            return cropGuide;
        case Tool::CROP_TOOL:
            return crop;
        case Tool::ICM:
            return icm;
        case Tool::WAVELET:
            return wavelet;
        case Tool::DIR_PYR_EQUALIZER:
            return dirpyrequalizer;
        case Tool::HSV_EQUALIZER:
            return hsvequalizer;
        case Tool::FILM_SIMULATION:
            return filmSimulation;
        case Tool::SOFT_LIGHT:
            return softlight;
        case Tool::DEHAZE:
            return dehaze;
        case Tool::SENSOR_BAYER:
            return sensorbayer;
        case Tool::SENSOR_XTRANS:
            return sensorxtrans;
        case Tool::BAYER_PROCESS:
            return bayerprocess;
        case Tool::XTRANS_PROCESS:
            return xtransprocess;
        case Tool::BAYER_PREPROCESS:
            return bayerpreprocess;
        case Tool::PREPROCESS:
            return preprocess;
        case Tool::DARKFRAME_TOOL:
            return darkframe;
        case Tool::FLATFIELD_TOOL:
            return flatfield;
        case Tool::RAW_CA_CORRECTION:
            return rawcacorrection;
        case Tool::RAW_EXPOSURE:
            return rawexposure;
        case Tool::PREPROCESS_WB:
            return preprocessWB;
        case Tool::BAYER_RAW_EXPOSURE:
            return bayerrawexposure;
        case Tool::XTRANS_RAW_EXPOSURE:
            return xtransrawexposure;
        case Tool::FATTAL:
            return fattal;
        case Tool::FILM_NEGATIVE:
            return filmNegative;
        case Tool::PD_SHARPENING:
            return pdSharpening;
        case Tool::GRAIN:
            return grain;
    };
    assert(false);
    return nullptr;
}

FoldableToolPanel *ToolPanelCoordinator::getFoldableToolPanel(const ToolTree &toolTree) const
{
    return getFoldableToolPanel(toolTree.id);
}

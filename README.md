# Sepiarium

Sepiarium is [RawTherapee](https://www.rawtherapee.com/) 5.13 with a new interface, free, for Windows: a photo library, developing of raw and ordinary photos, and export, in one window.

### [Download Sepiarium 0.9 for Windows](../../releases/download/v0.9/Sepiarium-0.9-win64.zip)

ZIP, 120 MB. See [Installing](#installing) and [what has changed](#what-has-changed-since-rawtherapee-513).

**This is a modified version of RawTherapee, changed in 2026.** The processing engine is RawTherapee's, with a few additions: film grain, a linear gradient mask and faster previews. Most of the changes are in the interface. Sepiarium is an independent project. It is not affiliated with, or endorsed by, the RawTherapee team or any company. Please do not report problems of Sepiarium to the RawTherapee team.

Version 0.9 is a trial version. So far it has been tested mostly on the computer it was made on.

![A short tour of Sepiarium: the library, the sliders, before and after, presets and masks](doc/screenshots/en/tour.gif)

A short video without sound, `sepiarium-demo-en.mp4`, is attached to [release 0.9](../../releases/tag/v0.9).

## Why I made it

I sometimes take photos for myself. Right now I can't afford the expensive subscriptions that well-known companies charge for photo editors. Then I found RawTherapee, which is free. I had some Claude credits left, so I used them to make a comfortable interface for it.

I will be glad if it helps someone else too and they like the interface.

The code was written with the help of Claude. If something does not work or feels awkward, please tell me in [Issues](../../issues). A screenshot and your Windows version help a lot.

## What it does

- **Library:** add folders or single photos, import from a memory card, browse by day, rate, label, search and filter.
- **Develop:** one category of tools at a time (light, curves, colour, details, optics, effects, masks, raw), a search over all tools, before and after, history and snapshots. The filmstrip lies above the photo; a right click on it moves it to the bottom.
- **Masks** with a list, an overlay and a linear gradient.
- **Presets** in folders, with a preview under the pointer.
- **Copying of settings** from one photo to many, with a choice of what to copy.
- **Film grain**, tone curves, colour equalizers, lens corrections and the other RawTherapee tools.
- **Export** of one photo or a selection to JPEG, TIFF or PNG in a background queue.
- **Languages:** the program starts in English, which is complete. Another language can be chosen in Preferences, on the General tab under Language. In Russian, the new parts and the basic tools are translated, and many specialised tools and hints are still in English. The other translations of RawTherapee are included, with the new parts in English.

The original photos are never changed. Your edits are saved in small `.pp3` files next to them.

## What has changed since RawTherapee 5.13

**Speed.** We measured where the time goes and removed the repeated work. 24-megapixel JPEG photos in the "Fit" view, on one computer:

| | Before | Now |
|---|---|---|
| The photo follows a dragged slider | 4 frames per second | about 14 |
| The photo after one slider step | 0.25–0.41 s | 0.07–0.25 s |
| Next photo on the screen | 0.8–0.95 s | usually 0.46–0.6 s |

"Before" is our own build before this work. We have not measured the official RawTherapee.

- While a slider moves, the photo is drawn in a lighter form, and in full as soon as you let go.
- The photo is no longer read again at every slider step, unless a tool needs it.
- The next photo is read ahead while you work on the current one.
- Folders are scanned in the background, so the window keeps responding while a large library loads. Checked with 5,000 photos.

**Interface.** New: the library, the tool categories with a search, the mask list with its own panel of sliders, the preset tree with a preview, one export window and the dark theme.

**Processing.** New: film grain and the linear gradient mask. Microcontrast shows in the preview at any zoom, not only at 100%. The other tools still use the processing of RawTherapee 5.13, and your `.pp3` files keep working.

**Fixed.** A photo that could not be saved stays in the export queue, and the queue can be started again. The preview of local adjustments no longer crashes with certain contrast and lightness settings.

## Screenshots

| | |
|---|---|
| **Library**<br>![Library](doc/screenshots/en/1-library.jpg) | **Develop**<br>![Develop](doc/screenshots/en/2-develop.jpg) |
| **Before and after**<br>![Before and after](doc/screenshots/en/3-before-after.jpg) | **Presets**<br>![Presets](doc/screenshots/en/4-presets.jpg) |
| **Masks**<br>![Masks](doc/screenshots/en/5-masks.jpg) | **Export**<br>![Export](doc/screenshots/en/6-export.jpg) |

The photos in the pictures are free (CC0) samples from [raw.pixls.us](https://raw.pixls.us/).

## Installing

Sepiarium needs 64-bit Windows 10 or 11.

1. Download [Sepiarium-0.9-win64.zip](../../releases/download/v0.9/Sepiarium-0.9-win64.zip) and unpack it into a folder of its own.
2. Start `sepiarium.exe`.

The program is not digitally signed, so Windows may show a SmartScreen warning at the first start. Check that the SHA-256 of the ZIP matches the one published next to it.

Settings and the thumbnail cache are kept in `%LOCALAPPDATA%\Sepiarium`. To remove the program, delete its folder and that one.

## Next to RawTherapee

Both programs can be on one computer: each has its own settings. They share the edits, though, because both keep them in the `.pp3` file next to the photo. RawTherapee does not know the film grain and the linear gradient mask of Sepiarium, so a photo that uses them looks different there.

## Building

You need [MSYS2](https://www.msys2.org/) with the UCRT64 packages listed at the top of `tools/win/build-windows.sh`. In the MSYS2 UCRT64 shell:

```sh
tools/win/build-windows.sh /c/sepiarium-build
```

The script builds the program, adds the libraries it needs with their licences, and packs the ZIP.

## Licence

Sepiarium is free software under the [GNU General Public License](LICENSE), version 3 or later, and comes without any warranty. You may use, study, share and change it under the terms of that licence.

The authors of RawTherapee are listed in `AUTHORS.txt`. The licences of third-party components are in the `licenses` folder; the ZIP also has `licenses/libraries`, with a list of the libraries, their versions and the addresses of their source code.

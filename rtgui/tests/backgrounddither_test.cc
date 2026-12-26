// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the window background dithering. Built and run by Scripts/test-backgrounddither.sh.
#include <cairo.h>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

#include "../backgrounddither.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const char* what)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << std::endl;
    }
}

// An RGB96F buffer as cairo lays it out: three floats per pixel, rows stride bytes apart.
struct FloatImage {
    int width;
    int height;
    int stride;
    std::vector<unsigned char> bytes;

    FloatImage(int w, int h) :
        width(w), height(h), stride(cairo_format_stride_for_width(CAIRO_FORMAT_RGB96F, w)),
        bytes(static_cast<size_t>(stride) * h) {}

    float* pixel(int x, int y)
    {
        return reinterpret_cast<float*>(bytes.data() + static_cast<size_t>(y) * stride) + 3 * x;
    }
};

struct Rgb24Image {
    int width;
    int height;
    int stride;
    std::vector<unsigned char> bytes;

    Rgb24Image(int w, int h) :
        width(w), height(h), stride(cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, w)),
        bytes(static_cast<size_t>(stride) * h) {}

    uint32_t pixel(int x, int y) const
    {
        return reinterpret_cast<const uint32_t*>(bytes.data() + static_cast<size_t>(y) * stride)[x];
    }
};

int red(uint32_t p) { return (p >> 16) & 0xff; }
int green(uint32_t p) { return (p >> 8) & 0xff; }
int blue(uint32_t p) { return p & 0xff; }

void dither(FloatImage& in, Rgb24Image& out)
{
    backgrounddither::toRgb24(in.bytes.data(), in.stride, out.bytes.data(), out.stride, in.width, in.height);
}

}

int main()
{
    // A dark ramp like the window background: 14 to 36 (of 255) over 2200 px, 128 rows.
    const int width = 2200;
    const int height = 128;
    FloatImage ramp(width, height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const float v = (14.f + 22.f * x / (width - 1)) / 255.f;
            float* p = ramp.pixel(x, y);
            p[0] = p[1] = p[2] = v;
        }
    }
    Rgb24Image out(width, height);
    dither(ramp, out);

    // Plain rounding gives each column the nearest step, up to half a step away from the exact value;
    // dithering keeps the average of every column on the exact value.
    double worstColumn = 0.;
    for (int x = 0; x < width; ++x) {
        double sum = 0.;
        for (int y = 0; y < height; ++y) {
            sum += red(out.pixel(x, y));
        }
        const double exact = 14. + 22. * x / (width - 1);
        worstColumn = std::max(worstColumn, std::fabs(sum / height - exact));
    }
    check(worstColumn < 0.25, "the average of every column follows the ramp, not its 8-bit steps");

    // The noise stays within one and a half steps of the exact value (triangular noise of one step plus rounding)
    // and is the same in all channels (grey grain, no colour speckles).
    bool withinStep = true;
    bool grey = true;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t p = out.pixel(x, y);
            const double exact = 14. + 22. * x / (width - 1);
            withinStep = withinStep && std::fabs(red(p) - exact) < 1.5001;
            grey = grey && red(p) == green(p) && green(p) == blue(p);
        }
    }
    check(withinStep, "every pixel is within one and a half 8-bit steps of the exact value");
    check(grey, "a grey input stays grey");

    // The pattern depends only on the pixel position, so a redraw gives the same pixels.
    Rgb24Image again(width, height);
    dither(ramp, again);
    check(out.bytes == again.bytes, "the same input gives the same pixels");

    // A flat value on an exact step keeps its average and only gets a faint grain.
    FloatImage flat(256, 256);
    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 256; ++x) {
            float* p = flat.pixel(x, y);
            p[0] = 72.f / 255.f;
            p[1] = 72.f / 255.f;
            p[2] = 72.f / 255.f;
        }
    }
    Rgb24Image flatOut(256, 256);
    dither(flat, flatOut);
    double flatSum = 0.;
    int unchanged = 0;
    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 256; ++x) {
            const int v = red(flatOut.pixel(x, y));
            flatSum += v;
            unchanged += v == 72;
        }
    }
    check(std::fabs(flatSum / (256 * 256) - 72.) < 0.05, "a flat background keeps its value on average");
    check(unchanged > 256 * 256 / 2, "most pixels of a flat background are unchanged");

    // Black and white do not wrap around.
    FloatImage ends(64, 64);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            float* p = ends.pixel(x, y);
            p[0] = 0.f;
            p[1] = 1.f;
            p[2] = x < 32 ? -0.1f : 1.1f;
        }
    }
    Rgb24Image endsOut(64, 64);
    dither(ends, endsOut);
    bool clamped = true;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            const uint32_t p = endsOut.pixel(x, y);
            clamped = clamped && red(p) <= 1 && green(p) >= 254 && blue(p) == (x < 32 ? 0 : 255);
        }
    }
    check(clamped, "black and white stay at the ends");

    // Cairo draws a gradient into an RGB96F surface with more than 8-bit precision; the background relies on it.
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_RGB96F, 512, 4);
    check(cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS, "cairo creates an RGB96F surface");
    cairo_t* cr = cairo_create(surface);
    cairo_pattern_t* gradient = cairo_pattern_create_linear(0, 0, 512, 0);
    cairo_pattern_add_color_stop_rgb(gradient, 0., 14. / 255., 14. / 255., 14. / 255.);
    cairo_pattern_add_color_stop_rgb(gradient, 1., 36. / 255., 36. / 255., 36. / 255.);
    cairo_set_source(cr, gradient);
    cairo_paint(cr);
    cairo_pattern_destroy(gradient);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    const unsigned char* data = cairo_image_surface_get_data(surface);
    int between = 0;
    for (int x = 0; x < 512; ++x) {
        const float v = reinterpret_cast<const float*>(data)[3 * x] * 255.f;
        between += std::fabs(v - std::round(v)) > 0.1f;
    }
    cairo_surface_destroy(surface);
    check(between > 100, "the gradient in the float surface has values between the 8-bit steps");

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

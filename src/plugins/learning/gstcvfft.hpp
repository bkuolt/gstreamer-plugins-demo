/**
 * @file gstcvfft.hpp
 * @brief GStreamer element @c cvfft — 2D DFT frequency-domain spectrum and filtering.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvFftMode, default: @c spectrum): Frequency display or filter mode.
 * - @c cutoff-low (@c gdouble, 0.02..0.95, default: 0.15): Normalized low cutoff radius.
 * - @c cutoff-high (@c gdouble, 0.02..0.95, default: 0.50): Normalized high cutoff radius.
 * - @c smooth-edge (@c gboolean, default: @c TRUE): Smooth Butterworth roll-off vs hard cutoff.
 * - @c mix (@c gdouble, 0.0..1.0, default: 1.0): Blend factor with original frame.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvFft. */
#define GST_TYPE_CV_FFT (gst_cv_fft_get_type())
G_DECLARE_FINAL_TYPE(GstCvFft, gst_cv_fft, GST, CV_FFT, GstVideoFilter)

/**
 * @brief Operating modes for @c cvfft.
 */
typedef enum {
    GST_CV_FFT_SPECTRUM = 0, ///< Visualize log-magnitude 2D frequency spectrum.
    GST_CV_FFT_LOWPASS,      ///< Attenuate high spatial frequencies.
    GST_CV_FFT_HIGHPASS,     ///< Attenuate low spatial frequencies.
    GST_CV_FFT_BANDPASS,     ///< Retain frequencies between cutoff-low and cutoff-high.
} GstCvFftMode;

/** @brief GType macro for @ref GstCvFftMode. */
#define GST_TYPE_CV_FFT_MODE (gst_cv_fft_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvFftMode.
 * @return Enum @c GType.
 */
GType gst_cv_fft_mode_get_type(void);

G_END_DECLS

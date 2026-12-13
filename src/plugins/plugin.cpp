#include <gst/gst.h>

#include "plugins/core/gstcvfocus.hpp"
#include "plugins/core/gstcvkernel.hpp"
#include "plugins/core/gstcvmotion.hpp"
#include "plugins/core/gstcvoverlay.hpp"
#include "plugins/learning/gstcvasync.hpp"
#include "plugins/learning/gstcvcrop.hpp"
#include "plugins/learning/gstcvcropmeta.hpp"
#include "plugins/learning/gstcvfft.hpp"
#include "plugins/learning/gstcvflow.hpp"
#include "plugins/learning/gstcvintegral.hpp"
#include "plugins/learning/gstcvmatch.hpp"
#include "plugins/learning/gstcvnavroi.hpp"
#include "plugins/learning/gstcvoverlaycomp.hpp"
#include "plugins/learning/gstcvpalette.hpp"
#include "plugins/learning/gstcvperspective.hpp"
#include "plugins/learning/gstcvpool.hpp"
#include "plugins/learning/gstcvreplay.hpp"
#include "plugins/learning/gstcvscenecut.hpp"
#include "plugins/learning/gstcvyuvluma.hpp"
#include "plugins/studio/gstcvbeauty.hpp"
#include "plugins/studio/gstcvcartoon.hpp"
#include "plugins/studio/gstcvchroma.hpp"
#include "plugins/studio/gstcvfeatures.hpp"
#include "plugins/studio/gstcvglitch.hpp"
#include "plugins/studio/gstcvhalftone.hpp"
#include "plugins/studio/gstcvkaleido.hpp"
#include "plugins/studio/gstcvlens.hpp"
#include "plugins/studio/gstcvlut.hpp"
#include "plugins/studio/gstcvneon.hpp"
#include "plugins/studio/gstcvnight.hpp"
#include "plugins/studio/gstcvprivacy.hpp"
#include "plugins/studio/gstcvptz.hpp"
#include "plugins/studio/gstcvrelight.hpp"
#include "plugins/studio/gstcvscope.hpp"
#include "plugins/studio/gstcvshake.hpp"
#include "plugins/studio/gstcvsketch.hpp"
#include "plugins/studio/gstcvthermal.hpp"
#include "plugins/studio/gstcvtiltshift.hpp"
#include "plugins/studio/gstcvtrails.hpp"

static gboolean plugin_init(GstPlugin* plugin) {
    return gst_element_register(plugin, "cvkernel", GST_RANK_NONE, GST_TYPE_CV_KERNEL) &&
           gst_element_register(plugin, "cvfocus", GST_RANK_NONE, GST_TYPE_CV_FOCUS) &&
           gst_element_register(plugin, "cvmotion", GST_RANK_NONE, GST_TYPE_CV_MOTION) &&
           gst_element_register(plugin, "cvoverlay", GST_RANK_NONE, GST_TYPE_CV_OVERLAY) &&
           gst_element_register(plugin, "cvprivacy", GST_RANK_NONE, GST_TYPE_CV_PRIVACY) &&
           gst_element_register(plugin, "cvrelight", GST_RANK_NONE, GST_TYPE_CV_RELIGHT) &&
           gst_element_register(plugin, "cvbeauty", GST_RANK_NONE, GST_TYPE_CV_BEAUTY) &&
           gst_element_register(plugin, "cvptz", GST_RANK_NONE, GST_TYPE_CV_PTZ) &&
           gst_element_register(plugin, "cvchroma", GST_RANK_NONE, GST_TYPE_CV_CHROMA) &&
           gst_element_register(plugin, "cvcartoon", GST_RANK_NONE, GST_TYPE_CV_CARTOON) &&
           gst_element_register(plugin, "cvthermal", GST_RANK_NONE, GST_TYPE_CV_THERMAL) &&
           gst_element_register(plugin, "cvnight", GST_RANK_NONE, GST_TYPE_CV_NIGHT) &&
           gst_element_register(plugin, "cvglitch", GST_RANK_NONE, GST_TYPE_CV_GLITCH) &&
           gst_element_register(plugin, "cvhalftone", GST_RANK_NONE, GST_TYPE_CV_HALFTONE) &&
           gst_element_register(plugin, "cvneon", GST_RANK_NONE, GST_TYPE_CV_NEON) &&
           gst_element_register(plugin, "cvsketch", GST_RANK_NONE, GST_TYPE_CV_SKETCH) &&
           gst_element_register(plugin, "cvkaleido", GST_RANK_NONE, GST_TYPE_CV_KALEIDO) &&
           gst_element_register(plugin, "cvlens", GST_RANK_NONE, GST_TYPE_CV_LENS) &&
           gst_element_register(plugin, "cvtiltshift", GST_RANK_NONE, GST_TYPE_CV_TILTSHIFT) &&
           gst_element_register(plugin, "cvlut", GST_RANK_NONE, GST_TYPE_CV_LUT) &&
           gst_element_register(plugin, "cvshake", GST_RANK_NONE, GST_TYPE_CV_SHAKE) &&
           gst_element_register(plugin, "cvtrails", GST_RANK_NONE, GST_TYPE_CV_TRAILS) &&
           gst_element_register(plugin, "cvscope", GST_RANK_NONE, GST_TYPE_CV_SCOPE) &&
           gst_element_register(plugin, "cvfeatures", GST_RANK_NONE, GST_TYPE_CV_FEATURES) &&
           gst_element_register(plugin, "cvintegral", GST_RANK_NONE, GST_TYPE_CV_INTEGRAL) &&
           gst_element_register(plugin, "cvperspective", GST_RANK_NONE, GST_TYPE_CV_PERSPECTIVE) &&
           gst_element_register(plugin, "cvpalette", GST_RANK_NONE, GST_TYPE_CV_PALETTE) &&
           gst_element_register(plugin, "cvmatch", GST_RANK_NONE, GST_TYPE_CV_MATCH) &&
           gst_element_register(plugin, "cvfft", GST_RANK_NONE, GST_TYPE_CV_FFT) &&
           gst_element_register(plugin, "cvyuvluma", GST_RANK_NONE, GST_TYPE_CV_YUV_LUMA) &&
           gst_element_register(plugin, "cvcrop", GST_RANK_NONE, GST_TYPE_CV_CROP) &&
           gst_element_register(plugin, "cvcropmeta", GST_RANK_NONE, GST_TYPE_CV_CROP_META) &&
           gst_element_register(plugin, "cvoverlaycomp", GST_RANK_NONE, GST_TYPE_CV_OVERLAY_COMP) &&
           gst_element_register(plugin, "cvpool", GST_RANK_NONE, GST_TYPE_CV_POOL) &&
           gst_element_register(plugin, "cvscenecut", GST_RANK_NONE, GST_TYPE_CV_SCENE_CUT) &&
           gst_element_register(plugin, "cvflow", GST_RANK_NONE, GST_TYPE_CV_FLOW) &&
           gst_element_register(plugin, "cvnavroi", GST_RANK_NONE, GST_TYPE_CV_NAV_ROI) &&
           gst_element_register(plugin, "cvreplay", GST_RANK_NONE, GST_TYPE_CV_REPLAY) &&
           gst_element_register(plugin, "cvasync", GST_RANK_NONE, GST_TYPE_CV_ASYNC);
}

GST_PLUGIN_DEFINE(GST_VERSION_MAJOR, GST_VERSION_MINOR, cv,
                  "OpenCV video filter, analysis, and studio plugin suite", plugin_init,
                  PACKAGE_VERSION, "LGPL", GST_PACKAGE_NAME, GST_PACKAGE_ORIGIN)

#include <gst/gst.h>

#include "plugins/lab/gstcvautostudio.hpp"
#include "plugins/lab/gstcvpip.hpp"
#include "plugins/lab/gstcvsplit.hpp"
#include "plugins/lab/gstcvstatsink.hpp"
#include "plugins/lab/gstcvsynthsrc.hpp"

static gboolean plugin_init(GstPlugin* plugin) {
    return gst_element_register(plugin, "cvsynthsrc", GST_RANK_NONE, GST_TYPE_CV_SYNTH_SRC) &&
           gst_element_register(plugin, "cvstatsink", GST_RANK_NONE, GST_TYPE_CV_STAT_SINK) &&
           gst_element_register(plugin, "cvpip", GST_RANK_NONE, GST_TYPE_CV_PIP) &&
           gst_element_register(plugin, "cvsplit", GST_RANK_NONE, GST_TYPE_CV_SPLIT) &&
           gst_element_register(plugin, "cvautostudio", GST_RANK_NONE, GST_TYPE_CV_AUTO_STUDIO);
}

GST_PLUGIN_DEFINE(GST_VERSION_MAJOR, GST_VERSION_MINOR, cv_lab,
                  "OpenCV lab GStreamer elements (src, sink, aggregator, splitter, bin)",
                  plugin_init, PACKAGE_VERSION, "LGPL", GST_PACKAGE_NAME, GST_PACKAGE_ORIGIN)

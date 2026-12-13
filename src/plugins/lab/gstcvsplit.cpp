#include "plugins/lab/gstcvsplit.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <gst/base/gstflowcombiner.h>
#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstring>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_split_debug);
#define GST_CAT_DEFAULT gst_cv_split_debug

enum {
    PROP_0,
    PROP_MOTION_THRESH,
    PROP_ROI_SIZE,
};

struct SplitState {
    GstPad* sinkpad = nullptr;
    GstPad* full_pad = nullptr;
    GstPad* mask_pad = nullptr;
    GstPad* roi_pad = nullptr;
    GstFlowCombiner* combiner = nullptr;
    GstVideoInfo in_info{};
    bool has_caps = false;
    int last_roi_size = 0;
    cv::Mat gray_scratch;
    cv::Mat prev_gray;
    cv::Mat diff;
    cv::Mat mask;
    cv::Mat bgr_scratch;
    cv::Mat roi_resized;
};

struct _GstCvSplit {
    GstElement parent;
    gint motion_thresh;
    gint roi_size;
    SplitState* state;
};

G_DEFINE_TYPE(GstCvSplit, gst_cv_split, GST_TYPE_ELEMENT)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate full_template =
    GST_STATIC_PAD_TEMPLATE("full", GST_PAD_SRC, GST_PAD_REQUEST,
                            GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA }")));
static GstStaticPadTemplate mask_template = GST_STATIC_PAD_TEMPLATE(
    "mask", GST_PAD_SRC, GST_PAD_REQUEST, GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("GRAY8")));
static GstStaticPadTemplate roi_template =
    GST_STATIC_PAD_TEMPLATE("roi", GST_PAD_SRC, GST_PAD_REQUEST,
                            GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA }")));

static void push_pad_caps(GstCvSplit* self, GstPad* pad, const char* kind, int roi_size) {
    auto& st = *self->state;
    if (pad == nullptr || !st.has_caps) {
        return;
    }
    GstVideoInfo out_info = st.in_info;
    if (std::strcmp(kind, "mask") == 0) {
        gst_video_info_set_format(&out_info, GST_VIDEO_FORMAT_GRAY8,
                                  static_cast<guint>(GST_VIDEO_INFO_WIDTH(&st.in_info)),
                                  static_cast<guint>(GST_VIDEO_INFO_HEIGHT(&st.in_info)));
        out_info.fps_n = st.in_info.fps_n;
        out_info.fps_d = st.in_info.fps_d;
    } else if (std::strcmp(kind, "roi") == 0) {
        gst_video_info_set_format(&out_info, GST_VIDEO_INFO_FORMAT(&st.in_info),
                                  static_cast<guint>(roi_size), static_cast<guint>(roi_size));
        out_info.fps_n = st.in_info.fps_n;
        out_info.fps_d = st.in_info.fps_d;
    }
    GstCaps* out_caps = gst_video_info_to_caps(&out_info);
    if (out_caps != nullptr) {
        gst_pad_push_event(pad, gst_event_new_caps(out_caps));
        gst_caps_unref(out_caps);
    }
}

static void gst_cv_split_set_property(GObject* obj, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvSplit* self = GST_CV_SPLIT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MOTION_THRESH:
        self->motion_thresh = g_value_get_int(value);
        break;
    case PROP_ROI_SIZE:
        self->roi_size = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_split_get_property(GObject* obj, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvSplit* self = GST_CV_SPLIT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MOTION_THRESH:
        g_value_set_int(value, self->motion_thresh);
        break;
    case PROP_ROI_SIZE:
        g_value_set_int(value, self->roi_size);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_split_sink_query(GstPad* pad, GstObject* parent, GstQuery* query) {
    if (GST_QUERY_TYPE(query) == GST_QUERY_CAPS) {
        GstCaps* filter = nullptr;
        gst_query_parse_caps(query, &filter);
        GstCaps* tmpl_caps = gst_pad_get_pad_template_caps(pad);
        GstCaps* res = (filter != nullptr)
                           ? gst_caps_intersect_full(filter, tmpl_caps, GST_CAPS_INTERSECT_FIRST)
                           : gst_caps_ref(tmpl_caps);
        gst_caps_unref(tmpl_caps);
        gst_query_set_caps_result(query, res);
        gst_caps_unref(res);
        return TRUE;
    }
    return gst_pad_query_default(pad, parent, query);
}

static gboolean gst_cv_split_sink_event(GstPad* pad, GstObject* parent, GstEvent* event) {
    GstCvSplit* self = GST_CV_SPLIT(parent);
    auto& st = *self->state;

    if (GST_EVENT_TYPE(event) == GST_EVENT_CAPS) {
        GstCaps* caps = nullptr;
        gst_event_parse_caps(event, &caps);
        if (caps == nullptr || !gst_video_info_from_caps(&st.in_info, caps)) {
            gst_event_unref(event);
            return FALSE;
        }
        st.has_caps = true;
        st.prev_gray.release();
        int roi_size = 256;
        {
            gstcv::ObjectLock lock(self);
            roi_size = std::clamp(self->roi_size, 64, 512);
        }
        st.last_roi_size = roi_size;
        push_pad_caps(self, st.full_pad, "full", roi_size);
        push_pad_caps(self, st.mask_pad, "mask", roi_size);
        push_pad_caps(self, st.roi_pad, "roi", roi_size);
        gst_event_unref(event);
        return TRUE;
    }

    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) {
        st.prev_gray.release();
        gst_flow_combiner_reset(st.combiner);
    }

    return gst_pad_event_default(pad, parent, event);
}

static GstFlowReturn gst_cv_split_chain(GstPad* /*pad*/, GstObject* parent, GstBuffer* buf) {
    GstCvSplit* self = GST_CV_SPLIT(parent);
    auto& st = *self->state;

    int thresh = 25;
    int roi_size = 256;
    {
        gstcv::ObjectLock lock(self);
        thresh = std::clamp(self->motion_thresh, 5, 100);
        roi_size = std::clamp(self->roi_size, 64, 512);
    }

    if (st.roi_pad != nullptr && st.has_caps && roi_size != st.last_roi_size) {
        st.last_roi_size = roi_size;
        push_pad_caps(self, st.roi_pad, "roi", roi_size);
    }

    GstFlowReturn combined = GST_FLOW_OK;

    if (st.full_pad != nullptr && gst_pad_is_linked(st.full_pad)) {
        const GstFlowReturn r = gst_pad_push(st.full_pad, gst_buffer_ref(buf));
        combined = gst_flow_combiner_update_pad_flow(st.combiner, st.full_pad, r);
    }

    const bool need_mask = (st.mask_pad != nullptr && gst_pad_is_linked(st.mask_pad));
    const bool need_roi = (st.roi_pad != nullptr && gst_pad_is_linked(st.roi_pad));

    if (need_mask || need_roi) {
        GstVideoFrame vf{};
        if (!gst_video_frame_map(&vf, &st.in_info, buf, GST_MAP_READ)) {
            gst_buffer_unref(buf);
            return GST_FLOW_ERROR;
        }

        cv::Mat gray = gstcv::extract_grayscale(&vf, st.gray_scratch);
        if (st.prev_gray.empty() || st.prev_gray.size() != gray.size()) {
            st.mask = cv::Mat::zeros(gray.size(), CV_8UC1);
        } else {
            cv::absdiff(gray, st.prev_gray, st.diff);
            cv::threshold(st.diff, st.mask, static_cast<double>(thresh), 255.0, cv::THRESH_BINARY);
        }
        gray.copyTo(st.prev_gray);

        if (need_mask) {
            GstVideoInfo mask_info{};
            gst_video_info_set_format(&mask_info, GST_VIDEO_FORMAT_GRAY8,
                                      static_cast<guint>(st.mask.cols),
                                      static_cast<guint>(st.mask.rows));
            GstBuffer* mbuf =
                gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&mask_info), nullptr);
            if (mbuf != nullptr) {
                GST_BUFFER_PTS(mbuf) = GST_BUFFER_PTS(buf);
                GST_BUFFER_DURATION(mbuf) = GST_BUFFER_DURATION(buf);
                GstVideoFrame mvf{};
                if (gst_video_frame_map(&mvf, &mask_info, mbuf, GST_MAP_WRITE)) {
                    cv::Mat dst = gstcv::wrap_plane0(&mvf);
                    st.mask.copyTo(dst);
                    gst_video_frame_unmap(&mvf);
                }
                const GstFlowReturn r = gst_pad_push(st.mask_pad, mbuf);
                combined = gst_flow_combiner_update_pad_flow(st.combiner, st.mask_pad, r);
            }
        }

        if (need_roi) {
            cv::Mat raw = gstcv::wrap_plane0(&vf);
            cv::Mat bgr = gstcv::to_bgr(raw, GST_VIDEO_INFO_FORMAT(&st.in_info), st.bgr_scratch);
            // Default preroll fallback: center square crop so roi sink never stalls on static frame
            const int side = std::min(bgr.cols, bgr.rows);
            cv::Rect crop_rect((bgr.cols - side) / 2, (bgr.rows - side) / 2, side, side);

            std::vector<std::vector<cv::Point>> contours;
            cv::findContours(st.mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
            double best_area = 64.0;
            for (const auto& c : contours) {
                const double a = cv::contourArea(c);
                if (a > best_area) {
                    best_area = a;
                    crop_rect = cv::boundingRect(c) & cv::Rect(0, 0, bgr.cols, bgr.rows);
                }
            }
            if (crop_rect.width < 2 || crop_rect.height < 2) {
                crop_rect = cv::Rect(0, 0, bgr.cols, bgr.rows);
            }
            cv::resize(bgr(crop_rect), st.roi_resized, cv::Size(roi_size, roi_size), 0.0, 0.0,
                       cv::INTER_LINEAR);

            GstVideoInfo roi_info{};
            gst_video_info_set_format(&roi_info, GST_VIDEO_INFO_FORMAT(&st.in_info),
                                      static_cast<guint>(roi_size), static_cast<guint>(roi_size));
            GstBuffer* rbuf =
                gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&roi_info), nullptr);
            if (rbuf != nullptr) {
                GST_BUFFER_PTS(rbuf) = GST_BUFFER_PTS(buf);
                GST_BUFFER_DURATION(rbuf) = GST_BUFFER_DURATION(buf);
                GstVideoFrame rvf{};
                if (gst_video_frame_map(&rvf, &roi_info, rbuf, GST_MAP_WRITE)) {
                    cv::Mat dst = gstcv::wrap_plane0(&rvf);
                    if (dst.channels() == 4) {
                        dst.setTo(cv::Scalar(0, 0, 0, 255));
                    }
                    gstcv::from_bgr(st.roi_resized, dst, GST_VIDEO_INFO_FORMAT(&st.in_info));
                    gst_video_frame_unmap(&rvf);
                }
                const GstFlowReturn r = gst_pad_push(st.roi_pad, rbuf);
                combined = gst_flow_combiner_update_pad_flow(st.combiner, st.roi_pad, r);
            }
        }

        gst_video_frame_unmap(&vf);
    }

    gst_buffer_unref(buf);
    return combined;
}

static GstPad* gst_cv_split_request_new_pad(GstElement* element, GstPadTemplate* templ,
                                            const gchar* /*name*/, const GstCaps* /*caps*/) {
    GstCvSplit* self = GST_CV_SPLIT(element);
    auto& st = *self->state;
    const gchar* tname = GST_PAD_TEMPLATE_NAME_TEMPLATE(templ);
    GstPad** slot = nullptr;
    if (std::strcmp(tname, "full") == 0) {
        slot = &st.full_pad;
    } else if (std::strcmp(tname, "mask") == 0) {
        slot = &st.mask_pad;
    } else if (std::strcmp(tname, "roi") == 0) {
        slot = &st.roi_pad;
    } else {
        return nullptr;
    }

    if (*slot != nullptr) {
        GST_WARNING_OBJECT(self, "Request pad '%s' already exists", tname);
        return nullptr;
    }

    GstPad* pad = gst_pad_new_from_template(templ, tname);
    gst_pad_set_active(pad, TRUE);
    gst_element_add_pad(element, pad);
    gst_flow_combiner_add_pad(st.combiner, pad);
    *slot = pad;
    return pad;
}

static void gst_cv_split_release_pad(GstElement* element, GstPad* pad) {
    GstCvSplit* self = GST_CV_SPLIT(element);
    auto& st = *self->state;
    if (pad == st.full_pad) {
        st.full_pad = nullptr;
    } else if (pad == st.mask_pad) {
        st.mask_pad = nullptr;
    } else if (pad == st.roi_pad) {
        st.roi_pad = nullptr;
    }
    gst_flow_combiner_remove_pad(st.combiner, pad);
    gst_pad_set_active(pad, FALSE);
    gst_element_remove_pad(element, pad);
}

static void gst_cv_split_finalize(GObject* obj) {
    GstCvSplit* self = GST_CV_SPLIT(obj);
    if (self->state != nullptr && self->state->combiner != nullptr) {
        gst_flow_combiner_free(self->state->combiner);
        self->state->combiner = nullptr;
    }
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_split_parent_class)->finalize(obj);
}

static void gst_cv_split_class_init(GstCvSplitClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);

    gobject_class->set_property = gst_cv_split_set_property;
    gobject_class->get_property = gst_cv_split_get_property;
    gobject_class->finalize = gst_cv_split_finalize;

    g_object_class_install_property(gobject_class, PROP_MOTION_THRESH,
                                    g_param_spec_int("motion-thresh", "Motion Threshold",
                                                     "Frame-difference binary threshold", 5, 100,
                                                     25, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_SIZE,
                                    g_param_spec_int("roi-size", "ROI Size",
                                                     "Square output size for roi request pad", 64,
                                                     512, 256, gstcv::kPropReadWrite));

    gst_element_class_add_static_pad_template(element_class, &sink_template);
    gst_element_class_add_static_pad_template(element_class, &full_template);
    gst_element_class_add_static_pad_template(element_class, &mask_template);
    gst_element_class_add_static_pad_template(element_class, &roi_template);
    gstcv::set_element_details(element_class, "OpenCV 1-to-3 Stream Splitter", "Demuxer/Video",
                               "Raw GstElement splitting video into full, GRAY8 mask, and roi");

    element_class->request_new_pad = gst_cv_split_request_new_pad;
    element_class->release_pad = gst_cv_split_release_pad;

    GST_DEBUG_CATEGORY_INIT(gst_cv_split_debug, "cvsplit", 0, "OpenCV 1-to-3 video splitter");
}

static void gst_cv_split_init(GstCvSplit* self) {
    self->motion_thresh = 25;
    self->roi_size = 256;
    gstcv::init_state(self->state);
    self->state->combiner = gst_flow_combiner_new();

    self->state->sinkpad = gst_pad_new_from_static_template(&sink_template, "sink");
    gst_pad_set_chain_function(self->state->sinkpad, gst_cv_split_chain);
    gst_pad_set_event_function(self->state->sinkpad, gst_cv_split_sink_event);
    gst_pad_set_query_function(self->state->sinkpad, gst_cv_split_sink_query);
    gst_element_add_pad(GST_ELEMENT(self), self->state->sinkpad);
}

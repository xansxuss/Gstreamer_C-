#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#include <opencv2/opencv.hpp>
#include <iostream>
#include <nvbufsurface.h>

// Wrap NvBufSurface 取得 GpuMat
cv::cuda::GpuMat WrapNvBufSurface(NvBufSurface *surface)
{
    if (!surface || surface->numFilled == 0)
        throw std::runtime_error("Invalid NvBufSurface");

    auto &s = surface->surfaceList[0];

    // 注意：這裡不負責記憶體釋放，wrap 期間有效
    cv::cuda::GpuMat mat;
    mat.create(s.height, s.width, CV_8UC4);
    mat.data = static_cast<uchar *>(s.dataPtr);
    return mat;
}

int main(int argc, char *argv[])
{
    gst_init(&argc, &argv);

    GstElement *pipeline = gst_pipeline_new("rtsp-pipeline");

    GstElement *rtspsrc = gst_element_factory_make("rtspsrc", "rtspsrc");
    GstElement *depay = gst_element_factory_make("rtph264depay", "depay");
    GstElement *parse = gst_element_factory_make("h264parse", "parse");
    GstElement *decoder = gst_element_factory_make("nvv4l2decoder", "decoder");
    GstElement *rate = gst_element_factory_make("videorate", "rate");
    GstElement *capfilter1 = gst_element_factory_make("capsfilter", "capfilter1");
    GstElement *conv1 = gst_element_factory_make("nvvideoconvert", "conv1");
    GstElement *capfilter2 = gst_element_factory_make("capsfilter", "capfilter2");
    GstElement *conv2 = gst_element_factory_make("videoconvert", "conv2");
    GstElement *sink = gst_element_factory_make("appsink", "sink");

    // 設定 RTSP 來源
    g_object_set(G_OBJECT(rtspsrc), "location", "rtsp://192.168.33.240:8554/C220", nullptr);
    g_object_set(G_OBJECT(rtspsrc), "latency", 0, "is-live", TRUE, nullptr);

    // 設定 caps：framerate = 120/1（注意 memory:NVMM 對應 NVIDIA pipeline）
    GstCaps *caps1 = gst_caps_from_string("video/x-raw(memory:NVMM), framerate=30/1");
    g_object_set(G_OBJECT(capfilter1), "caps", caps1, nullptr);
    gst_caps_unref(caps1);

    // 設定 caps：format=BGR
    GstCaps *caps2 = gst_caps_from_string("video/x-raw, format=BGR");
    g_object_set(G_OBJECT(capfilter2), "caps", caps2, nullptr);
    gst_caps_unref(caps2);

    // appsink 設定（可選擇同步與快取）
    g_object_set(G_OBJECT(sink),
                 "emit-signals", TRUE,
                 "sync", FALSE,
                 "max-buffers", 1,
                 "drop", TRUE,
                 nullptr);

    // rtspsrc 是特殊的 bin，需要連接 pad-added 訊號
    g_signal_connect(rtspsrc, "pad-added", G_CALLBACK(+[](GstElement *src, GstPad *new_pad, gpointer user_data)
                                                      {
                                                          GstElement *depay = static_cast<GstElement *>(user_data);
                                                          GstPad *sink_pad = gst_element_get_static_pad(depay, "sink");
                                                          if (!gst_pad_is_linked(sink_pad))
                                                          {
                                                              if (gst_pad_link(new_pad, sink_pad) != GST_PAD_LINK_OK)
                                                              {
                                                                  g_printerr("Failed to link rtspsrc to depay\n");
                                                              }
                                                          }
                                                          gst_object_unref(sink_pad);
                                                      }),
                     depay);

    // 將 pipeline 中元素加入與連接
    gst_bin_add_many(GST_BIN(pipeline),
                     rtspsrc, depay, parse, decoder, rate,
                     capfilter1, conv1, capfilter2, conv2, sink,
                     nullptr);

    if (!gst_element_link_many(depay, parse, decoder, rate,
                               capfilter1, conv1, capfilter2, conv2, sink, nullptr))
    {
        std::cerr << "Failed to link elements" << std::endl;
        return -1;
    }

    // 啟動 pipeline
    gst_element_set_state(pipeline, GST_STATE_PLAYING);

    // 等待接收幾個 frame（範例）
    GstSample *sample;

    // for (int i = 0; i < 10; ++i)
    while (true)
    {
        g_signal_emit_by_name(sink, "pull-sample", &sample, nullptr);

        if (sample)
        {
            GstBuffer *buffer = gst_sample_get_buffer(sample);
            // std::cout << "Got frame with size: " << gst_buffer_get_size(buffer) << " bytes" << std::endl;
            GstCaps *caps = gst_sample_get_caps(sample);
            GstStructure *s = gst_caps_get_structure(caps, 0);
            // gchar *caps_str = gst_caps_to_string(caps);
            // std::cout << "[appsink] Received sample caps: " << caps_str << std::endl;
            // g_free(caps_str);
            


            int width, height;
            gst_structure_get_int(s, "width", &width);
            gst_structure_get_int(s, "height", &height);

            GstMapInfo map;
            if (gst_buffer_map(buffer, &map, GST_MAP_READ))
            {
                // 建立 OpenCV Mat：BGR 格式
                cv::Mat img(height, width, CV_8UC3, (char *)map.data, cv::Mat::AUTO_STEP);
                cv::namedWindow("RTSP Video", cv::WINDOW_AUTOSIZE);
                cv::resizeWindow("RTSP Video", 1920, 1080);
                cv::imshow("RTSP Video", img);
                if (cv::waitKey(1) == 27)
                    break; // ESC to quit

                gst_buffer_unmap(buffer, &map);
            }

            gst_sample_unref(sample);
        }
        else
        {
            std::cerr << "Failed to pull sample" << std::endl;
        }
    }

    // 清理
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);

    return 0;
}
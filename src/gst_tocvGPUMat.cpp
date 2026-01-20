#include <gst/gst.h>
#include <gst/rtsp/gstrtsptransport.h>
#include <gst/app/gstappsink.h>
#include <opencv2/opencv.hpp>
#include <opencv2/cudaimgproc.hpp>
#include <cuda_runtime_api.h>
#include <iostream>
#include <nvbufsurface.h>

// Bus message callback：用來監控錯誤訊息與 EOS（End of Stream）
static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data)
{
    // GstElement *pipeline = GST_ELEMENT(data);

    GstElement *pipeline = GST_IS_ELEMENT(data) ? GST_ELEMENT(data) : nullptr;
    if (!pipeline)
    {
        g_printerr("bus_call(): Invalid pipeline pointer.\n");
        return FALSE;
    }

    switch (GST_MESSAGE_TYPE(msg))
    {
    case GST_MESSAGE_ERROR:
    {
        GError *err;
        gchar *debug_info;
        gst_message_parse_error(msg, &err, &debug_info);

        // g_printerr("Error from element %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
        // g_printerr("Debug info: %s\n", debug_info ? debug_info : "none");

        g_printerr("ERROR from %s: %s\n",
                   GST_OBJECT_NAME(msg->src),
                   err ? err->message : "Unknown error");
        g_printerr("Debug info: %s\n", debug_info ? debug_info : "none");

        // g_error_free(err);
        // g_free(debug_info);

        // 判斷是否為 fatal error，無法 recover 時直接退出
        if (err &&
            ((err->domain == GST_STREAM_ERROR && err->code == GST_STREAM_ERROR_FAILED) ||
             (err->domain == GST_CORE_ERROR && err->code == GST_CORE_ERROR_MISSING_PLUGIN)))
        {
            g_printerr("Fatal error encountered. Stopping pipeline.\n");
            gst_element_set_state(pipeline, GST_STATE_NULL);
            g_error_free(err);
            g_free(debug_info);
            return FALSE; // 停止主 loop 的 watch
        }

        // 嘗試重啟 pipeline
        GstStateChangeReturn ret;
        ret = gst_element_set_state(pipeline, GST_STATE_NULL);
        if (ret == GST_STATE_CHANGE_FAILURE)
        {
            g_printerr("Failed to set pipeline to NULL\n");
            return FALSE;
        }
        ret = gst_element_set_state(pipeline, GST_STATE_READY);
        if (ret == GST_STATE_CHANGE_FAILURE)
        {
            g_printerr("Failed to set pipeline to READY\n");
            return FALSE;
        }

        ret = gst_element_set_state(pipeline, GST_STATE_PLAYING);
        if (ret == GST_STATE_CHANGE_FAILURE)
        {
            g_printerr("Failed to restart pipeline to PLAYING\n");
            return FALSE;
        }
        break;
    }
    case GST_MESSAGE_EOS:
        g_print("End-Of-Stream reached.\n");
        gst_element_set_state(pipeline, GST_STATE_NULL);
        break;

    default:
        break;
    }

    return TRUE;
}

// Wrap NvBufSurface 取得 GpuMat
cv::cuda::GpuMat WrapNvBufSurface(NvBufSurface *surface)
{
    if (!surface || surface->numFilled == 0)
        throw std::runtime_error("Invalid NvBufSurface");

    // 注意：這裡不負責記憶體釋放，wrap 期間有效
    auto &src = surface->surfaceList[0];
    // cv::cuda::GpuMat dst(src.height, src.width, CV_8UC4);
    // cudaMemcpy(dst.data, src.dataPtr, size, cudaMemcpyDeviceToDevice);
    // std::cout<<"batchSize:"<<surface->batchSize<<"colorFormat:"<<src.colorFormat<<"layout"<<src.layout<<std::endl;
    // std::cout<<"width:"<<src.width<<"height"<<src.height<<"pitch"<<src.pitch<<std::endl;
    // cv::cuda::GpuMat dst(src.height, src.width, CV_8UC3,src.dataPtr,src.pitch);
    cv::cuda::GpuMat dst(src.height, src.width, CV_8UC3);
    size_t size = dst.step * dst.rows;
    cudaMemcpy(dst.data, src.dataPtr, size, cudaMemcpyDeviceToDevice);
    return dst;
}

int main(int argc, char *argv[])
{
    gst_init(&argc, &argv);

    /*gstreamer command line*/
    // gst-launch-1.0 -v rtspsrc location=rtsp://192.168.33.103:8554/C520WS latency=1000 ! rtph264depay ! h264parse ! nvv4l2decoder ! nvvideoconvert ! 'video/x-raw(memory:NVMM), format=NV12' ! nveglglessink

    GstElement *pipeline = gst_pipeline_new("rtsp-pipeline");

    GstElement *src = gst_element_factory_make("rtspsrc", "src");
    GstElement *depay = gst_element_factory_make("rtph264depay", "depay");
    GstElement *parse = gst_element_factory_make("h264parse", "parse");
    GstElement *decoder = gst_element_factory_make("nvv4l2decoder", "decoder");
    GstElement *conv = gst_element_factory_make("nvvideoconvert", "conv");
    GstElement *sink = gst_element_factory_make("appsink", "sink");

    if (!pipeline || !src || !depay || !parse || !decoder || !conv || !sink)
    {
        std::cerr << "Failed to create GStreamer elements." << std::endl;
        return -1;
    }

    // 設定 RTSP URL 與參數
    g_object_set(G_OBJECT(src), "location", "rtsp://192.168.33.103:8554/C520WS", "latency", 1000, "is-live", TRUE, "protocols", GST_RTSP_LOWER_TRANS_TCP, nullptr);

    // 設定 appsink，允許 signal 拉 buffer
    g_object_set(G_OBJECT(sink),
                 "emit-signals", TRUE,
                 "sync", FALSE,
                 "max-buffers", 10,
                 "drop", TRUE,
                 "enable-last-sample", FALSE,
                 nullptr);

    // 設定格式為 NVMM
    GstCaps *caps = gst_caps_from_string("video/x-raw(memory:NVMM), format=BGR");
    g_object_set(sink, "caps", caps, nullptr);
    gst_caps_unref(caps);

    // rtspsrc 是 dynamic pad，要 connect
    g_signal_connect(src, "pad-added", G_CALLBACK(+[](GstElement *src, GstPad *pad, gpointer user_data)
                                                  {
                                                      GstElement *depay = static_cast<GstElement *>(user_data);
                                                      GstPad *sinkpad = gst_element_get_static_pad(depay, "sink");
                                                      if (!gst_pad_is_linked(sinkpad))
                                                      {
                                                          if (gst_pad_link(pad, sinkpad) != GST_PAD_LINK_OK)
                                                              g_printerr("Failed to link rtspsrc to depay\n");
                                                      }
                                                      gst_object_unref(sinkpad);
                                                  }),
                     depay);

    gst_bin_add_many(GST_BIN(pipeline), src, depay, parse, decoder, conv, sink, nullptr);
    if (!gst_element_link_many(depay, parse, decoder, conv, sink, nullptr))
    {
        std::cerr << "Failed to link elements." << std::endl;
        return -1;
    }

    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    GstBus *bus = gst_element_get_bus(pipeline);
    gst_bus_add_watch(bus, bus_call, pipeline);
    gst_object_unref(bus);
    GstAppSink *appsink = GST_APP_SINK(sink); // 需要轉型成 GstAppSink*
    while (true)
    {
        // GstSample *sample = gst_app_sink_pull_sample(appsink);
        GstSample *sample = gst_app_sink_try_pull_sample(appsink, 100 * GST_MSECOND); // GST_MSECOND = 1 毫秒
        if (!sample)
        {
            // std::cerr << "No sample received." << std::endl;
            continue;
        }

        GstBuffer *buffer = gst_sample_get_buffer(sample);
        GstMapInfo map = {};
        if (!gst_buffer_map(buffer, &map, GST_MAP_READ))
        {
            // std::cerr << "Failed to map buffer." << std::endl;
            gst_sample_unref(sample);
            continue;
        }

        // 將 map.data 視為 NvBufSurface
        NvBufSurface *surface = reinterpret_cast<NvBufSurface *>(map.data);
        try
        {
            cv::cuda::GpuMat gpu_img = WrapNvBufSurface(surface);

            // 可選擇拷貝回 host 顯示
            cv::Mat host_img;
            gpu_img.download(host_img);
            cv::namedWindow("GPU Frame", cv::WINDOW_NORMAL);
            // cv::resizeWindow("GPU Frame",surface->surfaceList[0].width,surface->surfaceList[0].height);
            // cv::moveWindow("GPU Frame",0,0);
            cv::imshow("GPU Frame", host_img);
            if (cv::waitKey(1) == 27)
                break;
        }
        catch (const std::exception &e)
        {
            std::cerr << "Exception: " << e.what() << std::endl;
        }

        gst_buffer_unmap(buffer, &map);
        gst_sample_unref(sample);
    }

    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
    return 0;
}
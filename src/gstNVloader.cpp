#include "gstNVloader.h"

// Bus message callback：用來監控錯誤訊息與 EOS（End of Stream）
static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data)
{
    GstElement *pipeline = GST_IS_ELEMENT(data) ? GST_ELEMENT(data) : nullptr;
    if (!pipeline)
    {
        g_printerr("bus_call(): Invalid pipline pointer.\n");
        return FALSE;
    }
    switch (GST_MESSAGE_TYPE(msg))
    {
    case GST_MESSAGE_ERROR:
    {
        GError *err;
        gchar *debug_info;
        gst_message_parse_error(msg, &err, &debug_info);
        g_printerr("ERROR from %s: %s\n",
                   GST_OBJECT_NAME(msg->src),
                   err ? err->message : "Unknown error");
        g_printerr("Debug info: %s\n", debug_info ? debug_info : "none");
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
    auto &src = surface->surfaceList[0];
    cv::cuda::GpuMat dst(src.height, src.width, CV_8UC3);
    size_t size = dst.step * dst.rows;
    cudaMemcpy(dst.data, src.dataPtr, size, cudaMemcpyDeviceToDevice);
    return dst;
}


#ifndef GSTNVLOADER_H
#define GSTNVLOADER_H
#pragma once
#include <cuda_runtime_api.h>
#include <gst/gst.h>
#include <gst/rtsp/gstrtsptransport.h>
#include <gst/app/gstappsink.h>
#include <iostream>
#include <nvbufsurface.h>
#include <opencv2/opencv.hpp>
#include <opencv2/cudaimgproc.hpp>

// Bus message callback：用來監控錯誤訊息與 EOS（End of Stream）
static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data);

// Wrap NvBufSurface 取得 GpuMat
cv::cuda::GpuMat WrapNvBufSurface(NvBufSurface *surface);

class gstNVloader
{
public:
    gstnvloader(const std:string RTSPurl,);
    ~gstnvloader();
    void init();

private:
    GstElement *pipeline = nullptr;
    GstElement *src = nullptr;
    GstElement *depay = nullptr;
    GstElement *parse = nullptr;
    GstElement *decoder = nullptr;
    GstElement *conv = nullptr;
    GstElement *sink = nullptr;
};

#endif
#include <iostream>
#include <gst/gst.h>
#include <glib.h>
#include <string>
#include <nvdsmeta.h>
#include <nvdsmeta_schema.h>

#define num_sources 4

static gboolean graph_generation(gpointer data){
    GstElement *pipeline = (GstElement *)data;

    GST_DEBUG_BIN_TO_DOT_FILE(
        GST_BIN(pipeline),
        GST_DEBUG_GRAPH_SHOW_ALL,
        "basic_pipeline_graph"
    );

    return FALSE;
}

static void cb_newpad1(GstElement *src, GstPad *new_pad, gpointer data){
    GstElement *streammux = (GstElement *)data;

    GstPad *sinkpad = gst_element_request_pad_simple(streammux, "sink_0");

    if(!sinkpad){
        std::cout << "Failed to get pad for sink. Exiting." << std::endl;
        return;
    }

    if(gst_pad_is_linked(sinkpad)){
        std::cout << "Pad linked already " << std::endl;
        gst_object_unref(sinkpad);
        return;
    }

    if(gst_pad_link(new_pad, sinkpad) != GST_PAD_LINK_OK){
        std::cout << "Failed to link new pad. Exiting." << std::endl;
    }

    gst_object_unref(sinkpad);
}

static void cb_newpad2(GstElement *src, GstPad *new_pad, gpointer data){
    GstElement *streammux = (GstElement *)data;

    GstPad *sinkpad = gst_element_request_pad_simple(streammux, "sink_1");

    if(!sinkpad){
        std::cout << "Failed to get pad for sink. Exiting." << std::endl;
        return;
    }

    if(gst_pad_is_linked(sinkpad)){
        std::cout << "Pad linked already " << std::endl;
        gst_object_unref(sinkpad);
        return;
    }

    if(gst_pad_link(new_pad, sinkpad) != GST_PAD_LINK_OK){
        std::cout << "Failed to link new pad. Exiting." << std::endl;
    }

    gst_object_unref(sinkpad);
}

static void cb_newpad3(GstElement *src, GstPad *new_pad, gpointer data){
    GstElement *streammux = (GstElement *)data;

    GstPad *sinkpad = gst_element_request_pad_simple(streammux, "sink_2");

    if(!sinkpad){
        std::cout << "Failed to get pad for sink. Exiting." << std::endl;
        return;
    }

    if(gst_pad_is_linked(sinkpad)){
        std::cout << "Pad linked already " << std::endl;
        gst_object_unref(sinkpad);
        return;
    }

    if(gst_pad_link(new_pad, sinkpad) != GST_PAD_LINK_OK){
        std::cout << "Failed to link new pad. Exiting." << std::endl;
    }

    gst_object_unref(sinkpad);
}

static void cb_newpad4(GstElement *src, GstPad *new_pad, gpointer data){
    GstElement *streammux = (GstElement *)data;

    GstPad *sinkpad = gst_element_request_pad_simple(streammux, "sink_3");

    if(!sinkpad){
        std::cout << "Failed to get pad for sink. Exiting." << std::endl;
        return;
    }

    if(gst_pad_is_linked(sinkpad)){
        std::cout << "Pad linked already " << std::endl;
        gst_object_unref(sinkpad);
        return;
    }

    if(gst_pad_link(new_pad, sinkpad) != GST_PAD_LINK_OK){
        std::cout << "Failed to link new pad. Exiting." << std::endl;
    }

    gst_object_unref(sinkpad);
}

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data){
    GMainLoop *loop = (GMainLoop *)data;

    switch(GST_MESSAGE_TYPE(msg)){
        case GST_MESSAGE_EOS:
            g_print("End of stream\n");
            g_main_loop_quit(loop);
            break;
        case GST_MESSAGE_ERROR: {
            GError *err = NULL;
            gchar *dbg = NULL;
            gst_message_parse_error(msg, &err, &dbg);
            g_printerr("ERROR from %s: %s\n%s\n", GST_OBJECT_NAME(msg->src), err->message, dbg ? dbg : "");
            g_error_free(err);
            g_free(dbg);
            g_main_loop_quit(loop);
            break;
        }
        default:
            break;
    }
    return TRUE;
}

int main(int argc, char *argv[]){
    GMainLoop *loop = NULL;

    //initialize Gstreamer
    gst_init(&argc, &argv);
    loop = g_main_loop_new(NULL, FALSE);

    GstElement *pipeline= gst_pipeline_new("ds-pipeline");

    GstElement *source1= gst_element_factory_make("nvurisrcbin", "source1");
    GstElement *source2= gst_element_factory_make("nvurisrcbin", "source2");
    GstElement *source3= gst_element_factory_make("nvurisrcbin", "source3");
    GstElement *source4= gst_element_factory_make("nvurisrcbin", "source4");

    GstElement *streammux= gst_element_factory_make("nvstreammux", "stream-muxer");
    GstElement *pgie= gst_element_factory_make("nvinfer", "infer");
    GstElement *tiler = gst_element_factory_make("nvmultistreamtiler", "stream-tiler");
    GstElement *nvosd= gst_element_factory_make("nvdsosd", "onscreen-display");
    //file-sink for testing
    GstElement *sink= gst_element_factory_make("filesink", "sink");
    GstElement *vidconv = gst_element_factory_make("nvvideoconvert", "video-converter");
    GstElement *parser = gst_element_factory_make("h264parse", "h264-parser");
    GstElement *encoder = gst_element_factory_make("nvv4l2h264enc", "h264-encoder");
    GstElement *muxer = gst_element_factory_make("qtmux", "muxer");

    if(!pipeline || !source1 || !source2 || !source3 || !source4 || !streammux || !pgie || !tiler || !nvosd || !sink || !vidconv || !parser || !encoder || !muxer){
        std::cout << "One of the elements could not be created. Exiting." << std::endl;
        return -1;
    }

    //configure elements
    g_object_set(G_OBJECT(source1), "uri", "file:///workspace/data/outputs_basic_pipeline/output.mp4", NULL);
    g_object_set(G_OBJECT(source2), "uri", "file:///workspace/data/outputs_basic_pipeline/output.mp4", NULL);
    g_object_set(G_OBJECT(source3), "uri", "file:///workspace/data/outputs_basic_pipeline/output.mp4", NULL);
    g_object_set(G_OBJECT(source4), "uri", "file:///workspace/data/outputs_basic_pipeline/output.mp4", NULL);

    g_object_set(G_OBJECT(streammux), "width", 1280, "height", 720, "batch-size", 4, "batched-push-timeout", 4000000,"live-source", 0, NULL);
    g_object_set(G_OBJECT(pgie), "config-file-path", "/workspace/basic_pipeline/config_infer_primary_yolov8.txt", NULL);
    g_object_set(G_OBJECT(nvosd), "process-mode", 1, NULL);
    g_object_set(G_OBJECT(nvosd), "display-text", 1, NULL);
    g_object_set(G_OBJECT(nvosd), "gpu-id", 0, NULL);
    g_object_set(G_OBJECT(tiler),"rows", 1,"columns", 1,"width", 1280,"height", 720, NULL);
    g_object_set(G_OBJECT(encoder), "bitrate", 4000000, NULL);
    g_object_set(G_OBJECT(sink), "location", "/workspace/data/output.mp4","sync", FALSE, NULL);
    //Add elements to pipeline
    gst_bin_add_many(GST_BIN(pipeline), source1, source2, source3, source4, streammux, pgie, tiler, nvosd, vidconv, encoder, parser, muxer, sink, NULL);
    
    //creating capsfilter to make sure the encoder gets the right format(NV12)
    GstCaps *caps = gst_caps_from_string("video/x-raw(memory:NVMM), format=NV12");
    GstElement *capsfilter = gst_element_factory_make("capsfilter", "caps");

    g_object_set(G_OBJECT(capsfilter), "caps", caps, NULL);
    gst_caps_unref(caps);

    gst_bin_add(GST_BIN(pipeline), capsfilter);

    if(!gst_element_link_many(streammux, pgie, tiler, nvosd, vidconv, capsfilter, encoder, parser, muxer, sink, NULL)){
        std::cout << "Elements could not be linked. Exiting." << std::endl;
        gst_object_unref(pipeline);
        return -1;
    }
    //Start pipeline

    //connecting all 4 sources to streammux
    g_signal_connect(source1, "pad-added", G_CALLBACK(cb_newpad1), streammux);
    g_signal_connect(source2, "pad-added", G_CALLBACK(cb_newpad2), streammux);
    g_signal_connect(source3, "pad-added", G_CALLBACK(cb_newpad3), streammux);
    g_signal_connect(source4, "pad-added", G_CALLBACK(cb_newpad4), streammux);

    GstBus *bus = gst_element_get_bus(pipeline);
    guint bus_watch_id = gst_bus_add_watch(bus, bus_call, loop);
    gst_object_unref(bus);

    g_timeout_add_seconds(3, graph_generation, pipeline);

    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    g_main_loop_run(loop);

    gst_element_set_state(pipeline, GST_STATE_NULL);
    g_source_remove(bus_watch_id);
    g_main_loop_unref(loop);
    gst_object_unref(pipeline);

    return 0;
}   
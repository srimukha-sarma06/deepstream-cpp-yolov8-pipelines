# DeepStream Pipeline Architectures

This document describes the design and data flow of the DeepStream pipelines in this repository:

* **Basic Pipeline** – Four-source batched YOLOv8 inference with MP4 file output
* **Multi-Stream Pipeline** – Four-source batched inference with demux and RTSP fan-out
* **`deepstream-app` prototype** – The same detector driven by a config file instead of custom C++

The two C++ pipelines use **GStreamer and the NVIDIA DeepStream SDK** and run the detector with **TensorRT**.

---

## 1. Basic Pipeline (4 Sources, Single MP4 Output)

### Overview

The basic pipeline ingests four sources with `nvurisrcbin`, batches them with `nvstreammux` (batch size 4, 1280×720), runs YOLOv8 inference once per batch with `nvinfer`, and writes one H.264 MP4 file. The tiler is configured as a 1×1 grid, so the output shows the first stream. Set `rows=2, columns=2` to show all four.

This pipeline is suitable for:

* Model validation and debugging
* Benchmarking batched inference
* Offline analytics and dataset generation

---

### Pipeline Architecture

```
nvurisrcbin ×4 ─> nvstreammux (batch 4, 1280×720)
  ↓
nvinfer (YOLOv8, FP16)
  ↓
nvmultistreamtiler (1×1)
  ↓
nvdsosd
  ↓
nvvideoconvert
  ↓
capsfilter (video/x-raw(memory:NVMM), format=NV12)
  ↓
nvv4l2h264enc (4 Mbit/s)
  ↓
h264parse
  ↓
qtmux
  ↓
filesink (/workspace/data/output.mp4)
```

The graph below was exported from a running instance of this pipeline:

![Basic pipeline graph](data/basic_pipeline_graph/graph.png)

---

### Data Flow Summary

* Each `nvurisrcbin` decodes one source. A `pad-added` callback links its video pad to a `sink_N` request pad on `nvstreammux`.
* `nvstreammux` batches frames from the four sources into one GPU buffer.
* `nvinfer` runs YOLOv8 with TensorRT and the custom parser, and attaches detections as `NvDsObjectMeta`.
* `nvmultistreamtiler` composes the batch into one frame.
* `nvdsosd` draws bounding boxes and class labels.
* `nvvideoconvert` and the `capsfilter` convert to NV12 in GPU memory (NVMM) for the encoder.
* `nvv4l2h264enc` does hardware H.264 encoding, `h264parse` fixes up the bitstream, and `qtmux` writes the MP4 container.
* `filesink` writes the file with `sync=FALSE`.

---

### Application Lifecycle

* The program runs a **GLib main loop** with a **bus watch**. A `GST_MESSAGE_ERROR` prints the source element and message and quits the loop. `GST_MESSAGE_EOS` quits the loop, so `qtmux` finalizes the file.
* A 3-second timer dumps the pipeline graph (`basic_pipeline_graph.dot`) once the pipeline is playing. It needs `GST_DEBUG_DUMP_DOT_DIR` to be set in the environment.

---

### Design Characteristics

* End-to-end GPU processing with no CPU copies of the frames
* Batched inference across sources
* Deterministic file output for reproducible testing

---

## 2. Multi-Stream Pipeline (4-Source Demux + RTSP Fan-Out)

### Overview

The multi-stream pipeline performs **batched GPU inference across four input sources**, then **demultiplexes the batch** and serves each source as its own RTSP stream. Each branch encodes H.264 and sends RTP over local UDP. A `gst-rtsp-server` instance inside the same process reads those UDP ports and exposes `rtsp://127.0.0.1:8554/streamN`.

This architecture reflects the layout of multi-camera analytics systems: one shared inference stage, independent per-camera outputs.

---

### High-Level Design

`nvmultiurisrcbin` decodes the sources (`uri-list`, file looping on) and batches them with an internal `nvstreammux`. `nvinfer` runs YOLOv8 once per batch. `nvstreamdemux` then splits the batch back into one stream per source.

`nvstreamdemux` source pads are **request pads**, so the program requests `src_0` to `src_3` before going to PLAYING. Requesting each pad fires `pad-added`, and the callback builds that source's output branch.

---

### Pipeline Architecture

```
nvmultiurisrcbin (4 URIs, batched) ─> nvinfer (YOLOv8) ─> nvstreamdemux
                                                              │
  src_0 ─> queue ─> nvvideoconvert ─> capsfilter (RGBA) ─> nvdsosd ─> nvvideoconvert ─> capsfilter (NV12) ─> nvv4l2h264enc ─> rtph264pay ─> udpsink 127.0.0.1:5400
  src_1 ─> (same branch)                                                                                                                         udpsink 127.0.0.1:5401
  src_2 ─> (same branch)                                                                                                                         udpsink 127.0.0.1:5402
  src_3 ─> (same branch)                                                                                                                         udpsink 127.0.0.1:5403

gst-rtsp-server (port 8554), one mount per stream:
  /streamN ─> udpsrc port=540N ─> rtph264depay ─> rtph264pay (pay0)
```

The full pipeline graph is in [data/multi_stream_pipeline_graph/graph.png](data/multi_stream_pipeline_graph/graph.png). It is a very wide image (about 17,500 px), so open it directly and zoom in.

---

### Element Breakdown

| Element | Purpose |
| ------- | ------- |
| **nvmultiurisrcbin** | Decodes the URI list and batches frames; also starts a REST API on port 9000 |
| **nvinfer** | Runs YOLOv8 on batched frames using TensorRT and the custom parser |
| **nvstreamdemux** | Splits the batch back into per-source streams (request pads `src_%u`) |
| **queue** | Isolates each branch so a slow consumer does not block the others |
| **nvvideoconvert** | The first converter feeds `nvdsosd` with RGBA; the second converts back to NV12 for the encoder |
| **capsfilter** | Pins RGBA before the OSD and NV12 before the encoder, both in NVMM memory |
| **nvdsosd** | Draws boxes, labels and a clock overlay (`display-clock`) per stream |
| **nvv4l2h264enc** | Hardware H.264 encoder (4 Mbit/s) |
| **rtph264pay** | Packetizes H.264 into RTP (payload type 96, `config-interval=1`) |
| **udpsink** | Sends RTP to `127.0.0.1:540N` |
| **gst-rtsp-server** | Serves `/stream0` to `/stream3` on port 8554, reading from the UDP ports |

---

### Design Principles

#### Batched Inference

* One TensorRT call per batch of four frames keeps the GPU busy
* Lower per-stream inference overhead than running four separate pipelines

#### Per-Branch Isolation

* Each output stream has its own queue, OSD, encoder and UDP port
* A stalled consumer on one branch does not stall the others

#### Hardware Acceleration

* Uses NVIDIA hardware decoders and encoders
* Buffers stay in NVMM memory from decode to encode

#### Dynamic Branch Creation

* Branches are built in the `pad-added` callback, one per requested demux pad
* The callback parses the stream index from the pad name (`src_N`) and uses it to pick the UDP port

---

### RTSP Integration

RTSP is served in-process by `gst-rtsp-server` on port 8554, using one media factory per stream. Each factory pulls RTP from its UDP port, so the encoder branches and the RTSP server are decoupled. Clients connect to:

```
rtsp://<host-ip>:8554/stream0
rtsp://<host-ip>:8554/stream1
rtsp://<host-ip>:8554/stream2
rtsp://<host-ip>:8554/stream3
```

The UDP side is bound to `127.0.0.1`. Use `--net=host` (as in the Docker command) or publish port 8554 to reach it from other machines.

---

### Known Limitations

* The URI list and `num_sources` are hardcoded in `main.cpp` and must match.
* The pipeline has no GStreamer bus watch, so errors are not printed.
* There is no signal handler, so Ctrl+C ends the process without a clean shutdown.
* The RTSP side re-payloads the stream (`rtph264depay ! rtph264pay`), so a late-joining client may wait for the next keyframe's SPS/PPS.
* `nvmultiurisrcbin` starts a REST server on port 9000 by default.

---

## 3. deepstream-app Prototype

`deepstream_text_pipelines/deepstream_app.txt` runs the same detector through NVIDIA's stock `deepstream-app` instead of custom C++:

```
source0..source9 (type=3 URI, placeholder test.mp4) ─> streammux ─> primary-gie ─> tiled-display ─> osd ─> sink0 (type=3, file)
```

* 10 sources, all the placeholder `file:///workspace/data/test.mp4`
* `[streammux]`: 1920×1080, batch size 10, `batched-push-timeout=40000`, `enable-padding=0`
* `[primary-gie]`: `nvinfer` with `deepstream_text_pipelines/config_infer_primary_yolov8.txt` (batch 10, FP16, pre-cluster threshold 0.25)
* `[tiled-display]`: 2 rows × 5 columns at 2560×1440
* `[osd]`: border width 1, text size 25, clock off (`show-clock=0`)
* `[sink0]`: `type=3` (file), writing `/workspace/data/out_test2.mp4` with `sync=0`
* `[application]`: `enable-perf-measurement=1` with a 5-second interval, which prints the per-stream FPS
* There is no tracker or secondary model in this config

It averaged about 25 FPS per stream (about 250 FPS total) with all ten streams on an RTX 3050 (6GB). It is also the quickest way to check that a model and parser work before moving to custom pipeline code.

---

## 4. Performance Considerations

* **Batch size tuning** in `nvstreammux` directly impacts latency versus throughput. The nvinfer `batch-size` should match the number of sources.
* **`batched-push-timeout`** sets how long the muxer waits for a full batch. The basic pipeline uses 4,000,000 µs (4 s), the multistream pipeline 400,000 µs, and the `deepstream-app` prototype 40,000 µs (the value commonly used for live sources). With file inputs the batch fills before the timeout, so it rarely matters.
* GPU memory bandwidth becomes a bottleneck at higher resolutions and stream counts.
* Encoder bitrate affects both quality and latency.
* Network bandwidth must be provisioned for multiple concurrent RTP streams.
* The TensorRT engine is built once (about 2 minutes) and cached. It must be rebuilt after a change of GPU, TensorRT version or batch size.

---

## 5. Engineering Highlights

* Custom YOLO TensorRT bounding box parser integration
* Request-pad handling for `nvstreammux` sources (basic) and `nvstreamdemux` outputs (multistream)
* Branch construction in a `pad-added` callback
* GLib main loop with a bus watch for error reporting and clean EOS handling
* Pipeline graph export for debugging
* Containerized development and deployment environment for reproducibility

---

## 6. Future Extensions

* Bus watch and signal handling in the multistream pipeline
* Read URIs and element settings from the command line or a config file instead of hardcoding them
* Dynamic source add and remove at runtime through `nvmultiurisrcbin`
* Adaptive bitrate streaming per branch
* Multi-model inference (detection + tracking + classification)
* Metadata extraction through `NvDsBatchMeta` and `NvDsObjectMeta`
* Web-based RTSP stream management dashboard

# DeepStream C++ YOLOv8 Pipelines

NVIDIA DeepStream pipelines written in C++ (GStreamer) that run a custom YOLOv8 fire/smoke detector through TensorRT (NVInfer) with a custom YOLO parser. Three variants are included:

| Pipeline | What it does |
| :--- | :--- |
| [`basic_pipeline`](basic_pipeline/) | 4 sources, batched inference, tiled into one H.264 MP4 file |
| [`multistream_rtspout`](multistream_rtspout/) | 4 looped sources, batched inference, demuxed into 4 independent RTSP streams |
| [`deepstream_text_pipelines`](deepstream_text_pipelines/) | `deepstream-app` config-file prototype (10 sources, 2×5 tiled display, MP4 sink) |

Diagrams and element-by-element breakdowns are in [PIPELINE_ARCHITECTURES.md](PIPELINE_ARCHITECTURES.md).

Everything is built and tested inside NVIDIA's DeepStream Docker image with the repo mounted at `/workspace`.

## Repository Structure

```text
basic_pipeline/
  ├── main.cpp                         # 4 x nvurisrcbin -> nvstreammux -> nvinfer -> tiler -> OSD -> encoder -> MP4
  ├── config_infer_primary_yolov8.txt  # NVInfer config (batch 4)
  └── CMakeLists.txt                   # builds `ds_pipeline`

multistream_rtspout/
  ├── main.cpp                         # nvmultiurisrcbin -> nvinfer -> nvstreamdemux -> 4 RTSP streams
  ├── config_infer_primary_yolov8.txt  # NVInfer config (batch 4)
  └── CMakeLists.txt                   # builds `ds_pipeline` (needs gst-rtsp-server)

deepstream_text_pipelines/
  ├── deepstream_app.txt               # deepstream-app prototype config
  └── config_infer_primary_yolov8.txt  # NVInfer config (batch 10)

model_labels/model_labels.txt          # class label file (3 classes)
models/Fire_Smoke.onnx                 # YOLOv8 ONNX model used by all three configs
models/engine_models/                  # cached TensorRT engines (git-ignored)
yolo-custom-parser/                    # prebuilt libnvdsinfer_custom_impl_Yolo.so
data/                                  # input videos and run outputs (videos are git-ignored)
  ├── basic_pipeline_graph/graph.png
  └── multi_stream_pipeline_graph/graph.png
PIPELINE_ARCHITECTURES.md
```

## Features

* YOLOv8 inference with TensorRT (NVInfer), FP16
* 4-source batched inference through `nvstreammux` (basic pipeline)
* `nvmultiurisrcbin` + `nvstreamdemux` + in-process RTSP server (multistream pipeline)
* Dynamic pad linking for `nvurisrcbin` sources and request-pad handling for `nvstreamdemux`
* GLib main loop with a bus watch (errors are printed, EOS exits cleanly) in the basic pipeline
* Pipeline graph export to Graphviz `.dot` files
* CMake build and a Docker-based environment

## Requirements

* NVIDIA GPU and the NVIDIA Container Toolkit
* Docker
* DeepStream SDK 7.1 (the container below provides it, along with CUDA and TensorRT)
* For the multistream pipeline: `libgstrtspserver-1.0-dev` (see below)

## Docker Environment

Developed and tested with `nvcr.io/nvidia/deepstream:7.1-gc-triton-devel`.

```bash
docker pull nvcr.io/nvidia/deepstream:7.1-gc-triton-devel
```

From the repository root:
```bash
docker run -it --gpus all \
  -v $(pwd):/workspace \
  --net=host \
  nvcr.io/nvidia/deepstream:7.1-gc-triton-devel
```

Run this once per container to get the RTSP server headers and Graphviz:
```bash
apt-get update && apt-get install -y libgstrtspserver-1.0-dev graphviz
```
These installs live in the container only. Add them to a Dockerfile if you want them to persist.

## Input Videos

Videos are not stored in git (`*.mp4`, `*.avi` and `*.mkv` are ignored). The paths below are placeholders. Point them at your own H.264 MP4 clips, or put clips at these paths:

| Pipeline | Input path (placeholder) | Output |
| :--- | :--- | :--- |
| `basic_pipeline` | `/workspace/data/outputs_basic_pipeline/output.mp4` (all four sources) | `/workspace/data/output.mp4` |
| `multistream_rtspout` | `/workspace/data/test.mp4` (all four sources, looped) | RTSP at `rtsp://127.0.0.1:8554/stream0` to `stream3` |
| `deepstream_text_pipelines` | `/workspace/data/test.mp4` (all ten sources) | `/workspace/data/out_test2.mp4` |

The paths are set in `main.cpp` (`uri` properties and `uri_list`) and in `deepstream_app.txt`. Change them there to use a different clip. A clip that contains fire or smoke gives the detector something to find.

## Model and Custom Parser

* **Model:** `models/Fire_Smoke.onnx`, a YOLOv8 detector with 3 classes, 640 × 640 input and an `8400 x 6` output. The ONNX has to be exported in the format the DeepStream-Yolo parser expects.
* **Labels:** `model_labels/model_labels.txt` (3 entries).
* **Parser:** DeepStream has no native YOLO support, so the configs load the custom parser from [DeepStream-Yolo](https://github.com/marcoslucianops/deepstream-yolo). A prebuilt copy is in `yolo-custom-parser/libnvdsinfer_custom_impl_Yolo.so`, built for the DeepStream 7.1 container. To rebuild it inside the container:

```bash
git clone https://github.com/marcoslucianops/deepstream-yolo.git
cd deepstream-yolo
CUDA_VER=12.6 make -C nvdsinfer_custom_impl_Yolo   # match CUDA_VER to the container
cp nvdsinfer_custom_impl_Yolo/libnvdsinfer_custom_impl_Yolo.so /workspace/yolo-custom-parser/
```

The nvinfer configs reference it as:
```text
custom-lib-path=/workspace/yolo-custom-parser/libnvdsinfer_custom_impl_Yolo.so
parse-bbox-func-name=NvDsInferParseYolo
engine-create-func-name=NvDsInferYoloCudaEngineGet
```

## TensorRT Engines

On first run nvinfer builds an engine from the ONNX (about 2 minutes, FP16). If the file named by `model-engine-file` does not exist, it saves the new engine to the **current working directory** as `model_b<batch>_gpu0_fp16.engine`, so the next run rebuilds again. Each config expects a different filename:

| Config | Expected engine |
| :--- | :--- |
| `basic_pipeline` | `/workspace/models/engine_models/model_final4_b4.engine` |
| `multistream_rtspout` | `/workspace/models/engine_models/model_b4_gpu0_fp16.engine` |
| `deepstream_text_pipelines` (batch 10) | `/workspace/models/engine_models/model_final4_b10.engine` |

After the first run, copy the generated engine to the expected name. For example, for the batch-4 pipelines:
```bash
cp model_b4_gpu0_fp16.engine /workspace/models/engine_models/model_final4_b4.engine
cp model_b4_gpu0_fp16.engine /workspace/models/engine_models/model_b4_gpu0_fp16.engine
```
The two batch-4 configs use the same engine. Engines are tied to the GPU and TensorRT version, so they are git-ignored.

## Build and Run

### Basic pipeline
```bash
cd /workspace/basic_pipeline
mkdir -p build && cd build
cmake ..
make -j$(nproc)
./ds_pipeline
```
This reads the four sources, writes `/workspace/data/output.mp4`, prints any pipeline error, and exits on end of stream. Four sources are batched into one tile (the tiler is 1 × 1, so only the first stream appears in the output; set `rows=2, columns=2` to show all four).

### Multistream RTSP pipeline
```bash
cd /workspace/multistream_rtspout
mkdir -p build && cd build
cmake ..
make -j$(nproc)
./ds_pipeline
```
It decodes four looped sources, runs batched inference, and serves each source at `rtsp://127.0.0.1:8554/stream0` through `stream3`. It also starts a DeepStream REST server on port 9000.

Test one stream from a second shell in the same container (press Ctrl+C after about 10 seconds):
```bash
gst-launch-1.0 -e rtspsrc location=rtsp://127.0.0.1:8554/stream0 \
  ! rtph264depay ! h264parse ! mp4mux ! filesink location=/workspace/data/s0.mp4
```
The program has no signal handler, so stop it with Ctrl+C. The `Got data flow before segment event` warning on `nvv4l2decoderN` appears at startup and each time the looped files restart. It is harmless.

### deepstream-app prototype
```bash
deepstream-app -c /workspace/deepstream_text_pipelines/deepstream_app.txt
```

### Pipeline graphs
Set the dump directory in the environment before the command, not as an argument:
```bash
mkdir -p /tmp/dots
GST_DEBUG_DUMP_DOT_DIR=/tmp/dots ./ds_pipeline
dot -Tsvg /tmp/dots/*pipeline_playing.dot -o /workspace/data/graph.svg
```
The graph is written about 3 seconds after start. The basic pipeline names its file `*basic_pipeline_graph.dot`, and the multistream pipeline names it `*pipeline_playing.dot`. Rendered examples are in `data/basic_pipeline_graph/graph.png` and `data/multi_stream_pipeline_graph/graph.png`.

## Model Statistics

* **Model:** YOLOv8 fire/smoke detector (`Fire_Smoke.onnx`, ~12 MB, 3 classes)
* **Input resolution:** 640 × 640
* **Precision:** FP16 (`network-mode=2`)
* **Batch size:** 4 (basic and multistream), 10 (deepstream-app prototype)
* **Pre-cluster threshold:** 0.15 (basic), 0.25 (multistream and deepstream-app)
* **Backend:** TensorRT through DeepStream NVInfer
* **Parser:** DeepStream-Yolo custom parser

## Performance Benchmarks

| Device | Streams | FPS (per stream) | Total Throughput | Latency (avg) |
| :--- | :--- | :--- | :--- | :--- |
| RTX 3050 (6GB) | 4 (`multistream_rtspout`) | ~150 FPS | ~600 FPS | ~6–8 ms |
| RTX 3050 (6GB) | 10 (`deepstream_text_pipelines`) | ~25 FPS | ~250 FPS | not measured |

*The 4-stream figure was measured with a DeepStream FPS probe after NVInfer with batched inference enabled in the multi-stream pipeline, and includes GPU decode, inference, OSD, and H.264 encoding. The 10-stream figure is the average per-stream FPS of the `deepstream-app` prototype (batch size 10, 2×5 tiled display, file sink), which reports FPS every 5 seconds through `enable-perf-measurement`. The two setups differ in stream count, batch size and output path, so they are not directly comparable.*

## Notes

* Videos and TensorRT engines are not in the repository. The model, labels, parser `.so` and the rendered graphs are.
* `nvdsosd` and `nvv4l2h264enc` expose different properties across DeepStream versions and platforms. Check with `gst-inspect-1.0 <element>` if `g_object_set` reports an unknown property.
* `deepstream_text_pipelines/` is early prototyping, kept as a reference config.

## License

Code: MIT License. The model weights and the YOLO parser come from upstream projects (Ultralytics YOLOv8, DeepStream-Yolo) with their own licenses; check them before redistributing.

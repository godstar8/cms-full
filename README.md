# CMS Camera Surveillance System

CMS is a Windows camera surveillance system written in C++ for Visual Studio 2022. It has two main parts:

- **Server**: `CMSMainServer` records and streams camera video/audio. `CMSDetectServer` analyzes recorded files.
- **Client**: `CMSClient` loads cameras from MySQL and plays live streams.

All three programs connect to MySQL. The main server captures camera streams, records the main stream, and sends live video/audio to clients. The detect server reads those recordings, detects objects with YOLO26s, extracts OSNet embeddings for people, tracks objects, and stores tubes plus person re-id results.

## Architecture

```text
IP cameras / CMSCameraSim
        |  RTSP TCP/UDP or CMS TCP/UDP
        v
 CMSMainServer  ---- live main/sub stream (TCP 9200) ---->  CMSClient
        |  encrypted GOP files (.cmsr)
        v
 CMSDetectServer ---- YOLO26s + OSNet + tracker ----> MySQL
        ^
        |
      MySQL (cameras, recordings, detections, tubes, persons)
```

Data flow:

1. `CMSMainServer` connects to each camera and receives main and sub streams.
2. The main stream is encrypted and written to disk. Files split on GOP boundaries.
3. Clients connect to the main server and request main or sub stream for live view.
4. After a recording file is closed, its path is stored in MySQL with `analyzed=0`.
5. `CMSDetectServer` picks up pending recordings, decodes them, detects, tracks, and writes results.

## Solution projects

Open `CMS.sln`. The solution contains:

| Project | Type | Role |
| --- | --- | --- |
| `CMSCommon` | Static library | Shared protocol, sockets, MySQL client, AES-GCM, GOP parser, Media Foundation decoder, config |
| `CMSMainServer` | Win32 GUI | Camera capture, recording, live streaming, MySQL camera list |
| `CMSDetectServer` | Win32 GUI | Recording analysis, YOLO26s, OSNet re-id, tracking, tube results |
| `CMSClient` | Win32 GUI | MySQL login, camera list, live view with main/sub selection |
| `CMSCameraSim` | Console | Local TCP camera that emits main and sub H.264 + audio |

`CMSCommon` is built first. The other projects link against it.

## Repository layout

```text
CMS.sln
Directory.Build.props
README.md
sql\cms_schema.sql
models\
  yolo26s.onnx
  osnet_x1_0.onnx
third_party\
  onnxruntime-win-x64-1.21.0\
  onnxruntime-win-x64-gpu-1.21.0\
CMSCommon\
CMSMainServer\
CMSDetectServer\
CMSClient\
CMSCameraSim\
bin\x64\Release\          (created by the build)
obj\                      (intermediate files)
```

## Requirements

### Build

- Windows 10/11 x64
- Visual Studio 2022 with:
  - Desktop development with C++
  - MSVC v143 toolset
  - Windows 10/11 SDK
- C++17

The project files target **Visual Studio 2022 / v143 / x64**. Visual Studio 2026 can also open and build the solution if the v143 toolset is installed.

### Runtime

- MySQL 8.x, reachable from the server and client machines
- ONNX Runtime 1.21 DLLs (copied next to `CMSDetectServer.exe` during the build)
- YOLO26s and OSNet ONNX models
- For GPU detection: NVIDIA GPU, matching CUDA runtime, and the GPU ONNX Runtime provider DLLs
- CPU detection works without CUDA

Default ports:

| Service | Port | Notes |
| --- | --- | --- |
| MySQL | 3306 | Configurable in each UI |
| Main server live stream | 9200 | Clients connect here |
| Camera simulator main | 9300 | `CMSCameraSim` |
| Camera simulator sub | 9301 | Main port + 1 |
| Typical IP camera RTSP | 554 | Configurable per camera |

## Build

### Visual Studio

1. Open `d:\Workspace\CMS\CMS.sln`.
2. Select **Release | x64** (or **Debug | x64**).
3. Build the solution: **Build > Build Solution** (`Ctrl+Shift+B`).

Output goes to:

```text
bin\x64\Release\
  CMSMainServer.exe
  CMSDetectServer.exe
  CMSClient.exe
  CMSCameraSim.exe
  CMSCommon.lib
  onnxruntime.dll
  onnxruntime_providers_cuda.dll
  onnxruntime_providers_shared.dll
  onnxruntime_providers_tensorrt.dll
  models\
    yolo26s.onnx
    osnet_x1_0.onnx
```

If `models\` exists in the repo, copy the ONNX files into `bin\x64\Release\models\` before running Detect Server. Detect Server also searches the executable folder and `models\` next to the executable.

### Command line

From a **x64 Native Tools** or **Developer PowerShell** prompt:

```powershell
cd d:\Workspace\CMS
msbuild CMS.sln /p:Configuration=Release /p:Platform=x64 /m
```

Debug build:

```powershell
msbuild CMS.sln /p:Configuration=Debug /p:Platform=x64 /m
```

Rebuild from scratch:

```powershell
msbuild CMS.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64 /m
```

Build one project:

```powershell
msbuild CMS.sln /t:CMSMainServer /p:Configuration=Release /p:Platform=x64
```

Always build through `CMS.sln` so `SolutionDir` and include paths resolve correctly.

## MySQL setup

1. Install MySQL 8 and start the service.
2. Create a user that can create and use the `cms` database.

Example:

```sql
CREATE USER 'cms'@'localhost' IDENTIFIED WITH mysql_native_password BY 'cms';
CREATE USER 'cms'@'%' IDENTIFIED WITH mysql_native_password BY 'cms';
GRANT ALL ON cms.* TO 'cms'@'localhost';
GRANT ALL ON cms.* TO 'cms'@'%';
FLUSH PRIVILEGES;
```

3. Optionally create the schema yourself:

```powershell
mysql -u cms -p < sql\cms_schema.sql
```

Each program can also create the schema after **Connect MySQL**.

4. In Main Server, Detect Server, and Client, enter:

- MySQL IP
- Port
- User name
- Password

Then click **Connect MySQL**.

If login fails with MySQL 8 `caching_sha2_password`, create a `mysql_native_password` user as shown above.

### Tables

| Table | Purpose |
| --- | --- |
| `cameras` | Camera name, host, port, transport, main/sub path, credentials |
| `recordings` | Closed recording files, size, GOP count, analyzed flag |
| `detections` | Per-frame boxes from tracking |
| `tubes` | Tracked object tubes with time span, person id, embedding |
| `persons` | Person gallery used for re-id |
| `users` | Reserved user table |

## Models

The detect server expects:

| File | Model | Input | Output |
| --- | --- | --- | --- |
| `models\yolo26s.onnx` | YOLO26s detector | `1 x 3 x 640 x 640` | `1 x 300 x 6` (`x1,y1,x2,y2,score,class`) |
| `models\osnet_x1_0.onnx` | OSNet re-id | `N x 3 x 256 x 128` | `N x 512` |

These files are already in the repository `models\` folder.

To export YOLO26s yourself:

```python
from ultralytics import YOLO
YOLO("yolo26s.pt").export(format="onnx", imgsz=640, dynamic=True)
```

The official YOLO26s ONNX file in this repo uses a fixed batch of 1. Detect Server still accepts a batch-size setting: it groups frames, runs YOLO on the model batch, and runs OSNet in the requested batch size.

OSNet is used only for class `person` (COCO class 0). Embeddings are L2-normalized and matched by cosine similarity. The default re-id threshold is `0.55`.

## Configuration files

Each GUI writes an INI file in its working directory after a successful connect or model load:

| Program | File |
| --- | --- |
| `CMSMainServer` | `cms_main.ini` |
| `CMSDetectServer` | `cms_detect.ini` |
| `CMSClient` | `cms_client.ini` |

Main server defaults:

| Setting | Default |
| --- | --- |
| Record folder | `D:\CMS\Recordings` |
| Split time | `300` seconds |
| Stream port | `9200` |
| Max cameras | `128` |
| Encrypt recordings | yes |
| Record password | `cms-record-key` |
| Live delay window | 400-500 ms |

Create `D:\CMS\Recordings` or change the record folder in the Main Server window before starting capture. The process must be able to write to that folder.

Detect server defaults:

| Setting | Default |
| --- | --- |
| YOLO model | `models\yolo26s.onnx` |
| OSNet model | `models\osnet_x1_0.onnx` |
| Device | CPU |
| Batch size | `8` |
| Frame stride | `2` |
| Confidence | `0.35` |

Client defaults:

| Setting | Default |
| --- | --- |
| Main server host | `127.0.0.1` |
| Stream port | `9200` |
| Preferred stream | Sub |

## Run

Start the programs in this order.

### 1. Start MySQL

Confirm MySQL is listening on the IP and port you will enter in the UIs.

### 2. Start CMSMainServer

```text
bin\x64\Release\CMSMainServer.exe
```

In the window:

1. Enter MySQL IP, port, user, and password.
2. Click **Connect MySQL**.
3. Set **Record folder** and **Split (sec)**.
4. Add cameras, or click **Load Cameras** if they are already in MySQL.
5. Click **Start All**.

Status line shows active cameras, connected clients, last stream delay, and MySQL state.

To add a camera, fill:

- Camera name
- Host
- Port
- Transport: `RTSP TCP`, `RTSP UDP`, `TCP`, or `UDP`

Then click **Add Camera**.

RTSP cameras use these default paths unless you change them in MySQL:

- Main: `/Streaming/Channels/101`
- Sub: `/Streaming/Channels/102`

For a CMS TCP camera, Main Server connects to the given port for the main stream and to `port + 1` for the sub stream.

Logs are written to `cms_main_server.log`.

### 3. Start CMSDetectServer

```text
bin\x64\Release\CMSDetectServer.exe
```

1. Enter MySQL settings and click **Connect MySQL**.
2. Confirm YOLO and OSNet paths.
3. Set **Batch** size.
4. Check **Use GPU** if CUDA is available. If CUDA is missing, the server falls back to CPU.
5. Click **Load Models**.
6. Click **Start Detect**.

The worker looks for recordings with `analyzed=0`, decrypts each `.cmsr` file, decodes video, detects objects, extracts person embeddings, tracks objects, and writes detections and tubes. The tube list shows track id, class, start/end time, sample count, and person id.

Logs are written to `cms_detect_server.log`.

### 4. Start CMSClient

```text
bin\x64\Release\CMSClient.exe
```

1. Enter MySQL settings and click **Connect MySQL**.
2. Click **Load Cameras**.
3. Set main server host and stream port (`9200` by default).
4. Select a camera in the list.
5. Choose **Sub stream** or **Main stream**.
6. Click **Live View**.

The status line shows live delay. The client keeps about 400 ms of jitter buffer and tries to stay inside 400-500 ms.

## Local test without IP cameras

1. Start MySQL and `CMSMainServer`. Connect MySQL.
2. Start the simulator from `bin\x64\Release`:

```powershell
.\CMSCameraSim.exe 1 9300
```

Arguments:

- first: camera id used in simulator packets (`1`)
- second: main stream TCP port (`9300`)

The simulator serves:

- main stream: 1280x720 H.264 + audio on port 9300
- sub stream: 640x360 H.264 + audio on port 9301

3. In Main Server add:

- Name: `Sim1`
- Host: `127.0.0.1`
- Port: `9300`
- Transport: `TCP`

4. Click **Start All**.
5. Start `CMSClient`, load cameras, select `Sim1`, and open live view.
6. After a recording file is closed, start Detect Server to analyze it.

To simulate more cameras, run more simulator processes on different ports, for example `CMSCameraSim.exe 2 9310`.

## Recording

- Only the **main** stream is recorded.
- Video and audio packets from the main stream are stored together.
- Each GOP is encrypted with AES-256-GCM.
- Split time is configurable in the Main Server window.
- When the split time is reached, the current GOP is finished first.
- A file always starts on an I picture and ends on the last picture of a GOP.

File layout:

```text
D:\CMS\Recordings\cam001\20261223\cam001_20261223_143015_123.cmsr
```

A closed file is inserted into `recordings` with `analyzed=0`. Detect Server sets `analyzed=1` after a successful pass.

The detect server currently decrypts with the default record password `cms-record-key`. Keep that password unless both programs are updated together.

## Streaming

- Clients connect to Main Server port `9200`.
- The client sends camera id and requested stream type.
- Main Server sends the requested main or sub stream.
- Recording always uses main stream, independent of what clients request.
- Live delay target is at least 400 ms and at most 500 ms.
- If a client falls behind 500 ms, the server skips forward to the next keyframe.

## Detection and tracking

For each pending recording:

1. Open and decrypt GOP chunks.
2. Decode H.264/H.265 frames with Media Foundation.
3. Run YOLO26s on sampled frames.
4. For every `person` box, crop and run OSNet.
5. Match the embedding against the `persons` table, or insert a new person.
6. Track objects with IoU association.
7. Save detections and tubes to MySQL.

A tube contains:

- track id
- class id and class name
- start and end timestamps
- box samples over time
- person id and embedding when the class is person

## Troubleshooting

**Solution does not build**

- Confirm the v143 toolset and Windows SDK are installed.
- Build `CMS.sln`, not a single `.vcxproj` from a random working directory.
- Use `x64`, not `Win32`.

**MySQL connect fails**

- Check IP, port, user, and password.
- Allow the MySQL port through the firewall.
- If the account uses `caching_sha2_password` and login still fails, create a `mysql_native_password` user.

**Main Server starts but no recording files appear**

- Confirm **Start All** was clicked after cameras were added.
- Confirm the record folder exists and is writable.
- For the simulator, use transport `TCP` and port `9300`.
- Recording starts on the first main-stream keyframe.

**Client cannot open live view**

- Main Server must be running and **Start All** must have been clicked, because that starts the stream listener on port 9200.
- Select a camera in the client list first.
- Check server host and stream port.

**Detect Server cannot load models**

- Put `yolo26s.onnx` and `osnet_x1_0.onnx` in `models\` next to the executable, or enter a full path.
- Keep `onnxruntime.dll` in the same folder as `CMSDetectServer.exe`.

**GPU checkbox does nothing useful**

- GPU mode needs an NVIDIA GPU, CUDA, and `onnxruntime_providers_cuda.dll`.
- If CUDA is unavailable, Detect Server logs a warning and continues on CPU.

**Detect Server finds no work**

- Recordings appear in MySQL only after a file is closed.
- Lower the split time, for example to 30 seconds, while testing.
- Confirm Main Server connected to MySQL before recording, otherwise file rows are not inserted.

## Notes

- This solution is a working CMS skeleton for capture, record, stream, detect, track, and re-id.
- Camera capacity depends on CPU, disk, and network. The main server is written to manage 120 or more camera sessions.
- Run the GUI programs from `bin\x64\Release` so relative model paths and copied DLLs resolve correctly.

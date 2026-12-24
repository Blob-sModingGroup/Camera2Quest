# 📷 Camera2 (Quest)

Unofficial Quest port of Camera2 for Beat Saber

![Platform](https://img.shields.io/badge/platform-Meta_Quest-black?style=for-the-badge)

![Modloader](https://img.shields.io/badge/modloader-Scotland2-green?style=for-the-badge)

![Language](https://img.shields.io/badge/language-C%2B%2B-purple?style=for-the-badge)

![Status](https://img.shields.io/badge/status-Tested%20but%20Incomplete-orange?style=for-the-badge)

*Bringing customizable cameras, advanced camera controls and remote streaming to Beat Saber on Meta Quest.*

### Creator: Lars27110

---

### 📋 Project Information

| Property | Value |
|---|---|
| Project | Camera2 (Quest) |
| Platform | Meta Quest |
| Game | Beat Saber |
| Modloader | Scotland2 |
| Language | C++ |
| Creator | Lars27110 |
| Status | Compiled & Tested |

---

## ✨ Features

### 📷 Camera System

- First-person cameras.
- Attached cameras.
- Freely positionable cameras.
- Customizable Field of View (FOV).
- Adjustable resolution.
- Anti-aliasing settings.
- Configurable FPS.
- Multiple camera support.

### 🎥 Camera Controls

- Position smoothing.
- Rotation smoothing.
- Wall visibility.
- Note visibility.
- Debris visibility.
- Interface visibility.
- Saber visibility.

### 🌐 Web Interface

Camera2 Quest includes a built-in HTTP server for remote camera management and live viewing.

- View individual camera feeds.
- Add and remove cameras.
- Remote camera management.
- MJPEG streaming.
- Authentication token protection.
- OBS-compatible camera streams.

Camera images are only encoded while a browser is watching the corresponding stream.

### 🎮 Gameplay Support

- 360° map camera tracking.
- 90° map camera tracking.
- Noodle Extensions track following.
- Custom movement scripts.
- Camera scene management.

---

## 🔨 Build

| Command / File | Description |
|---|---|
| `qpm ndk resolve` | Resolves the Android NDK configuration |
| `qpm s build` | Compiles the Quest project |
| `qpm.json` | Project and dependency configuration |
| `build/` | Build output directory |

### Dependencies

| Dependency | Description |
|---|---|
| `beatsaber-hook` | Beat Saber hooks and mod functionality |
| `bs-cordl` | Generated Beat Saber and Unity bindings |
| `BSML` | In-game settings interface |
| Android NDK | Native Android compilation |

---

## 📂 Project Structure

| File / Directory | Role |
|---|---|
| `include/` | Header files and declarations |
| `src/game/` | Beat Saber integration, hooks, cameras and rendering |
| `src/` | Main implementation and supporting components |
| `tests/` | Portable PC-side tests |
| `qpm.json` | QPM project configuration |
| `README.md` | Project documentation |

---

## 🌐 Web Streaming

Camera2 Quest hosts a web interface directly on the headset.

Default address:

```text
http://<QUEST_IP>:8080
```

### MJPEG Streams

Individual cameras expose their own MJPEG streams.

```text
http://<QUEST_IP>:8080/stream/<camera>.mjpg?t=<token>
```

### OBS Integration

Camera feeds can be viewed externally through OBS.

1. Connect your PC and Quest to the same network.
2. Open the Camera2 web interface.
3. Copy the desired camera stream URL.
4. Add a Browser Source in OBS.
5. Paste the stream URL.

**Note:** The Quest browser can also be opened through:

`Mod Settings → Camera2 → Open in the Quest browser`

Opening the browser puts Beat Saber in the background. Use an external device to watch the feeds during gameplay.

---

## ⚙️ Configuration

Camera2 Quest supports existing PC Camera2 configuration files.

| File | Description |
|---|---|
| `Cameras/*.json` | Individual camera configurations |
| `Scenes.json` | Camera scene configurations |
| `Quest.json` | Quest-specific settings |

Existing PC camera and scene configurations can be reused directly.

Unsupported configuration keys are preserved when files are rewritten.

### Quest Performance Settings

Default settings:

| Setting | Default |
|---|---:|
| Maximum camera FPS | 30 |
| Maximum camera width | 1280 px |
| Web server port | 8080 |

Values can be adjusted through `Quest.json`.

---

## 🚫 Not Ported

The following PC features are not available in this Quest port:

- Desktop camera window.
- Drag-and-drop camera positioning.
- Original PC transparency shaders.
- Replay functionality.
- Multiplayer functionality.
- FPFC mode.
- VMC / OSC integration.
- Controller-based camera movement.

Transparency shaders require bundles compiled specifically for Quest and have not been ported.

---

## ⚠️ Performance Information

Each active camera renders the entire scene independently.

Using multiple cameras can therefore increase GPU workload and affect performance.

To reduce the impact:

- Camera FPS is limited to 30 by default.
- Camera width is limited to 1280 pixels by default.
- MJPEG encoding only occurs when a browser is watching.

Adjust these settings according to your headset's performance.

---

## 🧪 Testing

The project includes PC-side tests for components that do not depend on Beat Saber or Unity.

Tested components include:

- JSON reading and writing.
- Configuration transformations.
- Smoothing algorithms.
- 360° camera functionality.
- Movement scripts.
- Scene management.
- Web server functionality.

Tests have been executed with AddressSanitizer (ASan) and UndefinedBehaviorSanitizer (UBSan).

Run the test suite:

```bash
tests/run.sh
```

---

## 💾 Data & Storage

Camera2 Quest uses JSON configuration files to store camera and scene information.

Camera configurations:

```text
Cameras/*.json
```

Scene configurations:

```text
Scenes.json
```

Quest-specific configuration:

```text
Quest.json
```

---

## ⚠️ Important Information

- This mod was made with the help of ClaudeAI.
- This is an unofficial Quest port of Camera2.
- PC configuration compatibility is supported.
- Multiple active cameras can affect headset performance.
- Please report bugs and compatibility issues in the repository's Issues section.
- Contributions and improvements are welcome.

---

## 💖 Credits

Original PC Mod: [Camera2](https://github.com/kinsi55/CS_BeatSaber_Camera2)

Quest Port: [Lars27110](https://github.com/Lars27110)

AI Assistance: [ClaudeAI](https://claude.ai)

---

**Camera2 (Quest) — Bringing customizable cameras to Beat Saber on Meta Quest.**

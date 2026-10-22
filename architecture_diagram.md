# ColourBot Architecture

ColourBot is a high-performance, color-based aiming assistant. It captures screen data in real-time, detects designated target colors (either via CPU or GPU), calculates the necessary mouse movements, and injects hardware-level inputs using the Interception driver.

## High-Level Architecture

```mermaid
flowchart TD
    subgraph UI ["User Interface (ImGui + DirectX 9)"]
        A1[ImGui Menu] -->|Update config| C(Configuration System)
        A1 -->|Display stats/toggles| A1
    end

    subgraph Capture ["Screen Capture Module"]
        D1[DXGI Desktop Duplication]
        D2[GDI Fallback]
        D1 -.->|If unavailable| D2
        D1 -->|Capture Frame| F(Pixel Buffer / Texture)
        D2 -->|Capture Frame| F
    end

    subgraph Detection ["Color Detection Module"]
        F --> G1{Is GPU Fast enabled?}
        G1 -- Yes --> G2[GpuColorDetectorDx12 <br/> Compute Shader]
        G1 -- No --> G3[CpuDetector <br/> CustomPriority, FirstColor, SingleTarget]
        G2 -.->|Fallback| G3
        G2 -->|Target Coords| H(Targeting Math)
        G3 -->|Target Coords| H
    end

    subgraph Input ["Input Injection Module"]
        H --> I1[Calculate Delta X/Y <br/> Recoil Control / Flick Aim]
        I1 --> I2[Interception Driver]
        I2 --> I3[Hardware Mouse Movement]
    end

    C -.->|Settings| Detection
    C -.->|Settings| Input
    C -.->|Settings| Capture
```

## Main Components & Workflow

### 1. Configuration & UI (`ConfigIO.cpp`, ImGui)
- **Role**: Manages user settings, colors to track, detection modes, and input settings (speed, recoil control, flick aim).
- **How it works**: Uses an ImGui overlay rendered with DirectX 9 (`main.cpp`). `ConfigIO` loads and saves these settings to `config.txt` to persist across sessions.

### 2. Screen Capture (`main.cpp`)
- **Role**: Rapidly grabs the current screen state to analyze.
- **How it works**: Primarily attempts to use **DXGI Desktop Duplication** for zero-latency screen capturing directly from the GPU. If DXGI fails or is unsupported, it falls back to a standard Windows **GDI `BitBlt`** capture. The captured frame is stored in a DirectX texture/buffer.

### 3. Color Detection Pipeline (`CpuDetector.cpp`, `GpuColorDetector.cpp`)
- **Role**: Scans the pixel buffer for enemies based on designated color bounds.
- **How it works**:

  - **CPU Modes**: Maps the DirectX texture to CPU memory and scans pixels. It supports various algorithms:
    - `FirstColor`: A fast, naïve approach that iterates through the bounding box pixels and returns the coordinate of the very first pixel that matches the target color.
    - `CustomPriority`: Iterates through the bounding box and collects *all* matching pixels. It then groups nearby pixels (to treat them as a single enemy body) and sorts them based on distance to the crosshair, prioritizing the closest viable target.
    - `SingleTargetPriority`: Acts like an object tracker. After acquiring a target using the `CustomPriority` method, it drastically reduces the scanning bounds in subsequent frames to only a small box around the last known target location. This saves significant CPU cycles.
  - **GPU Mode**: `GpuColorDetectorDx12` uses a DirectX 12 Compute Shader pipeline to process the frame directly on the GPU, avoiding the latency and overhead of copying large textures to CPU memory.
    - **Compute Pipeline**: It employs a highly optimized, three-stage reduction compute shader architecture:
      1. **Stage 1 (Scan & Wave Reduction)**: Dispatches a grid of `16x16` thread groups. Each thread samples a pixel, performs the color check (`IsPurple`), and calculates a distance score to the crosshair. Using DirectX 12 Wave Intrinsics (e.g., `WaveActiveMin`), the threads within a wave collaborate to find the best candidate without atomic locks, writing the wave's best result to a structured buffer.
      2. **Stage 2 (Group Reduction)**: A second compute shader takes the wave results and further reduces them to find the best candidate per thread group.
      3. **Stage 3 (Final Reduction)**: A final compute shader processes the stage 2 results to determine the single best global target.
    - The CPU simply maps the final 16-byte result buffer, containing the absolute best target coordinate, ensuring maximum performance.

### 4. Targeting & Math
- **Role**: Translates pixel differences into actual 3D game engine movements.
- **How it works**: Based on the detected target, `GetCoordsX` and `GetCoordsY` calculate the needed angle changes. It scales this based on a configured "full 360" turn distance. It also applies modifiers like:
  - **Recoil Control**: Offsets the Y-axis targeting gradually over time when the user holds the left mouse button.
  - **Flick Aim**: Forces an immediate snap to the target instead of smooth tracking.

### 5. Input Injection (`interception`)
- **Role**: Simulates mouse movement indistinguishable from hardware.
- **How it works**: Uses the **Interception** driver (`interception_send`), which injects mouse stroke events at the kernel level. This avoids common API detection (like `mouse_event` or `SendInput`) and ensures the game treats the movements as genuine physical mouse inputs.

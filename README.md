# Path Tracing

A real-time, interactive GPU path tracer written in C++ and GLSL, with a built-in scene editor. Load OBJ models, move lights and objects around, and watch the image converge.

It runs on [GLIM](https://github.com/Krishiv00/GLIM), an OpenGL framework I also wrote, so it doubles as a real application of that framework.

## Features

- **Two renderers, switchable at runtime:** a fast rasterizer for editing and a progressive path tracer for the final image.
- **Scene editor:** mouse picking, move / rotate / scale gizmos, orbit, zoom and focus.
- **Drag and drop OBJ loading** with MTL materials, including emissive surfaces that act as lights.
- **Triangles and analytic spheres** in the same scene.
- **Procedural sky** that can be turned off to light the scene with emitters only.

## Rendering

The path tracer runs in a fragment shader over a full-screen triangle, with scene data in shader storage buffers.

- **Next event estimation:** diffuse surfaces sample a light directly at each bounce.
- **Multiple importance sampling:** light samples and bounce samples are combined with the power heuristic.
- **Power-weighted light selection:** lights are chosen in proportion to the power they emit, using a binary search over a cumulative distribution.
- **Solid angle sampling for sphere lights:** only the cone the sphere covers is sampled.
- **Russian roulette:** paths that contribute little are ended early, without biasing the result.
- **Materials:** Lambertian diffuse and mirror reflection, mixed stochastically by roughness.

## Acceleration structure

The scene uses a **two-level BVH**:

- Each model has its own tree in local space, built once when it is loaded.
- A small top-level tree over model instances and spheres is rebuilt when objects change.

Moving, rotating or scaling a model therefore never rebuilds its triangle tree. Rays are transformed into the model's local space instead.

The builder uses a **binned surface area heuristic** (16 bins), falls back to median splits in very deep branches and builds large subtrees on multiple threads.

## Optimisations

| Technique | What it saves |
|---|---|
| Two-level BVH | Triangle trees are not rebuilt when a model is transformed |
| Leaf primitives reordered to be contiguous | Leaves are a start and a count, with no index buffer |
| Triangles stored as a vertex and two edges | Edges are not recomputed for every intersection test |
| Partial buffer updates | Unchanged triangle data is not uploaded again |
| Cached meshes and instanced spheres in the rasterizer | Fewer uploads and draw calls |
| Cached bounds, computed by searching the BVH | The editor avoids visiting every vertex each frame |

I used AI to analyse the code and point out inefficiencies, then improved them over several passes.

## Controls

The program starts in the rasterizer with the mouse captured. Press `Tab` to release the cursor and edit the scene.

| Input | Action |
|---|---|
| `W` `A` `S` `D`, `Space`, `Left Shift` | Move the camera |
| Mouse | Look around (while captured) |
| `Tab` | Capture or release the mouse |
| `Ctrl` + `1` / `Ctrl` + `2` | Rasterizer / path tracer |
| `Ctrl` + `3` | Toggle the sky |
| Left click | Select an object or drag a gizmo |
| `Ctrl` + click | Select and focus |
| `E` / `Ctrl` + `E` | Select the next object / and focus it |
| `1` `2` `3` | Move / rotate / scale tool |
| `Ctrl` while scaling | Scale from the centre |
| Arrow keys, `Page Up`, `Page Down` | Move the selected object |
| `Delete` | Delete the selected object |
| Right drag | Orbit |
| Scroll wheel | Zoom, or move forward while captured |
| Drop `.obj` files on the window | Load models |
| `F11` / `Esc` | Fullscreen / quit |

## Building

**Requirements:** Windows, MinGW-w64 (GCC 11 or newer), GNU make, CMake 3.18+ and a GPU with OpenGL 4.6.

1. Set up GLIM by following its [installation guide](https://krishiv00.github.io/GLIM/installation/).
2. In this project's folder, run:

```bash
make
```

Run the program from the project folder, because shaders are loaded from `Resources/`.

## Current limitations

- No anti-aliasing: primary rays are not jittered.
- No tone mapping or gamma correction.
- Materials use colour values only, without textures.

<div align="center">

# Path Tracing

**A real-time GPU path tracer with a built-in scene editor.**

![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![OpenGL](https://img.shields.io/badge/OpenGL-4.6-5586A4?logo=opengl&logoColor=white)
![GLSL](https://img.shields.io/badge/GLSL-compute-8A2BE2)
![Platform](https://img.shields.io/badge/platform-Windows-0078D6?logo=windows&logoColor=white)

<br>

<img src="docs/example.webp" alt="A path traced scene of many 3D models placed on a pedestal" width="85%">

<br>

[Features](#features) · [Rendering](#rendering) · [Materials](#materials) · [Importing models](#importing-models) · [Controls](#controls) · [Building](#building) · [Limitations](#limitations)

</div>

---

Built on [GLIM](https://github.com/Krishiv00/GLIM), an OpenGL framework I also wrote.

## Features

- A rasterizer for editing and a progressive path tracer for the final image, switchable at runtime.
- Mouse picking with move, rotate and scale gizmos, plus orbit, zoom and focus.
- Drag and drop OBJ loading with MTL materials, smooth normals and textures. Emissive surfaces become lights.
- A physically based material model: metals, plastics, rough and polished glass, and emitters.
- Triangle meshes and analytic spheres (spheres are added in code through `Scene::Spheres`).
- Procedural sky, or emitter-only lighting with the sky off.

## Rendering

The tracer is a compute shader (`trace.comp`) that accumulates into a storage buffer. A fragment shader then draws that buffer.

- **Progressive:** one jittered sample per pixel per frame, up to 4096. Any edit restarts accumulation and drops from 6 bounces to 3 until the scene has been still for 0.1 seconds.
- **Lighting:** next event estimation with multiple importance sampling. The light sample and the bounce sample evaluate the same BSDF, so the MIS weights use the real pdf of every lobe. Light picking is weighted by power, distance and orientation (power only above 16 emitters), spheres are sampled by solid angle, and Russian roulette ends weak paths.
- **Shading normals:** interpolated vertex normals and tangent space normal maps shade the surface. The geometric normal decides which side a ray is on and where it leaves, which avoids light leaks. Models built in code without vertex normals fall back to flat shading.
- **Acceleration:** a two-level BVH, with one tree per model built once and a small top-level tree rebuilt on change, so transforming a model never rebuilds its triangles. It uses a binned SAH builder, multithreading for large trees, and packed 64-byte nodes holding both child boxes.
- **Rasterizer preview:** shows base colors, textures, normal maps, smooth shading, roughness and metallic highlights, and blended glass. It is lit by the emitters and the sky, with no shadows, bounce light, reflections or refraction. See [Materials](#materials) for what the path tracer adds.

I used AI to find inefficiencies in the code, then improved them over several passes.

## Materials

Every surface uses one BSDF built from three lobes. Each bounce picks a lobe at random, then evaluates the full mix for the weight and pdf.

| Lobe | Model |
|---|---|
| Diffuse | Lambert, scaled by one minus the Fresnel reflectance at the view angle. Absent for metals and fully transmissive materials. |
| Reflection | GGX microfacet with visible-normal sampling, height-correlated Smith masking and Schlick Fresnel. |
| Transmission | Rough dielectric refraction (Walter et al. 2007) with the same GGX sampling. Past the critical angle everything reflects. |

| Parameter | Meaning |
|---|---|
| `Color` | Base color. Tints metals and diffuse, and tints transmitted light. For emitters it is the emission color. |
| `Roughness` | Perceptual roughness, with GGX alpha equal to roughness squared. Alpha is floored at 0.002, so a mirror is very slightly blurred. |
| `Metallic` | Blends from a dielectric to a metal. A metal's F0 is the base color and it has no diffuse. |
| `Transmission` | Share of the dielectric part that refracts instead of scattering diffusely. 1 is clear glass. |
| `Ior` | Index of refraction. Sets refraction and the dielectric F0, `((ior - 1) / (ior + 1))²`, which is 0.04 at 1.5. |
| `Emission` | Light emitted, multiplied by `Color`. |
| Maps | Diffuse, roughness, metallic and normal textures. Roughness and metallic maps multiply the scalar value. |

Notes on the glass model:

- Shadow rays are blocked by glass, so light through a glass object reaches diffuse surfaces by bounce sampling only. Caustics are noisy and take many samples to settle.
- The radiance scaling by the squared IOR ratio is left out. It cancels for paths that enter and leave a medium.
- Transmission needs closed meshes with outward vertex normals, or analytic spheres, so the renderer can tell entering from leaving.

## Importing models

Drop `.obj` files into the window. Materials come from the MTL file next to each model:

| MTL | Becomes |
|---|---|
| `Kd` | Base color. If it is black and the material has a diffuse map or is transparent, it becomes white. |
| `Ke` | Emission. The color is normalized and the strength is its largest channel times 10. An emitter ignores its diffuse map. |
| `d` / `Tr` | `Transmission`, equal to one minus the opacity. |
| `Ni` | `Ior`, or 1.5 when it is 1 or less. |
| `Pr` | `Roughness`. |
| `Ns` | `Roughness` when `Pr` is missing, as `1 - sqrt(Ns / 1000)`, the same mapping Blender uses. A material with a roughness map and no `Pr` uses the map at full strength. |
| `Pm` | `Metallic`, 0 when missing. A material with a metallic map and no `Pm` uses the map at full strength. |
| `map_Kd` | Diffuse texture, treated as sRGB. |
| `map_Pr` / `map_Pm` | Roughness and metallic textures, read from the red channel. |
| `norm`, or `map_Bump` / `bump` | Tangent space normal map. A bump map is only used when its pixels look like a normal map, so grayscale height maps are skipped. |

Textures:

- Paths are looked up next to the model. If a file is missing, the loader searches the model's folder and subfolders for the same filename, ignoring case, and accepts another image format with the same name. A texture that cannot be found or read prints a `[TEXTURE WARNING]` to the console and is skipped.
- Formats are whatever GLIM loads: PNG, JPG, BMP and TGA.
- All textures are resampled into one 1024 by 1024 RGBA array. Larger images are downsampled and smaller ones are upscaled.

> **Check your `Pm` and `Pr` values.** Some exporters write `Pm 1` and `Pr 1` for every material, which are the glTF defaults and not real values. Read literally, that makes the whole model a fully rough metal, which renders dark and flat. If a model looks wrong, set `Pm 0` and a roughness you like in its MTL file.

## Controls

The program starts with the mouse captured. Press `Tab` to release it and edit.

| Input | Action |
|---|---|
| `W` `A` `S` `D`, `Space`, `Left Shift` | Move the camera |
| `Tab` | Capture or release the mouse |
| `Ctrl` + `1` / `2` | Rasterizer / path tracer |
| `Ctrl` + `3` | Toggle the sky |
| Left click | Select or drag a gizmo |
| `Ctrl` + click | Select and focus |
| `E` / `Ctrl` + `E` | Next object / and focus it |
| `1` `2` `3` | Move / rotate / scale tool |
| `Ctrl` while scaling | Scale from the centre |
| Arrow keys, `Page Up`, `Page Down` | Nudge the selection |
| `Delete` | Delete the selection |
| Right drag | Orbit the selection |
| Scroll | Zoom (move forward while captured) |
| Drop `.obj` files | Load models |
| `F11` / `Esc` | Fullscreen / quit |

Editing keys only work while the mouse is released.

## Building

**Requirements:** Windows, MinGW-w64 (GCC 11+), GNU make, CMake 3.18+ and a GPU with OpenGL 4.6.

1. Set up GLIM with its [installation guide](https://krishiv00.github.io/GLIM/installation/).
2. Run `make` in this folder, then launch from here so `Resources/` is found.

## Limitations

- No tone mapping or gamma correction. Output is linear.
- Single-scattering GGX, so very rough metals come out slightly dark.
- Emission maps and opacity (cutout) maps are not supported. Emitters use a single color.
- Textures have no mipmaps and are capped at 1024 by 1024. Distant textures alias until enough samples accumulate.
- Glass casts no clear shadows or caustics from light sampling, as described above. The radiance scaling of refraction is also left out.
- The rasterizer preview is an approximation. It has no shadows, global illumination, reflections or refraction, and overlapping glass objects are not sorted.

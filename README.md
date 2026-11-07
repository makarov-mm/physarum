# Physarum 3D — Slime-Mould Networks

[![GitHub Sponsors](https://img.shields.io/github/sponsors/makarov-mm?style=flat&logo=github)](https://github.com/sponsors/makarov-mm)
[![License](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
![C++](https://img.shields.io/badge/C%2B%2B-00599C)
![OpenGL](https://img.shields.io/badge/OpenGL-5586A4?logo=opengl&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-0078D6?logo=windows&logoColor=white)
[![LinkedIn](https://img.shields.io/badge/LinkedIn-0A66C2?logo=linkedin&logoColor=white)](https://www.linkedin.com/in/makarov-mm/)
[![Threads](https://img.shields.io/badge/Threads-000000?logo=threads&logoColor=white)](https://www.threads.net/@m.m.makarov)
[![Instagram](https://img.shields.io/badge/Instagram-E4405F?logo=instagram&logoColor=white)](https://www.instagram.com/m.m.makarov/)

A real-time 3D simulation of *Physarum polycephalum* — the slime mould famous
for growing optimal transport networks — written from scratch in C++ with a
native Win32 + OpenGL viewer. Millions of agents lay down and follow a chemical
trail; out of three tiny local rules a living web of veins self-assembles and
fills the volume. The trail field is drawn with a **volumetric ray-marcher** so
you fly through a glowing 3D network, not a flat slice.

## Screenshot
![Screenshot](screenshot1.png)  

## Highlights

- **Agent-based Physarum in 3D** (Jones' model) — each of ~1.2 million agents
  senses the trail ahead through a cone of sensors, steers toward the strongest
  scent, moves, and deposits a little trail. The field diffuses and decays, and
  reticulated transport networks emerge with no global planning.
- **Volumetric rendering** — the trail field is uploaded to a 3D texture every
  frame and ray-marched in a fragment shader with front-to-back compositing, a
  teal→cyan→white transfer function, auto-exposure, and **gradient-based
  shading** that turns the veins into lit 3D tubes. Ray-start jitter removes
  slice banding.
- **Points mode** — a fallback/compare view that draws the agents themselves as
  additive sprites.
- **Built for scale** — the field update and agent step run across all cores
  with a hand-rolled `std::thread` pool; every few steps the agents are sorted by
  position so the sensing stays cache-friendly. The result doesn't depend on the
  number of threads. The grid is toroidal, so networks wrap seamlessly and fill
  space.
- **On-screen HUD** — live FPS, current settings, and the key legend, drawn with
  an embedded bitmap font (no GDI, no external font files).
- **Zero dependencies** — links only `opengl32`, `gdi32`, `user32` from the
  Windows SDK. Modern GL entry points are resolved at runtime.

## Build & run

1. Open `PhysarumViewer.slnx` in **Visual Studio 2026**.
2. Select **Release | x64**.
3. Run with **Ctrl+F5** (Release — Debug is far too slow for ~1.2M agents plus a
   per-frame volume ray-march).

Run the viewer on a machine with real GPU drivers (OpenGL 3.3+); it will not work
over Remote Desktop. With Visual Studio 2022, right-click the solution →
*Retarget solution* to use its **v143** toolset.

There is no CMake build here; the viewer is Windows-only by design (native
Win32 windowing + WGL context). The simulation core (`physarum`, `field3d`,
`thread_pool`) is plain standard C++ and also compiles on Linux/macOS.

## Controls

| Input | Action |
| --- | --- |
| Left-drag | Orbit the camera |
| Mouse wheel | Zoom |
| `V` / `P` | Volume / points mode |
| `L` | Shading on / off (volume) |
| `[` / `]` | Exposure (volume) |
| `-` / `=` (or `+`) | Ray steps — quality vs. speed (volume) |
| `Space` | Pause / resume |
| `Up` / `Down` | Simulation speed (substeps per frame) |
| `H` | Hide / show the on-screen UI (clean view for screenshots) |
| `R` | Reset |
| `Esc` | Quit |

If the volume looks too dark or washed out, nudge exposure with `[` and `]`.
If it runs slowly, drop the ray-step count with `-` (default 96); integrated
GPUs prefer ~48–64, a discrete GPU handles 128–192 easily.

## How it works

### The agents

Each agent has a position and a heading in continuous 3D space. Every step it:

1. **Senses** the trail field at a small cone of points ahead (one forward
   sensor plus four around it).
2. **Steers** toward whichever sensor reads the strongest trail, with a little
   random wobble; if there's nothing to follow, it wanders.
3. **Moves** forward and wraps around the toroidal domain.
4. **Deposits** a fixed amount of trail at its new position.

After every agent has moved, the deposits are added and the whole field is
**diffused** (a separable binomial blur) and **decayed** (multiplied by a
factor < 1). Diffusion spreads the scent so trails attract nearby agents; decay
keeps strong, well-travelled paths and lets unused ones fade. That feedback loop
is the entire mechanism — the optimal-looking network is emergent.

A note from building this: seeding the agents in a shell collapses everything to
a blob. Seeding them **uniformly through the volume** is what produces the
space-filling vein network.

### Rendering

The trail field is a `G³` scalar grid (default 128³). Whenever it changes it's
pushed to a single-channel, repeating 3D texture, and the viewer draws one
fullscreen triangle; the fragment shader reconstructs a camera ray per pixel,
intersects it with the domain box (slab test), and marches front-to-back
accumulating colour and opacity. Density drives a teal→cyan→white transfer
function. Where the field is dense enough, a central-difference gradient gives a
surface normal and the sample is lit (diffuse + rim), so the veins look like
glossy tubes instead of flat fog. Exposure auto-scales to the current field
maximum.

## Tuning

The behaviour lives in `PhysarumParams` (`src/physarum.hpp`):

| Field | Meaning |
| --- | --- |
| `grid`, `agents` | Field resolution (128) and agent count (1.2M) |
| `sensorAngle`, `sensorDist` | How wide and how far ahead agents look |
| `turnRate` | How hard they steer toward the trail |
| `stepSize` | Move distance per step |
| `deposit` | Trail dropped per agent per step |
| `decay` | Trail fade (lower = sharper, thinner veins) |

## Project layout

```
PhysarumViewer.slnx      VS 2026 solution
PhysarumViewer.vcxproj   the viewer
src/
  vec3.hpp             3D vector maths
  mat4.hpp             matrices + orbit camera
  thread_pool.hpp      worker threads for the parallel loops
  field3d.hpp/.cpp     toroidal trail field (sample, deposit, diffuse+decay)
  physarum.hpp/.cpp    agents: sense / steer / move / deposit, multi-threaded
  gl_api.hpp/.cpp      the OpenGL 3.3 functions, loaded at run time
  renderer.hpp/.cpp    volume ray-march, points, HUD
  viewer_win32.cpp     native Win32 + WGL window, input and main loop
  font_atlas.hpp       embedded bitmap font for the HUD
```

## Technical notes

- **Native Win32 + WGL** — the window, input loop and an OpenGL 3.3 core profile
  context are all set up by hand; there is no GLFW/GLAD/GLEW. GL functions are
  loaded at runtime via `wglGetProcAddress`.
- **C++23** (`/std:c++latest`), no third-party dependencies.
- The work scales across cores with a hand-rolled thread pool.
- Per-monitor DPI aware: the window and the HUD follow the display scale.

## License

MIT License

Copyright (c) 2026 Mykhailo Makarov

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Support

If you found this project interesting or useful, you can support my work:

[![GitHub Sponsors](https://img.shields.io/github/sponsors/makarov-mm?style=flat&logo=github)](https://github.com/sponsors/makarov-mm)

# Libraries

## Standard library (v1)
- Core: strings, lists, key-value maps, math.
- Everyday: files, processes, time, random numbers.
- Internet and networking: v2.

## Optional official libraries
| Area | Build on | First milestone |
| --- | --- | --- |
| Window and input | SDL3 | Window, keys, mouse, touch |
| Graphics | SDL3 GPU API | Shapes, sprites, text, then 3D |
| UI | Dear ImGui (cimgui) | Buttons, sliders, panels |
| Sound | miniaudio | Sounds and music |
| 2D physics | Box2D | Falling and colliding boxes |
| 3D physics (later) | Jolt Physics (C wrapper) | Rigid bodies |

Wrap proven libraries behind a safe Y# API, and check each license. Dear ImGui suits tools; polished app UI needs its own toolkit later.

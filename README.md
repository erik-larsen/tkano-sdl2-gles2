# RigidBody 1.06, reconstructed

![screenshot](media/screenshot.png)

This is a reconstruction of *RigidBody* 1.06, Tomohide Kano's real-time rigid
body simulation demo from 2000, as portable C running natively on Mac, Linux,
and Windows, and in the browser via WebGL.

The original is a single Win32 executable (`original-binary/RigidBody.exe`,
MSVC6, no symbols) implementing the volumetric penalty method from Kano's
paper [*Real-time Rigid Body Simulation Based on Volumetric Penalty
Method*](original-screenshots/real-time-rigid-body-simulation-based-on-volumetric-penalty-dg1qinfqfo.pdf).
It was reverse-engineered from the binary — physics constants, scene layouts,
camera behavior, and rendering exactly as shipped — and rewritten as five C
files on a GLUT host.  See [Implementation](#implementation) for how, and
[web/compare.html](web/compare.html) for side-by-side screenshots of the
original versus the reconstruction.

The port runs on a stack chosen for portability to both native and web
targets: [freeglut-sdl2-ogles2](https://github.com/sgi-demos/freeglut-sdl2-ogles2)
(GLUT on SDL2/GLES2) + [gl4es](https://github.com/ptitSeb/gl4es) (OpenGL 1.x
over GLES2) + GLU-ES, with GLES2 provided natively by ANGLE and in the
browser by WebGL.

Goals:

- Preserve a small, well-crafted piece of physics-demo history in buildable,
  readable source form, faithful to the original binary.

- Enable cross-platform native builds on Mac, Windows, and Linux, and a WebGL
  build via Emscripten, from one Makefile.

- Document the reverse-engineering method thoroughly enough to reproduce it
  on similar binaries ([re/REVERSE_ENGINEERING.md](re/REVERSE_ENGINEERING.md)).

## Demo

Eleven scenes: billiards, stacks, rail and balls, linked rings, dominoes, and
more.  Fling the cue ball at things, grab and throw individual bodies, orbit
the camera, and toggle environment mapping and stencil shadows.

Controls:
```
Fling cue:     Left mouse drag (along ground), middle drag (vertical)
Follow body:   '0'-'9' keys ('-' follows the cue, 'F' toggles follow)
Orbit camera:  Arrow keys
Zoom:          ',' / '.' keys (or '<' / '>', or Home / End)
Next scene:    'N' or F1 key (F2 previous)
Reset:         'R' key (scene + view; F3 resets the scene only)
Scatter:       F4 key (F5 add ball, F6 remove ball)
Pause / step:  'P' key / Space
Env mapping:   'E' key
Shadows:       'H' key
Menu:          Right mouse button
Quit:          'ESC' key
```

## Building and Running

`make` builds everything: the native app and the web (Emscripten) target.
`make clean` cleans both. The web target is skipped with a notice if the
Emscripten SDK is not installed, so the native workflow works on its own —
see [Web (Emscripten)](#web-emscripten) for the web setup.

All third-party headers and prebuilt libraries (freeglut, gl4es, GLU-ES,
ANGLE) are vendored under [deps/](deps/README.md), so the only external
requirement for a native build is SDL2.

### Mac

Install [Homebrew](https://brew.sh/) if you don't have it, then SDL2:
```bash
brew install sdl2
```

Build and run:
```bash
git clone https://github.com/erik-larsen/tkano-rigid-body-sdl2-gles2.git
cd tkano-rigid-body-sdl2-gles2
make
make run
```

(`make run` runs `./bin-mac-arm64/rigidbody` from the repo root so the
`.bmp` textures resolve.)

### Linux

```bash
sudo apt update
sudo apt install build-essential libsdl2-dev
```

The vendored ANGLE libraries are mac-arm64 only; on Linux GLES2/EGL come from
the system (Mesa) instead:
```bash
make GLES_LIBS_PATH=/usr/lib/x86_64-linux-gnu
make run
```

### Windows

From an MSYS2 CLANG64 shell (see [hello-vt](https://github.com/erik-larsen/hello-vt#windows)
for MSYS2 setup), install SDL2 with `pacman -S mingw-w64-clang-x86_64-SDL2`,
point `GLES_LIBS_PATH` at a directory containing ANGLE's `libGLESv2.dll` and
`libEGL.dll` (e.g. copied from Chrome or Edge), then `make`.

### Web (Emscripten)

Install and activate the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html):

```
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh
```

Then build and serve:

```
make web
python3 -m http.server -d web
```

and open http://localhost:8000/rigidbody.html in your browser.

`make web` (also part of plain `make`) uses `emcc` from `PATH` if the SDK is
activated; otherwise it tries to activate emsdk from `$EMSDK` (default
`~/Github/emsdk`) automatically, e.g. `make web EMSDK=/path/to/emsdk`. The
build emits `web/rigidbody.js` / `.wasm` / `.data` (textures preloaded); the
page `web/rigidbody.html` is hand-maintained and displays the controls
overlaid on the full-window canvas. No special server headers are needed —
any static file server works.

## Implementation

The reconstruction is five C files:

| File | Contents |
|------|----------|
| `engine_physics.c` | Fixed-step integrator, volumetric penalty collision response, drag/fling input |
| `engine_scene.c`   | The eleven scene builders, world stepping, camera |
| `engine_shapes.c`  | Sphere/cylinder/torus tessellation and display lists |
| `engine_render.c`  | Immediate-mode rendering, environment mapping, stencil shadows |
| `rigidbody_glut.c` | GLUT host: window, input, menu, timing (replaces all Win32/WGL code) |

How the binary was reverse-engineered — a hand-rolled annotated disassembler
on top of `objdump`, structure recovery from RTTI and constructors, parallel
decode passes, and the wrong turns along the way — is documented in
[re/REVERSE_ENGINEERING.md](re/REVERSE_ENGINEERING.md), with the recovered
symbol map in [re/ADDRESS_MAP.md](re/ADDRESS_MAP.md).

Dependency provenance and how to re-vendor them is in
[deps/README.md](deps/README.md).

## Authors

- Tomohide Kano (original RigidBody 1.06, 2000)
- Erik Larsen (reconstruction and port)

## Related Projects

- [hello-vt](https://github.com/erik-larsen/hello-vt) — virtual texturing on
  the same cross-platform SDL2/GLES2 + Emscripten approach, whose unified
  Makefile and web page style this repo follows.
- [freeglut-sdl2-ogles2](https://github.com/sgi-demos/freeglut-sdl2-ogles2) —
  the GLUT-on-SDL2/GLES2 port this app runs on.
- [gl4es](https://github.com/ptitSeb/gl4es) — OpenGL 1.x/2.x over GLES2,
  which makes the original immediate-mode GL code portable.

# Vendored dependencies

Headers and prebuilt libraries so this repo builds standalone.

| Dir | Contents | Source |
|-----|----------|--------|
| `gl4es/` | `include` (GL 1.x/GLU headers); `libGL-native.a`, `libGL-web.a` | [gl4es](https://github.com/ptitSeb/gl4es) (OpenGL 1.x/2.x over GLES2) |
| `glues/` | `libglues-native.a`, `libglues-web.a` | GLU-ES (gluPerspective/gluLookAt/gluBuild2DMipmaps), built with gl4es' `mglu*` mangling so it matches the gl4es headers; prototypes come from gl4es' `GL/glu.h` |
| `angle/lib-mac-arm64/` | `libGLESv2.dylib`, `libEGL.dylib` | Google ANGLE (GLES2 over Metal), from the opengl-for-mac tree |

Native builds also need **SDL2** and **SDL2_ttf** from the system
(`brew install sdl2 sdl2_ttf`, `sdl2-config` on PATH); web builds get both
from Emscripten's ports (`-s USE_SDL=2 -s USE_SDL_TTF=2`).

The ANGLE dylibs are mac-arm64 only. On Linux, GLES2/EGL usually come from
the system (Mesa) — point the build at them with
`make GLES_LIBS_PATH=/usr/lib/...`; on Windows use ANGLE DLLs the same way.

To re-vendor after rebuilding the source trees (siblings of this repo by
default): `./refresh.sh`

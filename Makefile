# Makefile -- build the reconstructed RigidBody 1.06 demo (T. Kano) for
# native (Mac/Linux/Win via ANGLE) and the browser (Emscripten), on the
# freeglut SDL2/GLES2/gl4es port.
#
# Headers and prebuilt libs are vendored under deps/ (see deps/README.md for
# provenance and ./deps/refresh.sh to re-vendor), so this repo builds
# standalone.  External requirements: SDL2 for native builds (sdl2-config on
# PATH, e.g. `brew install sdl2`) and emcc for web builds (SDL2 comes from
# Emscripten's port).
#
#   make            native + web builds (web is skipped with a notice if
#                   emcc is missing and no emsdk is found at $(EMSDK))
#   make native     native build  -> ./bin-<os>-<arch>/rigidbody
#   make run        build + run native (cwd = this dir, so *.bmp resolve)
#   make web        Emscripten    -> ./web/rigidbody.js  (loaded by ./web/rigidbody.html)
#   make clean
#
# Every dep path is ?= so an external tree can be swapped in, e.g.
#   make GL4ES_LIB=~/Github/gl4es/lib/libGL-native.a GL4ES_INC=~/Github/gl4es/include

APPNAME = rigidbody
SRC     = engine_physics.c engine_scene.c engine_shapes.c engine_render.c rigidbody_glut.c
ASSETS  = body.bmp floor.bmp env.bmp

# emsdk location used to auto-activate emcc for the web build when it isn't
# already on PATH. Override with: make EMSDK=/path/to/emsdk
EMSDK ?= $(HOME)/Github/emsdk

# ---- platform detection ----
OS := $(shell uname -s)
HW := $(shell uname -m)
ifeq ($(OS),Darwin)
	OS = mac
	DYL_EXT = dylib
else ifeq ($(OS),Linux)
	OS = linux
	DYL_EXT = so
else ifneq ($(findstring MINGW64_NT,$(OS)),)
	OS = win
	DYL_EXT = dll
	CONSOLE_FLAGS = -mconsole
else ifneq ($(findstring MSYS_NT,$(OS)),)
	OS = win
	DYL_EXT = dll
	CONSOLE_FLAGS = -mconsole
endif

BIN_DIR = ./bin-$(OS)-$(HW)
WEB_DIR = ./web
APP     = $(BIN_DIR)/$(APPNAME)
EM_OUT   = $(WEB_DIR)/$(APPNAME).js
WEB_PAGE ?= $(WEB_DIR)/$(APPNAME).html

# ---- vendored deps (all overridable; see deps/README.md) ----
DEPS ?= ./deps
FREEGLUT_INC    ?= $(DEPS)/freeglut/include
FREEGLUT_LIB    ?= $(DEPS)/freeglut/lib/native/libglut.a
EM_FREEGLUT_LIB ?= $(DEPS)/freeglut/lib/web/libglut.a
GL4ES_INC       ?= $(DEPS)/gl4es/include
GL4ES_LIB       ?= $(DEPS)/gl4es/lib/libGL-native.a
EM_GL4ES_LIB    ?= $(DEPS)/gl4es/lib/libGL-web.a
# glues (GLU-ES: gluPerspective/gluLookAt/gluBuild2DMipmaps definitions;
# prototypes come from gl4es' GL/glu.h, so no glues headers are needed)
GLUES_LIB       ?= $(DEPS)/glues/lib/libglues-native.a
EM_GLUES_LIB    ?= $(DEPS)/glues/lib/libglues-web.a
# ANGLE GLES2/EGL dynamic libs (mac-arm64 vendored; on Linux point this at
# the system Mesa libs, on Windows at ANGLE DLLs)
GLES_LIBS_PATH  ?= $(DEPS)/angle/lib-$(OS)-$(HW)

# ---- SDL2 (system; web uses Emscripten's port) ----
SDL_INC  = $(shell sdl2-config --cflags)
SDL_LIBS = $(shell sdl2-config --libs)

# ---- ANGLE GLES2 / EGL (static gl4es needs these supplied by the exe) ----
GLES_LIBS   = -L$(GLES_LIBS_PATH) -lGLESv2 -lEGL
GLES_DYLIBS = libGLESv2.$(DYL_EXT) libEGL.$(DYL_EXT)

ifeq ($(OS),mac)
	GLES_LINK = -Wl,-rpath,$(GLES_LIBS_PATH)
define GLES_INSTALL
	for dylib in $(GLES_DYLIBS); \
		do install_name_tool -change ./$$dylib @rpath/$$dylib $@ 2>/dev/null || true; \
	done;
endef
else ifeq ($(OS),linux)
	GLES_LINK = -Wl,-rpath,$(abspath $(GLES_LIBS_PATH))
else ifeq ($(OS),win)
define GLES_INSTALL
	for dylib in $(GLES_DYLIBS); \
		do cp $(GLES_LIBS_PATH)/$$dylib $(BIN_DIR)/$$dylib; \
	done;
endef
endif

# gl4es include must precede SDL/system includes.
# -DFREEGLUT_SDL2_GL4ES routes <GL/freeglut.h> to gl4es' GL headers.
# -DFREEGLUT_STATIC: we link freeglut's static lib.
INCS = -I$(GL4ES_INC) -I$(FREEGLUT_INC) $(SDL_INC) -DFREEGLUT_SDL2_GL4ES -DFREEGLUT_STATIC

CC   = cc
EMCC = emcc -s WASM=1

OPT_ZERO = -O0 -g
OPT_TWO = -DNDEBUG -O2
OPT = $(OPT_TWO)
EM_OPT = -DNDEBUG -O2

WARN = -Wall -Wextra -Wno-unused-parameter

EM_SDL_FLAGS    = -s USE_SDL=2 -s FULL_ES2=1
EM_OUTPUT_FLAGS = -s ALLOW_MEMORY_GROWTH=1 -s EXIT_RUNTIME=0
EM_INCS = -I$(GL4ES_INC) -I$(FREEGLUT_INC) -DFREEGLUT_SDL2_GL4ES -DFREEGLUT_STATIC

all: native web

native: $(APP)

# web: build $(EM_OUT) with emcc from PATH, or auto-activate emsdk from
# $(EMSDK); otherwise skip with a notice so the native workflow stands alone.
# (Recursive make is used so the emsdk env applies to the sub-invocation only.)
web:
	@if command -v emcc >/dev/null 2>&1; then \
		$(MAKE) browser; \
	elif [ -f "$(EMSDK)/emsdk_env.sh" ]; then \
		echo "web: activating emsdk from $(EMSDK)"; \
		. "$(EMSDK)/emsdk_env.sh" >/dev/null 2>&1 && $(MAKE) browser; \
	else \
		echo "web: SKIPPED - emcc not on PATH and no emsdk at $(EMSDK)"; \
		echo "web: install emsdk (https://emscripten.org) and 'source emsdk_env.sh', or pass EMSDK=/path/to/emsdk"; \
	fi

# (no rule for $(WEB_DIR): "./web" would normalize to "web" and collide with
# the phony web target above; the emcc recipe mkdirs it instead)
$(BIN_DIR):
	mkdir -p $@

# ---- native link ----
# Order: app, freeglut, gl4es (static), then ANGLE GLES/EGL, SDL, libm.
# glues precedes gl4es because glues' glu* call gl4es' (m)gl* functions.
$(APP): $(SRC) engine.h RigidBody.h | $(BIN_DIR)
	@test -f "$(FREEGLUT_LIB)" || { echo "ERROR: $(FREEGLUT_LIB) not found -- run ./deps/refresh.sh or set FREEGLUT_LIB."; exit 1; }
	@test -f "$(GL4ES_LIB)" || { echo "ERROR: $(GL4ES_LIB) not found -- run ./deps/refresh.sh or set GL4ES_LIB."; exit 1; }
	@test -f "$(GLUES_LIB)" || { echo "ERROR: $(GLUES_LIB) not found -- run ./deps/refresh.sh or set GLUES_LIB."; exit 1; }
	$(CC) $(OPT) $(WARN) $(INCS) $(SRC) \
		$(FREEGLUT_LIB) $(GLUES_LIB) $(GL4ES_LIB) \
		$(GLES_LIBS) $(GLES_LINK) $(SDL_LIBS) -lm $(CONSOLE_FLAGS) -o $@
	$(call GLES_INSTALL)
	@echo "BUILT (native): $@"

run: native
	DYLD_FALLBACK_LIBRARY_PATH=$(GLES_LIBS_PATH) \
	LD_LIBRARY_PATH=$(GLES_LIBS_PATH) $(APP)

# ---- emscripten ----
# emcc emits rigidbody.js/.wasm/.data ONLY -- never rigidbody.html -- so the
# hand-maintained page ($(WEB_PAGE)) survives rebuilds and `make clean`.
browser: $(EM_OUT)

$(EM_OUT): $(SRC) engine.h RigidBody.h $(ASSETS)
	@mkdir -p $(WEB_DIR)
	@test -f "$(EM_FREEGLUT_LIB)" || { echo "ERROR: $(EM_FREEGLUT_LIB) not found -- run ./deps/refresh.sh or set EM_FREEGLUT_LIB."; exit 1; }
	@test -f "$(EM_GL4ES_LIB)" || { echo "ERROR: $(EM_GL4ES_LIB) not found -- run ./deps/refresh.sh or set EM_GL4ES_LIB."; exit 1; }
	@test -f "$(EM_GLUES_LIB)" || { echo "ERROR: $(EM_GLUES_LIB) not found -- run ./deps/refresh.sh or set EM_GLUES_LIB."; exit 1; }
	$(EMCC) $(EM_OPT) $(WARN) $(EM_INCS) $(EM_SDL_FLAGS) $(SRC) \
		$(EM_FREEGLUT_LIB) $(EM_GLUES_LIB) $(EM_GL4ES_LIB) \
		$(EM_OUTPUT_FLAGS) \
		$(foreach a,$(ASSETS),--preload-file $(a)@/$(a)) \
		-lm -o $@
	@echo "BUILT (web): $@"

run-browser: browser
	emrun $(WEB_PAGE)

clean:
	rm -rf $(BIN_DIR)
	rm -f $(WEB_DIR)/$(APPNAME).js $(WEB_DIR)/$(APPNAME).wasm $(WEB_DIR)/$(APPNAME).data

.PHONY: all native web browser run run-browser clean

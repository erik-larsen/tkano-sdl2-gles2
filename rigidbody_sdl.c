// =============================================================================
//  rigidbody_sdl.c  --  SDL2 host (replaces the GLUT host, which replaced all
//  Win32/WGL code). Maps each recovered Win32 handler onto the SDL2 event
//  loop (see re/ADDRESS_MAP.md). timeGetTime -> SDL_GetTicks; the Win32 menu
//  -> context_menu.c drawn in-scene. GL context is GLES2 (ANGLE natively,
//  WebGL via Emscripten) with gl4es layering GL 1.x on top.
// =============================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "context_menu.h"
#include <SDL.h>
#include <GL/gl.h>
#include <GL/glu.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// ---- gl4es bootstrap (gl4es is built NOEGL: the host must hand it a GLES2
//      proc resolver and a framebuffer-size callback before any GL call) ----
extern void set_getprocaddress(void *(*proc)(const char *));
extern void set_getmainfbsize(void (*cb)(int *width, int *height));
extern void initialize_gl4es(void);
extern void gl4es_pre_swap(void);
extern void gl4es_post_swap(void);
#ifdef __EMSCRIPTEN__
// WebGL has no real back buffer: with LIBGL_FB=2 gl4es renders into an
// internal FBO that gl4es_pre_swap() blits to the canvas at swap time, so a
// clear issued after the swap cannot erase the presented frame.
extern void createMainFBO(int width, int height);
extern void bindMainFBO(void);
#endif

static SDL_Window*   g_window = 0;
static SDL_GLContext g_glctx  = 0;
static float         g_scale  = 1.0f;  // drawable pixels per window point
                                       // (SDL_WINDOW_ALLOW_HIGHDPI)

// ---- app state (was the global App object @0x463a2c) ----
static World* g_world = 0;
static int    g_running = 1;

// Exit (Esc / menu 0x9C44). On the web the standard behavior is navigation:
// go back to the previous page, or to the site home when there is none
// (cancelling the main loop would just leave a dead canvas).
static void appExit(void){
#ifdef __EMSCRIPTEN__
    EM_ASM({
        if (history.length > 1) history.back();
        else window.location.href = 'https://erik-larsen.github.io/';
    });
#else
    g_running = 0;
#endif
}
static int    g_animating = 1;            // App+0x49
static float  g_dtSmoothed = 0.01f;       // App+0x4c (initial 0.01 @0x401583)
static int    g_lastMs = 0;
static int    g_winW = 640, g_winH = 480; // App+0x40/+0x44
static float  g_mouseX = 0, g_mouseY = 0; // normalized pick (0x463978/7c)
static float  g_prevX  = 0, g_prevY  = 0; // 0x4639a8/ac (prev mouse)
static float  g_dragVX = 0, g_dragVY = 0; // 0x463a00/04 (mouse velocity EMA)
static int    g_btnL = 0, g_btnM = 0;     // 0x423924 / 0x423926
static int    g_modCtrl = 0, g_modShift = 0; // GetKeyState(VK_CONTROL/VK_SHIFT)
// left-drag split (port addition): a press ON the cue ball grabs it and moves
// it 1:1 with the cursor; a press anywhere else orbits the camera instead
static int    g_cueDrag = 0, g_orbitDrag = 0;
static float  g_grabZ = 0;                 // drag plane height (cue z at grab)
static float  g_grabOffX = 0, g_grabOffY = 0; // ball center - plane hit at grab

// textures: NON-static so engine_shapes.c / engine_render.c can reference them
GLuint g_texEnv = 0, g_texFloor = 0, g_texBody = 0;

// ---- context menu ----
static CMenu* g_menu = 0;
#define MENU_FONT "Inter-Medium.ttf"

// ---- screenshot mode (--shot <scene> <file.bmp> [delayMs]) ----
static const char* g_shotFile  = 0;
static int         g_shotScene = 0;
static int         g_shotDelay = 1500; // SIM milliseconds (deterministic)
static float       g_shotDist  = 0;   // camera distance override (0 = default)
static int         g_simMs     = 0;   // sim clock for shot mode

// write the current back buffer as a 24bpp BMP (rows already bottom-up)
static void WriteShotBMP(const char* path, int w, int h){
    long stride = (w*3 + 3) & ~3, n = stride*h;
    unsigned char* px = (unsigned char*)malloc(n);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    for (long i = 0; i < h*(long)w; ++i){            // RGB -> BGR in place
        unsigned char* p = px + (i/w)*stride + (i%w)*3;
        unsigned char r = p[0]; p[0] = p[2]; p[2] = r;
    }
    unsigned char hdr[54] = {'B','M'};
    *(int*)(hdr+2) = 54 + (int)n; *(int*)(hdr+10) = 54;
    *(int*)(hdr+14) = 40; *(int*)(hdr+18) = w; *(int*)(hdr+22) = h;
    *(short*)(hdr+26) = 1; *(short*)(hdr+28) = 24;
    FILE* f = fopen(path, "wb");
    if (f){ fwrite(hdr,1,54,f); fwrite(px,1,n,f); fclose(f); }
    free(px);
}

// ---- portable BMP loader (128x128 24-bit BGR) ----
static GLuint LoadBMPTexture(const char* path){
    FILE* f = fopen(path, "rb");
    if (!f){ fprintf(stderr, "cannot open %s\n", path); return 0; }
    unsigned char hdr[54];
    if (fread(hdr,1,54,f)!=54){ fclose(f); return 0; }
    int w = *(int*)(hdr+18), h = *(int*)(hdr+22);
    short bpp = *(short*)(hdr+28); long off = *(int*)(hdr+10);
    if (bpp != 24){ fclose(f); fprintf(stderr,"%s: not 24bpp\n",path); return 0; }
    long n = (long)w*h*3; unsigned char* px = (unsigned char*)malloc(n);
    fseek(f, off, SEEK_SET); fread(px,1,n,f); fclose(f);
    // BMP stores BGR; glues (GLU-ES) only accepts GL_RGB, so swizzle in place
    for (long i = 0; i < n; i += 3){
        unsigned char b = px[i]; px[i] = px[i+2]; px[i+2] = b;
    }
    GLuint t=0; glGenTextures(1,&t); glBindTexture(GL_TEXTURE_2D,t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGB, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    free(px); return t;
}

// ---- GL init (WM_CREATE/OnCreate @0x4017d0) ----
static void initGL(void){
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);                  // InitGL @0x401c20
    glFrontFace(GL_CCW); glCullFace(GL_BACK); glEnable(GL_CULL_FACE);
    glClearColor(0,0,0,0); glClearStencil(0);
    g_texBody  = LoadBMPTexture("body.bmp");
    g_texFloor = LoadBMPTexture("floor.bmp");
    g_texEnv   = LoadBMPTexture("env.bmp");
}

// ---- reshape (WM_SIZE/OnResize @0x402350): exact projection ----
// w,h are drawable pixels; g_winW/H and all mouse handling live in that space
static void reshape(int w, int h){
    g_winW = w; g_winH = h ? h : 1;
    glViewport(0,0,w,g_winH);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(30.0, (double)w/g_winH, 1.0, 1000.0);   // fovy=30 near=1 far=1000
    glMatrixMode(GL_MODELVIEW);
}

// drawable-vs-window ratio; >1 on high-DPI displays
static void updateScale(void){
    int dw = 0, dh = 0, ww = 0, wh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    SDL_GetWindowSize(g_window, &ww, &wh);
    g_scale = (ww > 0) ? (float)dw / (float)ww : 1.0f;
    (void)dh; (void)wh;
}

// ---- display (App::Render @0x402560) ----
static void display(void){
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    World_Draw(g_world);
    if (g_shotFile && g_simMs >= g_shotDelay){
        WriteShotBMP(g_shotFile, g_winW, g_winH);
        printf("shot: %s (scene %d)\n", g_shotFile, g_shotScene);
        exit(0);
    }
    cm_draw(g_menu, g_winW, g_winH);
    gl4es_pre_swap();
    SDL_GL_SwapWindow(g_window);
    gl4es_post_swap();
}

// camera key hold-state
static int g_kLeft=0,g_kRight=0,g_kUp=0,g_kDown=0,g_kHome=0,g_kEnd=0;
// zoom key hold-state (port addition): ,/< zoom out, ./> zoom in. Set on
// keydown, cleared on keyup, and ALSO dropped by a watchdog when key events
// stop arriving: environments that lose keyups (virtual keyboards, synthetic
// events) must not leave zoom running. Autorepeat keydowns re-arm it, so a
// real held key stays continuous.
static int g_zoomDir = 0, g_zoomMs = 0;
#define ZOOM_HOLD_TIMEOUT_MS 1000

static void mouseRay(Vec3* ro, Vec3* rd);   // defined with the mouse handlers

// ---- idle (tick/ComputeStepAndSimulate @0x4023e0) ----
// The original ticks EVERY frame (paused or not): dt EMA, mouse-velocity EMA,
// then World_Step(dt, paused) which skips integration but keeps the camera live.
static void idle(void){
    int now = (int)SDL_GetTicks();                 // replaces timeGetTime()
    int elapsed = now - g_lastMs; g_lastMs = now;
    if (elapsed > DT_CLAMP_MS) elapsed = DT_CLAMP_MS;
    g_dtSmoothed = elapsed * DT_SCALE + DT_EMA * g_dtSmoothed;
    if (g_shotFile){                               // deterministic: fixed 16ms sim/frame
        g_dtSmoothed = 0.016f;
        g_simMs += 16;
    }

    // mouse velocity EMA (@0x402442..0x402535): v = (m - mPrev)/dt, then 50/50 EMA
    if (g_dtSmoothed > 0.0f){
        g_dragVX = ((g_mouseX - g_prevX) / g_dtSmoothed) * 0.5f + g_dragVX * 0.5f;
        g_dragVY = ((g_mouseY - g_prevY) / g_dtSmoothed) * 0.5f + g_dragVY * 0.5f;
    }
    g_prevX = g_mouseX; g_prevY = g_mouseY;

    // drag mode: left-press ON the cue tracks the cursor 1:1 (mode 3); Ctrl
    // keeps the original ground-plane fling; Shift or Middle = vertical fling
    int mode = g_cueDrag ? 3
             : g_modCtrl ? 1
             : (g_modShift || g_btnM) ? 2 : 0;
    if (g_cueDrag){   // re-aim every frame so camera motion also re-targets
        Vec3 ro, rd; mouseRay(&ro, &rd);
        if (fabsf(rd.z) > 1e-6f){
            float t = (g_grabZ - ro.z) / rd.z;   // hit on the grab-height plane
            if (t > 0.0f)
                World_SetCueTarget(g_world, v3(ro.x + rd.x*t + g_grabOffX,
                                               ro.y + rd.y*t + g_grabOffY,
                                               g_grabZ));
        }
    }
    World_SetDragInput(g_world, g_dragVX, g_dragVY, mode);

    // camera orbit from held arrow/home/end keys (FUN_00403400) + ,/. zoom
    int zoom  = (g_zoomDir && now - g_zoomMs < ZOOM_HOLD_TIMEOUT_MS) ? g_zoomDir : 0;
    int ddist = g_kEnd - g_kHome + zoom;
    World_OrbitInput(g_world, g_kRight-g_kLeft, g_kUp-g_kDown,
                     ddist < -1 ? -1 : (ddist > 1 ? 1 : ddist));

    g_externalTorque = v3(0,0,0);
    World_Step(g_world, g_dtSmoothed, /*paused=*/!g_animating);

}

// restore the startup view (Camera_Init @0x402f90): eye (0,-150,100) looking
// at (0,0,0.5), smoothing velocities zeroed; dist/yaw/pitch are re-derived
// from eye/center by the next camera tick. Also drops follow (GrabBody with
// an out-of-range index clears hasPicked) and any zoom hold.
static void ResetView(void){
    Camera* cm = World_Cam(g_world);
    memset(cm, 0, sizeof(*cm));
    cm->eye[0]=0; cm->eye[1]=-150; cm->eye[2]=100;
    cm->center[0]=0; cm->center[1]=0; cm->center[2]=0.5f;
    World_GrabBody(g_world, 9999);
    g_zoomDir = 0;
}

// ---- keyboard: digits follow body N (-/minus follows the cue), f = follow
//      toggle, ,/. zoom hold (port addition), r = reset scene + view,
//      space = single step when paused, pause/p toggles, e = env, h = shadows
static void keyboard(int k){
    if (k >= '0' && k <= '9'){ World_GrabBody(g_world, k - '0'); return; } // @0x40b920
    switch (k){
        case '-': World_GrabBody(g_world, -1); break;     // numpad-minus: follow the cue
        case ',': case '<': g_zoomDir =  1; g_zoomMs = (int)SDL_GetTicks(); break;
        case '.': case '>': g_zoomDir = -1; g_zoomMs = (int)SDL_GetTicks(); break;
        case 'f': World_ToggleFollow(g_world); break;     // accelerator 'F' -> 0x9C4D
        case 'p': g_animating = !g_animating; break;      // Pause key -> 0x9C42
        case ' ': if (!g_animating) World_Step(g_world, g_dtSmoothed, 0); // 0x9C43 single step
                  else g_animating = 0; break;
        case 'e': World_SetEnvMode(g_world, !World_EnvMode(g_world)); break; // 0x9C4A env toggle
        case 'h': World_ToggleShadow(g_world); break;     // shadow mode 0x9C4C/51/52
        case 'b': World_SetRollingCue(g_world,            // rolling cue (port addition)
                                      !World_RollingCue(g_world)); break;
        case 'n': World_CycleScene(g_world,  1); break;   // alias of F1
        case 'r': World_Reset(g_world); ResetView(); break; // F3 + view reset
        case 27 : appExit(); break;                       // 0x9C44 (Exit)
    }
}

// ---- mouse (WM_MOUSEMOVE @0x401f30: x/w, -y/h -- only Y is negated) ----
static void updateMouse(int x, int y){
    g_mouseX =  (float)x / (float)g_winW;   // 0x463978
    g_mouseY = -(float)y / (float)g_winH;   // 0x46397c
}

// world-space ray through the cursor; must match the render camera exactly
// (gluPerspective fovy=30 in reshape() + gluLookAt up=+Z in SetupCamera)
static void mouseRay(Vec3* ro, Vec3* rd){
    Camera* cm = World_Cam(g_world);
    Vec3 eye = v3(cm->eye[0], cm->eye[1], cm->eye[2]);
    Vec3 fwd = norml(sub(v3(cm->center[0], cm->center[1], cm->center[2]), eye));
    Vec3 rgt = norml(cross(fwd, v3(0,0,1)));
    Vec3 up  = cross(rgt, fwd);
    float tanY = 0.26794919f;               // tan(fovy/2), fovy = 30 deg
    float tanX = tanY * (float)g_winW / (float)g_winH;
    float nx =  2.0f*g_mouseX - 1.0f;       // g_mouseX =  x/w -> [-1,1]
    float ny =  2.0f*g_mouseY + 1.0f;       // g_mouseY = -y/h -> [-1,1], +up
    *ro = eye;
    *rd = norml(add(fwd, add(scale(rgt, nx*tanX), scale(up, ny*tanY))));
}

// does the cursor ray hit the cue ball? rscale widens the target (touch:
// fingertips occlude the ball and land less precisely than a cursor)
static int cueUnderCursor(Vec3 ro, Vec3 rd, float rscale){
    Body* cue = World_ExtraBody(g_world);
    if (!cue) return 0;
    Vec3  oc  = sub(cue->pos, ro);
    float tca = dot(oc, rd);
    float d2  = dot(oc, oc) - tca*tca;
    float r   = cue->boundRadius * rscale;
    return tca > 0.0f && d2 <= r * r;
}

// ---- menu (original Win32 menu semantics; Shadowing submenu flattened) ----
enum { M_PAUSE=1, M_STEP, M_ENVMAP, M_SHAD0, M_SHAD1, M_SHAD2, M_FOLLOW,
       M_ROLL, M_NEXT, M_PREV, M_RESET, M_ABOUT, M_EXIT };
static void setShadow(int m){ while (World_ShadowOn(g_world) != m) World_ToggleShadow(g_world); }
static void menuAction(int id){
    switch (id){
        case M_PAUSE:  g_animating = !g_animating; break;             // 0x9C42 Pause
        case M_STEP:   if (!g_animating) World_Step(g_world, g_dtSmoothed, 0); break; // 0x9C43
        case M_ENVMAP: World_SetEnvMode(g_world, !World_EnvMode(g_world)); break;     // 0x9C4A
        case M_SHAD0:  setShadow(0); break;                           // 0x9C4C None
        case M_SHAD1:  setShadow(1); break;                           // 0x9C51 Fake Shadow
        case M_SHAD2:  setShadow(2); break;                           // 0x9C52 True Shadow
        case M_FOLLOW: World_ToggleFollow(g_world); break;            // 0x9C4D
        case M_ROLL:   World_SetRollingCue(g_world,                   // port addition
                                           !World_RollingCue(g_world)); break;
        case M_NEXT:   World_CycleScene(g_world,  1); break;          // 0x9C4E
        case M_PREV:   World_CycleScene(g_world, -1); break;          // 0x9C4F
        case M_RESET:  World_Reset(g_world); ResetView(); break;      // 0x9C50 + view
        case M_ABOUT:  printf("RigidBody 1.06  Copyright Tomohide Kano (SDL2 port)\n"); break;
        case M_EXIT:   appExit(); break;
    }
}
static void openMenu(int x, int y){
    int shad = World_ShadowOn(g_world);
    CMenuItem shadowSub[] = {               // original Win32 submenu (0x9C4C/51/52)
        { "None",        M_SHAD0, shad == 0, 0, 0 },
        { "Fake Shadow", M_SHAD1, shad == 1, 0, 0 },
        { "True Shadow", M_SHAD2, shad == 2, 0, 0 },
    };
    CMenuItem items[] = {
        { "Pause (p)",              M_PAUSE,  !g_animating,           0, 0 },
        { "Single Step (space)",    M_STEP,   0,                      0, 0 },
        { "-",                      0,        0,                      0, 0 },
        { "Enviroment Mapping (e)", M_ENVMAP, World_EnvMode(g_world), 0, 0 }, // sic, as shipped
        { "Shadowing",              0,        0,            shadowSub, 3 },
        { "-",                      0,        0,                      0, 0 },
        { "Camera Follow (f)",      M_FOLLOW, 0,                      0, 0 },
        { "Rolling Cue Ball (b)",   M_ROLL,   World_RollingCue(g_world), 0, 0 },
        { "Next Scene (n)",         M_NEXT,   0,                      0, 0 },
        { "Prev Scene (F2)",        M_PREV,   0,                      0, 0 },
        { "Reset (r)",              M_RESET,  0,                      0, 0 },
        { "-",                      0,        0,                      0, 0 },
        { "About",                  M_ABOUT,  0,                      0, 0 },
        { "Exit (esc)",             M_EXIT,   0,                      0, 0 },
    };
    cm_open(g_menu, items, (int)(sizeof(items)/sizeof(items[0])), x, y,
            g_winW, g_winH);
}

// ---- event pump (replaces the GLUT callbacks) ----
static void handleEvent(const SDL_Event* e){
    // while the menu is up it owns the pointer and keyboard
    if (cm_visible(g_menu)){
        int id = cm_event(g_menu, e);
        if (id != CM_NONE) menuAction(id);
        return;
    }
    switch (e->type){
        case SDL_QUIT: g_running = 0; break;

        // resize, unified native/web: SDL's Emscripten backend keeps the
        // canvas matched to its CSS size for SDL_WINDOW_RESIZABLE windows and
        // delivers browser resizes as this same event. gl4es' main FBO must
        // follow the new size or its swap blit letterboxes at the old one.
        case SDL_WINDOWEVENT:
            if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED){
                int dw, dh;
                updateScale();
                SDL_GL_GetDrawableSize(g_window, &dw, &dh);
                reshape(dw, dh);
#ifdef __EMSCRIPTEN__
                createMainFBO(g_winW, g_winH);
                bindMainFBO();
#endif
                cm_set_scale(g_menu, g_scale);
            }
            break;

        case SDL_KEYDOWN: {
            SDL_Keycode k = e->key.keysym.sym;
            switch (k){   // arrows orbit, Home/End zoom (camera); F1..F6 actions
                case SDLK_LEFT:  g_kLeft=1;  break;
                case SDLK_RIGHT: g_kRight=1; break;
                case SDLK_UP:    g_kUp=1;    break;
                case SDLK_DOWN:  g_kDown=1;  break;
                case SDLK_HOME:  g_kHome=1;  break;
                case SDLK_END:   g_kEnd=1;   break;
                case SDLK_F1: World_CycleScene(g_world,  1); break;  // 0x9C4E
                case SDLK_F2: World_CycleScene(g_world, -1); break;  // 0x9C4F
                case SDLK_F3: World_Reset(g_world); break;           // 0x9C50
                case SDLK_F4: World_Scatter(g_world); break;         // @0x40b9b0
                case SDLK_F5: World_AddBall(g_world); break;         // @0x40b6d0
                case SDLK_F6: World_RemoveBall(g_world); break;      // @0x40b890
                default:
                    if (k >= 0 && k < 128) keyboard((int)k);
            }
            break;
        }
        case SDL_KEYUP:
            switch (e->key.keysym.sym){
                case SDLK_LEFT:  g_kLeft=0;  break;
                case SDLK_RIGHT: g_kRight=0; break;
                case SDLK_UP:    g_kUp=0;    break;
                case SDLK_DOWN:  g_kDown=0;  break;
                case SDLK_HOME:  g_kHome=0;  break;
                case SDLK_END:   g_kEnd=0;   break;
                case SDLK_COMMA: case SDLK_PERIOD:
                case SDLK_LESS:  case SDLK_GREATER: g_zoomDir = 0; break;
            }
            break;

        case SDL_MOUSEMOTION:   // window points -> drawable pixels
            updateMouse((int)(e->motion.x * g_scale),
                        (int)(e->motion.y * g_scale));
            if (g_orbitDrag){   // left-drag off the cue: grab-the-scene orbit
                float dx = (e->motion.xrel * g_scale) / (float)g_winW;
                float dy = (e->motion.yrel * g_scale) / (float)g_winH;
                World_MouseOrbit(g_world, -dx * 3.14159265f, dy * 3.14159265f);
            }
            break;

        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            int down = (e->type == SDL_MOUSEBUTTONDOWN);
            int px = (int)(e->button.x * g_scale);
            int py = (int)(e->button.y * g_scale);
            SDL_Keymod mods = SDL_GetModState();
            g_modCtrl  = (mods & KMOD_CTRL)  != 0;
            g_modShift = (mods & KMOD_SHIFT) != 0;
            updateMouse(px, py);
            if (e->button.button == SDL_BUTTON_LEFT){
                g_btnL = down;
                g_cueDrag = g_orbitDrag = 0;
                if (down){
                    Vec3 ro, rd; mouseRay(&ro, &rd);
                    Body* cue = World_ExtraBody(g_world);
                    int touch = (e->button.which == SDL_TOUCH_MOUSEID);
                    if (cueUnderCursor(ro, rd, touch ? 1.3f : 1.0f) &&
                        fabsf(rd.z) > 1e-6f){
                        g_cueDrag = 1;               // grab: drag on the plane
                        g_grabZ   = cue->pos.z;      // at the ball's height,
                        float t = (g_grabZ - ro.z) / rd.z;  // keeping the
                        g_grabOffX = cue->pos.x - (ro.x + rd.x*t); // initial
                        g_grabOffY = cue->pos.y - (ro.y + rd.y*t); // offset
                    } else {
                        g_orbitDrag = 1;
                    }
                }
            }
            if (e->button.button == SDL_BUTTON_MIDDLE) g_btnM = down;
            if (e->button.button == SDL_BUTTON_RIGHT && down)
                openMenu(px, py);
            break;
        }
    }
}

static void frame(void){
    SDL_Event e;
    while (SDL_PollEvent(&e)) handleEvent(&e);
    idle();
    display();
#ifdef __EMSCRIPTEN__
    if (!g_running) emscripten_cancel_main_loop();
#endif
}

// gl4es framebuffer-size callback
static void getMainFBSize(int* width, int* height){
    if (g_window) SDL_GL_GetDrawableSize(g_window, width, height);
    else { *width = 0; *height = 0; }
}

#if defined(__APPLE__) && !defined(__EMSCRIPTEN__)
    // Force ANGLE to use Metal backend on native macOS builds
    // Fixes black screen issue on older Intel Macs (e.g., Mac Pro 2013 with AMD FirePro running Sonoma)
    // where ANGLE defaults to OpenGL backend which doesn't render correctly
    #define FORCE_ANGLE_METAL_BACKEND_ON_MAC SDL_setenv("ANGLE_DEFAULT_PLATFORM", "metal", 1)
#else
    #define FORCE_ANGLE_METAL_BACKEND_ON_MAC
#endif

int main(int argc, char** argv){
    for (int i = 1; i < argc-1; ++i){
        if (!strcmp(argv[i], "--shot") && i+2 < argc+1){
            g_shotScene = atoi(argv[i+1]);
            g_shotFile  = argv[i+2];
            if (i+3 < argc) g_shotDelay = atoi(argv[i+3]);
            if (i+4 < argc) g_shotDist  = (float)atof(argv[i+4]);
        }
    }


#ifdef __EMSCRIPTEN__
    setenv("LIBGL_FB", "2", 0);   // see the gl4es extern block above
#endif

    // Use ANGLE's GLES
    FORCE_ANGLE_METAL_BACKEND_ON_MAC;
    SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1"); // get GLES2 context from ANGLE

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0)
    {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_version version;
    SDL_GetVersion(&version);
    printf("INFO: SDL version: %d.%d.%d\n", version.major, version.minor, version.patch);

    // Init GLES2 context
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE,     8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE,   8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE,    8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,   24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8); // stencil needed for shadows
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    g_window = SDL_CreateWindow("RigidBody 1.06",
                                SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                g_winW, g_winH,
                                SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                SDL_WINDOW_ALLOW_HIGHDPI);
    if (!g_window){ fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError()); return 1; }
    g_glctx = SDL_GL_CreateContext(g_window);
    if (!g_glctx){ fprintf(stderr, "SDL_GL_CreateContext: %s\n", SDL_GetError()); return 1; }

    SDL_GL_SetSwapInterval(1);

    // Init GL4ES, no GL calls before this
    set_getprocaddress((void *(*)(const char *))SDL_GL_GetProcAddress);
    set_getmainfbsize(getMainFBSize);
    initialize_gl4es();
    printf("INFO: GL vendor: %s\n", glGetString(GL_VENDOR));
    printf("INFO: GL renderer: %s\n", glGetString(GL_RENDERER));
    printf("INFO: GL version: %s\n", glGetString(GL_VERSION));

    updateScale();
    {   // start from the actual drawable size (HiDPI: pixels != points)
        int dw, dh;
        SDL_GL_GetDrawableSize(g_window, &dw, &dh);
        if (dw > 0 && dh > 0){ g_winW = dw; g_winH = dh; }
    }
#ifdef __EMSCRIPTEN__
    // gl4es built NOEGL never creates the LIBGL_FB=2 main FBO on its own
    // (that normally happens in its EGL MakeCurrent path); create and bind it
    // here so rendering goes to the FBO that gl4es_pre_swap() blits.
    createMainFBO(g_winW, g_winH);
    bindMainFBO();
#endif

    initGL();                 // load textures + GL state FIRST...
    g_world = World_Create(); // ...then build the scene (which compiles display lists)
    for (int i = 0; i < g_shotScene; ++i) World_CycleScene(g_world, 1);
    if (g_shotDist > 0) World_Cam(g_world)->dist = g_shotDist;

    // font at drawable-pixel size so HiDPI text is rendered, not upscaled
    g_menu = cm_create(MENU_FONT, (int)(13.0f * g_scale + 0.5f));
    if (g_menu) cm_set_scale(g_menu, g_scale);
    else fprintf(stderr, "context menu disabled: %s\n", SDL_GetError());

    reshape(g_winW, g_winH);
    g_lastMs = (int)SDL_GetTicks();

#ifdef __EMSCRIPTEN__
    // No startup size query needed: SDL's Emscripten backend detects the
    // CSS-sized canvas during SDL_CreateWindow and delivers the adopted size
    // as a normal SDL_WINDOWEVENT_SIZE_CHANGED, handled above.
    emscripten_set_main_loop(frame, 0, 1);
#else
    while (g_running) frame();
#endif

    cm_destroy(g_menu);
    SDL_GL_DeleteContext(g_glctx);
    SDL_DestroyWindow(g_window);
    SDL_Quit();
    return 0;
}

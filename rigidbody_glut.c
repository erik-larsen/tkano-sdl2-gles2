// =============================================================================
//  rigidbody_glut.c  --  GLUT host (replaces all Win32/WGL code)
//  Portable GLUT immediate-mode entry point for the reconstructed RigidBody.
//  Maps each recovered Win32 handler to a GLUT callback (see ADDRESS_MAP.md).
//  timeGetTime -> glutGet(GLUT_ELAPSED_TIME); Win32 menu -> GLUT popup.
// =============================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#if defined(__APPLE__) && !defined(FREEGLUT_SDL2_GL4ES)
  #include <GLUT/glut.h>
#else
  #include <GL/glut.h>
#endif

// ---- app state (was the global App object @0x463a2c) ----
static World* g_world = 0;
static int    g_animating = 1;            // App+0x49
static float  g_dtSmoothed = 0.01f;       // App+0x4c (initial 0.01 @0x401583)
static int    g_lastMs = 0;
static int    g_winW = 640, g_winH = 480; // App+0x40/+0x44
static float  g_mouseX = 0, g_mouseY = 0; // normalized pick (0x463978/7c)
static float  g_prevX  = 0, g_prevY  = 0; // 0x4639a8/ac (prev mouse)
static float  g_dragVX = 0, g_dragVY = 0; // 0x463a00/04 (mouse velocity EMA)
static int    g_btnL = 0, g_btnM = 0;     // 0x423924 / 0x423926
static int    g_modCtrl = 0, g_modShift = 0; // GetKeyState(VK_CONTROL/VK_SHIFT)

// textures: NON-static so engine_shapes.c / engine_render.c can reference them
GLuint g_texEnv = 0, g_texFloor = 0, g_texBody = 0;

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
static void reshape(int w, int h){
    g_winW = w; g_winH = h ? h : 1;
    glViewport(0,0,w,g_winH);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(30.0, (double)w/g_winH, 1.0, 1000.0);   // fovy=30 near=1 far=1000
    glMatrixMode(GL_MODELVIEW);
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
    glutSwapBuffers();
}

// camera key hold-state (GLUT special keys)
static int g_kLeft=0,g_kRight=0,g_kUp=0,g_kDown=0,g_kHome=0,g_kEnd=0;
// zoom key hold-state (port addition): ,/< zoom out, ./> zoom in. Set on
// keydown, cleared on keyup, and ALSO dropped by a watchdog when key events
// stop arriving: environments that lose keyups (virtual keyboards, synthetic
// events) must not leave zoom running. Autorepeat keydowns re-arm it, so a
// real held key stays continuous.
static int g_zoomDir = 0, g_zoomMs = 0;
#define ZOOM_HOLD_TIMEOUT_MS 1000

// ---- idle (tick/ComputeStepAndSimulate @0x4023e0) ----
// The original ticks EVERY frame (paused or not): dt EMA, mouse-velocity EMA,
// then World_Step(dt, paused) which skips integration but keeps the camera live.
static void idle(void){
    int now = glutGet(GLUT_ELAPSED_TIME);          // replaces timeGetTime()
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

    // drag mode (World_Step @0x40ba2e): Ctrl or Left = ground-plane fling;
    // Shift or Middle = screen-x + vertical fling; else cue velocity is zeroed
    int mode = (g_modCtrl || g_btnL) ? 1 : ((g_modShift || g_btnM) ? 2 : 0);
    World_SetDragInput(g_world, g_dragVX, g_dragVY, mode);

    // camera orbit from held arrow/home/end keys (FUN_00403400) + ,/. zoom
    int zoom  = (g_zoomDir && now - g_zoomMs < ZOOM_HOLD_TIMEOUT_MS) ? g_zoomDir : 0;
    int ddist = g_kEnd - g_kHome + zoom;
    World_OrbitInput(g_world, g_kRight-g_kLeft, g_kUp-g_kDown,
                     ddist < -1 ? -1 : (ddist > 1 ? 1 : ddist));

    g_externalTorque = v3(0,0,0);
    World_Step(g_world, g_dtSmoothed, /*paused=*/!g_animating);
    glutPostRedisplay();
}

// ---- special keys: arrows orbit, Home/End zoom (camera); F1..F6 actions
//      (original accelerator table + OnKeyDown @0x401fe0) ----
static void special(int k, int x, int y){ (void)x;(void)y;
    switch(k){ case GLUT_KEY_LEFT:g_kLeft=1;break; case GLUT_KEY_RIGHT:g_kRight=1;break;
               case GLUT_KEY_UP:g_kUp=1;break; case GLUT_KEY_DOWN:g_kDown=1;break;
               case GLUT_KEY_HOME:g_kHome=1;break; case GLUT_KEY_END:g_kEnd=1;break;
               case GLUT_KEY_F1: World_CycleScene(g_world,  1); break;  // 0x9C4E
               case GLUT_KEY_F2: World_CycleScene(g_world, -1); break;  // 0x9C4F
               case GLUT_KEY_F3: World_Reset(g_world); break;           // 0x9C50
               case GLUT_KEY_F4: World_Scatter(g_world); break;         // @0x40b9b0
               case GLUT_KEY_F5: World_AddBall(g_world); break;         // @0x40b6d0
               case GLUT_KEY_F6: World_RemoveBall(g_world); break; }    // @0x40b890
    glutPostRedisplay(); }
static void specialUp(int k, int x, int y){ (void)x;(void)y;
    switch(k){ case GLUT_KEY_LEFT:g_kLeft=0;break; case GLUT_KEY_RIGHT:g_kRight=0;break;
               case GLUT_KEY_UP:g_kUp=0;break; case GLUT_KEY_DOWN:g_kDown=0;break;
               case GLUT_KEY_HOME:g_kHome=0;break; case GLUT_KEY_END:g_kEnd=0;break; } }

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
static void keyboard(unsigned char k, int x, int y){
    (void)x;(void)y;
    if (k >= '0' && k <= '9'){ World_GrabBody(g_world, k - '0'); return; } // @0x40b920
    switch (k){
        case '-': World_GrabBody(g_world, -1); break;     // numpad-minus: follow the cue
        case ',': case '<': g_zoomDir =  1; g_zoomMs = glutGet(GLUT_ELAPSED_TIME); break;
        case '.': case '>': g_zoomDir = -1; g_zoomMs = glutGet(GLUT_ELAPSED_TIME); break;
        case 'f': World_ToggleFollow(g_world); break;     // accelerator 'F' -> 0x9C4D
        case 'p': g_animating = !g_animating; break;      // Pause key -> 0x9C42
        case ' ': if (!g_animating) World_Step(g_world, g_dtSmoothed, 0); // 0x9C43 single step
                  else g_animating = 0; break;
        case 'e': World_SetEnvMode(g_world, !World_EnvMode(g_world)); break; // 0x9C4A env toggle
        case 'h': World_ToggleShadow(g_world); break;     // shadow mode 0x9C4C/51/52
        case 'n': World_CycleScene(g_world,  1); break;   // alias of F1
        case 'r': World_Reset(g_world); ResetView(); break; // F3 + view reset
        case 27 : exit(0);                                // 0x9C44 (Exit)
    }
    glutPostRedisplay();
}
// Deliberately inert beyond the zoom flag: keyup delivery is less reliable
// than keydown (lost entirely for events without physical scancodes), so
// nothing here may trigger actions -- it only ends the zoom hold.
static void keyboardUp(unsigned char k, int x, int y){
    (void)x;(void)y;
    switch (k){ case ',': case '<': case '.': case '>': g_zoomDir = 0; }
}

// ---- mouse (WM_MOUSEMOVE @0x401f30: x/w, -y/h -- only Y is negated) ----
static void updateMouse(int x, int y){
    g_mouseX =  (float)x / (float)g_winW;   // 0x463978
    g_mouseY = -(float)y / (float)g_winH;   // 0x46397c
}
static void mouseButton(int btn, int state, int x, int y){
    int down = (state == GLUT_DOWN);
    int mods = glutGetModifiers();
    g_modCtrl  = (mods & GLUT_ACTIVE_CTRL)  != 0;
    g_modShift = (mods & GLUT_ACTIVE_SHIFT) != 0;
    if (btn == GLUT_LEFT_BUTTON)   g_btnL = down;
    if (btn == GLUT_MIDDLE_BUTTON) g_btnM = down;
    updateMouse(x,y);
}
static void motion(int x, int y){ updateMouse(x,y); }

// ---- menu (original Win32 menu semantics -> GLUT popup on right button) ----
enum { M_PAUSE=1, M_STEP, M_ENVMAP, M_SHAD0, M_SHAD1, M_SHAD2, M_FOLLOW,
       M_NEXT, M_PREV, M_RESET, M_ABOUT, M_EXIT };
static void setShadow(int m){ while (World_ShadowOn(g_world) != m) World_ToggleShadow(g_world); }
static void menu(int id){
    switch (id){
        case M_PAUSE:  g_animating = !g_animating; break;             // 0x9C42 Pause
        case M_STEP:   if (!g_animating) World_Step(g_world, g_dtSmoothed, 0); break; // 0x9C43
        case M_ENVMAP: World_SetEnvMode(g_world, !World_EnvMode(g_world)); break;     // 0x9C4A
        case M_SHAD0:  setShadow(0); break;                           // 0x9C4C None
        case M_SHAD1:  setShadow(1); break;                           // 0x9C51 Fake Shadow
        case M_SHAD2:  setShadow(2); break;                           // 0x9C52 True Shadow
        case M_FOLLOW: World_ToggleFollow(g_world); break;            // 0x9C4D
        case M_NEXT:   World_CycleScene(g_world,  1); break;          // 0x9C4E
        case M_PREV:   World_CycleScene(g_world, -1); break;          // 0x9C4F
        case M_RESET:  World_Reset(g_world); break;                   // 0x9C50
        case M_ABOUT:  printf("RigidBody 1.06  Copyright Tomohide Kano (GLUT port)\n"); break;
        case M_EXIT:   exit(0);
    }
    glutPostRedisplay();
}
static void buildMenu(void){
    int shad = glutCreateMenu(menu);
    glutAddMenuEntry("None", M_SHAD0);
    glutAddMenuEntry("Fake Shadow", M_SHAD1);
    glutAddMenuEntry("True Shadow", M_SHAD2);
    glutCreateMenu(menu);
    glutAddMenuEntry("Pause (p)", M_PAUSE);
    glutAddMenuEntry("Single Step (space)", M_STEP);
    glutAddMenuEntry("Enviroment Mapping (e)", M_ENVMAP);   // sic, as shipped
    glutAddSubMenu("Shadowing", shad);
    glutAddMenuEntry("Camera Follow (f)", M_FOLLOW);
    glutAddMenuEntry("Next Scene (F1)", M_NEXT);
    glutAddMenuEntry("Prev Scene (F2)", M_PREV);
    glutAddMenuEntry("Reset (F3)", M_RESET);
    glutAddMenuEntry("About", M_ABOUT);
    glutAddMenuEntry("Exit (esc)", M_EXIT);
    glutAttachMenu(GLUT_RIGHT_BUTTON);
}

int main(int argc, char** argv){
    for (int i = 1; i < argc-1; ++i){
        if (!strcmp(argv[i], "--shot") && i+2 < argc+1){
            g_shotScene = atoi(argv[i+1]);
            g_shotFile  = argv[i+2];
            if (i+3 < argc) g_shotDelay = atoi(argv[i+3]);
            if (i+4 < argc) g_shotDist  = (float)atof(argv[i+4]);
        }
    }
#ifdef __APPLE__
    // ANGLE's default backend on macOS chains GLES -> desktop GL -> Metal and
    // stalls on every per-draw buffer upload (~10 fps). The native Metal
    // backend renders the same scene at 60+ fps. Overridable from the env.
    setenv("ANGLE_DEFAULT_PLATFORM", "metal", 0);
#endif
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_RGBA | GLUT_DOUBLE | GLUT_DEPTH | GLUT_STENCIL); // STENCIL!
    glutInitWindowSize(g_winW, g_winH);
    glutCreateWindow("RigidBody 1.06 (GLUT port)");

    initGL();                 // load textures + GL state FIRST...
    g_world = World_Create(); // ...then build the scene (which compiles display lists)
    for (int i = 0; i < g_shotScene; ++i) World_CycleScene(g_world, 1);
    if (g_shotDist > 0) World_Cam(g_world)->dist = g_shotDist;

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutKeyboardUpFunc(keyboardUp);
    glutSpecialFunc(special);
    glutSpecialUpFunc(specialUp);
    glutMouseFunc(mouseButton);
    glutMotionFunc(motion);
    glutPassiveMotionFunc(motion);
    glutIdleFunc(idle);
    buildMenu();

    g_lastMs = glutGet(GLUT_ELAPSED_TIME);
    glutMainLoop();
    return 0;
}

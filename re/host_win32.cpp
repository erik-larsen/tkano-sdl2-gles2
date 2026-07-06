// =============================================================================
//  host_win32.cpp  --  reconstructed Win32 + WGL host skeleton
//  Source: RigidBody.exe v1.06 (Tomohide Kano, MSVC6, 2000-05-05)
//
//  This is the platform/host layer, recovered from import call-site clustering
//  and partial disassembly. It is a faithful *structural* skeleton: the exact
//  Win32/WGL call ORDER is recovered (addresses noted); message-handler bodies
//  inside WndProc were not fully decoded and are marked TODO.
//
//  Despite linking glut32.dll, GLUT is used for only two calls
//  (glutSolidSphere, glutExtensionSupported). All windowing is hand-rolled
//  Win32 + WGL below.
//
//  Confidence tags: [HIGH] decoded, [MED] inferred, [LOW] guess / TODO.
// =============================================================================
#include <windows.h>
#include <GL/gl.h>
#include <GL/glu.h>

// ---- forward decls into the engine ----
class CFloor;            // see RigidBody.h
// "World" / "Scene" is NOT an RTTI class (plain struct or non-polymorphic
// container). It owns the body list and drives the step. Methods recovered:
//   World::Step(dt, flag)  @0x40b9e0   World::Integrate(h) @0x40bba0
//   World::Draw()          @0x40bf30
struct World;

// -----------------------------------------------------------------------------
//  Application object (the `this` threaded through the message loop as esi).
//  Members observed at the loop / tick sites:
//      +0x48  bool  running        (idle animates only when set)        [HIGH]
//      +0x49  bool  dragging       (mouse-pick active)                  [MED]
//      +0x4C  float dtSmoothed     (EMA of frame time, see ComputeStep) [HIGH]
//      +0x50  World* world                                              [HIGH]
//      ...    HWND, HDC, HGLRC, GLuint textures[3], etc.                [MED]
// -----------------------------------------------------------------------------
struct App {
    HWND   hwnd;
    HDC    hdc;
    HGLRC  hglrc;
    bool   running;            // +0x48
    bool   dragging;           // +0x49
    float  dtSmoothed;         // +0x4C
    World* world;              // +0x50
    GLuint texEnv, texFloor, texBody;

    void  Tick();              // @0x4023c0
    void  ComputeStepAndSimulate(); // @0x4023e0
    void  Render();            // @0x402560
    void  PostFrame();         // @0x402590  (FPS / window-title update?) [LOW]
};


// =============================================================================
//  Window + GL context bring-up   (one function @0x40174e .. 0x4019f9, [HIGH])
//  Exact recovered call order:
// =============================================================================
bool CreateGLWindow(App* app, HINSTANCE hInst)
{
    WNDCLASSEXA wc = {0};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;        // [MED] address stored into WNDCLASSEX
    wc.hInstance     = hInst;
    // ... style / cursor / icon ...
    RegisterClassExA(&wc);                                   // @0x40174e

    app->hwnd = CreateWindowExA(/*...*/ 0, wc.lpszClassName, /*title*/ 0,
                                /*style*/ 0, /*x,y,w,h*/ 0,0,0,0,
                                0, /*hMenu*/ 0, hInst, 0);    // @0x401789

    app->hdc = GetDC(app->hwnd);                             // @0x4017de

    PIXELFORMATDESCRIPTOR pfd = {0};                         // [MED] fields TODO
    pfd.nSize      = sizeof(pfd);
    pfd.dwFlags    = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 24;     // [LOW] verify
    pfd.cDepthBits = 24;     // [LOW] verify
    pfd.cStencilBits = 8;    // REQUIRED: stencil shadows clear GL_STENCIL  [HIGH]
    int pf = ChoosePixelFormat(app->hdc, &pfd);              // @0x401864
    SetPixelFormat(app->hdc, pf, &pfd);                      // @0x4018c5

    app->hglrc = wglCreateContext(app->hdc);                 // @0x40195d
    wglMakeCurrent(app->hdc, app->hglrc);                    // @0x4019f9

    // ... GL state init, extension checks (glutExtensionSupported for
    //     GL_NV_register_combiners / GL_ARB_multitexture), build display
    //     lists & env-map texgen here -> @0x404300 region ...
    return true;
}


// =============================================================================
//  Texture loading  (@~0x401d00, [HIGH] for the 3 filenames/order)
//  Loads three 128x128 24-bit BMPs and uploads with mipmaps.
//      env.bmp   @0x401d44   -> sphere-map reflection texture
//      floor.bmp @0x401d21   -> ground texture
//      body.bmp  @0x401d03   -> per-body grayscale checker (tinted at draw)
// =============================================================================
GLuint LoadBMPTexture(const char* path)        // [MED] BMP parse + gluBuild2DMipmaps
{
    // open file (CRT fopen, ultimately CreateFileA @0x4131c8)
    // read BITMAPFILEHEADER + BITMAPINFOHEADER (54 bytes), expect 128x128x24
    // glGenTextures / glBindTexture
    // gluBuild2DMipmaps(GL_TEXTURE_2D, 3, 128, 128, GL_RGB? GL_BGR?, GL_UNSIGNED_BYTE, pixels)
    return 0; // TODO
}

void LoadTextures(App* app)
{
    app->texBody  = LoadBMPTexture("body.bmp");    // @0x401d03
    app->texFloor = LoadBMPTexture("floor.bmp");   // @0x401d21
    app->texEnv   = LoadBMPTexture("env.bmp");     // @0x401d44
}


// =============================================================================
//  Window procedure   (@0x401e60; entry thunk @0x401e30 injects the global
//  App* from 0x463a2c).  Fully recovered [HIGH].
//  App fields used: +0x24 HWND, +0x30 HMENU, +0x40/+0x44 window w/h,
//  +0x49 animating flag, +0x50 World*.
//  Mouse button states are globals: left 0x423924, right 0x423925, mid 0x423926.
//  Normalized mouse pos (drag pick point) -> globals 0x463978 / 0x46397c.
// =============================================================================
LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:      OnCreate(h, lp);                  break; // @0x4017d0 GL/window init
    case WM_SIZE:        OnResize(LOWORD(lp), HIWORD(lp)); break; // @0x402350 glViewport/proj
    case WM_PAINT:       /* BeginPaint; App::Render(); EndPaint; */  // @0x402560
                         break;
    case WM_CLOSE:       PostQuitMessage(0);               break;
    case WM_KEYDOWN:     OnKeyDown((int)wp);               break; // @0x401fe0
    case WM_COMMAND:     OnMenuCommand(LOWORD(wp));        break; // @0x4020c0
    case WM_MOUSEMOVE:   // normalized: mouseX = -LOWORD(lp)/width; mouseY = -HIWORD(lp)/height
                         g_mouseX = -float((short)LOWORD(lp)) / app.windowW;   // -> 0x463978
                         g_mouseY = -float((short)HIWORD(lp)) / app.windowH;   // -> 0x46397c
                         break;
    case WM_LBUTTONDOWN: g_btnL = 1; break;  case WM_LBUTTONUP: g_btnL = 0; break; // 0x423924
    case WM_RBUTTONDOWN: g_btnR = 1; break;  case WM_RBUTTONUP: g_btnR = 0; break; // 0x423925
    case WM_MBUTTONDOWN: g_btnM = 1; break;  case WM_MBUTTONUP: g_btnM = 0; break; // 0x423926
    }
    return DefWindowProcA(h, msg, wp, lp);
}

// ---- WM_KEYDOWN (@0x401fe0, [HIGH]) ----
//  digits '0'..'9' (and numpad) -> World::SelectScene(n)  @0x40b920
//  '-'(numpad) -> SelectScene(-1);  's'->@0x40b9b0; 't'->@0x40b6d0; 'u'->@0x40b890
void OnKeyDown(int vk);

// ---- WM_COMMAND menu (@0x4020c0, [HIGH]) ----  resource IDs:
//  0x9C41 About box           0x9C42 toggle Animate (App+0x49)
//  0x9C43 Single Step         0x9C44 Exit (PostQuitMessage)
//  0x9C4A toggle Shadows (World+0x3C)
//  0x9C4C env-map mode=0   0x9C51 mode=1   0x9C52 mode=2   (World+0x40)
//    -> the three reflection paths; higher modes greyed out per hardware caps
//       (DAT_00463a34 = max supported, set from the GL extension checks)
//  0x9C4D toggle World+0x44   0x9C4E next (@0x40b540,+1)  0x9C4F prev (-1)
//  0x9C50 reset (@0x40b560)
void OnMenuCommand(unsigned short id);


// =============================================================================
//  Per-frame tick   (@0x4023c0, [HIGH])  -- called from the idle branch.
// =============================================================================
void App::Tick()
{
    ComputeStepAndSimulate();   // @0x4023e0
    Render();                   // @0x402560
    PostFrame();                // @0x402590
}

// dt pipeline + physics step   (@0x4023e0, [HIGH])
void App::ComputeStepAndSimulate()
{
    static DWORD last = 0; static bool init = false;        // globals 0x463a28/0x4639f8
    if (!init) { init = true; last = timeGetTime(); }       // timeGetTime via 'call edi'
    DWORD now = timeGetTime();
    DWORD elapsed = now - last; last = now;
    if (elapsed > 50) elapsed = 50;                         // clamp (anti spiral-of-death)
    dtSmoothed = elapsed * (1.0f/2000.0f) + 0.5f * dtSmoothed; // EMA  (consts 0x41e274/0x41e270)

    // build interactive drag force from mouse pick delta / dt
    //   (globals 0x463978.. current pick, 0x4639a8.. previous)            [HIGH]

    // world->Step(dtSmoothed, dragging)
    World_Step(world, dtSmoothed, dragging);                 // @0x40b9e0
}

// render   (@0x402560, [HIGH])
void App::Render()
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT); // mask 0x4500
    World_Draw(world);                                       // @0x40bf30
    glFlush();
    SwapBuffers(hdc);                                        // @0x402587
}


// =============================================================================
//  WinMain   (CRT entry @ RVA 0x14993 -> WinMain)  [MED structure]
// =============================================================================
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int)
{
    App app = {0};
    CreateGLWindow(&app, hInst);     // @0x40174e..
    LoadTextures(&app);              // @0x401d00..
    // build initial scene/world; app.running = true

    // ---- message loop (@0x401dcb, [HIGH]) ----
    MSG msg;
    for (;;) {
        if (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) {        // 'call edi'
            if (msg.message == WM_QUIT) break;
            // TranslateAcceleratorA / TranslateMessage / DispatchMessageA
            TranslateMessage(&msg);
            DispatchMessageA(&msg);                          // @0x401e05
        } else if (app.running) {
            app.Tick();                                      // @0x4023c0  (idle animate)
        } else {
            WaitMessage();                                   // @0x401e1d  (block when paused)
        }
    }
    return (int)msg.wParam;
}

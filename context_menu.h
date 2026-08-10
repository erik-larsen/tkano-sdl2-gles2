// =============================================================================
//  context_menu.h  --  tiny right-click context menu for SDL2 + OpenGL
//
//  A popup menu with optional one-level cascading submenus: open at a point,
//  hover highlight, hovering (or clicking) a submenu row opens its flyout,
//  click to select, click-outside / Esc to dismiss. Text is rendered with
//  SDL_ttf into cached GL textures drawn 1:1 at integer positions, so it
//  stays crisp; everything else is colored rectangles.
//
//  Renderer backends (pick ONE at compile time when building context_menu.c):
//    -DCM_BACKEND_GL1    draw with fixed-function GL 1.x immediate mode.
//                        Use this when the app renders through a GL1 layer
//                        (e.g. gl4es) so the menu shares its state machine.
//    -DCM_BACKEND_GLES2  draw with a self-contained GLES2 shader + VBO,
//                        saving/restoring the GL state it touches. Use this
//                        in plain SDL2 + OpenGL ES 2.0 apps.
//
//  Coordinates: the menu lives in DRAWABLE PIXELS (SDL_GL_GetDrawableSize
//  space). On high-DPI windows, call cm_set_scale with drawable/window --
//  SDL mouse events arrive in window points and are converted internally;
//  padding also scales so the menu keeps its apparent size. Pass pixel
//  coordinates to cm_open and cm_draw. With scale 1 (the default) window
//  points and pixels coincide.
//
//  Dependencies: SDL2, SDL2_ttf, and the GL headers matching the backend.
//
//  Usage:
//      static const CMenuItem SHADOW_SUB[] = {
//          { "None", 10 }, { "Fake", 11 }, { "True", 12, 1 /*checked*/ },
//      };
//      CMenuItem items[] = {
//          { "Pause",     1 },
//          { "-" },                             // separator
//          { "Shadowing", 0, 0, SHADOW_SUB, 3 },// cascading submenu
//      };
//      CMenu* m = cm_create("font.ttf", 14 * scale);
//      cm_set_scale(m, scale);
//      ...
//      cm_open(m, items, count, pxX, pxY, pxW, pxH);
//      int id = cm_event(m, &sdlEvent);     // CM_NONE while open/idle,
//                                           // item id when one is picked
//      cm_draw(m, pxW, pxH);                // after the scene, before swap
//
//  License: MIT.
// =============================================================================
#ifndef CONTEXT_MENU_H
#define CONTEXT_MENU_H

#include <SDL.h>

#define CM_NONE (-1)

typedef struct CMenuItem {
    const char* label;    // "-" renders a separator (other fields ignored)
    int         id;       // returned by cm_event on selection; any int
    int         checked;  // 1 draws a check mark gutter dot
    const struct CMenuItem* sub;  // optional flyout submenu (may not nest)
    int         nsub;
} CMenuItem;

typedef struct CMenu CMenu;

// Load the font and build an empty menu. Returns NULL on failure (missing
// font file / SDL_ttf error; details via SDL_GetError()). For crisp high-DPI
// text pass the point size already multiplied by the pixel scale.
CMenu* cm_create(const char* ttfPath, int ptSize);
void   cm_destroy(CMenu*);

// Pixel scale (drawable size / window size), default 1. Converts incoming
// SDL mouse coordinates and scales the menu's paddings.
void cm_set_scale(CMenu*, float scale);

// Open at (x,y) in drawable pixels with these items (items and submenus are
// copied; labels must outlive the menu being open). The menu is nudged
// inside the winW x winH pixel bounds. Re-opening while open just moves it.
void cm_open(CMenu*, const CMenuItem* items, int count,
             int x, int y, int winW, int winH);
void cm_close(CMenu*);
int  cm_visible(const CMenu*);

// Feed every SDL event while the menu is visible. Returns the picked item's
// id on left-click over a (sub)menu item, CM_NONE otherwise. Clicking
// outside or pressing Esc dismisses the menu (also CM_NONE). While visible
// the host should route mouse/keyboard events here exclusively.
int cm_event(CMenu*, const SDL_Event*);

// Draw the menu and any open flyout (no-op when hidden). Call with the
// drawable pixel size, after the scene is rendered.
void cm_draw(CMenu*, int winW, int winH);

#endif

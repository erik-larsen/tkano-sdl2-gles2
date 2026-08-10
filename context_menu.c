// =============================================================================
//  context_menu.c  --  tiny right-click context menu for SDL2 + OpenGL
//  See context_menu.h for the API, coordinate conventions, and backend
//  selection (-DCM_BACKEND_GL1 or -DCM_BACKEND_GLES2).
//  License: MIT.
// =============================================================================
#include "context_menu.h"
#include <SDL_ttf.h>
#include <string.h>
#include <stdlib.h>

#if defined(CM_BACKEND_GL1)
  #include <GL/gl.h>
#elif defined(CM_BACKEND_GLES2)
  #include <SDL_opengles2.h>
#else
  #error "define CM_BACKEND_GL1 or CM_BACKEND_GLES2 when compiling context_menu.c"
#endif

#define CM_MAX_ITEMS 24    // rows in the main panel
#define CM_MAX_SUB   24    // total submenu rows across all parents

// ---- style (0xRRGGBB; matches the web page's palette) ----
#define CM_COL_PANEL  0x1d2026
#define CM_COL_EDGE   0x2c3038
#define CM_COL_HOVER  0xe0a458
#define CM_COL_TEXT   0xe8e6df
#define CM_COL_TEXTHI 0x16181d   // text on the hover highlight
#define CM_COL_SEP    0x2c3038
#define CM_ALPHA      0.96f

// base paddings in window points; multiplied by the pixel scale
#define CM_PAD_X      14         // text inset from panel edge
#define CM_PAD_Y      5          // vertical padding around each item's text
#define CM_GUTTER     16         // check-mark gutter width
#define CM_SEP_H      7          // separator row height
#define CM_ARROW_PAD  10         // gap reserved for the submenu arrow

typedef struct {
    CMenuItem it;
    GLuint    tex;               // cached label texture (0 for separators)
    int       tw, th;            // texture size in pixels
} CMRow;

struct CMenu {
    TTF_Font* font;
    float     scale;             // drawable pixels per window point
    CMRow     rows[CM_MAX_ITEMS];
    int       count;
    CMRow     subrows[CM_MAX_SUB];      // flattened submenu rows
    int       subStart[CM_MAX_ITEMS];   // rows[i]'s subs begin here (-1 none)
    int       nsub;
    GLuint    arrowTex;                 // shared "submenu" arrow glyph
    int       arrowW, arrowH;
    int       visible;
    int       winW, winH;        // pixel bounds from cm_open (flyout nudging)
    int       x, y, w, h;        // main panel rect (pixels)
    int       itemH;
    int       hover;             // main row under the mouse, -1 none
    int       openSub;           // main row whose flyout is open, -1 none
    int       fx, fy, fw, fh;    // flyout panel rect
    int       subHover;          // flyout row under the mouse, -1 none
};

// scaled paddings
static int cmPx(const CMenu* m, int v){ return (int)(v * m->scale + 0.5f); }

// ---- small helpers ---------------------------------------------------------

static void cmColor(int rgb, float a, float out[4]){
    out[0] = ((rgb >> 16) & 255) / 255.0f;
    out[1] = ((rgb >>  8) & 255) / 255.0f;
    out[2] = ( rgb        & 255) / 255.0f;
    out[3] = a;
}

static int cmIsSep(const CMenuItem* it){ return it->label && it->label[0]=='-' && !it->label[1]; }

// Render a label with SDL_ttf (white, alpha-blended) into a GL texture.
// Drawn 1:1 at integer positions, so NEAREST keeps every edge pixel-exact.
static GLuint cmMakeTextTexture(TTF_Font* font, const char* text, int* w, int* h){
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Surface* s = TTF_RenderUTF8_Blended(font, text, white);
    if (!s) return 0;
    SDL_Surface* rgba = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
    SDL_FreeSurface(s);
    if (!rgba) return 0;
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba->w, rgba->h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    *w = rgba->w; *h = rgba->h;
    SDL_FreeSurface(rgba);
    return t;
}

static void cmFreeTextures(CMenu* m){
    for (int i = 0; i < m->count; ++i)
        if (m->rows[i].tex){ glDeleteTextures(1, &m->rows[i].tex); m->rows[i].tex = 0; }
    for (int i = 0; i < m->nsub; ++i)
        if (m->subrows[i].tex){ glDeleteTextures(1, &m->subrows[i].tex); m->subrows[i].tex = 0; }
    if (m->arrowTex){ glDeleteTextures(1, &m->arrowTex); m->arrowTex = 0; }
    m->count = m->nsub = 0;
}

// generic row geometry over a CMRow array
static int cmRowH(const CMenu* m, const CMRow* r){
    return cmIsSep(&r->it) ? cmPx(m, CM_SEP_H) : m->itemH;
}
static int cmRowYOf(const CMenu* m, const CMRow* rows, int i){
    int y = 0;
    for (int k = 0; k < i; ++k) y += cmRowH(m, &rows[k]);
    return y;
}
static int cmRowAtIn(const CMenu* m, const CMRow* rows, int n,
                     int px, int py, int ox, int oy, int ow){
    if (px < ox || px >= ox + ow) return -1;
    int y = oy;
    for (int i = 0; i < n; ++i){
        int h = cmRowH(m, &rows[i]);
        if (py >= y && py < y + h)
            return cmIsSep(&rows[i].it) ? -1 : i;
        y += h;
    }
    return -1;
}
static int cmInRect(int px, int py, int x, int y, int w, int h){
    return px >= x && px < x + w && py >= y && py < y + h;
}

// panel width for a row range: widest label + gutter + pads (+ arrow slot)
static int cmPanelW(const CMenu* m, const CMRow* rows, int n, int withArrows){
    int maxw = 0;
    for (int i = 0; i < n; ++i)
        if (rows[i].tw > maxw) maxw = rows[i].tw;
    int w = cmPx(m, CM_GUTTER) + maxw + 2*cmPx(m, CM_PAD_X);
    if (withArrows) w += m->arrowW + cmPx(m, CM_ARROW_PAD);
    return w;
}
static int cmPanelH(const CMenu* m, const CMRow* rows, int n){
    int h = 0;
    for (int i = 0; i < n; ++i) h += cmRowH(m, &rows[i]);
    return h;
}

// ---- API -------------------------------------------------------------------

CMenu* cm_create(const char* ttfPath, int ptSize){
    if (!TTF_WasInit() && TTF_Init() != 0) return 0;
    TTF_Font* f = TTF_OpenFont(ttfPath, ptSize);
    if (!f) return 0;
    CMenu* m = (CMenu*)calloc(1, sizeof(CMenu));
    if (!m){ TTF_CloseFont(f); return 0; }
    m->font    = f;
    m->scale   = 1.0f;
    m->hover   = -1;
    m->openSub = -1;
    m->subHover= -1;
    return m;
}

void cm_destroy(CMenu* m){
    if (!m) return;
    cmFreeTextures(m);
    TTF_CloseFont(m->font);
    free(m);
}

void cm_set_scale(CMenu* m, float scale){
    if (m && scale > 0.0f) m->scale = scale;
}

static void cmCloseFlyout(CMenu* m){ m->openSub = -1; m->subHover = -1; }

void cm_open(CMenu* m, const CMenuItem* items, int count,
             int x, int y, int winW, int winH){
    cmFreeTextures(m);
    m->itemH = TTF_FontHeight(m->font) + 2*cmPx(m, CM_PAD_Y);
    m->count = count > CM_MAX_ITEMS ? CM_MAX_ITEMS : count;
    m->winW  = winW; m->winH = winH;

    int anySub = 0;
    for (int i = 0; i < m->count; ++i){
        m->rows[i].it  = items[i];
        m->rows[i].tex = 0;
        m->subStart[i] = -1;
        if (cmIsSep(&items[i])) continue;
        m->rows[i].tex = cmMakeTextTexture(m->font, items[i].label,
                                           &m->rows[i].tw, &m->rows[i].th);
        // deep-copy the submenu rows (caller's array may be stack-local)
        if (items[i].sub && items[i].nsub > 0){
            anySub = 1;
            m->subStart[i] = m->nsub;
            for (int k = 0; k < items[i].nsub && m->nsub < CM_MAX_SUB; ++k){
                CMRow* r = &m->subrows[m->nsub++];
                r->it  = items[i].sub[k];
                r->it.sub = 0; r->it.nsub = 0;         // no nesting
                r->tex = cmIsSep(&r->it) ? 0 :
                         cmMakeTextTexture(m->font, r->it.label, &r->tw, &r->th);
            }
        }
    }
    if (anySub)
        m->arrowTex = cmMakeTextTexture(m->font, "\xE2\x80\xBA" /* U+203A */,
                                        &m->arrowW, &m->arrowH);
    else { m->arrowW = m->arrowH = 0; }

    m->w = cmPanelW(m, m->rows, m->count, anySub);
    m->h = cmPanelH(m, m->rows, m->count);
    if (x + m->w > winW) x = winW - m->w;
    if (y + m->h > winH) y = winH - m->h;
    m->x = x < 0 ? 0 : x;
    m->y = y < 0 ? 0 : y;
    m->hover   = -1;
    cmCloseFlyout(m);
    m->visible = 1;
}

void cm_close(CMenu* m){
    if (!m) return;
    m->visible = 0;
    m->hover = -1;
    cmCloseFlyout(m);
}
int cm_visible(const CMenu* m){ return m && m->visible; }

static void cmOpenFlyout(CMenu* m, int row){
    const CMRow* sub = &m->subrows[m->subStart[row]];
    int n  = m->rows[row].it.nsub;
    m->fw = cmPanelW(m, sub, n, 0);
    m->fh = cmPanelH(m, sub, n);
    m->fx = m->x + m->w - cmPx(m, 2);           // slight overlap with parent
    if (m->fx + m->fw > m->winW)                // flip to the left side
        m->fx = m->x - m->fw + cmPx(m, 2);
    if (m->fx < 0) m->fx = 0;
    m->fy = m->y + cmRowYOf(m, m->rows, row);
    if (m->fy + m->fh > m->winH) m->fy = m->winH - m->fh;
    if (m->fy < 0) m->fy = 0;
    m->openSub  = row;
    m->subHover = -1;
}

int cm_event(CMenu* m, const SDL_Event* e){
    if (!m || !m->visible) return CM_NONE;
    switch (e->type){
        case SDL_MOUSEMOTION: {
            int px = (int)(e->motion.x * m->scale);
            int py = (int)(e->motion.y * m->scale);
            if (m->openSub >= 0 &&
                cmInRect(px, py, m->fx, m->fy, m->fw, m->fh)){
                m->subHover = cmRowAtIn(m, &m->subrows[m->subStart[m->openSub]],
                                        m->rows[m->openSub].it.nsub,
                                        px, py, m->fx, m->fy, m->fw);
                m->hover = m->openSub;          // keep the parent highlighted
                break;
            }
            m->hover = cmRowAtIn(m, m->rows, m->count, px, py, m->x, m->y, m->w);
            m->subHover = -1;
            if (m->hover >= 0 && m->hover != m->openSub){
                if (m->subStart[m->hover] >= 0) cmOpenFlyout(m, m->hover);
                else                            cmCloseFlyout(m);
            }
            break;
        }
        case SDL_MOUSEBUTTONDOWN: {
            int px = (int)(e->button.x * m->scale);
            int py = (int)(e->button.y * m->scale);
            if (m->openSub >= 0 &&
                cmInRect(px, py, m->fx, m->fy, m->fw, m->fh)){
                int row = cmRowAtIn(m, &m->subrows[m->subStart[m->openSub]],
                                    m->rows[m->openSub].it.nsub,
                                    px, py, m->fx, m->fy, m->fw);
                if (e->button.button == SDL_BUTTON_LEFT && row >= 0){
                    int id = m->subrows[m->subStart[m->openSub] + row].it.id;
                    cm_close(m);
                    return id;
                }
                break;                          // press inside flyout: keep open
            }
            int row = cmRowAtIn(m, m->rows, m->count, px, py, m->x, m->y, m->w);
            if (e->button.button == SDL_BUTTON_LEFT && row >= 0){
                if (m->subStart[row] >= 0){     // parent row: (re)open flyout
                    cmOpenFlyout(m, row);
                    break;
                }
                cm_close(m);
                return m->rows[row].it.id;
            }
            // any other press (or press outside) dismisses
            if (row < 0 || e->button.button != SDL_BUTTON_LEFT) cm_close(m);
            break;
        }
        case SDL_KEYDOWN:
            if (e->key.keysym.sym == SDLK_ESCAPE){
                if (m->openSub >= 0) cmCloseFlyout(m);  // Esc: flyout first,
                else                 cm_close(m);       // then the whole menu
            }
            break;
    }
    return CM_NONE;
}

// ---- drawing ---------------------------------------------------------------
// The backend provides these primitives used by cm_draw's body:
//   cmDrawBegin/End(winW, winH)   -- enter/leave 2D pixel-coordinate drawing
//   cmRect(x,y,w,h, rgba)         -- filled rectangle
//   cmTexRect(x,y,w,h, tex, rgba) -- textured rectangle tinted by rgba

#if defined(CM_BACKEND_GL1)

static GLboolean s_depth, s_cull, s_light, s_tex2d, s_blend, s_stencil;

static void cmDrawBegin(int winW, int winH){
    s_depth   = glIsEnabled(GL_DEPTH_TEST);
    s_cull    = glIsEnabled(GL_CULL_FACE);
    s_light   = glIsEnabled(GL_LIGHTING);
    s_tex2d   = glIsEnabled(GL_TEXTURE_2D);
    s_blend   = glIsEnabled(GL_BLEND);
    s_stencil = glIsEnabled(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);   glDisable(GL_STENCIL_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    glOrtho(0, winW, winH, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
}
static void cmDrawEnd(void){
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW);  glPopMatrix();
    if (s_depth)   glEnable(GL_DEPTH_TEST);
    if (s_cull)    glEnable(GL_CULL_FACE);
    if (s_light)   glEnable(GL_LIGHTING);
    if (s_stencil) glEnable(GL_STENCIL_TEST);
    if (!s_blend)  glDisable(GL_BLEND);
    if (s_tex2d) glEnable(GL_TEXTURE_2D); else glDisable(GL_TEXTURE_2D);
}
static void cmQuad(float x, float y, float w, float h, int uv){
    glBegin(GL_QUADS);
    if (uv) glTexCoord2f(0,0); glVertex2f(x,     y);
    if (uv) glTexCoord2f(1,0); glVertex2f(x + w, y);
    if (uv) glTexCoord2f(1,1); glVertex2f(x + w, y + h);
    if (uv) glTexCoord2f(0,1); glVertex2f(x,     y + h);
    glEnd();
}
static void cmRect(float x, float y, float w, float h, const float c[4]){
    glDisable(GL_TEXTURE_2D);
    glColor4f(c[0], c[1], c[2], c[3]);
    cmQuad(x, y, w, h, 0);
}
static void cmTexRect(float x, float y, float w, float h, GLuint tex, const float c[4]){
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor4f(c[0], c[1], c[2], c[3]);
    cmQuad(x, y, w, h, 1);
}

#elif defined(CM_BACKEND_GLES2)

static GLuint s_prog = 0;
static GLint  s_aPos, s_aUV, s_uScale, s_uColor, s_uUseTex, s_uTex;
// saved state
static GLint s_prevProg, s_prevArrayBuf, s_prevTex, s_prevActive;
static GLint s_prevBlendSrcRGB, s_prevBlendDstRGB, s_prevBlendSrcA, s_prevBlendDstA;
static GLboolean sv_blend, sv_depth, sv_cull, sv_scissor, sv_stencil;
static GLint s_prevAttrib[2][2];  // [attr][enabled, bufferBinding]

static const char* CM_VS =
    "attribute vec2 aPos; attribute vec2 aUV;\n"
    "uniform vec2 uScale;\n"     // (2/w, 2/h)
    "varying vec2 vUV;\n"
    "void main(){\n"
    "  vUV = aUV;\n"
    "  gl_Position = vec4(aPos.x*uScale.x - 1.0, 1.0 - aPos.y*uScale.y, 0.0, 1.0);\n"
    "}\n";
static const char* CM_FS =
    "precision mediump float;\n"
    "varying vec2 vUV;\n"
    "uniform vec4 uColor; uniform float uUseTex; uniform sampler2D uTex;\n"
    "void main(){\n"
    "  vec4 t = mix(vec4(1.0), texture2D(uTex, vUV), uUseTex);\n"
    "  gl_FragColor = uColor * t;\n"
    "}\n";

static GLuint cmCompile(GLenum type, const char* src){
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, 0);
    glCompileShader(sh);
    return sh;
}
static void cmEnsureProgram(void){
    if (s_prog) return;
    GLuint vs = cmCompile(GL_VERTEX_SHADER, CM_VS);
    GLuint fs = cmCompile(GL_FRAGMENT_SHADER, CM_FS);
    s_prog = glCreateProgram();
    glAttachShader(s_prog, vs); glAttachShader(s_prog, fs);
    glLinkProgram(s_prog);
    glDeleteShader(vs); glDeleteShader(fs);
    s_aPos    = glGetAttribLocation(s_prog, "aPos");
    s_aUV     = glGetAttribLocation(s_prog, "aUV");
    s_uScale  = glGetUniformLocation(s_prog, "uScale");
    s_uColor  = glGetUniformLocation(s_prog, "uColor");
    s_uUseTex = glGetUniformLocation(s_prog, "uUseTex");
    s_uTex    = glGetUniformLocation(s_prog, "uTex");
}

static void cmDrawBegin(int winW, int winH){
    cmEnsureProgram();
    glGetIntegerv(GL_CURRENT_PROGRAM, &s_prevProg);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s_prevArrayBuf);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &s_prevActive);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &s_prevTex);
    glGetIntegerv(GL_BLEND_SRC_RGB, &s_prevBlendSrcRGB);
    glGetIntegerv(GL_BLEND_DST_RGB, &s_prevBlendDstRGB);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &s_prevBlendSrcA);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &s_prevBlendDstA);
    sv_blend   = glIsEnabled(GL_BLEND);
    sv_depth   = glIsEnabled(GL_DEPTH_TEST);
    sv_cull    = glIsEnabled(GL_CULL_FACE);
    sv_scissor = glIsEnabled(GL_SCISSOR_TEST);
    sv_stencil = glIsEnabled(GL_STENCIL_TEST);
    for (int i = 0; i < 2; ++i){
        glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &s_prevAttrib[i][0]);
        glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &s_prevAttrib[i][1]);
    }
    glUseProgram(s_prog);
    glBindBuffer(GL_ARRAY_BUFFER, 0);   // client-side arrays
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUniform2f(s_uScale, 2.0f/winW, 2.0f/winH);
    glUniform1i(s_uTex, 0);
    glEnableVertexAttribArray(s_aPos);
    glEnableVertexAttribArray(s_aUV);
}
static void cmDrawEnd(void){
    for (int i = 0; i < 2; ++i){
        if (s_prevAttrib[i][0]) glEnableVertexAttribArray(i);
        else                    glDisableVertexAttribArray(i);
    }
    if (sv_depth)    glEnable(GL_DEPTH_TEST);
    if (sv_cull)     glEnable(GL_CULL_FACE);
    if (sv_scissor)  glEnable(GL_SCISSOR_TEST);
    if (sv_stencil)  glEnable(GL_STENCIL_TEST);
    if (!sv_blend)   glDisable(GL_BLEND);
    glBlendFuncSeparate(s_prevBlendSrcRGB, s_prevBlendDstRGB,
                        s_prevBlendSrcA,   s_prevBlendDstA);
    glBindTexture(GL_TEXTURE_2D, (GLuint)s_prevTex);
    glActiveTexture((GLenum)s_prevActive);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)s_prevArrayBuf);
    glUseProgram((GLuint)s_prevProg);
}
static void cmQuad(float x, float y, float w, float h){
    const float v[8]  = { x,y,  x+w,y,  x,y+h,  x+w,y+h };
    const float uv[8] = { 0,0,  1,0,    0,1,    1,1 };
    glVertexAttribPointer(s_aPos, 2, GL_FLOAT, GL_FALSE, 0, v);
    glVertexAttribPointer(s_aUV,  2, GL_FLOAT, GL_FALSE, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static void cmRect(float x, float y, float w, float h, const float c[4]){
    glUniform4fv(s_uColor, 1, c);
    glUniform1f(s_uUseTex, 0.0f);
    cmQuad(x, y, w, h);
}
static void cmTexRect(float x, float y, float w, float h, GLuint tex, const float c[4]){
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform4fv(s_uColor, 1, c);
    glUniform1f(s_uUseTex, 1.0f);
    cmQuad(x, y, w, h);
}

#endif  // backend

// draw one panel (main or flyout) of rows at (x,y,w) with given hover index
static void cmDrawPanel(CMenu* m, const CMRow* rows, int n,
                        int x, int y, int w, int hover, int withArrows,
                        int openSub){
    float panel[4], edge[4], hoverC[4], text[4], textHi[4], sep[4];
    cmColor(CM_COL_PANEL,  CM_ALPHA, panel);
    cmColor(CM_COL_EDGE,   1.0f,     edge);
    cmColor(CM_COL_HOVER,  1.0f,     hoverC);
    cmColor(CM_COL_TEXT,   1.0f,     text);
    cmColor(CM_COL_TEXTHI, 1.0f,     textHi);
    cmColor(CM_COL_SEP,    1.0f,     sep);

    int h = cmPanelH(m, rows, n);
    int padX = cmPx(m, CM_PAD_X), gutter = cmPx(m, CM_GUTTER);
    cmRect(x - 1, y - 1, w + 2, h + 2, edge);   // 1px border
    cmRect(x, y, w, h, panel);
    for (int i = 0; i < n; ++i){
        int ry = y + cmRowYOf(m, rows, i), rh = cmRowH(m, &rows[i]);
        if (cmIsSep(&rows[i].it)){
            cmRect(x + padX/2, ry + rh/2, w - padX, 1, sep);
            continue;
        }
        const float* fg = text;
        if (i == hover || i == openSub){
            cmRect(x, ry, w, rh, hoverC);
            fg = textHi;
        }
        if (rows[i].it.checked){
            int s = cmPx(m, 6);
            cmRect(x + padX/2 + cmPx(m,2), ry + (rh - s)/2, s, s, fg);
        }
        // integer-aligned 1:1 blit keeps the text crisp
        cmTexRect(x + gutter + padX/2, ry + (rh - rows[i].th)/2,
                  rows[i].tw, rows[i].th, rows[i].tex, fg);
        if (withArrows && rows[i].it.sub && m->arrowTex)
            cmTexRect(x + w - m->arrowW - cmPx(m, CM_ARROW_PAD)/2 - padX/2,
                      ry + (rh - m->arrowH)/2,
                      m->arrowW, m->arrowH, m->arrowTex, fg);
    }
}

void cm_draw(CMenu* m, int winW, int winH){
    if (!m || !m->visible) return;
    cmDrawBegin(winW, winH);
    cmDrawPanel(m, m->rows, m->count, m->x, m->y, m->w,
                m->hover, m->arrowTex != 0, m->openSub);
    if (m->openSub >= 0)
        cmDrawPanel(m, &m->subrows[m->subStart[m->openSub]],
                    m->rows[m->openSub].it.nsub,
                    m->fx, m->fy, m->fw, m->subHover, 0, -1);
    cmDrawEnd();
}

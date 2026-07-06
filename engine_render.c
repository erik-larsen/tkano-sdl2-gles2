// =============================================================================
//  engine_render.c  --  reconstructed render layer (immediate-mode GL)
//
//  Faithful reconstruction of RigidBody.exe v1.06's World_Draw (@0x40bf30) and
//  its helpers, as portable immediate-mode GL for gl4es/SDL2/GLES2.
//
//  Source functions (see ADDRESS_MAP.md):
//    World_Draw           @0x40bf30   orchestration + lighting + shadow pass
//    SetupCamera          @0x4035f0   gluLookAt(eye, center, up=+Z)
//    DrawBody             @0x404830   glMultMatrixf(body+8) + glCallList(body+0x8c)
//    DrawBodyAlt          @0x404860   ... glCallList(body+0x90)  (2nd list)
//    BuildShapeLists      @0x404100   bakes per-shape geometry + sphere-map texgen
//    CFloor::Draw         @0x40dXXX   textured 80x120 strip on z=0
//
//  Constants are EXACT (decoded from the binary). The shadow projection matrix
//  and the env-map combiner paths are reconstructed to the recovered algorithm;
//  see notes inline.  +Z is up; the ground plane is z = 0.
// =============================================================================
#include "engine.h"
#include <string.h>
#if defined(__APPLE__) && !defined(FREEGLUT_SDL2_GL4ES)
  #include <GLUT/glut.h>
#else
  #include <GL/glut.h>
#endif

// textures live in the host (rigidbody_glut.c)
extern GLuint g_texEnv, g_texFloor, g_texBody;

// =============================================================================
//  Camera  (@0x4035f0)
// =============================================================================
static void SetupCamera(const Camera* c)
{
    gluLookAt(c->eye[0], c->eye[1], c->eye[2],
              c->center[0], c->center[1], c->center[2],
              0.0, 0.0, 1.0);                 // up = +Z  (exact)
}

// =============================================================================
//  Lighting  (exact values decoded from World_Draw @0x40bf54..0x40c113)
//    model ambient (0.4,0.4,0.4,1)
//    LIGHT0: directional (-1,-1,5,0), ambient black, diffuse/specular 0.5
//    LIGHT1: positional  (50,0,50,1), ambient black, diffuse/specular 0.6
// =============================================================================
static const GLfloat kLight0Pos[4] = {-1.0f, -1.0f, 5.0f, 0.0f};
static const GLfloat kLight1Pos[4] = {50.0f, 0.0f, 50.0f, 1.0f};

static void SetupLighting(void)
{
    GLfloat amb[4]   = {0.4f, 0.4f, 0.4f, 1.0f};
    GLfloat black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    GLfloat half[4]  = {0.5f, 0.5f, 0.5f, 1.0f};
    GLfloat six[4]   = {0.6f, 0.6f, 0.6f, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);    // 0xb53
    glLightfv(GL_LIGHT0, GL_AMBIENT,  black);
    glLightfv(GL_LIGHT0, GL_DIFFUSE,  half);
    glLightfv(GL_LIGHT0, GL_SPECULAR, half);
    glLightfv(GL_LIGHT0, GL_POSITION, kLight0Pos);
    glLightfv(GL_LIGHT1, GL_AMBIENT,  black);
    glLightfv(GL_LIGHT1, GL_DIFFUSE,  six);
    glLightfv(GL_LIGHT1, GL_SPECULAR, six);
    glLightfv(GL_LIGHT1, GL_POSITION, kLight1Pos);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
}

// =============================================================================
//  Floor  (textured triangle strip; exact verts/texcoords)
//    80x120 quad on z=0, texcoords scaled (1.4 x 2.0)
// =============================================================================
static void DrawFloor(void)
{
    GLfloat white[4] = {1,1,1,1}, black[4] = {0,0,0,1};
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT,  white);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE,  white);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, black);
    glBindTexture(GL_TEXTURE_2D, g_texFloor);
    glEnable(GL_TEXTURE_2D);
    glBegin(GL_TRIANGLE_STRIP);
        glNormal3f(0.0f, 0.0f, 1.0f);
        glTexCoord2f(-1.4f, -2.0f); glVertex3f(-40.0f, -60.0f, 0.0f);
        glTexCoord2f( 1.4f, -2.0f); glVertex3f( 40.0f, -60.0f, 0.0f);
        glTexCoord2f(-1.4f,  2.0f); glVertex3f(-40.0f,  60.0f, 0.0f);
        glTexCoord2f( 1.4f,  2.0f); glVertex3f( 40.0f,  60.0f, 0.0f);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

// =============================================================================
//  Body  (@0x404830 / @0x404860): matrix + the material passes (pass 0 base /
//  1 additive specular / 2 additive env; blend/texture state set per pass in
//  World_Draw so gl4es sees homogeneous state within each pass)
// =============================================================================
static void DrawBody(const Body* b, int pass)
{
    glPushMatrix();
    glMultMatrixf(Body_Matrix(b));                       // body+0x08
    Body_DrawGeom(b, pass);                              // was glCallList(+0x90/+0x94)
    glPopMatrix();
}

static void DrawAllBodies(World* w, int pass)
{
    for (Body** p = World_BodiesBeg(w); p != World_BodiesEnd(w); ++p)
        DrawBody(*p, pass);
    Body* extra = World_ExtraBody(w);
    if (extra) DrawBody(extra, pass);                    // World+0x2c
}

// bare-geometry silhouettes (list1 @0x404830) for the shadow passes
static void DrawAllBodiesBare(World* w)
{
    for (Body** p = World_BodiesBeg(w); p != World_BodiesEnd(w); ++p){
        glPushMatrix(); glMultMatrixf(Body_Matrix(*p)); Body_DrawBare(*p); glPopMatrix();
    }
    Body* extra = World_ExtraBody(w);
    if (extra){ glPushMatrix(); glMultMatrixf(Body_Matrix(extra)); Body_DrawBare(extra); glPopMatrix(); }
}

// =============================================================================
//  Planar shadow projection onto z=0 (@0x40c562 / @0x40c668):
//  m = dot(p,L)*I - L (x) p for plane p=(0,0,1,0); handles directional (w=0)
//  and positional (w=1) lights. Column-major for glMultMatrixf.
// =============================================================================
static void ShadowMatrix(float m[16], const float L[4])
{
    memset(m, 0, 16 * sizeof(float));
    m[0]  = L[2];
    m[5]  = L[2];
    m[8]  = -L[0];
    m[9]  = -L[1];
    m[10] = 0.0f;
    m[11] = -L[3];
    m[15] = L[2];
}

// one multiplicative shadow pass (@0x40c4f8..0x40c642): darken the already-
// drawn floor where the flattened silhouettes land, each pixel at most once
static void ShadowPass(World* w, const float L[4], float darken)
{
    float m[16];
    ShadowMatrix(m, L);
    glStencilFunc(GL_EQUAL, 0, 1);                // 0x202: only untouched pixels
    glStencilMask(1);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);       // mark so overlaps darken once
    glColor3f(darken, darken, darken);
    glPushMatrix();
    glMultMatrixf(m);
    DrawAllBodiesBare(w);
    glPopMatrix();
    glClear(GL_STENCIL_BUFFER_BIT);
}

// =============================================================================
//  World_Draw  (@0x40bf30, env/shadow mode 1 path @0x40c4e0)  -- order:
//  lit floor -> multiplicative stencil shadows (one per light, depth test
//  OFF, blend ZERO/SRC_COLOR) -> lit bodies (+ additive env pass).
// =============================================================================
void World_Draw(World* w)
{
    glLoadIdentity();
    SetupCamera(World_Cam(w));
    glPushAttrib(GL_ALL_ATTRIB_BITS);                // 0xfffff
    SetupLighting();

    DrawFloor();

    if (World_ShadowOn(w)) {
        glDisable(GL_LIGHTING);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ZERO, GL_SRC_COLOR);          // multiply dst by color
        glEnable(GL_STENCIL_TEST);
        ShadowPass(w, kLight0Pos, 0.7f);             // @0x40c54d
        ShadowPass(w, kLight1Pos, 0.8f);             // @0x40c653
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_LIGHTING);
    }

    // --- bodies: base pass (textured diffuse, list2 pass 1) ---
    glBindTexture(GL_TEXTURE_2D, g_texBody);
    glEnable(GL_TEXTURE_2D);
    DrawAllBodies(w, 0);
    glDisable(GL_TEXTURE_2D);

    // --- additive specular highlights over the same depth (list2 pass 2) ---
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    DrawAllBodies(w, 1);

    // --- additive env reflection (list3 @0x404306) ---
    if (World_EnvMode(w)){
        glBindTexture(GL_TEXTURE_2D, g_texEnv);
        glEnable(GL_TEXTURE_2D);
        glDisable(GL_LIGHTING);
        glColor3f(0.3f, 0.3f, 0.25f);                // exact tint (@0x404344)
        glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
        glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
        glEnable(GL_TEXTURE_GEN_S);
        glEnable(GL_TEXTURE_GEN_T);
        DrawAllBodies(w, 2);
        glDisable(GL_TEXTURE_GEN_S);
        glDisable(GL_TEXTURE_GEN_T);
        glDisable(GL_TEXTURE_2D);
        glEnable(GL_LIGHTING);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    glPopAttrib();
}

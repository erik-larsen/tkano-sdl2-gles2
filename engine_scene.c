// =============================================================================
//  engine_scene.c  --  world, gravity, walls, camera + the 11 exact scenes
//
//  All 11 scene builders are decoded exactly from the binary (constants,
//  positions, orientations); names from the title-bar table @0x421290:
//  Billiards 1 / Rings 1 / Bowling / Rail and Balls / Spinning Tops /
//  Billiards 2 / A Disk on Balls / Tower / Billiards 3 / Dominoes / Rings 2.
//  Gravity (0,0,-500), walls, camera, Scatter and interaction all match the
//  recovered functions (see ADDRESS_MAP.md v7).
// =============================================================================
#include "engine.h"
#include <stdlib.h>
#include <string.h>

extern void Body_UpdateMatrix(Body*);

// ---- exact globals ----
Vec3 g_externalTorque = {0,0,0};          // DAT_00463f80 (seeded by interaction)
Vec3 GravityAt(Vec3 pos){ (void)pos; return v3(0.0f, 0.0f, GRAVITY_Z); }  // FUN_0040b970

// ---- simple fixed pools (a real scene loader would allocate dynamically) ----
#define MAX_BODIES 64
#define MAX_SHAPES 128
static Body   s_bodies[MAX_BODIES];
static Body*  s_bodyPtrs[MAX_BODIES];
static Shape  s_shapes[MAX_SHAPES];
static int    s_nBodies = 0, s_nShapes = 0;

static Shape* s_partSlots[MAX_SHAPES];

// begin a body (identity orientation, default material)
static Body* NewBody(void){
    Body* b = &s_bodies[s_nBodies];
    memset(b, 0, sizeof(*b));
    b->axisU = v3(1,0,0); b->axisV = v3(0,1,0); b->axisW = v3(0,0,1);
    b->restitution = 0.7f; b->friction = 0.4f;   // CBody ctor @0x402b07/0x402b13
    b->partsBeg = &s_partSlots[s_nShapes];
    b->partsEnd = b->partsBeg;
    return b;
}
// add a shape to the in-progress body
// radius: sphere r / torus MAJOR / cylinder r.  tube: torus TUBE / cyl FULL length.
static Shape* AddShape(Body* b, ShapeKind kind, Vec3 lp, float radius, float tube, float mass){
    Shape* s = &s_shapes[s_nShapes];
    memset(s, 0, sizeof(*s));
    s->kind = kind; s->localPos = lp; s->axis = v3(0,0,1);
    s->radius = radius; s->tubeRadius = tube; s->mass = mass;
    s->visible = 1; s->collidable = 1; s->parent = b;
    s_partSlots[s_nShapes] = s;
    s_nShapes++;
    b->partsEnd = &s_partSlots[s_nShapes];
    return s;
}
// finalize: mass props (recenters parts to COM), place, bounding radius
static Body* FinishBody(World* w, Body* b, Vec3 pos, int addToList){
    // random per-body tint (CInertialBody ctor @0x405ace): each channel
    // rand()*0.4/32767 + 0.5, i.e. uniform in [0.5, 0.9]
    for (int i = 0; i < 3; ++i)
        b->color[i] = (float)(rand() & 32767) * 1.22074034e-05f + 0.5f;
    ComputeMassProperties(b);
    b->pos = pos;
    float br = 0.0f;
    for (Shape** sp = b->partsBeg; sp != b->partsEnd; ++sp){
        float d = len((*sp)->localPos) + Shape_BoundRadius(*sp);
        if (d > br) br = d;
    }
    b->boundRadius = br;
    Body_UpdateMatrix(b);   // geometry drawn directly (Body_DrawGeom); no lists
    if (addToList){ s_bodyPtrs[s_nBodies] = b; s_nBodies++; w->end = s_bodyPtrs + s_nBodies; }
    return b;
}
static void SetBasis(Body* b, Vec3 u, Vec3 v, Vec3 w){
    b->axisU = u; b->axisV = v; b->axisW = w; Body_UpdateMatrix(b);
}

// convenience: single-sphere body added to the world
static Body* AddSphere(World* w, Vec3 pos, float radius, float mass){
    Body* b = NewBody();
    AddShape(b, SHAPE_SPHERE, v3(0,0,0), radius, 0, mass);
    return FinishBody(w, b, pos, 1);
}

// cue/extra body (world+0x2c, never in the vector): plain MakeSphereBody
static void Cue(World* w, float mass, float radius, float z){
    Body* c = NewBody(); AddShape(c, SHAPE_SPHERE, v3(0,0,0), radius, 0, mass);
    w->extra = FinishBody(w, c, v3(0,-50,z), 0);
}

// -----------------------------------------------------------------------------
//  Scene 0 -- Billiards  (@0x4086a0, exact)
//   one ball at (0,-30,3.5), a triangular rack (rows of 1/2/3, spacing 7.35),
//   and the cue (m10 r2) at (0,-50,3).
// -----------------------------------------------------------------------------
static void BuildBilliards(World* w){
    AddSphere(w, v3(0, -30, 3.5f), 3.5f, 30.0f);
    float rowY = -8.487048f;
    for (int row = 0; row < 3; ++row){
        float x = row * -3.6749997f;
        float y = rowY + 15.0f;
        for (int k = 0; k <= row; ++k){
            AddSphere(w, v3(x, y, 3.5f), 3.5f, 30.0f);
            x += 7.3499994f;
        }
        rowY += 6.365286f;
    }
    Cue(w, 10.0f, 2.0f, 3.0f);
}

// single-shape body helpers (positions/orientation applied by the caller)
static Body* AddTorusB(World* w, Vec3 pos, float tube, float major, float mass){
    Body* b = NewBody(); AddShape(b, SHAPE_TORUS, v3(0,0,0), major, tube, mass);
    return FinishBody(w, b, pos, 1);
}
static Body* AddCylinderB(World* w, Vec3 pos, float radius, float length, float mass){
    Body* b = NewBody(); AddShape(b, SHAPE_CYLINDER, v3(0,0,0), radius, length, mass);
    return FinishBody(w, b, pos, 1);
}

// 1 (@0x4087e0, exact): three falling rings (torus tube 1.5 / major 6, m50)
//   flat, 45deg-tilted, and upright; cue m10 r2 at (0,-50,4)
static void BuildScene1(World* w){
    const float s = 0.70710678f;
    AddTorusB(w, v3(-8,0,20), 1.5f, 6.0f, 50.0f);              // identity basis
    SetBasis(AddTorusB(w, v3( 0,0,20), 1.5f, 6.0f, 50.0f),     // tilted 45 about X
             v3(1,0,0), v3(0,-s,s), v3(0,s,s));
    SetBasis(AddTorusB(w, v3( 8,0,20), 1.5f, 6.0f, 50.0f),     // upright, axis +Y
             v3(1,0,0), v3(0,0,1), v3(0,1,0));
    Cue(w, 10.0f, 2.0f, 4.0f);
}
// 2 (@0x408ab0, exact): bowling -- ball m50 r4 + triangle of 6 standing
//   columns (cylinder r2.5, half-len 8 -> height 16, at z=8) + cue
static void BuildScene2(World* w){
    AddSphere(w, v3(0,-30,4), 4.0f, 50.0f);
    float dy = 1.73205078f * 4.5f;
    float yAcc = dy * -1.33333337f;
    for (int i = 0; i < 3; ++i){
        float x = (float)i * -4.5f;
        float y = yAcc + 15.0f;
        for (int j = 0; j <= i; ++j){
            AddCylinderB(w, v3(x, y, 8.0f), 2.5f, 16.0f, 20.0f);
            x += 9.0f;
        }
        yAcc += dy;
    }
    Cue(w, 10.0f, 2.0f, 5.0f);
}
// 3 (@0x408bf0, exact): circular track -- ONE composite body of two flat
//   concentric tori (tube 1.5, majors 21 and 29, m10 each) at z=1.5 with
//   5 balls (m20 r3.5) in the groove at ring radius 25, z=4.6; cue
static void BuildScene3(World* w){
    Body* track = NewBody();
    AddShape(track, SHAPE_TORUS, v3(0,0,0), 21.0f, 1.5f, 10.0f);
    AddShape(track, SHAPE_TORUS, v3(0,0,0), 29.0f, 1.5f, 10.0f);
    FinishBody(w, track, v3(0,0,1.5f), 1);
    for (float t = 0.2f; t < 6.28318548f; t += 6.28318548f*0.2f)
        AddSphere(w, v3(cosf(t)*25.0f, sinf(t)*25.0f, 4.6f), 3.5f, 20.0f);
    Cue(w, 10.0f, 2.0f, 5.0f);
}
// 4 (@0x408e50, exact): spinning tops -- 2x (5-part top + random 3-sphere
//   top) + lone ball, all placed/spun by Scatter; cue m10 r1.5 at (0,-50,4)
static void BuildScene4(World* w){
    for (int iter = 0; iter < 2; ++iter){
        Body* a = NewBody();                                   // composite A: top
        AddShape(a, SHAPE_SPHERE,   v3(0,0,-5), 0.4f, 0, 0.0f);      // tip knob
        AddShape(a, SHAPE_SPHERE,   v3(0,0, 0), 3.0f, 0, 5.0f);      // core
        AddShape(a, SHAPE_SPHERE,   v3(0,0, 4), 2.0f, 0, 2.0f);      // crown
        AddShape(a, SHAPE_TORUS,    v3(0,0, 2), 5.0f, 1.0f, 3.0f);   // ring
        AddShape(a, SHAPE_CYLINDER, v3(0,0,-3), 0.3f, 4.0f, 0.0f)    // spindle
            ->collidable = 0;                                        // flags (1,0)
        FinishBody(w, a, v3(0,0,0), 1);

        float k = (float)(rand() & 32767) * 1.22074052e-05f + 0.8f;  // [0.8,1.2]
        Body* b = NewBody();                                   // composite B
        Shape* s = AddShape(b, SHAPE_SPHERE, v3(0,0,-4.0f*k), k, 0, 2.0f);
        s->visible = 0; s->collidable = 0;                           // flags (0,0)
        AddShape(b, SHAPE_SPHERE, v3(0,0,0),       4.0f*k, 0, 10.0f);
        AddShape(b, SHAPE_SPHERE, v3(0,0,5.0f*k),  3.0f*k, 0, 0.0f);
        FinishBody(w, b, v3(0,0,0), 1);
    }
    Body* ball = NewBody();
    AddShape(ball, SHAPE_SPHERE, v3(0,0,0), 3.5f, 0, 20.0f);
    FinishBody(w, ball, v3(0,0,0), 1);
    Cue(w, 10.0f, 1.5f, 4.0f);
    World_Scatter(w);                                          // @0x409301
}
// 6 (@0x409910, exact): Disk on Balls -- big disk (cylinder r12, thickness 2,
//   m50) at (0,-29,7) with a tiny random tilt, on a 9-row zig-zag line of
//   balls (m30 r3; even rows 1 at x=0, odd rows 2 at x=-6/+6); cue at z=6
static void BuildScene6(World* w){
    Body* d = AddCylinderB(w, v3(0,-29,7), 12.0f, 2.0f, 50.0f);
    {   // random tilt <= ~0.014 rad (@0x40994a..0x409aa1); reflected frame as shipped
        float r1 = (float)(rand()&32767), r2 = (float)(rand()&32767);
        float r3 = (float)(rand()&32767), r4 = (float)(rand()&32767);
        Vec3 V  = v3(r1*3.05185094e-05f*0.01f, 1.0f, r2*3.05185097e-07f);
        Vec3 wl = norml(v3(r3*3.05185094e-05f*0.01f, r4*3.05185097e-07f, 1.0f));
        Vec3 vv = norml(cross(V, wl));
        Vec3 uu = norml(cross(wl, vv));
        SetBasis(d, uu, vv, wl);
    }
    float y = -36.0f;
    for (int i = 0; i < 9; ++i){
        int n = (i % 2) + 1;
        float x = (float)(n - 1) * -6.0f;
        for (int j = 0; j < n; ++j){
            AddSphere(w, v3(x, y, 3.0f), 3.0f, 30.0f);
            x += 12.0f;
        }
        y += 9.0f;
    }
    Cue(w, 10.0f, 2.0f, 6.0f);
}
// 5 (@0x409320, exact): billiards 2 -- striker + 10-ball rack fenced by a
//   triangle of three lying rods (cylinder r2, half-len 12)
static void BuildScene5(World* w){
    AddSphere(w, v3(0,-30,3), 3.0f, 30.0f);
    float s = 1.73205078f * 3.14999986f;             // sqrt3 * 3.15
    float y = s * -2.0f;
    for (int i = 0; i < 4; ++i){
        float x = (float)i * -3.14999986f;
        for (int j = 0; j <= i; ++j){
            AddSphere(w, v3(x, y + 15.0f, 3.0f), 3.0f, 30.0f);
            x += 6.29999971f;
        }
        y += s;
    }
    float h = (1.73205078f + 1.0f) * 3.14999986f + 2.0f;   // 10.6059595
    static const float D[3][3] = {{0,1,0},{0.86602539f,-0.5f,0},{-0.86602539f,-0.5f,0}};
    static const float A[3][3] = {{1,0,0},{0.5f,0.86602539f,0},{-0.5f,0.86602539f,0}};
    static const float VZ[3]   = {-1, 1, -1};        // as-shipped (left-handed frames)
    for (int k = 0; k < 3; ++k){
        Body* rod = AddCylinderB(w, v3(D[k][0]*h, D[k][1]*h + 15.0f, 2.0f), 2.0f, 24.0f, 50.0f);
        SetBasis(rod, v3(D[k][0],D[k][1],D[k][2]), v3(0,0,VZ[k]), v3(A[k][0],A[k][1],A[k][2]));
    }
    Cue(w, 10.0f, 2.0f, 3.0f);
}
// 7 (@0x409ba0, exact): log-cabin tower -- 8 alternating layers of 2 shrinking
//   rods (r1.5) pre-settled into each other + heavy ball (m50 r4) + cue
static float frand11(void){ return (float)(rand() & 32767) * 6.10370189e-05f - 1.0f; }
static void BuildScene7(World* w){
    AddSphere(w, v3(0,-30,4), 4.0f, 50.0f);
    float P = 10.0f, L = 15.0f, acc = -1.4249999523f;
    float Z = 2.8050000668f;
    for (int it = 0; it < 4; ++it){
        acc += Z;                                    // layer along X
        Body* r1 = AddCylinderB(w, v3(0.01f*frand11(), -0.6f*L + 0.01f*frand11(), acc), 1.5f, 2.0f*L, P);
        SetBasis(r1, v3(0,0,1), v3(0,1,0), v3(1,0,0));
        Body* r2 = AddCylinderB(w, v3(0, 0.6f*L, acc), 1.5f, 2.0f*L, P);
        SetBasis(r2, v3(0,0,1), v3(0,1,0), v3(1,0,0));
        L *= 0.899999976f; P *= 0.899999976f;
        Z = (float)(3.0 - (3.0 - (double)Z)*0.5);
        acc += Z;                                    // layer along Y
        Body* r3 = AddCylinderB(w, v3(-0.6f*L + 0.01f*frand11(), 0.01f*frand11(), acc), 1.5f, 2.0f*L, P);
        SetBasis(r3, v3(0,0,1), v3(-1,0,0), v3(0,1,0));
        Body* r4 = AddCylinderB(w, v3(0.6f*L, 0, acc), 1.5f, 2.0f*L, P);
        SetBasis(r4, v3(0,0,1), v3(-1,0,0), v3(0,1,0));
        L *= 0.899999976f; P *= 0.899999976f;
        Z = (float)(3.0 - (3.0 - (double)Z)*0.5);
    }
    Cue(w, 10.0f, 2.0f, 5.0f);
}
// 8 (@0x40a100, exact): ball pyramid in a log corral -- heavy striker (m120
//   r3.9), 10-ball tetrahedral pyramid with tiny jitter, 3 lying logs and
//   3 standing pillars around it; cue m10 r2.5 at (0,-50,4)
static void BuildScene8(World* w){
    AddSphere(w, v3(0,-30,3.9f), 3.9f, 120.0f);
    const Vec3 center = v3(0,15,0);
    float rowStep = 1.73205078f * 3.0f;              // 5.1961522
    float layerH  = 2.97f * (float)sqrt(8.0/3.0);    // 4.8499899
    float z = 2.0f*layerH + 3.0f;                    // 12.699980
    for (int i = 0; i < 3; ++i){
        float y = (float)i * rowStep * -0.666666687f;
        for (int j = 0; j <= i; ++j){
            float x = (float)j * -3.0f;
            for (int k = 0; k <= j; ++k){
                float jy = (float)(rand()&32767)*3.05185094e-05f;
                float jx = (float)(rand()&32767)*3.05185094e-05f;
                float jz = (float)(rand()&32767)*3.05185094e-05f;
                AddSphere(w, v3(center.x + x + jx*0.05f,
                                center.y + y + jy*0.05f,
                                center.z + z + jz*0.05f), 3.0f, 30.0f);
                x += 6.0f;
            }
            y += rowStep;
        }
        z -= layerH;
    }
    static const float RA[3][3] = {{0,1,0},{0.86602539f,-0.5f,0},{-0.86602539f,-0.5f,0}};
    static const float RB[3][3] = {{1,0,0},{0.5f,0.86602539f,0},{-0.5f,0.86602539f,0}};
    static const float RV[3]    = {1, -1, 1};        // as-shipped v = B x A
    float s1 = (1.73205078f*0.666666687f + 1.0f)*3.0f + 1.8f;   // 8.2641020
    float s2 = (1.73205078f*0.666666687f + 1.0f)*3.0f + 6.3f;   // 12.764102
    for (int k = 0; k < 3; ++k){
        Body* log = AddCylinderB(w, v3(center.x + RA[k][0]*s1,
                                       center.y + RA[k][1]*s1, 2.0f), 2.0f, 18.0f, 50.0f);
        SetBasis(log, v3(RA[k][0],RA[k][1],RA[k][2]), v3(0,0,RV[k]), v3(RB[k][0],RB[k][1],RB[k][2]));
    }
    for (int k = 0; k < 3; ++k)
        AddCylinderB(w, v3(center.x + RA[k][0]*s2, center.y + RA[k][1]*s2, 6.0f),
                     2.5f, 12.0f, 50.0f);
    Cue(w, 10.0f, 2.5f, 4.0f);
}
// 9 (@0x40ac70, exact): circular palisade -- 21 standing tri-rod columns on a
//   radius-30 circle with an entrance gap facing the cue; cue at (0,-50,12)
static void BuildScene9(World* w){
    for (float th = 0.300000012f; th < 6.28318548f - 0.200000003f;
              th += 6.28318548f * 0.0454545468f){
        Body* b = NewBody();
        AddShape(b, SHAPE_CYLINDER, v3(-2,0,0), 1.20000005f, 12.0f, 20.0f);
        AddShape(b, SHAPE_CYLINDER, v3( 0,0,0), 1.0f, 11.6000004f, 20.0f);
        AddShape(b, SHAPE_CYLINDER, v3( 2,0,0), 1.20000005f, 12.0f, 20.0f);
        FinishBody(w, b, v3(30.0f*sinf(th), -30.0f*cosf(th), 6.0f), 1);
        SetBasis(b, v3(sinf(th),-cosf(th),0), v3(-cosf(th),-sinf(th),0), v3(0,0,1));
    }
    Cue(w, 10.0f, 2.0f, 12.0f);
}
// 10 (@0x40b000, exact): serpentine slalom -- 11 standing rings (torus tube
//   1.5 / major 6.5, m50) along x=10sin(2 pi t), y=90t-40, each perpendicular
//   to the path, arc-length spaced ~9.9; cue m10 r3 lobbed from (0,-50,12)
static void BuildScene10(World* w){
    for (float t = 0.0f; t < 1.0f; ){
        float c = cosf(6.28318548f * t);
        Body* r = AddTorusB(w, v3(sinf(6.28318548f*t)*10.0f, t*90.0f - 40.0f, 8.0f),
                            1.5f, 6.5f, 50.0f);
        Vec3 wr = norml(v3(c * (6.28318548f/9.0f), 1.0f, 0.0f));
        Vec3 vr = norml(cross(wr, v3(0,0,1)));
        Vec3 ur = norml(cross(vr, wr));
        SetBasis(r, ur, vr, wr);
        t += 0.109999999f / sqrtf(1.0f + c*c*(6.28318548f*6.28318548f)/81.0f);
    }
    Cue(w, 10.0f, 3.0f, 12.0f);
}

static void BuildScene(World* w, int idx){
    s_nBodies = 0; s_nShapes = 0;
    w->beg = s_bodyPtrs; w->end = s_bodyPtrs; w->extra = 0; w->accum = 0.0f;
    switch (idx % 11){
        case 0:  BuildBilliards(w); break;   // @0x4086a0  billiards
        case 1:  BuildScene1(w);    break;   // @0x4087e0  three falling rings (chain)
        case 2:  BuildScene2(w);    break;   // @0x408ab0  bowling columns
        case 3:  BuildScene3(w);    break;   // @0x408bf0  ring track + balls
        case 4:  BuildScene4(w);    break;   // @0x408e50  spinning tops (scattered)
        case 5:  BuildScene5(w);    break;   // @0x409320  billiards 2 + rod fence
        case 6:  BuildScene6(w);    break;   // @0x409910  disk on balls
        case 7:  BuildScene7(w);    break;   // @0x409ba0  log-cabin tower
        case 8:  BuildScene8(w);    break;   // @0x40a100  ball pyramid in log corral
        case 9:  BuildScene9(w);    break;   // @0x40ac70  circular palisade
        case 10: BuildScene10(w);   break;   // @0x40b000  slalom rings
        default: BuildBilliards(w); break;
    }
    // World_Reset tail (@0x40b668..0x40b690): cue gets restitution -1.0 and
    // friction 0.8 (body +0xec/+0xf0); picked defaults to bodies[1]
    if (w->extra){ w->extra->restitution = -1.0f; w->extra->friction = 0.8f; }
    w->picked = (s_nBodies > 1) ? s_bodyPtrs[1] : (s_nBodies ? s_bodyPtrs[0] : w->extra);
}

World* World_Create(void){
    static World w;
    memset(&w, 0, sizeof(w));
    // Camera_Init @0x402f90: eye (0,-150,100), center (0,0,0.5), then
    // dist/yaw/pitch derived (@0x403370): dist ~180.0007, yaw -pi/2, pitch ~0.58569
    w.cam.eye[0]=0; w.cam.eye[1]=-150; w.cam.eye[2]=100;
    w.cam.center[0]=0; w.cam.center[1]=0; w.cam.center[2]=0.5f;
    {
        float dx = w.cam.eye[0]-w.cam.center[0], dy = w.cam.eye[1]-w.cam.center[1];
        float dz = w.cam.eye[2]-w.cam.center[2];
        w.cam.dist  = sqrtf(dx*dx+dy*dy+dz*dz);
        w.cam.yaw   = atan2f(dy, dx);
        w.cam.pitch = asinf(dz / w.cam.dist);
    }
    // planes: floor z=0 (+Z), 4 walls matching the 80x120 floor quad
    w.planes[0] = (Plane){ 0, 0, 1,  0 };   // floor   z >= 0
    w.planes[1] = (Plane){ 1, 0, 0, 40 };   // x = -40
    w.planes[2] = (Plane){-1, 0, 0, 40 };   // x =  40
    w.planes[3] = (Plane){ 0, 1, 0, 60 };   // y = -60
    w.planes[4] = (Plane){ 0,-1, 0, 60 };   // y =  60
    w.shadowOn = 2; w.envMode = 1; w.sceneIndex = 0;   // True Shadow + env map (@0x40b30a)
    BuildScene(&w, 0);
    return &w;
}

// ---- lifecycle / input (recovered semantics) ----
void World_CycleScene(World* w, int dir){          // @0x40b540
    w->sceneIndex = (w->sceneIndex + dir + 11) % 11;
    BuildScene(w, w->sceneIndex);                  // @0x40b560 dispatches 11 builders
}
void World_Reset(World* w){ BuildScene(w, w->sceneIndex); }

void World_GrabBody(World* w, int idx){            // @0x40b920 (digits / numpad-minus)
    if (idx < 0) { w->picked = w->extra; w->hasPicked = 1; return; }
    if (idx < (int)(w->end - w->beg)) { w->picked = w->beg[idx]; w->hasPicked = 1; }
    else w->hasPicked = 0;
}
void World_ToggleFollow(World* w){ w->hasPicked = !w->hasPicked; }  // 'F' / menu 0x9C4D
// Body_Scatter @0x405de0: random re-pose -- position, ORIENTATION, velocity
// and spin, weighted 60/20/20 across three behaviors
static float rnd01(void){ return (float)(rand() & 32767) / 32767.0f; }
static float rndrange(float lo, float hi){ return lo + rnd01()*(hi-lo); }
static void ScatterOne(Body* b){
    const float TWO_PI = 6.2831853f;
    float R = b->boundRadius, r = rnd01();
    Vec3 axis, om;
    b->pos.x = rndrange(-20,20); b->pos.y = rndrange(-20,20);
    if (r < 0.6f){                                   // toss flat, spin about Z
        b->pos.z = rndrange(R, 1.5f*R);
        axis = norml(v3(rndrange(-0.5f,0.5f), rndrange(-0.5f,0.5f),
                        (rnd01() < 0.8f) ? 1.0f : -1.0f));
        b->vel = v3(rndrange(-30,30), rndrange(-30,30), 0);
        om = scale(v3(0,0,1), (10.0f + rnd01()*20.0f) * TWO_PI *
                              ((rnd01() < 0.5f) ? -1.0f : 1.0f));
    } else if (r < 0.8f){                            // hurl upward, tumbling
        b->pos.z = rndrange(R, 2.0f*R);
        axis = norml(v3(rndrange(-1,1), rndrange(-1,1), rndrange(-1,1)));
        b->vel = v3(rndrange(-50,50), rndrange(-50,50), rnd01()*200.0f);
        om = scale(v3(rndrange(-1,1), rndrange(-1,1), rndrange(-1,1)), rnd01()*5.0f*TWO_PI);
    } else {                                         // spinning-top launch
        b->pos.z = rndrange(R, 1.5f*R);
        axis = norml(v3(rndrange(-1,1), rndrange(-1,1), 0.1f*rndrange(-1,1)));
        b->vel = v3(rndrange(-50,50), rndrange(-50,50), rnd01()*70.0f);
        om = scale(axis, (10.0f + rnd01()*10.0f) * TWO_PI *
                         ((rnd01() < 0.5f) ? -1.0f : 1.0f));
    }
    // orient the body: w = axis, rebuild an orthonormal frame around it
    Vec3 wax = axis;
    Vec3 vax = norml(cross(wax, (fabsf(wax.y) < 0.9f) ? v3(0,1,0) : v3(1,0,0)));
    Vec3 uax = cross(vax, wax);
    b->axisU = uax; b->axisV = vax; b->axisW = wax;
    b->omega = om;
    Body_UpdateMatrix(b);
}
void World_Scatter(World* w){                        // F4 (@0x40b9b0)
    for (Body** p = w->beg; p != w->end; ++p) ScatterOne(*p);
}

// ---- render accessors ----
Camera* World_Cam(World* w){ return &w->cam; }
Body**  World_BodiesBeg(World* w){ return w->beg; }
Body**  World_BodiesEnd(World* w){ return w->end; }
Body*   World_ExtraBody(World* w){ return w->extra; }
Body*   World_Floor(World* w){ (void)w; return 0; }   // floor drawn as a quad in render
int     World_ShadowOn(World* w){ return w->shadowOn; }
int     World_EnvMode(World* w){ return w->envMode; }

// ---- menu toggles (host) ----
int  g_envMapMaxMode = 1;   // env mapping is a boolean (menu 0x9C4A)
// shadow mode 0/1/2 = None / Fake / True (menu 0x9C4C/51/52); default 2.
// Mode 2's extra stencil relight pass is rendered like mode 1 here.
void World_ToggleShadow(World* w){ w->shadowOn = (w->shadowOn + 1) % 3; }
void World_SetRollingCue(World* w, int on){ w->rollingCue = on; }
int  World_RollingCue(World* w){ return w->rollingCue; }
void World_SetEnvMode(World* w, int mode){
    if (mode < 0) mode = 0;
    if (mode > g_envMapMaxMode) mode = g_envMapMaxMode;
    w->envMode = mode;
}

// =============================================================================
//  Camera + interaction  (FUN_00403040 follow, FUN_00403400 orbit, World_Step
//  velocity injection). +Z up; eye orbits the look-at center on a sphere.
// =============================================================================
static int s_orbYaw = 0, s_orbPitch = 0, s_orbDist = 0;   // held-key state (-1/0/+1)

void World_OrbitInput(World* w, int dyaw, int dpitch, int ddist){
    (void)w; s_orbYaw = dyaw; s_orbPitch = dpitch; s_orbDist = ddist;
}

// per-frame drag input (host mirrors the globals @0x463a00/04 + button state)
static float s_dragVX = 0, s_dragVY = 0;
static int   s_dragMode = 0;
static Vec3  s_cueTarget = {0,0,0};
void World_SetDragInput(World* w, float dvx, float dvy, int mode){
    (void)w; s_dragVX = dvx; s_dragVY = dvy; s_dragMode = mode;
}
void World_SetCueTarget(World* w, Vec3 target){ (void)w; s_cueTarget = target; }

// mouse-orbit deltas (port addition): accumulated by the host, consumed once
// per World_UpdateCamera tick after yaw/pitch are re-derived from eye/center
static float s_mobYaw = 0, s_mobPitch = 0;
void World_MouseOrbit(World* w, float dyaw, float dpitch){
    (void)w; s_mobYaw += dyaw; s_mobPitch += dpitch;
}

// World_Step @0x40ba2e..0x40bafd: EVERY unpaused step sets the cue body's
// velocity -- from the drag when a button/modifier is down, else to zero
// (global @0x464118). The cue "hovers" until flung; only world+0x2c is driven.
void World_ApplyDragToCue(World* w, float dt){
    Body* b = w->extra;
    if (!b) return;
    float th = w->cam.yaw, s = sinf(th), c = cosf(th);
    if (s_dragMode == 3){          // cursor-track: cover target - pos in one frame,
        b->vel = (dt > 0.0f)       // so the cue follows the pointer 1:1
               ? scale(sub(s_cueTarget, b->pos), 1.0f/dt) : v3(0,0,0);
    } else if (s_dragMode == 1){   // Ctrl or left button (@0x40baa3)
        b->vel = v3((c*s_dragVY + s*s_dragVX) * -200.0f,
                    (s*s_dragVY - c*s_dragVX) * -200.0f, 0.0f);
    } else if (s_dragMode == 2){   // Shift or middle button (@0x40ba62)
        b->vel = v3(s*s_dragVX * -100.0f, c*s_dragVX * 100.0f, s_dragVY * 50.0f);
    } else if (w->rollingCue){     // no drag, rolling cue: glide out the
        // release velocity -- a cursor-track drag released mid-motion FLINGS
        // the cue, which decays to a stop instead of freezing instantly
        b->vel = scale(b->vel, expf(-dt * 2.5f));
        if (len(b->vel) < 2.0f) b->vel = v3(0,0,0);
    } else {                       // no drag: hold the cue in place (@0x40ba58)
        b->vel = v3(0,0,0);
    }
}

// camera update: smooth-follow (CameraFollow @0x403040), orbit (@0x403400)
void World_UpdateCamera(World* w, float dt){
    Camera* cm = &w->cam;
    // follow: center chases the picked body (when follow is on), else the
    // fixed point (0,0,0.5); eye stays put and the angles are re-derived
    {
        float tgt[3] = {0.0f, 0.0f, 0.5f};
        if (w->hasPicked && w->picked){
            tgt[0] = w->picked->pos.x; tgt[1] = w->picked->pos.y; tgt[2] = w->picked->pos.z;
        }
        for (int i=0;i<3;++i){
            cm->centerV[i] = (1.0f - 0.1f*dt)*cm->centerV[i] + 0.1f*(tgt[i]-cm->center[i]);
            cm->center[i]  = (1.0f - 5.0f*dt)*cm->center[i] + 5.0f*dt*tgt[i] + dt*cm->centerV[i];
        }
        float dx = cm->eye[0]-cm->center[0], dy = cm->eye[1]-cm->center[1];
        float dz = cm->eye[2]-cm->center[2];
        float d  = sqrtf(dx*dx+dy*dy+dz*dz);
        if (d > 0.0001f){
            cm->dist = d; cm->yaw = atan2f(dy,dx); cm->pitch = asinf(dz/d);
        }
    }
    // mouse orbit: immediate (unsmoothed) deltas so the view tracks the drag
    cm->yaw += s_mobYaw; cm->pitch += s_mobPitch;
    s_mobYaw = s_mobPitch = 0.0f;
    // orbit: ease angular velocities toward held-key targets, then integrate
    float f = dt*10.0f, g = 1.0f - f;
    cm->yawV   = f*(float)s_orbYaw   + g*cm->yawV;
    cm->pitchV = f*(float)s_orbPitch + g*cm->pitchV;
    cm->distV  = f*(float)(s_orbDist*150) + g*cm->distV;
    if (fabsf(cm->yawV)<0.01f)   cm->yawV=0;
    if (fabsf(cm->pitchV)<0.01f) cm->pitchV=0;
    if (fabsf(cm->distV)<0.05f)  cm->distV=0;
    cm->yaw   += dt*cm->yawV;
    cm->pitch += dt*cm->pitchV;
    cm->dist  += dt*cm->distV;
    if (cm->pitch < -1.5393804f) cm->pitch = -1.5393804f;   // clamp +-88.2 deg
    if (cm->pitch >  1.5393804f) cm->pitch =  1.5393804f;
    if (cm->dist  <  5.0f)       cm->dist  =  5.0f;
    float cp = cosf(cm->pitch);
    cm->eye[0] = cosf(cm->yaw)*cm->dist*cp + cm->center[0];
    cm->eye[1] = sinf(cm->yaw)*cm->dist*cp + cm->center[1];
    cm->eye[2] = sinf(cm->pitch)*cm->dist  + cm->center[2];
}

// ---- F5/F6: add / remove a ball at runtime ----
static void ScatterOne(Body* b);            // fwd (Body_Scatter @0x405de0)
void World_AddBall(World* w){               // F5 (@0x40b6d0): m30 r3.5, scattered
    if (s_nBodies >= MAX_BODIES-1 || s_nShapes >= MAX_SHAPES-1) return;
    Body* b = AddSphere(w, v3(0,0,40.0f), 3.5f, 30.0f);
    ScatterOne(b);
}
void World_RemoveBall(World* w){            // F6 (@0x40b890): pop last, keep >= 1
    if (s_nBodies <= 1) return;
    Body* last = s_bodyPtrs[s_nBodies-1];
    if (w->picked == last) w->picked = w->extra;
    s_nBodies--;
    w->end = s_bodyPtrs + s_nBodies;
}

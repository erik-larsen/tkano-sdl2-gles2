// =============================================================================
//  engine.h  --  shared types + API for the reconstructed RigidBody engine
//  Single source of truth for Vec3/Plane/Shape/Body/Camera/World so that
//  engine_physics.c, engine_render.c, engine_shapes.c and engine_scene.c link.
// =============================================================================
#ifndef RB_ENGINE_H
#define RB_ENGINE_H
#include <math.h>

// ---- exact constants from the binary ----
#define FIXED_H        0.002f
#define DT_CLAMP_MS    50
#define DT_SCALE       0.0005f
#define DT_EMA         0.5f
#define DAMP_TC        30.0f
#define SPRING_K_PM    40000.0f
#define PI_SQ          9.869605f
#define LN2            0.6931472f
#define GRAVITY_Z      (-500.0f)     // FUN_0040b970: gravity = (0,0,-500)

typedef struct { float x, y, z; } Vec3;
typedef struct { float x, y, z, w; } Plane;     // n.xyz + w

static inline Vec3  v3(float x,float y,float z){ Vec3 r={x,y,z}; return r; }
static inline Vec3  add(Vec3 a,Vec3 b){ return v3(a.x+b.x,a.y+b.y,a.z+b.z); }
static inline Vec3  sub(Vec3 a,Vec3 b){ return v3(a.x-b.x,a.y-b.y,a.z-b.z); }
static inline Vec3  scale(Vec3 a,float s){ return v3(a.x*s,a.y*s,a.z*s); }
static inline float dot(Vec3 a,Vec3 b){ return a.x*b.x+a.y*b.y+a.z*b.z; }
static inline Vec3  cross(Vec3 a,Vec3 b){ return v3(a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x); }
static inline float len(Vec3 a){ return sqrtf(dot(a,a)); }
static inline Vec3  norml(Vec3 a){ float l=len(a); return l>0.0f? scale(a,1.0f/l):a; }

// ---- shape kinds ----
typedef enum { SHAPE_SPHERE, SHAPE_TORUS, SHAPE_CYLINDER } ShapeKind;

// CShape (named view of the recovered layout: localPos@+0x38, mass@+0x90,
// radius@+0x98, tubeRadius@+0x9C, parentBody@+0x88, collidable@+0x8D)
typedef struct Body Body;
typedef struct Shape {
    ShapeKind kind;
    Vec3      localPos;     // +0x38
    Vec3      axis;         // ring normal (body-local); torus only, default (0,0,1)
    float     mass;         // +0x90
    float     radius;       // +0x98  (sphere radius / torus major radius)
    float     tubeRadius;   // +0x9C  (torus)
    Body*     parent;       // +0x88
    int       visible;      // +0x8C (ctor flag f1: drawn)
    int       collidable;   // +0x8D (ctor flag f2: collides)
} Shape;

// CInertialBody
struct Body {
    Shape** partsBeg, **partsEnd;
    float   boundRadius;
    float   mass;
    Vec3    inertia;
    Vec3    pos;
    Vec3    axisU, axisV, axisW;
    Vec3    vel, omega;     // omega in body frame (+0x110)
    Vec3    wWorld;         // world-frame angular velocity (+0x11C), set by Integrate
    Vec3    force, torque;
    int     contacts;
    float   restitution, friction;  // +0xEC/+0xF0, defaults 0.7/0.4
    float   matrix[16];     // cached 4x4 for glMultMatrixf (rebuilt each frame)
    unsigned dlist1, dlist2;// body+0x8C / +0x90 display lists
    float    color[3];      // per-body tint (modulates grayscale body.bmp)
};

// orbit camera (recovered layout): yaw/pitch/dist + smoothing velocities,
// computed eye, follow center, center velocity.
typedef struct {
    float yaw, pitch, dist;     // +0x00 +0x04 +0x08
    float yawV, pitchV, distV;  // +0x0c +0x10 +0x14  (smoothing)
    float eye[3];               // +0x18 (computed)
    float center[3];            // +0x24 (look-at; follows picked body)
    float centerV[3];           // +0x30
} Camera;

typedef struct World {
    Camera   cam;
    Body**   beg, **end;
    Body*    extra;
    Plane    planes[5];
    float    accum;
    int      sceneIndex;    // World+0x34
    Body*    picked;        // World+0x28
    int      hasPicked;     // World+0x44
    int      shadowOn;      // World+0x3C
    int      envMode;       // World+0x40
    int      rollingCue;    // port addition (default 0): rolling-ball spin +
                            // fling-on-release glide + wall bounce for the cue
} World;

// ---- shape interface (CShape slot 2 + the RTTI pair functions @0x40e910) ----
float Shape_SupportTowardPlane(const Shape*, const Plane*, Vec3* outPt, float* outR);
float Shape_CollidePair(const Shape* a, const Shape* b, Vec3* outPt, Vec3* outN);
Vec3  Shape_GetInertiaDiagonal(const Shape*);
Vec3  Shape_WorldPos(const Shape*);
float Shape_Mass(const Shape*);
float Shape_BoundRadius(const Shape*);   // +0x94: sphere r / torus tube+major / cyl r+halfLen
int   Shape_Collidable(const Shape*);

// ---- body / render accessors ----
const float* Body_Matrix(const Body*);
void         Body_DrawGeom(const Body*, int pass); // 0 base / 1 specular / 2 env
void         Body_DrawBare(const Body*);        // geometry only (shadow silhouettes)
void         Body_UpdateMatrix(Body*);          // rebuild matrix[] from pos+basis

// ---- world accessors (render) ----
Camera* World_Cam(World*);
Body**  World_BodiesBeg(World*);
Body**  World_BodiesEnd(World*);
Body*   World_ExtraBody(World*);
Body*   World_Floor(World*);
int     World_ShadowOn(World*);
int     World_EnvMode(World*);
void    World_ToggleShadow(World*);
void    World_SetEnvMode(World*, int mode);
extern int g_envMapMaxMode;     // DAT_00463a34 (GL caps); 0 here (no combiners on GLES2)

// ---- physics / world API ----
Vec3 GravityAt(Vec3 pos);
extern Vec3 g_externalTorque;
void ComputeMassProperties(Body*);
void World_Step(World*, float dt, int dragging);
void World_Draw(World*);

// ---- scene / lifecycle ----
World* World_Create(void);
void   World_CycleScene(World*, int dir);   // @0x40b540
void   World_Reset(World*);                  // @0x40b560
void   World_GrabBody(World*, int idx);      // @0x40b920 (digits; -1 = cue)
void   World_ToggleFollow(World*);           // 'F' / menu 0x9C4D (world+0x44)
void   World_Scatter(World*);                // @0x40b9b0 (F4)

// ---- camera / interaction ----
void   World_UpdateCamera(World*, float dt);            // called from World_Step
void   World_OrbitInput(World*, int dyaw, int dpitch, int ddist); // held arrow/home/end
// rolling-cue toggle (port addition, default off): when on, the cue spins as
// if rolling, keeps its release velocity (fling) and bounces off the walls;
// when off it behaves as the original -- no spin, and it stops when released
void   World_SetRollingCue(World*, int on);
int    World_RollingCue(World*);
// per-frame drag state (mouse-velocity EMA @0x463a00/04 + mode from buttons):
// mode 0 = none (cue velocity zeroed; with rollingCue it decays instead),
// 1 = Ctrl fling, 2 = Shift/middle fling,
// 3 = cursor-track (port addition: left-drag picked up the cue; see target below)
void   World_SetDragInput(World*, float dvx, float dvy, int mode);
void   World_SetCueTarget(World*, Vec3 target);  // mode-3 world-space target
// immediate camera deltas from a left-drag that missed the cue (port addition)
void   World_MouseOrbit(World*, float dyaw, float dpitch);
void   World_ApplyDragToCue(World*, float dt);   // World_Step @0x40ba2e..0x40bafd
void   World_AddBall(World*);     // 't' (@0x40b6d0) spawn a ball
void   World_RemoveBall(World*);  // 'u' (@0x40b890) remove last ball
#endif

# RigidBody.exe v1.06 — recovered symbol map

Tomohide Kano, linked 2000-05-05, MSVC6, native Win32+WGL (GLUT linked but
used only for `glutSolidSphere` + `glutExtensionSupported`). ImageBase 0x400000.

Confidence: **H** decoded from disassembly · **M** inferred from vtable/calls ·
**L** guess, verify before trusting.

## Class vtables (from RTTI)

| class | vtable VA | bases (self→root) |
|---|---|---|
| CTransform | 0x41e2dc | CTransform |
| CDrawable | 0x41e2cc | CDrawable → CTransform |
| CShape | 0x41e444 | CShape → CTransform |
| CBody | 0x41e28c | CBody → CDrawable → CTransform |
| CInertialBody | 0x41e314 | CInertialBody → CBody → CDrawable → CTransform |
| CSphere | 0x41e460 | CSphere → CShape → CTransform |
| CTorus | 0x41e498 | CTorus → CShape → CTransform |
| CCylinder | *(unrecovered)* | CCylinder → CShape → CTransform |

`_purecall` thunk = **0x413f8b** (its appearance in a slot ⇒ that slot is pure virtual).

## Virtual methods

| addr | conf | symbol |
|---|---|---|
| 0x403d90 | M | CTransform::~CTransform (slot0) |
| 0x403bc0 | L | CTransform::vfunc1 (slot1) |
| 0x403ea0 | M | CDrawable::~CDrawable |
| 0x403f20 | L | CDrawable::vfunc1 (concrete; CFloor inherits) |
| 0x40d3c0 | M | CShape::~CShape |
| 0x40d3f0 | L | CShape::vfunc1 |
| 0x402b40 | M | CBody::~CBody |
| 0x402c40 | M | CBody::ComputeMassProperties (base) |
| 0x402d40 | H | CBody::Draw (iterates parts → part->Draw) |
| 0x405be0 | H | CInertialBody::~CInertialBody (deleting; →0x405c00→0x402b60) |
| 0x405c10 | H | CInertialBody::ComputeMassProperties (COM+recenter+inertia) |
| 0x404e00 | M | CFloor::~CFloor |
| 0x404e30 | H | CFloor::Draw (textured ground / shadow receiver) |
| 0x40dfe0 / 0x40e740 / 0x40d7d0 / 0x40de40 | M/L | CSphere slots 2..5 |
| 0x40e4c0 / 0x40e900 / 0x40dca0 / 0x40df00 | M/L | CTorus slots 2..5 |

## CInertialBody non-virtual physics (all H)

| addr | symbol |
|---|---|
| 0x406a90 | ApplyForces — `force = m·g + drag; torque = 0; n = 0` |
| 0x406b40 | CollideWithPlane(plane, e, μ) — sphere-vs-plane penalty + restitution |
| 0x407b50 | **Integrate(h)** — damping, F/τ averaging, linear Euler, Euler rotation eqs |
| 0x407210 | helper: position += v·h |
| 0x406820 | helper: rotate vec by basis R (body↔world) |
| 0x407ff0 | ReOrthonormalize (normalize + cross-product fix-up) |
| 0x406680 | sqrtf |
| 0x403300 | Vec3 temp constructor |

## World / scene (not an RTTI class)

| addr | conf | symbol |
|---|---|---|
| 0x40b9e0 | H | World::Step(dt, dragFlag) — input/drag + fixed-substep accumulator |
| 0x40bba0 | H | World::Integrate(h) — forces, 5-plane collisions, pairwise sphere collisions, integrate |
| 0x4072c0 | H | sphere-sphere collision |
| 0x40bf30 | M | World::Draw |

Globals: tAccum 0x464148 · fixed substep h ≈ 0.002 (`[0x41e41c]`) · drag/global force
vec 0x463f80 · wall/floor planes 0x4640c8 / 0x464048 / 0x464098 / 0x464088 / 0x463fb8 ·
restitution e=0.8 floor / 0.9 walls · friction μ=0.5 · damping `(1 − h/30)`.

## Host (Win32 / WGL)

| addr | conf | symbol |
|---|---|---|
| 0x14993 (RVA) | M | CRT entry → WinMain |
| 0x40174e | H | CreateGLWindow: RegisterClassExA |
| 0x401789 | H | …CreateWindowExA |
| 0x4017de | H | …GetDC |
| 0x401864 | H | …ChoosePixelFormat |
| 0x4018c5 | H | …SetPixelFormat |
| 0x40195d | H | …wglCreateContext |
| 0x4019f9 | H | …wglMakeCurrent |
| 0x401d00 | H | LoadTextures (env/floor/body.bmp at 0x401d44/0x401d21/0x401d03) |
| 0x401dcb | H | message loop (PeekMessage via `call edi`; DispatchMessageA 0x401e05; WaitMessage 0x401e1d) |
| 0x4023c0 | H | App::Tick |
| 0x4023e0 | H | App::ComputeStepAndSimulate (dt EMA+clamp, drag force, World::Step) |
| 0x402560 | H | App::Render (glClear COLOR\|DEPTH\|STENCIL; World::Draw; glFlush; SwapBuffers 0x402587) |
| 0x402590 | M | App::PostFrame (FPS/title?) |

## Rendering subsystems (clusters, not yet fully decoded)

- **Env-map / display-list builder** ~0x404300: glGenLists 0x404316/0x4043dd,
  glNewList 0x404328/0x4043ef, glTexGeni 0x404387/0x40439c (sphere-map),
  glBlendFunc 0x4042e2/0x404364.
- **Stencil shadows** cluster 0x40c168–0x40c547: glStencilFunc ×5, glStencilOp ×5,
  glBlendFunc 0x40c168/0x40c514, glColorMask. Planar projected shadows.

## Not yet recovered (next passes)

1. WndProc message-handler bodies (WM_SIZE / mouse pick / WM_COMMAND scene menu).
2. CShape pure-virtual semantics (slots 3–5: volume? inertia? radius?).
3. CCylinder vtable (likely unused by shipped scenes).
4. Env-map and stencil-shadow function bodies.
5. Scene/world construction per menu item.

---

# v2 — corrections & additions from Ghidra export

## Corrected: CShape interface is collision + mass-properties, not rendering

| addr | conf | corrected symbol |
|---|---|---|
| 0x40dfe0 | H | CSphere::SupportTowardPlane (slot2) — was "CSphere_Draw" |
| 0x40e740 | H | CSphere::CollideQuery (slot3) |
| 0x40d7d0 | H | CSphere::Draw (slot4) → glutSolidSphere(r,8,16) |
| 0x40de40 | H | CSphere::GetInertiaDiagonal (slot5) → 0.4·m·r² |
| 0x40e4c0 | H | CTorus::SupportTowardPlane (slot2) |
| 0x40e900 | H | CTorus::CollideQuery (slot3) |
| 0x40dca0 | H | CTorus::Draw (slot4) — hand-tessellated |
| 0x40df00 | H | CTorus::GetInertiaDiagonal (slot5) — analytic torus moments |
| 0x40e0b0 | H | TransformPoint(out, localPt, mat4) — helper |

CShape layout: +0x38 localPos, +0x88 parentBody*, +0x90 mass, +0x98 radius/majorR, +0x9c tubeR.

## New: WndProc and handlers (all H)

| addr | symbol |
|---|---|
| 0x401e30 | WndProc_thunk (injects global App* @0x463a2c) |
| 0x401e60 | WndProc |
| 0x4017d0 | OnCreate (WM_CREATE: GL/window init) |
| 0x402350 | OnResize (WM_SIZE) |
| 0x401fe0 | OnKeyDown (WM_KEYDOWN) |
| 0x4020c0 | OnMenuCommand (WM_COMMAND) |
| 0x402260 | UpdateMenuChecks (CheckMenuItem/EnableMenuItem) |
| 0x40b920 | World::SelectScene(int) — bound to number keys 0–9 |
| 0x40b540 | World::CycleScene(±1) — menu next/prev |
| 0x40b560 | World::Reset (menu) |

App fields: +0x24 HWND, +0x30 HMENU, +0x40/+0x44 window w/h, +0x49 animating, +0x50 World*.
World render flags: +0x3c shadows, +0x40 envMapMode (0/1/2 → none / ARB-multitex / NV-combiners),
+0x44 misc toggle. DAT_00463a34 = max env-map mode supported (from GL extension checks).
Mouse globals: buttons 0x423924/25/26 (L/R/M); normalized pos 0x463978/0x46397c.

## Rendering confirmations

- Env map: `glTexGeni(GL_S/GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP=0x2402)` — confirmed sphere map.
- Floor: `glBegin(GL_TRIANGLE_STRIP)` quad (−40,−60)→(40,60) at z=0, normal +Z.
- Shadows: planar projected, stencil `glStencilFunc(GL_NOTEQUAL,2,2)` +
  `glStencilOp(KEEP,KEEP,REPLACE)` to prevent double-blend of overlapping shadows.
- Bodies drawn via cached display lists (glCallList), built once from CShape::Draw.

## Menu resource IDs

0x9C41 About · 0x9C42 Animate · 0x9C43 Single-Step · 0x9C44 Exit ·
0x9C4A Shadows · 0x9C4C/0x9C51/0x9C52 env-map mode 0/1/2 · 0x9C4D toggle ·
0x9C4E next scene · 0x9C4F prev scene · 0x9C50 reset.

---

# v3 — torus path

| addr | conf | symbol |
|---|---|---|
| 0x40d6c0 | H | CSphere ctor — (parent, radius, mass) |
| 0x40d700 | H | CTorus ctor — (parent, tubeRadius, majorRadius, mass) |
| 0x40d780 | M | third shape ctor (cylinder/composite; scenes 3/4/9) |
| 0x40e4c0 | H | CTorus::SupportTowardPlane — ring-axis + radial projection |
| 0x40df00 | H | CTorus::GetInertiaDiagonal — full analytic (density·∫) |
| 0x40ca70 / 0x40c8a0 | H | std::vector insert (add body / add shape to part list) |

Torus support (0x40e4c0): axis = R_body·localAxis; radial u = in-plane component of
plane normal n; nearest tube point = center − R·u − tube·n; signed dist =
dot(n,center)+d − R·|proj(n)| − tube.  Reconstructed to exact geometry in engine_shapes.c.

Rings scene (FUN_00409320 / FUN_0040ac70): each body = 3 coaxial tori
(tube 1.2/1.0/1.2, major 6.0/5.8/6.0, mass 20 each), chained in a circle of ~8.
Implemented as scenes 5 and 9 in engine_scene.c.

Composite bodies confirmed: a CInertialBody owns a std::vector<CShape*>; mass/COM/
inertia summed over parts (parallel-axis); each shape carries its own transform
(localPos + axis), so multi-shape rigid bodies (rings, disk-on-balls) work directly.

---

# v4 — shadows finished + interaction model

## Camera (orbit; recovered struct)
+0x00 yaw  +0x04 pitch  +0x08 dist  +0x0c..0x14 angular smoothing velocities
+0x18 eye (computed)  +0x24 center (look-at)  +0x30 center velocity

| addr | conf | symbol |
|---|---|---|
| 0x4035f0 | H | SetupCamera — gluLookAt(eye@+0x18, center@+0x24, up=+Z) |
| 0x403040 | H | CameraFollow(target, dt) — center chases picked body (damped) |
| 0x403400 | H | CameraOrbit(dt) — arrow keys yaw/pitch, Home/End dist; |
|          |   | eye = center + dist*(cos p cos y, cos p sin y, sin p); pitch clamp +-88.2 deg, dist>=5 |
| 0x406a70 | H | set active body velocity (the mouse "fling") |

## Interaction (World_Step @0x40b9e0)
- Mouse + left/Ctrl (or Shift/middle) injects a screen-plane VELOCITY into the
  active body (World+0x2c), rotated by camera yaw, scaled x200 (x100/x50 variant).
  GetKeyState: 0x11=Ctrl 0x10=Shift; button globals 0x423924/26 = left/middle.
- Camera center smoothly follows the picked body (World+0x28), set by number keys.
- Arrow keys orbit (VK 0x25/0x27/0x26/0x28), Home/End zoom (0x24/0x23).

## Shadows (World_Draw)
Planar projected: flatten bodies onto z=0 along light dir, draw as dark blended
silhouettes; stencil GL_NOTEQUAL(ref 1)+REPLACE so overlapping shadows blend once.
Now implemented (was stubbed) in engine_render.c.

---

# v5 — all 11 scenes + cylinder shape

| addr | conf | symbol |
|---|---|---|
| 0x405310 | H | make sphere body (world, mass, radius) |
| 0x405550 | H | make torus body (world, mass, tube, major) -> CTorus ctor 0x40d700 |
| 0x4057a0 | H | make cylinder body (world, mass, radius, length) -> ctor 0x40d780 |
| 0x40d780 | H | CCylinder ctor (parent, radius, length, mass) -- the 3rd shape type |

Scene builders (index -> fn, contents):
 0 Billiards   FUN_004086a0  EXACT: ball + 1/2/3 sphere rack + cue
 1            FUN_004087e0  3 cylinders + cue                       [recon]
 2 Ring-rack  FUN_00408ab0  ball + 1/2/3 torus rack (tube2.5/maj8) + cue [recon]
 3 Rail&Balls FUN_00408bf0  2 cylinder rails (len21/29) + ring of balls + cue [recon]
 4 Disk/Balls FUN_00408e50  composite disk on support balls + cue   [recon]
 5 Rings      FUN_00409320  chained 3-torus rings                   (impl)
 6            FUN_00409910  fat torus + 9-wide ball grid + cue      [recon]
 7 Rings 2    FUN_00409ba0  chain of tori + cue                     [recon]
 8 Dominoes   FUN_0040a100  heavy ball(m120) + 3x3x3 ball stack + cue [recon]
 9 Rings      FUN_0040ac70  chained 3-torus rings (tube1.2/maj6)    EXACT-ish
10            FUN_0040b000  ring of cylinders + cue                 [recon]

Cylinder (SHAPE_CYLINDER): draw glutSolidCylinder; inertia exact (0.5mr^2 / (3r^2+L^2)/12);
collision via bounding sphere [approx]. Masses/radii/counts are recovered; loop
COORDINATES for scenes 1-4,6-8,10 are reconstructed (arrangement type matches the
builder; exact spacing would need per-line decode of each loop).

---
# v6 — polish
- 't' (FUN_0040b6d0) = spawn a ball (sphere m30 r3.5); 'u' (FUN_0040b890) = remove last body.
- Per-body color: original tints via glMaterialfv in the list builder; reconstruction
  assigns an 8-color palette per body, applied with glColor + GL_COLOR_MATERIAL
  (suppressed during the shadow pass).
- Remaining (not done): exact wall-plane globals (0x4640c8 etc., lazily set), FPS/title
  (App::PostFrame 0x402590), exact scene loop coordinates.

---

# v7 — deep pass: identity corrections, scenes, physics exact (2026-07-05)

## CRITICAL identity corrections (RTTI-verified)

- vtable 0x41e47c (ctor **0x40d700**) = **CCylinder** (Draw @0x40d810: side strip
  + 2 cap fans). vtable 0x41e498 (ctor **0x40d780**) = **CTorus** (Draw @0x40dca0:
  32x16 mesh). v3/v5's ctor labels were swapped.
- Factories: **0x405550 = MakeCylinderBody(world, mass, radius, halfLength)**,
  **0x4057a0 = MakeTorusBody(world, mass, tube, major)**.
- Torus fields: **+0x98 = TUBE radius, +0x9c = MAJOR radius** (v2 had them
  reversed). Cylinder: +0x98 radius, +0x9c HALF-length. Shape +0x94 = bound
  radius (sum of the two dims). Shape flags: +0x8c visible, +0x8d collidable.
- World fields: **+0x3c = env-map toggle, +0x40 = shadow mode 0/1/2**
  (None / Fake Shadow / True Shadow, gated by stencil bits; default 2) —
  v2 had these reversed. +0x44 = camera-follow toggle ('F', menu 0x9C4D).
- 0x40b9e0 World_Step arg2 = App+0x49 = **paused** flag (skips input+integration,
  camera stays live). App menu 0x9C42 = "Pause", 0x9C43 = "Single Step".
- Body: restitution +0xec (default **0.7**), friction +0xf0 (default **0.4**);
  cue overridden to (-1.0, 0.8) in World_Reset @0x40b668. wWorld at +0x11c is
  the WORLD-frame angular velocity used by all collision code.
- 0x4072c0 = generic Body-pair collide (not just spheres). Narrow phase =
  RTTI double dispatch @**0x40e910** -> 9 pair functions:
  ss 0x40ec90, sc 0x40ee80, st 0x40f710, cs 0x40f2f0, cc 0x40fe30,
  ct 0x410ee0, ts 0x40faa0, tc 0x4116e0, **tt 0x411e10** (64-sample ring
  scan + reprojection — the interlocking-rings collision).
  CollideQuery vtable slot 3 is DEAD CODE (cyl/torus stubs return +INF).
- Contact damping uses **L = ln(clamped mixed e)**, c = 4m*sqrt(40000 L^2/(L^2+pi^2))
  (v-earlier "ee*ln2" reading was wrong). Cue is KINEMATIC: pos += h*vel,
  z clamped >= 0 (@0x40be6b); it is never force-integrated.
- Integrate @0x407b50: Euler eqs run IN PLACE (later axes see updated omega);
  NO omega clamp; re-orthonormalization @0x407ff0 anchors **W first** and is
  RIGHT-handed: W=norm(newW), V=norm(newW x newU), U=norm(V x W). All cross
  products are STANDARD order (vc = vel + w x r, torque += r x F,
  row += h*(w x row)) -- byte-verified via the FSUBP operand chains; an
  earlier "mirrored convention" reading was a push-order misreading and
  produces a reflected (left-handed) frame: textures counter-rotate and
  face winding flips.
- ComputeMassProperties @0x405c10: recenters part localPos to the COM;
  per-part inertia helper @0x40d5f0 adds parallel-axis m*off^2 to Ix,Iy for
  single-axis offsets.

## Scene table (name strings @0x421290)

 0 0x4086a0 "Billiards 1"    ball+rack+cue (exact, unchanged)
 1 0x4087e0 "Rings 1"        3 falling tori (t1.5/M6 m50) at x=-8/0/8, z=20;
                             flat / 45deg-about-X / upright — they interlock
 2 0x408ab0 "Bowling"        ball m50 r4 + triangle of 6 columns (r2.5 hl8)
 3 0x408bf0 "Rail and Balls" ONE body: tori t1.5 M21+M29 @z1.5; 5 balls r3.5 @R25 z4.6
 4 0x408e50 "Spinning Tops"  2x(5-part top + 3-sphere top) + ball; Scatter'd
 5 0x409320 "Billiards 2"    10-ball rack (r3, pitch 6.3) + 3 rod fence (r2 hl12)
 6 0x409910 "A Disk on Balls" disk (cyl r12 hl1 m50) tiny random tilt + 13-ball zigzag
 7 0x409ba0 "Tower"          8-layer log cabin, rods r1.5, L*=0.9/layer, pre-settled
 8 0x40a100 "Billiards 3"    10-ball pyramid + 3 lying logs + 3 pillars + m120 striker
 9 0x40ac70 "Dominoes"       21 tri-rod columns (r1.2/1.0 hl6/5.8) on R30 circle, gap at cue
10 0x40b000 "Rings 2"        11 standing tori (t1.5 M6.5) on x=10sin(2pi t), y=90t-40

## Host/camera/input (v4 superseded)

- Camera_Init @0x402f90: eye (0,-150,100), center (0,0,0.5) -> dist 180.0007,
  yaw -pi/2, pitch 0.58569. CameraFollow @0x403040: centerV EMA(0.1) PLUS
  direct pull center = (1-5dt)center + 5dt*target + dt*centerV; eye fixed,
  angles re-derived. Follow target = picked (world+0x28, defaults to
  bodies[1] on reset) or (0,0,0.5).
- Mouse: WM_MOUSEMOVE stores (+x/w, -y/h). Drag velocity = EMA(0.5) of
  (mouse-prev)/dtSmoothed, computed EVERY tick @0x402442. Mode A = Ctrl or
  LButton (fling in ground plane, x200); mode B = Shift or RButton (screen-x
  + vertical, x100/50); else cue vel = (0,0,0) — set EVERY unpaused step.
  MButton (0x423925) is tracked but never read.
- Keys: digits/numpad = select body, numpad-minus = select cue; F4/F5/F6 =
  Scatter/AddBall/RemoveBall; accelerators Esc/F1/F2/F3/Pause/Space/'F' =
  Exit/Next/Prev/Reset/Pause/SingleStep/Follow.
- AddBall @0x40b6d0: m30 r3.5 then Body_Scatter @0x405de0 (random re-pose:
  60% flat toss / 20% upward hurl / 20% top-launch). RemoveBall keeps >= 1.
- Main loop: PeekMessage else App_Tick; NO frame limiter. dtSmoothed initial
  0.01; elapsed clamp 50ms; NO substep cap.
- Textures: RGBA via gluBuild2DMipmaps, LINEAR_MIPMAP_LINEAR/LINEAR, REPEAT.
  InitGL: LEQUAL, CCW/back cull, separate-specular if available.
- Lighting @0x40bf54: model ambient 0.4; LIGHT0 dir (-1,-1,5,0) diff/spec 0.5;
  LIGHT1 pos (50,0,50,1) diff/spec 0.6. Bodies drawn with per-body MATERIALS
  (ambient=diffuse=rand[0.5,0.9] per channel, spec 0.8, shin 20).
- Shadows (mode 1 path @0x40c4e0): lit floor first, then per light a
  multiplicative stencil pass (blend ZERO/SRC_COLOR, color 0.7 then 0.8,
  stencil EQUAL 0 / INCR, depth test OFF, bare-geometry lists through
  m = dot(p,L)I - L(x)p), stencil cleared between; then lit bodies
  (+ additive env list3: lighting off, ONE/ONE, color (0.3,0.3,0.25),
  SPHERE_MAP texgen). Mode 2 re-lights the floor through the stencil.
- Sphere draw = gluQuadric TEXTURED gluSphere(r,24,12) — object-space UVs
  (the rolling checkerboard). Torus 32x16, t wraps twice around the ring.
  Cylinder N=16/32 by aspect, cap UVs (0.5+0.25c, 0.5-0.5s).
- Global marker vector 0x464364 (yellow gluSphere r0.5 at each Vec3): cleared
  every World_Integrate, NO writers in the binary — dormant debug feature.

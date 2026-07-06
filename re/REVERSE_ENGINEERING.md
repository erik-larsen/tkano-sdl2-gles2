# Reverse-Engineering RigidBody.exe

How Tomohide Kano's *RigidBody* 1.06 (Win32, MSVC6, linked 2000-05-05) was
reconstructed as a portable C / GLUT program, in enough detail to reproduce
the process on a similar binary. The recovered symbol map lives in
[ADDRESS_MAP.md](ADDRESS_MAP.md); this document describes the **method** and
the reasoning that led to each discovery, including the wrong turns.

The subject is a single 32-bit PE, `original-binary/RigidBody.exe`
(ImageBase 0x400000, ~116 KB of `.text`), with no symbols but full MSVC RTTI.
The reconstruction is `engine_physics.c`, `engine_scene.c`, `engine_shapes.c`,
`engine_render.c`, `rigidbody_glut.c`.

---

## 1. Tooling: an annotated disassembler from scratch

No Ghidra/IDA was available in the environment — only macOS `objdump`
(LLVM), which happily disassembles PE/COFF. Raw objdump output of MSVC6 x87
code is nearly unreadable, so the first step was a ~150-line Python wrapper
(`dis.py`, session scratchpad) that post-processes it:

1. **PE parsing by hand** — section table (`.text` 0x401000, `.rdata`
   0x41e000, `.data` 0x421000, `.rsrc`) for VA→file-offset mapping, and the
   import directory walked manually to build an **IAT map**: every
   `calll *0x41e17c` annotates as `; 0x41e17c=opengl32!glGenLists`. This
   single feature makes GL-heavy functions self-describing.
2. **Float-constant annotation** — any operand address falling in
   `.rdata`/`.data` gets the bytes at that VA decoded as f32/f64/i32:
   `fmuls 0x41e370 ; [0x41e370: f32=7.34999943]`. MSVC6 x87 code is a wall
   of `flds/fmuls/fstps` against anonymous pool constants; with values
   inlined, formulas can be read off directly.
3. **Symbol map injection** — a dictionary of everything already known
   (from earlier sessions' Ghidra work) so call targets print as
   `; 0x405310=MakeSphereBody`. The map grew as functions were decoded.

A full annotated dump of `.text` (~39 K lines) was generated once so that
later passes could `grep` for cross-references ("who writes global
0x464118?") instead of re-disassembling.

Two x86 pitfalls dominated this project and are worth stating loudly:

* **AT&T FSUBP/FSUBRP mnemonic swap.** GNU/LLVM objdump prints the
  register-register forms of `fsub`/`fsubr` (and `fdiv`/`fdivr`) with
  historically swapped mnemonics. The only reliable method is to check raw
  bytes: `DE E9` = Intel **FSUBP** (st1 ← st1 − st0), `DE E1` = FSUBRP.
  Every cross product and subtraction direction in this binary was
  eventually settled by byte inspection, not by the printed mnemonic.
* **cdecl push order vs. argument order.** Args are pushed right-to-left,
  so the *first* push in the listing is the *last* argument. A helper like
  `cross(dst, a, b)` read by push order looks like `cross(b, a, dst)` —
  this exact confusion produced the project's biggest wrong turn (§7).

## 2. Calibration before scale

Before decoding anything new, a function whose behavior was already known
from earlier work — the Billiards scene builder @0x4086a0 — was decoded
end-to-end and checked against the working reconstruction. This calibrated:

* MSVC thiscall (`ecx` = this, `retl $N` pops N/4 stack args),
* the factory signature `MakeSphereBody(world, float mass, float radius)`,
* the pattern of scene builders: `call factory` → immediate-value writes to
  `body+0x38/0x3c/0x40` (position = matrix row 3) → `vec_insert_body`,
* how loop counters spill to stack slots and feed `fildl`.

Only after the calibration matched exactly was the same reading procedure
trusted on the ten unknown builders.

## 3. Structure recovery

Object layouts were recovered from three converging sources:

* **RTTI** — `.?AVCSphere@@` / `.?AVCCylinder@@` / `.?AVCTorus@@` type
  descriptors at 0x421900/18/30, complete-object locators at vtable−4,
  giving the exact class hierarchy (CTransform → CDrawable → CBody →
  CInertialBody; CTransform → CShape → CSphere/CCylinder/CTorus).
* **Constructors** — field-by-field: `CInertialBody` ctor @0x4059f0 zeroes
  mass/inertia/vel/omega/wWorld/force/torque (fixing their offsets:
  +0xf4, +0xf8..0x100, +0x104, +0x110, +0x11c, +0x128, +0x134) and rolls the
  per-body random diffuse color `rand()·0.4/32767 + 0.5`. `CBody` ctor
  @0x402ad0 sets **restitution 0.7 @+0xec, friction 0.4 @+0xf0**.
* **Consumers** — the integrator @0x407b50 reads the same offsets, which
  cross-checks every field. Shape layout (localPos @+0x38 inside its own
  4×4 @+0x08, parent @+0x88, flags @+0x8c/8d, mass @+0x90, bound @+0x94,
  dims @+0x98/0x9c) fell out of the shape ctors plus the collision code.

The matrices at `+0x08` are stored row0=U, row1=V, row2=W, row3=pos and fed
straight to `glMultMatrixf` — i.e. the rows are GL *columns*, so U/V/W are
the world-space basis vectors. That identity made the physics and rendering
reconstructions share one representation.

## 4. Scaling up: parallel decode passes

The remaining surface (~15 KB of scene builders, ~17 KB of collision
geometry, plus camera/input/host code) was too much to read serially, so it
was fanned out to parallel decode agents, each given:

* a shared brief (`AGENT_BRIEF.md`) with the conventions from §2–3, the
  annotated full-text dump, and the `dis.py` tool,
* a narrow slice (2–3 functions) with explicit expectations ("report every
  float constant with its address; track the x87 stack"),
* the instruction to decode any unfamiliar callee themselves.

Nine passes ran over the project: scene builders 1–3, 4+6, 5/7/9, 8+10;
physics core; camera/input/host/draw; and three passes over the pair-collision
suite once it was discovered. Crucially, agent claims were treated as
*hypotheses*: everything load-bearing (the cross-product directions, the
orthonormalization order, the ctor identities) was re-verified against raw
bytes before being coded, and two of those re-checks overturned agent
conclusions (§7).

A mid-flight **correction broadcast** proved essential: when the first
agent's vtable-vs-Draw analysis showed the torus/cylinder constructors were
mislabeled (§6), the correction was pushed to the still-running agents so
their outputs used the right identities.

## 5. The verification loop

Every change ran through the same loop:

1. `make` (native, gl4es → ANGLE → Metal),
2. `--shot <scene> <file.bmp> <simMs>` — a deterministic screenshot mode
   (fixed 16 ms sim ticks, unseeded `rand()`) added to the host for exactly
   this purpose; contact sheets of all 11 scenes at 4 s of simulation,
3. a **headless harness** compiling `engine_physics.c` + `engine_scene.c`
   + the collision half of `engine_shapes.c` with GL stubs, stepping 4 s
   and printing positions/omega/NaN flags — this separated "physics blew
   up" from "rendering artifact" several times,
4. `sample`-based profiling and pixel-level artifact scans (count non-black
   sky pixels above the horizon) when the symptom was visual.

Reference imagery: Kano's own screenshots (`original-screenshots/
RigidBody_files/*.jpg` — billiard, rings, rail, domino) served as ground
truth for the look, and the scene-name string table @0x421290 (found via the
FPS-title code @0x402590) served as ground truth for scene *identity*.

## 6. What the binary gave up, in order

**Input path.** WndProc @0x401e60: mouse stored as `(+x/w, −y/h)` (only Y
negated); buttons L/R/M at 0x423924/25/26. `App::ComputeStepAndSimulate`
@0x4023e0: `dt = clamp(elapsed,50ms)·0.0005 + 0.5·dt`, and a **mouse
velocity** `0.5·old + 0.5·(mouse−prev)/dt` computed every tick. `World_Step`
@0x40b9e0: Ctrl-or-LMB → ground-plane fling ×200 rotated by camera yaw;
Shift-or-RMB → screen-x + vertical ×100/×50; otherwise the cue's velocity is
set to a **zero constant** (0x464118, BSS) — the cue hovers by design. The
`World_Integrate` tail revealed the cue is *kinematic*: `pos += h·vel`,
`z = max(z,0)`, never force-integrated.

**Rendering.** BuildBodyLists @0x404100 bakes four display lists per body:
bare geometry; a materials+texture pass **without texgen** (so the texture
coordinates come from the geometry — object space, the checker rolls); an
additive sphere-mapped env pass with `glColor3f(0.3,0.3,0.25)`; an
ARB-multitexture combined variant. `CSphere::Draw` @0x40d7d0 resolves to
`gluNewQuadric / gluQuadricTexture(TRUE) / gluSphere(r,24,12)` — textured
quadrics, not `glutSolidSphere`. On hardware without separate specular
color, the base list is **two passes**: textured diffuse with *black*
specular, then additive untextured specular (0.8, shininess 20) — this is
the demo's polished-metal look. `World_Draw` @0x40bf30: model ambient 0.4,
LIGHT0 directional (−1,−1,5,0) at 0.5, **LIGHT1 positional (50,0,50,1) at
0.6**, and per light a **multiplicative** stencil shadow pass (blend
`ZERO/SRC_COLOR`, color 0.7 then 0.8, `GL_EQUAL 0`/`INCR`, depth test off,
bare-geometry lists through `m = dot(p,L)·I − L⊗p`). World +0x3c is the
env-map toggle and +0x40 the shadow mode 0/1/2 — reversed from the earlier
sessions' guess; settled by the menu-resource strings ("Enviroment Mapping",
"Shadowing: None / Fake Shadow / True Shadow").

**Scenes.** All 11 builders decoded to exact constants (see ADDRESS_MAP v7).
The headline: scenes 5/7/9, long believed to be "ring chain" scenes, contain
**no tori at all** — they are Billiards 2 (rod fence), the log-cabin Tower
(8 alternating layers, lengths ×0.9, pre-settled by a converging 3−(3−Z)/2
spacing sequence), and the Dominoes palisade (21 tri-rod columns on a
radius-30 circle with an entrance gap facing the cue). The real interlocking
rings are **scene 1** — three tori of radius 6 spaced 8 apart (flat / 45°
/ upright), genuinely linked at spawn. This mislabel traced back to swapped
constructor identities, caught because a "torus" resting perfectly on balls
made no sense while a *disk* (cylinder r12, half-length 1) did — and
confirmed by RTTI: ctor 0x40d700 installs vtable 0x41e47c whose Draw is a
capped cylinder; 0x40d780 installs 0x41e498 whose Draw is the 32×16 torus
mesh. Correspondingly torus fields are +0x98 = tube, +0x9c = major.

**Collision.** The pair narrow phase is not virtual at all: `CollidePair`
@0x4072c0 calls a free function @0x40e910 that does **MSVC RTTI double
dispatch** (`__RTtypeid` + descriptor compares + `__RTDynamicCast`) into
nine concrete pair functions — sphere/cylinder/torus × each other. The
`CollideQuery` vtable slot is dead code (cylinder/torus stubs return +∞,
spelled `pow(0.0, −1.0)` at CRT init). Highlights: sphere-cylinder tests the
infinite side wall vs the cap slab and takes the *shallower* penetration;
cylinder-cylinder is capsule-capsule via line-line intersection with a
two-pass clamp, and **exactly parallel axes return "no contact"** (the log
tower depends on layers crossing); cylinder-torus samples 37 points along
the capsule axis; torus-torus — the interlocking-ring case — scans **64
samples** around ring A's major circle against a closed-form point-vs-circle
distance to ring B, then re-evaluates once at the best sample for the
contact point (weighted by the *other* torus's tube radius) and normal.

**Integrator.** @0x407b50: damping `(1 − h/30)` on vel and omega, force and
torque divided by the contact count, semi-implicit Euler, Euler's rotation
equations computed **in place** (ωy uses the new ωx), no omega clamp,
`wWorld = R·ω` stored at +0x11c for the next step's collision code, basis
rows updated `row += h·(ω×row)` and re-orthonormalized **W-first**:
`W=norm(newW), V=norm(newW×newU), U=norm(V×W)`. Contact damping is
`c = 4m·√(40000·L²/(L²+π²))` with `L = ln(clamp(e_mixed, 0.001, 1))` —
natural log of the mixed restitution, so e=1 bounces perfectly and e→0 is
dead.

## 7. Wrong turns (and how they were caught)

These matter more than the successes:

1. **`ee·ln2` vs `ln(ee)`.** The earlier reconstruction read the
   `fldln2/fyl2x` pair as "multiply by ln 2"; it is the idiom for **natural
   log** (`ln x = ln2 · log2 x`). The mistake nearly inverts the
   restitution response and was the main cause of bodies never resting.
   Caught by a dedicated physics-diff pass instructed to compare the binary
   against the C line by line.
2. **The "mirrored convention".** A decode pass concluded the engine used
   reversed cross-product operand order everywhere plus a left-handed
   orthonormalization, and the reconstruction faithfully copied it. The
   left-handed frame is a *reflection*: textures counter-rotated against the
   roll and backface culling drew cylinders inside-out. Diagnosed from those
   two visual symptoms pointing at a negative-determinant modelview, then
   settled by re-reading `ReOrthonormalize` @0x407ff0 and the row update
   @0x407e24 at byte level: everything is standard right-handed. Root
   cause: the push-order/argument-order confusion of §1.
3. **Torus/cylinder ctor swap** (§6) — survived several earlier sessions
   because both shapes take two floats; broken only when scene geometry was
   checked for physical plausibility ("does this rest on the floor?").
4. **Trusting agent prose over bytes.** Every error above originated in a
   plausible-sounding decode summary. The rule that emerged: geometry and
   sign conventions get byte-level re-verification before implementation;
   constants and layouts can be trusted once two independent reads agree.

## 8. Porting-layer findings (not reverse engineering, but load-bearing)

* **~10 fps mystery**: profiling showed every draw stalling in
  `glMapBufferRange → gldWaitForObject` — ANGLE's default macOS backend
  chains GLES → *Apple's deprecated desktop GL* → Metal and syncs per
  upload. `setenv("ANGLE_DEFAULT_PLATFORM","metal")` → 55–65 fps.
* **gl4es batching**: interleaving blend/material state between
  `glBegin/glEnd` blocks of a single body corrupts its begin/end merger
  (stray triangles smeared across the sky). Fix: render base / specular /
  env as whole-scene passes with homogeneous state — do *not* reach for
  `LIBGL_BEGINEND=0`, which trades one artifact for another.
* **glues** ships `gluSphere`/`gluQuadricTexture` but the local build
  omitted `glues_quad.c`; added to its `SRC`.

## 9. Deliberately preserved quirks

Faithfulness beat "correctness" wherever they conflicted: the parallel-axis
inertia term that adds `m·x²` to Ix/Iy (only z-offsets occur in shipped
scenes, so the quirk is latent); parallel cylinders not colliding;
sphere-sphere contact weighted by each sphere's *own* radius while
torus-torus weights by the *other* tube; the 64/37-sample brute-force scans
with no refinement; the scene builders' left-handed basis writes (legal —
the shapes are symmetric, and the integrator's right-handed orthonormalization
snaps them on the first step exactly as the original does); the cue's
−1.0 restitution; `Scatter`'s 60/20/20 behavior split. Known remaining
deltas: shadow mode 2's stencil floor-relight renders as mode 1, and the
NV-register-combiner env mode is emulated by the additive two-pass.

## 10. Summary of the method

1. Build the smallest tool that makes the disassembly *readable* (imports +
   float pools + known symbols inlined); dump once, grep forever.
2. Calibrate the reading procedure on a function with known behavior.
3. Recover layouts from RTTI + ctors + consumers until three sources agree.
4. Fan out breadth (scenes, geometry) to parallel passes against a shared,
   correction-broadcasting brief; keep depth (signs, conventions) serial
   and byte-verified.
5. Close the loop with deterministic screenshots, a headless physics
   harness, reference imagery, and profiling — every hypothesis about the
   binary must survive contact with a running reconstruction.

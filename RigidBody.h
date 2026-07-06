// =============================================================================
//  RigidBody.h  --  reconstructed class skeleton
//  Source: RigidBody.exe v1.06 (Tomohide Kano, linked 2000-05-05, MSVC6)
//
//  This skeleton is recovered from the binary's MSVC RTTI (exact inheritance
//  and vtable layouts) plus hand-decoded x87 disassembly of the integrator and
//  draw paths. It is NOT the original source -- names of methods/members are
//  inferred. Every entity carries:
//      @0xADDR   = the function/vtable address in the binary
//      [HIGH]    = decoded directly from disassembly, high confidence
//      [MED]     = inferred from vtable slot position / call pattern
//      [LOW]     = guess; verify in a disassembler before trusting
//
//  Class system (from RTTI .?AV...@@ descriptors):
//
//      CTransform                         (root, vtable 0x41e2dc, 2 slots)
//      |- CDrawable : CTransform          (vtable 0x41e2cc, 3 slots)
//      |  |- CBody : CDrawable            (vtable 0x41e28c, 3 slots)
//      |  |  '- CInertialBody : CBody     (vtable 0x41e314, 3 slots)
//      |  '- CFloor : CDrawable           (vtable 0x41e2ec, 3 slots)
//      '- CShape : CTransform             (vtable 0x41e444, 6 slots; 4 pure)
//         |- CSphere : CShape             (vtable 0x41e460)
//         |- CCylinder : CShape           (vtable unrecovered; see note)
//         '- CTorus : CShape              (vtable 0x41e498)
//
//  Two separate branches under CTransform:
//    * CDrawable  = something with a transform that is drawn/simulated in world
//    * CShape     = a geometry generator (also has a transform of its own)
//  A CInertialBody owns a list of CShape* "elements" (point-mass parts); the
//  body's mass/COM/inertia are *derived* by summing over those parts.
//
//  _purecall thunk = 0x413f8b  (its presence in a vtable slot => pure virtual)
// =============================================================================
#pragma once

// ---- minimal math types (layout-compatible placeholders) --------------------
struct Vec3 { float x, y, z; };          // the engine pads vec storage to 16 B
struct Vec4 { float x, y, z, w; };       // (xyzw) so rows sit on 0x10 strides

// A row-major 4x4. In the binary this lives at CTransform+0x08 and is fed to
// glMultMatrixf directly. Rows 0..2 are the orthonormal basis (u,v,w); row 3
// holds the translation in .xyz.
struct Mat44 { float m[16]; };           // [@CTransform+0x08, HIGH]


// =============================================================================
//  CTransform  --  position + orientation, base of everything
//  size ~0x48.  vtable @0x41e2dc
// =============================================================================
class CTransform {
public:
    // ---- layout (offsets are byte offsets into the object) ----
    // +0x00  vtable
    // +0x04  <unknown 4-byte field>                              [LOW]
    // +0x08  Mat44 xform  (rows @ +0x08/+0x18/+0x28/+0x38)       [HIGH]
    //         row0=u axis, row1=v axis, row2=w axis  (basis)
    //         row3.xyz = position / center of mass
    Mat44 xform;

    virtual ~CTransform();                 // @0x403d90  slot[0]  [MED]
    virtual void vfunc1();                  // @0x403bc0  slot[1]  [LOW] (Identity/Apply?)

    // non-virtual helpers used by the integrator:
    // Vec3& Position();        // == row3.xyz, &this+0x38
    // void  ReOrthonormalize();// see CInertialBody::Integrate -> @0x407ff0
};


// =============================================================================
//  CDrawable : CTransform        vtable @0x41e2cc
//  Declares the pure-virtual Draw().
// =============================================================================
class CDrawable : public CTransform {
public:
    virtual ~CDrawable();                   // @0x403ea0  slot[0]  [MED]
    virtual void vfunc1();                   // @0x403f20  slot[1]  [LOW] concrete; CFloor inherits it
    virtual void Draw() = 0;                 // slot[2] = _purecall (0x413f8b)  [HIGH: is pure]
};


// =============================================================================
//  CShape : CTransform           vtable @0x41e444 (6 slots; [2..5] pure)
//  NOT a renderer interface -- it is a COLLISION + MASS-PROPERTIES interface.
//  All four pure slots [HIGH] (decoded from Ghidra export):
//      [2] SupportTowardPlane  -- closest feature toward a plane; signed dist
//      [3] CollideQuery        -- support vs another center; separation+contact
//      [4] Draw                -- emit GL geometry (baked into a display list)
//      [5] GetInertiaDiagonal  -- closed-form principal moments
//
//  ---- CShape layout (all [HIGH]) ----
//  +0x38  Vec3   localPos      (position within parent body, body frame)
//  +0x88  void*  parentBody    (parent's +0x08 = its 4x4 world matrix)
//  +0x90  float  mass
//  +0x98  float  radius        (sphere) / major radius (torus)
//  +0x9C  float  tubeRadius    (torus only)
// =============================================================================
class CShape : public CTransform {
public:
    void* parentBody;    // +0x88
    float mass;          // +0x90
    float radius;        // +0x98

    virtual ~CShape();                        // @0x40d3c0  slot[0]
    virtual void vfunc1();                     // @0x40d3f0  slot[1]  [LOW] concrete

    // slot[2]  worldPt = T(localPos); out = worldPt - radius*planeN;
    //          returns dot(planeN, out) + planeN.w   (signed dist to plane)
    virtual float SupportTowardPlane(const Vec4& planeN, Vec3& outPt,
                                     float& outRadius) = 0;          // pure
    // slot[3]  dir = otherCenter - worldPt; out = worldPt + radius*norm(dir);
    //          returns |dir| - radius   (separation; |dir| via fast-sqrt LUT)
    virtual float CollideQuery(const Vec3& otherCenter, Vec3& outPt,
                               Vec3& outNormal) = 0;                 // pure
    virtual void  Draw() = 0;                  // slot[4]  GL geometry  [HIGH]
    virtual void  GetInertiaDiagonal(Vec3& outI) = 0; // slot[5]      [HIGH]
};

class CSphere : public CShape {
public:
    virtual ~CSphere();                        // @0x40d750  slot[0]
    virtual float SupportTowardPlane(const Vec4&, Vec3&, float&); // @0x40dfe0 [2]
    virtual float CollideQuery(const Vec3&, Vec3&, Vec3&);        // @0x40e740 [3]
    virtual void  Draw();                      // @0x40d7d0 [4] -> glutSolidSphere(r,8,16)
    virtual void  GetInertiaDiagonal(Vec3& I); // @0x40de40 [5]
    //   I.x = I.y = I.z = 0.4f * mass * radius * radius;   // 2/5 m r^2 (solid sphere)
};

class CTorus : public CShape {
public:
    // "Rings" scenes.  major radius @+0x98, tube radius @+0x9C.
    float tubeRadius;    // +0x9C
    virtual ~CTorus();                         // @0x40d750  slot[0] (shared dtor thunk)
    virtual float SupportTowardPlane(const Vec4&, Vec3&, float&); // @0x40e4c0 [2]
    virtual float CollideQuery(const Vec3&, Vec3&, Vec3&);        // @0x40e900 [3]
    virtual void  Draw();                      // @0x40dca0 [4] hand-tessellated rings
    virtual void  GetInertiaDiagonal(Vec3& I); // @0x40df00 [5] analytic torus moments
};

// NOTE: CCylinder is declared in RTTI (.?AVCCylinder@@, derives CShape) but its
// vtable could not be cleanly recovered -- likely never instantiated by the
// shipped scenes (Billiards/Dominoes/Rings/Disk-on-balls use spheres + tori).
class CCylinder : public CShape { /* vtable unrecovered */ };


// =============================================================================
//  CBody : CDrawable             vtable @0x41e28c
//  A drawable made of one or more CShape parts. Base of the physics body.
// =============================================================================
class CBody : public CDrawable {
public:
    // ---- layout (shared by CInertialBody) ----
    // +0xDC  CShape**  partsBegin      (std::vector<CShape*>)    [HIGH]
    // +0xE0  CShape**  partsEnd                                  [HIGH]
    // +0xE4  CShape**  partsCapEnd                               [MED]
    // +0xE8  float     boundingRadius  (sphere-vs-plane test)    [HIGH]
    CShape** partsBegin;   // at +0xDC
    CShape** partsEnd;     // at +0xE0

    virtual ~CBody();                         // @0x402b40  slot[0]  [MED]
    virtual void ComputeMassProperties();     // @0x402c40  slot[1]  [MED] base version
    virtual void Draw();                      // @0x402d40  slot[2]  [HIGH]
                                              //   iterates parts, calls part->Draw()
};


// =============================================================================
//  CInertialBody : CBody         vtable @0x41e314
//  The physics workhorse. Rigid collection of point masses; mass/COM/inertia
//  derived by summation. Integrated with semi-implicit Euler at a fixed
//  substep (see Integrate). Orientation is the CTransform basis triad,
//  re-orthonormalized each step.
// =============================================================================
class CInertialBody : public CBody {
public:
    // ---- layout (all [HIGH], decoded from the integrator @0x407b50) ----
    // +0xF4  float mass            (Sigma m_i)
    // +0xF8  float Ix              \
    // +0xFC  float Iy               > principal moments (diagonal inertia tensor,
    // +0x100 float Iz             /   body frame -> no 3x3 inverse needed)
    // +0x104 Vec3  v              linear velocity
    // +0x110 Vec3  w              angular velocity (body frame)
    // +0x11C Vec3  wWorld         scratch: R * w  (built in Integrate)
    // +0x128 Vec3  force          accumulator
    // +0x134 Vec3  torque         accumulator
    // +0x140 int   contactCount   n  (used to average accumulated F/torque)
    float mass;
    float Ix, Iy, Iz;
    Vec3  v, w;
    Vec3  force, torque;
    int   contactCount;

    virtual ~CInertialBody();                 // @0x405be0  slot[0] (deleting dtor)
                                              //   -> real dtor 0x405c00 -> base 0x402b60
    virtual void ComputeMassProperties();     // @0x405c10  slot[1]  [HIGH]
                                              //   COM = sum(m_i r_i)/sum m_i;
                                              //   recenters parts to COM;
                                              //   accumulates inertia; calls base 0x402c40
    // Draw() inherited from CBody (slot[2] @0x402d40)

    // ---- non-virtual physics methods (called directly by World) ----
    void ApplyForces();                       // @0x406a90  [HIGH]
                                              //   force = mass*gravity + dragForce;
                                              //   torque = 0; contactCount = 0
    void CollideWithPlane(const Vec4& plane,  // @0x406b40  [HIGH]
                          float restitution,  //   sphere-vs-plane: signed dist vs
                          float friction);    //   boundingRadius -> penalty + restitution
    void Integrate(float h);                  // @0x407b50  [HIGH]  see below

    // ---- helpers used by Integrate ----
    // Vec3  RotateByR(const Vec3&);           // @0x406820  body<->world via basis [MED]
    // void  TranslateBy(const Vec3&);         // @0x407210  position += v*h        [MED]
    // void  ReOrthonormalize();               // @0x407ff0  normalize+cross fix-up [HIGH]
};

// -----------------------------------------------------------------------------
//  CInertialBody::Integrate(h)   reference pseudocode  (@0x407b50, [HIGH])
//  Fixed substep h ~= 0.002.  Reconstructed equations:
//
//      v *= (1 - h/30);   w *= (1 - h/30);          // viscous damping
//      contactCount = max(contactCount, 1);
//      force  /= contactCount;  torque /= contactCount;
//      v += (force / mass) * h;                      // linear Euler
//      position += v * h;                            // @0x407210
//      Vec3 tB = R^T * torque;                       // @0x406820 (to body frame)
//      w.x += h*(tB.x + (Iy-Iz)*w.y*w.z)/Ix;         // Euler's rotation eqs
//      w.y += h*(tB.y + (Iz-Ix)*w.z*w.x)/Iy;
//      w.z += h*(tB.z + (Ix-Iy)*w.x*w.y)/Iz;
//      Vec3 wW = R * w;                              // @0x406820 (to world frame)
//      u += (wW x u) * h;   w_axis += (wW x w_axis)*h; // first-order R update
//      // ReOrthonormalize @0x407ff0:
//      u = normalize(u);
//      v_axis = normalize(u x w_axis);
//      w_axis = u x v_axis;
// -----------------------------------------------------------------------------


// =============================================================================
//  CFloor : CDrawable            vtable @0x41e2ec
//  The textured ground plane; also the stencil shadow receiver.
// =============================================================================
class CFloor : public CDrawable {
public:
    virtual ~CFloor();                        // @0x404e00  slot[0]  [MED]
    // slot[1] inherited from CDrawable @0x403f20
    virtual void Draw();                      // @0x404e30  slot[2]  [HIGH] textured quad
};

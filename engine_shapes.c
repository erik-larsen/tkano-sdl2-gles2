// =============================================================================
//  engine_shapes.c  --  concrete CSphere/CTorus + Body helpers
//  Collision-support and inertia math are faithful to the recovered virtuals
//  (CShape slots 2/3/5). Torus support is approximated by an enclosing sphere
//  [recon] -- adequate for the demo; replace with the exact ring query (0x40e4c0)
//  for fidelity. Geometry/display-list building is portable immediate-mode GL.
// =============================================================================
#include "engine.h"
#if defined(__APPLE__) && !defined(FREEGLUT_SDL2_GL4ES)
  #include <GLUT/glut.h>
#else
  #include <GL/freeglut.h>   /* glutSolidCylinder is a freeglut extension */
#endif

extern GLuint g_texBody, g_texEnv;

// ---- world position of a shape: parent.pos + R * localPos (basis = U,V,W) ----
Vec3 Shape_WorldPos(const Shape* s){
    const Body* b = s->parent;
    if (!b) return s->localPos;
    Vec3 lp = s->localPos;
    return add(b->pos, v3(b->axisU.x*lp.x + b->axisV.x*lp.y + b->axisW.x*lp.z,
                          b->axisU.y*lp.x + b->axisV.y*lp.y + b->axisW.y*lp.z,
                          b->axisU.z*lp.x + b->axisV.z*lp.y + b->axisW.z*lp.z));
}
float Shape_Mass(const Shape* s){ return s->mass; }
// shape bound (+0x94, set by the ctors): sphere r / torus tube+major /
// cylinder radius+halfLength
float Shape_BoundRadius(const Shape* s){
    if (s->kind == SHAPE_TORUS)    return s->radius + s->tubeRadius;
    if (s->kind == SHAPE_CYLINDER) return s->radius + 0.5f*s->tubeRadius;
    return s->radius;
}
int   Shape_Collidable(const Shape* s){ return s->collidable; }

// world-space direction of a shape's local axis (torus ring normal / cyl axis)
static Vec3 ShapeWorldAxis(const Shape* s){
    const Body* b = s->parent;
    Vec3 la = s->axis;
    if (!b) return norml(la);
    return norml(v3(b->axisU.x*la.x + b->axisV.x*la.y + b->axisW.x*la.z,
                    b->axisU.y*la.x + b->axisV.y*la.y + b->axisW.y*la.z,
                    b->axisU.z*la.x + b->axisV.z*la.y + b->axisW.z*la.z));
}

// slot[2] SupportTowardPlane: nearest point toward plane, signed distance
float Shape_SupportTowardPlane(const Shape* s, const Plane* P, Vec3* outPt, float* outR){
    Vec3 n = v3(P->x, P->y, P->z);
    Vec3 wp = Shape_WorldPos(s);

    if (s->kind == SHAPE_TORUS){
        // CTorus @0x40e4c0: d = a(a.n) - n = NEGATIVE in-plane part of n,
        // HARD-normalized (exactly-flat ring collapses to the ring center);
        // cp = wp + d*major - n*tube;  outR = (tube+major)/2
        Vec3 a = ShapeWorldAxis(s);
        float R = s->radius, t = s->tubeRadius;   // major, tube
        Vec3 d = sub(scale(a, dot(a,n)), n);
        float dl = len(d);
        if (dl > 0.0f) d = scale(d, 1.0f/dl); else d = v3(0,0,0);
        Vec3 cp = sub(add(wp, scale(d, R)), scale(n, t));
        if (outPt) *outPt = cp;
        if (outR)  *outR  = (R + t) * 0.5f;
        return dot(n, cp) + P->w;
    }

    if (s->kind == SHAPE_CYLINDER){
        // CCylinder @0x40e130: standing/tilted -> low rim point of the bottom
        // cap (outR = r); lying (axis in-plane) -> surface line (outR = halfLen)
        Vec3 a = ShapeWorldAxis(s);
        float hl = 0.5f * s->tubeRadius, r = s->radius;
        float d = dot(a, n);
        Vec3 cp;
        if (d == 0.0f){
            cp = sub(wp, scale(n, r));
            if (outR) *outR = hl;
        } else {
            if (d < 0.0f) a = scale(a, -1.0f);            // axis away from plane
            Vec3 dn = sub(scale(a, dot(a,n)), n);         // downhill radial dir
            float dl = len(dn);
            if (dl > 0.0f) dn = scale(dn, 1.0f/dl); else dn = v3(0,0,0);
            cp = add(sub(wp, scale(a, hl)), scale(dn, r));
            if (outR) *outR = r;
        }
        if (outPt) *outPt = cp;
        return dot(n, cp) + P->w;
    }

    // sphere @0x40dfe0
    float r = s->radius;
    Vec3 cp = sub(wp, scale(n, r));
    if (outPt) *outPt = cp;
    if (outR)  *outR  = r;
    return dot(n, cp) + P->w;
}

// ---- pair narrow-phase (RTTI dispatcher @0x40e910 -> 9 pair functions) ----
// Output convention: n points b -> a; contact point is the radius-weighted
// average of the two surface features; return = signed separation.

// closest point on a torus's centerline circle to probe point p (in-plane
// projection of (p - center), pushed out to the major radius). Degenerate
// on-axis probe collapses to the ring CENTER (u = 0), as the original does.
static Vec3 RingClosest(const Shape* t, Vec3 p){
    Vec3 c = Shape_WorldPos(t);
    Vec3 a = ShapeWorldAxis(t);
    Vec3 q = sub(p, c);
    Vec3 rad = sub(q, scale(a, dot(a, q)));
    float rl = len(rad);
    if (rl <= 0.0f) return c;
    return add(c, scale(rad, t->radius/rl));  // major radius
}

static float signf(float x){ return x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f); }

// cylinder vs cylinder @0x40fe30: capsule-capsule via line-line intersection
// + two-pass segment clamp. PARALLEL AXES RETURN "NO CONTACT" (+INF) -- the
// log-cabin tower relies on layers crossing, replicate bug-for-bug.
static float CylCyl(const Shape* A, const Shape* B, Vec3* outPt, Vec3* outN){
    float rA = A->radius, hA0 = 0.5f*A->tubeRadius;
    float rB = B->radius, hB0 = 0.5f*B->tubeRadius;
    float hA = (rA < hA0) ? hA0 - rA : hA0;              // effective half-length
    float hB = (rB < hB0) ? hB0 - rB : hB0;
    Vec3 uA = ShapeWorldAxis(A), uB = ShapeWorldAxis(B);
    Vec3 cA = Shape_WorldPos(A), cB = Shape_WorldPos(B);
    Vec3 n = cross(uA, uB);
    if (n.x == 0.0f && n.y == 0.0f && n.z == 0.0f) return 1e30f;
    float nl = len(n); if (nl != 0.0f) n = scale(n, 1.0f/nl);
    Vec3 m = cross(uB, n);                               // plane holding axis B and n
    if (m.x == 0.0f && m.y == 0.0f && m.z == 0.0f) return 1e30f;
    Vec3 q = add(cA, uA);                                // line A vs that plane
    float d0 = dot(m, sub(cA, cB)), d1 = dot(m, sub(q, cB));
    if (d0 == d1) return 1e30f;
    Vec3 pA = scale(sub(scale(cA, d1), scale(q, d0)), 1.0f/(d1 - d0));
    Vec3 pB = sub(pA, scale(n, dot(n, sub(pA, cB))));    // foot on axis B
    float tA = dot(uA, sub(pA, cA));
    float tB = dot(uB, sub(pB, cB));
    Vec3 PA = pA, PB = pB;
    if (!(-hA < tA && tA < hA && -hB < tB && tB < hB)){  // strict, as shipped
        if      (tA < -hA) PA = sub(cA, scale(uA, hA));
        else if ( hA < tA) PA = add(cA, scale(uA, hA));
        if      (tB < -hB) PB = sub(cB, scale(uB, hB));
        else if ( hB < tB) PB = add(cB, scale(uB, hB));
        float tB2 = dot(uB, sub(PA, cB));
        if (-hB < tB2 && tB2 < hB) PB = add(cB, scale(uB, tB2));
        else {
            float tA2 = dot(uA, sub(PB, cA));
            if (-hA < tA2 && tA2 < hA) PA = add(cA, scale(uA, tA2));
            else {                                        // endpoint-endpoint
                PA = add(cA, scale(uA, signf(tA2)*hA));
                PB = add(cB, scale(uB, signf(tB2)*hB));
            }
        }
    }
    Vec3 delta = sub(PA, PB);
    float d = len(delta);
    if (outN)  *outN  = (d != 0.0f) ? scale(delta, 1.0f/d) : delta;
    if (outPt) *outPt = scale(add(scale(PB, rA), scale(PA, rB)), 1.0f/(rA+rB));
    return d - rA - rB;
}

// cylinder vs torus @0x410ee0 (mirrored @0x4116e0): 37 samples along the
// capsule segment vs the closest point on the torus core circle
static float CylTorus(const Shape* Y, const Shape* T, int cylIsA,
                      Vec3* outPt, Vec3* outN){
    float r = Y->radius, hEff = 0.5f*Y->tubeRadius - r;  // may be < 0: no contact
    float rt = T->tubeRadius;
    Vec3 cC = Shape_WorldPos(Y), uC = ShapeWorldAxis(Y);
    float best = 1e30f, tBest = 0.0f;
    if (hEff > 0.0f){
        for (float t = -hEff; t <= hEff; t += hEff * 0.055555556f){  // (h-r)/18
            Vec3 P = add(cC, scale(uC, t));
            Vec3 q = RingClosest(T, P);
            float d = len(sub(P, q)) - r - rt;
            if (d < best){ best = d; tBest = t; }
        }
    }
    if (best > 0.0f) return best;
    Vec3 P = add(cC, scale(uC, tBest));
    Vec3 q = RingClosest(T, P);
    Vec3 delta = sub(P, q);                              // toward the cylinder
    float dl = len(delta);
    Vec3 n = (dl != 0.0f) ? scale(delta, 1.0f/dl) : delta;
    if (outN)  *outN  = cylIsA ? n : scale(n, -1.0f);
    if (outPt) *outPt = scale(add(scale(P, rt), scale(q, r)), 1.0f/(r+rt));
    return best;
}

// finalize: n (b->a), radius-weighted contact (@0x40ed82: (ra*pa+rb*pb)/(ra+rb))
static float PairOut(Vec3 pa, float ra, Vec3 pb, float rb, Vec3* outPt, Vec3* outN){
    Vec3 dir = sub(pa, pb);
    float d = len(dir);
    if (outN)  *outN  = (d > 0.0f) ? scale(dir, 1.0f/d) : v3(0,0,1);
    if (outPt) *outPt = scale(add(scale(pa, ra), scale(pb, rb)), 1.0f/(ra+rb));
    return d - (ra + rb);
}

// sphere vs cylinder (@0x40ee80 / mirrored @0x40f2f0): test the infinite side
// wall and the cap slab, take the SHALLOWER penetration; contact on the
// sphere's surface; returned normal points b -> a
static float SphereCylinder(const Shape* S, const Shape* Y, int sphereIsA,
                            Vec3* outPt, Vec3* outN){
    Vec3 C = Shape_WorldPos(S), P = Shape_WorldPos(Y);
    Vec3 W = ShapeWorldAxis(Y);
    float t = dot(W, sub(C, P));
    Vec3 Q = add(P, scale(W, t));                 // closest pt on infinite axis
    Vec3 E = sub(C, Q);                           // radial, toward the sphere
    float rS = S->radius, rY = Y->radius, hY = 0.5f*Y->tubeRadius;
    float sepSide = len(E) - rS - rY;
    if (sepSide > 0.0f) return sepSide;
    Vec3 F = sub(Q, P);                           // axial, toward the sphere
    float sepAx = len(F) - rS - hY;
    if (sepAx > 0.0f) return sepAx;
    Vec3 dir; float sep;
    if (sepSide > sepAx){ dir = E; sep = sepSide; } else { dir = F; sep = sepAx; }
    float dl = len(dir);
    Vec3 n = (dl > 0.0f) ? scale(dir, 1.0f/dl) : dir;   // toward the sphere
    if (outPt) *outPt = sub(C, scale(n, rS));           // on the sphere surface
    if (outN)  *outN  = sphereIsA ? n : scale(n, -1.0f);
    return sep;
}

float Shape_CollidePair(const Shape* a, const Shape* b, Vec3* outPt, Vec3* outN){
    // torus-torus @0x411e10: 64 samples around a's major circle, then one
    // two-sided ring reprojection at the best sample
    if (a->kind == SHAPE_TORUS && b->kind == SHAPE_TORUS){
        Vec3 cA = Shape_WorldPos(a);
        Vec3 aAxis = ShapeWorldAxis(a);
        Vec3 u = norml(cross(aAxis, (fabsf(aAxis.x) < 0.9f) ? v3(1,0,0) : v3(0,1,0)));
        Vec3 v = cross(aAxis, u);
        float tA = a->tubeRadius, tB = b->tubeRadius;
        float best = 1e30f, bestTh = 0.0f;
        for (int i = 0; i < 64; ++i){
            float th = (float)i * (6.2831855f / 64.0f);
            Vec3 p = add(cA, add(scale(u, cosf(th)*a->radius), scale(v, sinf(th)*a->radius)));
            Vec3 q = RingClosest(b, p);
            float pen = len(sub(p, q)) - tA - tB;
            if (pen < best){ best = pen; bestTh = th; }
        }
        if (best > 0.0f) return best;
        // single re-evaluation at the best sample (@0x4123eb): n = P-Q toward
        // A; contact = (tubeB*P + tubeA*Q)/(tubeA+tubeB) -- OTHER-tube weights
        Vec3 pA = add(cA, add(scale(u, cosf(bestTh)*a->radius), scale(v, sinf(bestTh)*a->radius)));
        Vec3 qB = RingClosest(b, pA);
        PairOut(pA, tB, qB, tA, outPt, outN);
        return best;                                       // the SAMPLED penetration
    }
    // sphere-sphere @0x40ec90
    if (a->kind == SHAPE_SPHERE && b->kind == SHAPE_SPHERE)
        return PairOut(Shape_WorldPos(a), a->radius,
                       Shape_WorldPos(b), b->radius, outPt, outN);
    // sphere-cylinder @0x40ee80 / cylinder-sphere @0x40f2f0
    if (a->kind == SHAPE_SPHERE && b->kind == SHAPE_CYLINDER)
        return SphereCylinder(a, b, 1, outPt, outN);
    if (a->kind == SHAPE_CYLINDER && b->kind == SHAPE_SPHERE)
        return SphereCylinder(b, a, 0, outPt, outN);
    // sphere-torus @0x40f710 / torus-sphere @0x40faa0: sphere center vs the
    // closest point on the torus centerline; contact ON the sphere surface
    if (a->kind == SHAPE_SPHERE && b->kind == SHAPE_TORUS){
        Vec3 C = Shape_WorldPos(a), q = RingClosest(b, C);
        Vec3 vd = sub(C, q);
        float d = len(vd);
        float sep = d - a->radius - b->tubeRadius;
        Vec3 n = (d > 0.0f) ? scale(vd, 1.0f/d) : vd;      // toward the sphere = a
        if (outN)  *outN  = n;
        if (outPt) *outPt = sub(C, scale(n, a->radius));
        return sep;
    }
    if (a->kind == SHAPE_TORUS && b->kind == SHAPE_SPHERE){
        Vec3 C = Shape_WorldPos(b), q = RingClosest(a, C);
        Vec3 vd = sub(q, C);                               // toward the torus = a
        float d = len(vd);
        float sep = d - b->radius - a->tubeRadius;
        Vec3 n = (d > 0.0f) ? scale(vd, 1.0f/d) : vd;
        if (outN)  *outN  = n;
        if (outPt) *outPt = add(C, scale(n, b->radius));
        return sep;
    }
    // cylinder-cylinder @0x40fe30
    if (a->kind == SHAPE_CYLINDER && b->kind == SHAPE_CYLINDER)
        return CylCyl(a, b, outPt, outN);
    // cylinder-torus @0x410ee0 / torus-cylinder @0x4116e0
    if (a->kind == SHAPE_CYLINDER && b->kind == SHAPE_TORUS)
        return CylTorus(a, b, 1, outPt, outN);
    return CylTorus(b, a, 0, outPt, outN);
}

// slot[5] GetInertiaDiagonal: principal moments
Vec3 Shape_GetInertiaDiagonal(const Shape* s){
    float m = s->mass;
    if (s->kind == SHAPE_SPHERE){
        float i = 0.4f * m * s->radius * s->radius;     // 2/5 m r^2  (exact)
        return v3(i, i, i);
    } else if (s->kind == SHAPE_CYLINDER){
        float r = s->radius, L = s->tubeRadius;          // axis along local +Z
        float iz = 0.5f * m * r * r;
        float ip = m * (3.0f*r*r + L*L) / 12.0f;
        return v3(ip, ip, iz);
    } else { // torus: R major, t tube  [analytic]
        float R = s->radius, t = s->tubeRadius;
        float iz = m * (R*R + 0.75f*t*t);
        float ip = m * (0.5f*R*R + 0.625f*t*t);
        return v3(ip, ip, iz);
    }
}

// ---- render helpers ----
const float* Body_Matrix(const Body* b){ return b->matrix; }

// rebuild column-major 4x4 from basis (U,V,W) + position
void Body_UpdateMatrix(Body* b){
    float* m = b->matrix;
    m[0]=b->axisU.x; m[1]=b->axisU.y; m[2]=b->axisU.z; m[3]=0;
    m[4]=b->axisV.x; m[5]=b->axisV.y; m[6]=b->axisV.z; m[7]=0;
    m[8]=b->axisW.x; m[9]=b->axisW.y; m[10]=b->axisW.z; m[11]=0;
    m[12]=b->pos.x;  m[13]=b->pos.y;  m[14]=b->pos.z;   m[15]=1;
}

// CSphere::Draw @0x40d7d0: gluQuadric with TEXTURE COORDS -- gluSphere(r,24,12).
// Object-space texcoords are what makes the checker pattern roll with the
// ball (the old glutSolidSphere emitted none, so the texture never moved).
static void DrawSphereTextured(float r){
    GLUquadric* q = gluNewQuadric();
    gluQuadricTexture(q, GL_TRUE);
    gluSphere(q, r, 24, 12);
    gluDeleteQuadric(q);
}

// CTorus::Draw @0x40dca0: 32 ring strips x 16 tube segments; s wraps once
// around the tube, t goes 0..2 around the ring (texture repeats twice)
static void DrawTorusTextured(float tube, float major){
    for (int j = 0; j < 32; ++j){
        float p0 = 6.2831855f * (float)j / 32.0f;
        float p1 = 6.2831855f * (float)(j+1) / 32.0f;
        float t0 = 2.0f * (float)j / 32.0f, t1 = 2.0f * (float)(j+1) / 32.0f;
        glBegin(GL_TRIANGLE_STRIP);
        for (int i = 0; i <= 16; ++i){
            float th = 6.2831855f * (float)i / 16.0f;
            float ct = cosf(th), st = sinf(th);
            float rr = major + tube*ct, z = tube*st;
            glTexCoord2f((float)i/16.0f, t0);
            glNormal3f(ct*cosf(p0), ct*sinf(p0), st);
            glVertex3f(rr*cosf(p0), rr*sinf(p0), z);
            glTexCoord2f((float)i/16.0f, t1);
            glNormal3f(ct*cosf(p1), ct*sinf(p1), st);
            glVertex3f(rr*cosf(p1), rr*sinf(p1), z);
        }
        glEnd();
    }
}

// CCylinder::Draw @0x40d810: side strip + two cap fans, N = (2r < halfLen)
// ? 16 : 32 segments; side UV wraps once around / one tile along the length;
// cap UVs use the shipped asymmetric (0.25, 0.5) scales
static void DrawCylinderTextured(float r, float hl){
    int N = (2.0f*r < hl) ? 16 : 32;
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= N; ++i){
        float th = 6.2831855f * (float)i / (float)N;
        float c = cosf(th), s = sinf(th);
        glNormal3f(c, s, 0);
        glTexCoord2f((float)i/(float)N, 0.0f); glVertex3f(r*c, r*s,  hl);
        glTexCoord2f((float)i/(float)N, 1.0f); glVertex3f(r*c, r*s, -hl);
    }
    glEnd();
    glBegin(GL_TRIANGLE_FAN);                            // top cap
    glTexCoord2f(0.5f, 0.5f); glNormal3f(0,0,1); glVertex3f(0,0,hl);
    for (int i = 0; i <= N; ++i){
        float th = 6.2831855f * (float)i / (float)N;
        float c = cosf(th), s = sinf(th);
        glTexCoord2f(0.5f + 0.25f*c, 0.5f - 0.5f*s); glVertex3f(r*c, r*s, hl);
    }
    glEnd();
    glBegin(GL_TRIANGLE_FAN);                            // bottom cap
    glTexCoord2f(0.5f, 0.5f); glNormal3f(0,0,-1); glVertex3f(0,0,-hl);
    for (int i = 0; i <= N; ++i){
        float th = 6.2831855f * (float)i / (float)N;
        float c = cosf(th), s = sinf(th);
        glTexCoord2f(0.5f + 0.25f*c, 0.5f - 0.5f*s); glVertex3f(r*c, -r*s, -hl);
    }
    glEnd();
}

static void DrawParts(const Body* b){
    for (Shape** sp = b->partsBeg; sp != b->partsEnd; ++sp){
        const Shape* s = *sp;
        if (!s->visible) continue;                       // ctor flag f1 (+0x8c)
        glPushMatrix();
        glTranslatef(s->localPos.x, s->localPos.y, s->localPos.z);
        if (s->kind == SHAPE_SPHERE) DrawSphereTextured(s->radius);
        else if (s->kind == SHAPE_TORUS) DrawTorusTextured(s->tubeRadius, s->radius);
        else DrawCylinderTextured(s->radius, 0.5f*s->tubeRadius);
        glPopMatrix();
    }
}

// The original bakes three passes into per-body display lists (BuildBodyLists
// @0x404100, no-separate-specular path @0x4041fa). We render them as three
// whole-scene passes instead: the extra passes are additive over the same
// depth so the result is identical, and interleaving blend/material state
// between DrawParts calls of one body corrupts gl4es's batching.
//   pass 0 base     : textured diffuse -- emission black, ambient = diffuse =
//                     tint, specular BLACK (so GL_MODULATE cannot dull the
//                     highlights), shininess 20.
//   pass 1 specular : additive untextured highlights, specular 0.8 (@0x404283)
//                     -- the bright polished-metal look.
//   pass 2 env      : additive, lighting off, glColor3f(0.3, 0.3, 0.25),
//                     SPHERE_MAP texgen, env texture (list3 @0x404306).
// engine_render.c sets blend/depth/texture state once per pass and calls this
// per body inside the body's matrix.
void Body_DrawBare(const Body* b){ DrawParts(b); }   // list1 (@0x40410f)

void Body_DrawGeom(const Body* b, int pass){
    GLfloat tint[4] = {b->color[0], b->color[1], b->color[2], 1.0f};
    GLfloat spec[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    GLfloat blk[4]  = {0.0f, 0.0f, 0.0f, 1.0f};
    if (pass == 0){
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, blk);
        glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT,  tint);
        glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE,  tint);
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, blk);
        glMaterialf (GL_FRONT_AND_BACK, GL_SHININESS, 20.0f);
    } else if (pass == 1){
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, blk);
        glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT,  blk);
        glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE,  blk);
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spec);
        glMaterialf (GL_FRONT_AND_BACK, GL_SHININESS, 20.0f);
    }                                          // pass 2: color set by the caller
    DrawParts(b);
}

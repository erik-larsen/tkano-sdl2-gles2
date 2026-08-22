// =============================================================================
//  engine_physics.c  --  reconstructed physics core (portable C)
//  Decoded from RigidBody.exe v1.06 (see ADDRESS_MAP.md). Pure math, no deps.
//  Model: composite rigid bodies; semi-implicit Euler at fixed h=0.002;
//  damped-spring penalty contacts with ln(restitution)-tuned damping;
//  diagonal inertia + Euler's rotation equations (in-place / Gauss-Seidel).
//
//  Cross-product conventions byte-verified against the binary (FSUBP operand
//  chains): everything is STANDARD right-handed math -- vc = vel + w x r,
//  torque += r x F, row += h*(w x row), and ReOrthonormalize @0x407ff0 is
//  W = norml(newW), V = norml(newW x newU), U = norml(V x W). (An earlier
//  decode pass misread the argument push order and concluded a "mirrored"
//  convention -- that reading mirrors the frame and is wrong.)
//
//  Source: World_Step@0x40b9e0 World_Integrate@0x40bba0 ApplyForces@0x406a90
//          CollideWithPlane@0x406b40 CollidePair@0x4072c0 Integrate@0x407b50
//          ComputeMassProperties@0x405c10 (+ helper 0x40d5f0)
// =============================================================================
#include "engine.h"

// transforms between body and world frame (basis = U,V,W)  @0x406820
static Vec3 toWorld(const Body* b, Vec3 v){
    return v3(b->axisU.x*v.x + b->axisV.x*v.y + b->axisW.x*v.z,
              b->axisU.y*v.x + b->axisV.y*v.y + b->axisW.y*v.z,
              b->axisU.z*v.x + b->axisV.z*v.y + b->axisW.z*v.z);
}
static Vec3 toBody(const Body* b, Vec3 v){
    return v3(dot(b->axisU,v), dot(b->axisV,v), dot(b->axisW,v));
}

static float clampf(float v, float lo, float hi){
    return v < lo ? lo : (v > hi ? hi : v);
}
// restitution-tuned dashpot (@0x406bdd / @0x4073bf): L = ln(mixed e);
// e=1 -> no damping (perfect bounce), e->0.001 -> heavily damped (dead)
static float ContactDamping(float m, float eMixed){
    float L = logf(clampf(eMixed, 0.001f, 1.0f));
    return 4.0f * m * sqrtf((SPRING_K_PM * L * L) / (L * L + PI_SQ));
}

// ---- ApplyForces  (@0x406a90):  F = m*g ; torque = 0 ; n = 0 ----
static void ApplyForces(Body* b){
    Vec3 g = GravityAt(b->pos);
    b->force    = scale(g, b->mass);
    b->torque   = v3(0,0,0);
    b->contacts = 0;
}

// ---- CollideWithPlane  (@0x406b40):  damped-spring penalty + friction ----
static void CollideWithPlane(Body* b, const Plane* P, float e, float mu){
    Vec3 n = v3(P->x, P->y, P->z);
    if (dot(b->pos, n) + P->w >= b->boundRadius) return;       // broad reject

    float k  = b->mass * SPRING_K_PM;
    float c  = ContactDamping(b->mass, (e + b->restitution) * 0.5f);
    float fr = clampf((mu + b->friction) * 0.5f, 0.0f, 1.0f);

    for (Shape** sp = b->partsBeg; sp != b->partsEnd; ++sp){
        const Shape* s = *sp;
        if (!Shape_Collidable(s)) continue;
        if (dot(Shape_WorldPos(s), n) + P->w > Shape_BoundRadius(s)) continue;

        Vec3 cp; float outR;
        float pen = Shape_SupportTowardPlane(s, P, &cp, &outR);
        if (pen >= 0.0f) continue;

        Vec3 r  = sub(cp, b->pos);
        Vec3 vc = add(b->vel, cross(b->wWorld, r));            // @0x406d86: w x r
        float Fn = -(pen * k);
        Vec3 F  = scale(n, Fn);
        F = sub(F, scale(n, c * dot(vc, n)));                  // normal damping
        Vec3 vt = norml(sub(vc, scale(n, dot(vc, n))));
        F = sub(F, scale(vt, Fn * fr));                        // Coulomb friction

        b->force  = add(b->force, F);
        b->torque = add(b->torque, cross(r, F));
        float sg = (dot(n,b->wWorld) > 0.0f) ? 1.0f : (dot(n,b->wWorld) < 0.0f ? -1.0f : 0.0f);
        b->torque = add(b->torque, scale(n, sg * Fn * outR * fr * -0.1f)); // spin damping
        b->contacts++;
    }
}

// ---- CollidePair  (@0x4072c0):  two-body, reduced mass; RTTI narrow phase ----
static void CollidePair(Body* a, Body* b){
    if (len(sub(a->pos,b->pos)) >= a->boundRadius + b->boundRadius) return;

    float mr = (a->mass*b->mass)/(a->mass+b->mass);
    float k  = mr * SPRING_K_PM;
    float c  = ContactDamping(mr, (a->restitution + b->restitution) * 0.5f);
    float fr = clampf((a->friction + b->friction) * 0.5f, 0.0f, 1.0f);

    for (Shape** sa = a->partsBeg; sa != a->partsEnd; ++sa){
        if (!Shape_Collidable(*sa)) continue;
        for (Shape** sb = b->partsBeg; sb != b->partsEnd; ++sb){
            if (!Shape_Collidable(*sb)) continue;
            Vec3 cp, n;                                        // n points b -> a
            float pen = Shape_CollidePair(*sa, *sb, &cp, &n);
            if (pen >= 0.0f) continue;

            Vec3 ra = sub(cp,a->pos), rb = sub(cp,b->pos);
            Vec3 vrel = sub(add(a->vel, cross(a->wWorld, ra)),
                            add(b->vel, cross(b->wWorld, rb)));
            float Fn = -(pen * k);
            Vec3  F  = scale(n, Fn);
            F = sub(F, scale(n, c * dot(vrel, n)));
            Vec3 vt = norml(sub(vrel, scale(n, dot(vrel,n))));
            F = sub(F, scale(vt, Fn * fr));

            a->force = add(a->force,F);
            a->torque = add(a->torque, cross(ra, F));
            a->contacts++;
            b->force = sub(b->force,F);
            b->torque = add(b->torque, cross(rb, scale(F,-1.0f)));
            b->contacts++;
        }
    }
}

// ---- Integrate  (@0x407b50): damping, F/tau averaging, semi-implicit Euler,
//      IN-PLACE Euler rotation equations, W-anchored re-orthonormalization ----
static void Integrate(Body* b, float h){
    float dl = 1.0f - h / DAMP_TC;
    b->vel = scale(b->vel, dl);  b->omega = scale(b->omega, dl);

    int n = b->contacts < 1 ? 1 : b->contacts;
    b->force = scale(b->force, 1.0f/n);  b->torque = scale(b->torque, 1.0f/n);

    b->vel = add(b->vel, scale(b->force, h / b->mass));    // linear Euler
    b->pos = add(b->pos, scale(b->vel, h));

    Vec3 tB = toBody(b, b->torque); Vec3 I = b->inertia;   // Euler's eqs, in place:
    b->omega.x += h*(tB.x + (I.y-I.z)*b->omega.y*b->omega.z)/I.x;
    b->omega.y += h*(tB.y + (I.z-I.x)*b->omega.z*b->omega.x)/I.y;  // new x
    b->omega.z += h*(tB.z + (I.x-I.y)*b->omega.x*b->omega.y)/I.z;  // new x,y

    b->wWorld = toWorld(b, b->omega);                      // stored @+0x11c
    Vec3 nW = add(b->axisW, scale(cross(b->wWorld, b->axisW), h));  // @0x407e24: w x row
    Vec3 nU = add(b->axisU, scale(cross(b->wWorld, b->axisU), h));

    b->axisW = norml(nW);                                  // @0x407ff0: W anchored,
    b->axisV = norml(cross(nW, nU));                       // right-handed
    b->axisU = norml(cross(b->axisV, b->axisW));
}

// ---- ComputeMassProperties  (@0x405c10, decoded exactly) ----
// COM from part localPos (body frame); parts are RECENTERED so the body
// origin becomes the COM. Inertia sums each part's diagonal plus a
// parallel-axis term (@0x40d5f0): single-axis offsets add m*off^2 to Ix,Iy.
void ComputeMassProperties(Body* b){
    Vec3 com = v3(0,0,0); float M = 0.0f;
    for (Shape** sp = b->partsBeg; sp != b->partsEnd; ++sp){
        float m = Shape_Mass(*sp);
        com = add(com, scale((*sp)->localPos, m));  M += m;
    }
    b->mass = M;
    com = (M != 0.0f) ? scale(com, 1.0f/M) : v3(0,0,0);
    for (Shape** sp = b->partsBeg; sp != b->partsEnd; ++sp)
        (*sp)->localPos = sub((*sp)->localPos, com);
    Vec3 I = v3(0,0,0);
    for (Shape** sp = b->partsBeg; sp != b->partsEnd; ++sp){
        const Shape* s = *sp;
        Vec3 si = Shape_GetInertiaDiagonal(s);
        Vec3 lp = s->localPos; float m = Shape_Mass(s);
        if (lp.z != 0.0f && lp.x*lp.y == 0.0f){ si.x += m*lp.z*lp.z; si.y += m*lp.z*lp.z; }
        if (lp.x != 0.0f && lp.y*lp.z == 0.0f){ si.x += m*lp.x*lp.x; si.y += m*lp.x*lp.x; }
        I = add(I, si);
    }
    b->inertia = I;
}

// ---- World substep  (World_Integrate @0x40bba0) ----
static const float WALL_E[5] = {0.8f, 0.9f, 0.9f, 0.9f, 0.9f};   // floor 0.8, walls 0.9
static const float WALL_MU   = 0.5f;

static void World_IntegrateStep(World* w, float h){
    if (w->beg == w->end) return;                          // empty world: skip cue too
    for (Body** p=w->beg; p!=w->end; ++p) ApplyForces(*p);
    if (w->extra) ApplyForces(w->extra);
    for (Body** p=w->beg; p!=w->end; ++p)
        for (int i=0;i<5;++i) CollideWithPlane(*p, &w->planes[i], WALL_E[i], WALL_MU);
    for (Body** a=w->beg; a!=w->end; ++a)
        for (Body** b=a+1; b!=w->end; ++b) CollidePair(*a,*b);
    if (w->extra)                                          // cue collides with every body
        for (Body** p=w->beg; p!=w->end; ++p) CollidePair(w->extra, *p);
    for (Body** p=w->beg; p!=w->end; ++p) Integrate(*p, h);
    if (w->extra){                                         // cue is KINEMATIC (@0x40be6b)
        Body* c = w->extra;
        c->pos = add(c->pos, scale(c->vel, h));
        if (c->pos.z < 0.0f) c->pos.z = 0.0f;
        if (!w->rollingCue){                   // original behavior: no spin,
            c->wWorld = v3(0,0,0);             // no fling physics for the cue
            return;
        }
        // rolling cue (port addition, opt-in): spin as if rolling on the
        // floor without slipping (w = v x n / r, n = +Z), using the same
        // incremental row rotation + W-anchored renormalization as
        // Integrate(). Storing it in wWorld also lets CollidePair see the
        // spin, so a rolling hit imparts english.
        c->wWorld = scale(v3(-c->vel.y, c->vel.x, 0.0f), 1.0f / c->boundRadius);
        if (c->wWorld.x != 0.0f || c->wWorld.y != 0.0f){
            Vec3 nW = add(c->axisW, scale(cross(c->wWorld, c->axisW), h));
            Vec3 nU = add(c->axisU, scale(cross(c->wWorld, c->axisU), h));
            c->axisW = norml(nW);
            c->axisV = norml(cross(nW, nU));
            c->axisU = norml(cross(c->axisV, c->axisW));
        }
        // port addition: keep the cue inside the walls so a fling (release of
        // a cursor-track drag) bounces back into play instead of exiting
        for (int i = 1; i < 5; ++i){
            Vec3 n = v3(w->planes[i].x, w->planes[i].y, w->planes[i].z);
            float pen = dot(c->pos, n) + w->planes[i].w - c->boundRadius;
            if (pen < 0.0f){
                c->pos = sub(c->pos, scale(n, pen));       // push back inside
                float vn = dot(c->vel, n);
                if (vn < 0.0f) c->vel = sub(c->vel, scale(n, 1.8f*vn)); // e=0.8
            }
        }
    }
}

// World_Step @0x40b9e0: when paused, skip input + integration entirely but
// keep the camera live. Unpaused: drive the cue from the drag state, then run
// the fixed-h accumulator to catch up with real time -- NO substep cap in the
// original (dt is already clamped to 50ms upstream, bounding the debt at 25
// substeps per frame).
void World_Step(World* w, float dt, int paused){
    if (!paused){
        World_ApplyDragToCue(w, dt);                               // @0x40ba2e..0x40bafd
        float target = w->accum + dt;
        while (w->accum < target){ World_IntegrateStep(w, FIXED_H); w->accum += FIXED_H; }
        for (Body** p=w->beg; p!=w->end; ++p) Body_UpdateMatrix(*p);   // refresh render matrices
        if (w->extra) Body_UpdateMatrix(w->extra);
    }
    World_UpdateCamera(w, dt);                                     // follow + orbit (0x40304x)
}

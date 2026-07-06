# ApplyRigidBodySymbols.py  --  Ghidra script (Jython)
# Applies the recovered symbol map for RigidBody.exe v1.06 (ImageBase 0x400000).
# Run from: Window > Script Manager. Safe to re-run (idempotent).
#
# @category RigidBody
from ghidra.program.model.symbol import SourceType
from ghidra.program.model.listing import CodeUnit

# ---- function entry points we are confident about (addr -> name) ----
FUNCS = {
    # CInertialBody physics (HIGH confidence, decoded)
    0x407b50: "CInertialBody_Integrate",
    0x406a90: "CInertialBody_ApplyForces",
    0x406b40: "CInertialBody_CollideWithPlane",
    0x407210: "CInertialBody_TranslateBy",
    0x406820: "CInertialBody_RotateByR",
    0x407ff0: "CInertialBody_ReOrthonormalize",
    0x406680: "sqrtf_or_normalize_helper",
    0x403300: "Vec3_temp_ctor",
    # CInertialBody / CBody virtuals
    0x405be0: "CInertialBody_dtor_deleting",
    0x405c00: "CInertialBody_dtor",
    0x405c10: "CInertialBody_ComputeMassProperties",
    0x402b40: "CBody_dtor_deleting",
    0x402b60: "CBody_dtor",
    0x402c40: "CBody_ComputeMassProperties",
    0x402d40: "CBody_Draw",
    # CTransform / CDrawable / CShape virtuals
    0x403d90: "CTransform_dtor",
    0x403bc0: "CTransform_vfunc1",
    0x403ea0: "CDrawable_dtor",
    0x403f20: "CDrawable_vfunc1",
    0x40d3c0: "CShape_dtor",
    0x40d3f0: "CShape_vfunc1",
    # CSphere / CTorus / CFloor
    0x40d750: "CSphere_CTorus_dtor",
    0x40dfe0: "CSphere_Draw",
    0x40e740: "CSphere_vfunc3",
    0x40d7d0: "CSphere_vfunc4",
    0x40de40: "CSphere_vfunc5",
    0x40e4c0: "CTorus_Draw",
    0x40e900: "CTorus_vfunc3",
    0x40dca0: "CTorus_vfunc4",
    0x40df00: "CTorus_vfunc5",
    0x404e00: "CFloor_dtor",
    0x404e30: "CFloor_Draw",
    # World / scene
    0x40b9e0: "World_Step",
    0x40bba0: "World_Integrate",
    0x40bf30: "World_Draw",
    0x4072c0: "CollideSphereSphere",
    # App / host (known function starts)
    0x4023c0: "App_Tick",
    0x4023e0: "App_ComputeStepAndSimulate",
    0x402560: "App_Render",
    0x402590: "App_PostFrame",
    # CRT helpers
    0x413f8b: "_purecall",
    0x413f94: "srand",
    0x413f9e: "rand",
}

# ---- data labels: class vtables ----
VTABLES = {
    0x41e2dc: "vtable_CTransform",
    0x41e2cc: "vtable_CDrawable",
    0x41e444: "vtable_CShape",
    0x41e28c: "vtable_CBody",
    0x41e314: "vtable_CInertialBody",
    0x41e2ec: "vtable_CFloor",
    0x41e460: "vtable_CSphere",
    0x41e498: "vtable_CTorus",
}

# ---- annotations at mid-function host call sites (pre-comments, not renames) ----
NOTES = {
    0x40174e: "CreateGLWindow: RegisterClassExA",
    0x401789: "CreateGLWindow: CreateWindowExA",
    0x401864: "CreateGLWindow: ChoosePixelFormat (needs stencil bits)",
    0x40195d: "CreateGLWindow: wglCreateContext",
    0x401d03: "LoadTextures: body.bmp (tinted grayscale checker)",
    0x401d21: "LoadTextures: floor.bmp",
    0x401d44: "LoadTextures: env.bmp (sphere map)",
    0x401dcb: "Win32 message loop (PeekMessage via call edi)",
}

fm = currentProgram.getFunctionManager()
listing = currentProgram.getListing()

def addr(x):
    return currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(x)

renamed = 0
for a, name in FUNCS.items():
    ea = addr(a)
    f = fm.getFunctionAt(ea)
    if f is None:
        f = createFunction(ea, name)   # define if analysis missed it
    if f is not None:
        f.setName(name, SourceType.USER_DEFINED)
        renamed += 1
    else:
        # not code yet; drop a label so it is at least findable
        createLabel(ea, name, True)

for a, name in VTABLES.items():
    createLabel(addr(a), name, True)

for a, note in NOTES.items():
    cu = listing.getCodeUnitAt(addr(a))
    if cu is not None:
        cu.setComment(CodeUnit.PRE_COMMENT, "[recovered] " + note)

print("Applied %d function names, %d vtable labels, %d notes."
      % (renamed, len(VTABLES), len(NOTES)))

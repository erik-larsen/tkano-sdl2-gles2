// ApplyRigidBodySymbols.java  --  Ghidra script (Java; no PyGhidra required)
// Applies the recovered symbol map for RigidBody.exe v1.06 (ImageBase 0x400000).
// Run from: Window > Script Manager. Safe to re-run (idempotent).
//
// @category RigidBody
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.SourceType;

public class ApplyRigidBodySymbols extends GhidraScript {

    // function entry points (addr, name)
    private static final Object[][] FUNCS = {
        // CInertialBody physics (HIGH, decoded)
        {0x407b50L, "CInertialBody_Integrate"},
        {0x406a90L, "CInertialBody_ApplyForces"},
        {0x406b40L, "CInertialBody_CollideWithPlane"},
        {0x407210L, "CInertialBody_TranslateBy"},
        {0x406820L, "CInertialBody_RotateByR"},
        {0x407ff0L, "CInertialBody_ReOrthonormalize"},
        {0x406680L, "sqrtf_or_normalize_helper"},
        {0x403300L, "Vec3_temp_ctor"},
        // CInertialBody / CBody virtuals
        {0x405be0L, "CInertialBody_dtor_deleting"},
        {0x405c00L, "CInertialBody_dtor"},
        {0x405c10L, "CInertialBody_ComputeMassProperties"},
        {0x402b40L, "CBody_dtor_deleting"},
        {0x402b60L, "CBody_dtor"},
        {0x402c40L, "CBody_ComputeMassProperties"},
        {0x402d40L, "CBody_Draw"},
        // CTransform / CDrawable / CShape virtuals
        {0x403d90L, "CTransform_dtor"},
        {0x403bc0L, "CTransform_vfunc1"},
        {0x403ea0L, "CDrawable_dtor"},
        {0x403f20L, "CDrawable_vfunc1"},
        {0x40d3c0L, "CShape_dtor"},
        {0x40d3f0L, "CShape_vfunc1"},
        // CSphere / CTorus / CFloor
        {0x40d750L, "CSphere_CTorus_dtor"},
        {0x40dfe0L, "CSphere_Draw"},
        {0x40e740L, "CSphere_vfunc3"},
        {0x40d7d0L, "CSphere_vfunc4"},
        {0x40de40L, "CSphere_vfunc5"},
        {0x40e4c0L, "CTorus_Draw"},
        {0x40e900L, "CTorus_vfunc3"},
        {0x40dca0L, "CTorus_vfunc4"},
        {0x40df00L, "CTorus_vfunc5"},
        {0x404e00L, "CFloor_dtor"},
        {0x404e30L, "CFloor_Draw"},
        // World / scene
        {0x40b9e0L, "World_Step"},
        {0x40bba0L, "World_Integrate"},
        {0x40bf30L, "World_Draw"},
        {0x4072c0L, "CollideSphereSphere"},
        // App / host (known function starts)
        {0x4023c0L, "App_Tick"},
        {0x4023e0L, "App_ComputeStepAndSimulate"},
        {0x402560L, "App_Render"},
        {0x402590L, "App_PostFrame"},
        // CRT helpers
        {0x413f8bL, "_purecall"},
        {0x413f94L, "srand"},
        {0x413f9eL, "rand"},
    };

    // class vtables (data labels)
    private static final Object[][] VTABLES = {
        {0x41e2dcL, "vtable_CTransform"},
        {0x41e2ccL, "vtable_CDrawable"},
        {0x41e444L, "vtable_CShape"},
        {0x41e28cL, "vtable_CBody"},
        {0x41e314L, "vtable_CInertialBody"},
        {0x41e2ecL, "vtable_CFloor"},
        {0x41e460L, "vtable_CSphere"},
        {0x41e498L, "vtable_CTorus"},
    };

    // mid-function host call sites (pre-comments, not renames)
    private static final Object[][] NOTES = {
        {0x40174eL, "CreateGLWindow: RegisterClassExA"},
        {0x401789L, "CreateGLWindow: CreateWindowExA"},
        {0x401864L, "CreateGLWindow: ChoosePixelFormat (needs stencil bits)"},
        {0x40195dL, "CreateGLWindow: wglCreateContext"},
        {0x401d03L, "LoadTextures: body.bmp (tinted grayscale checker)"},
        {0x401d21L, "LoadTextures: floor.bmp"},
        {0x401d44L, "LoadTextures: env.bmp (sphere map)"},
        {0x401dcbL, "Win32 message loop (PeekMessage via call edi)"},
    };

    @Override
    public void run() throws Exception {
        int renamed = 0;
        for (Object[] e : FUNCS) {
            Address ea = toAddr((Long) e[0]);
            String name = (String) e[1];
            Function f = getFunctionAt(ea);
            if (f == null) {
                f = createFunction(ea, name);  // define if analysis missed it
            }
            if (f != null) {
                f.setName(name, SourceType.USER_DEFINED);
                renamed++;
            } else {
                createLabel(ea, name, true);   // not code yet; at least make it findable
            }
        }
        for (Object[] e : VTABLES) {
            createLabel(toAddr((Long) e[0]), (String) e[1], true);
        }
        for (Object[] e : NOTES) {
            setPreComment(toAddr((Long) e[0]), "[recovered] " + (String) e[1]);
        }
        println("Applied " + renamed + " function names, "
                + VTABLES.length + " vtable labels, " + NOTES.length + " notes.");
    }
}

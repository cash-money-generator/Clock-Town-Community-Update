#include "base.h"
#include "rt64_extended_gbi.h"

// The game makes 20 pictures a second. For the ones in between, the renderer blends the camera and every model separately,
// each in a straight line. In a fast turn those don't add up: something that moves along with the camera is pushed
// sideways in between and jumps back every time. Measured from the point the camera looks at, a vehicle and its rider
// hardly move at all, so then there is nothing left to go wrong.

#define FOCUS_VIEW_ID 0x00F0C500U

static s32 sIsActive;
static Vec3f sFocus;
static s32 sIsSaved;
static MtxF sSavedMtx;

// For what stays where it is. The renderer compares everything that looks alike with each other, to find out what moved where.
// With hundreds of stains or stones that is a lot of work for nothing. It doesn't compare those with a different id.
// This takes the place of the group around it.
Gfx* FocusView_Still(Gfx* gfx, u32 id) {
    gEXMatrixGroupSimple(gfx++, id, G_EX_NOPUSH, G_MTX_MODELVIEW, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP,
                         G_EX_COMPONENT_SKIP, G_EX_COMPONENT_SKIP, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
    return gfx;
}

static Gfx* PushView(Gfx* gfx, View* view, Mtx* viewing, s32 isSmooth) {
    u32 component = isSmooth ? G_EX_COMPONENT_INTERPOLATE : G_EX_COMPONENT_SKIP;

    gEXMatrixGroupSimple(gfx++, FOCUS_VIEW_ID, G_EX_PUSH, G_MTX_PROJECTION, component, component, component, component,
                         G_EX_COMPONENT_INTERPOLATE, G_EX_ORDER_LINEAR, G_EX_EDIT_NONE);
    gSPMatrix(gfx++, view->projectionPtr, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(gfx++, viewing, G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);
    return gfx;
}

static Gfx* PopView(Gfx* gfx, View* view, Mtx* viewing) {
    gEXPopMatrixGroup(gfx++, 1); // A single bit here, unlike above
    gSPMatrix(gfx++, view->projectionPtr, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(gfx++, viewing, G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);
    return gfx;
}

// Whether the camera moved on since the last frame, instead of jumping to another place
static s32 IsSmooth(PlayState* play, Vec3f* offset) {
    static Vec3f sLastOffset;
    static u32 sLastFrame;
    static s32 sWasSmooth;
    u32 frame = play->gameplayFrames;

    // Called more than once a frame
    if (frame != sLastFrame) {
        sWasSmooth = (frame == (sLastFrame + 1)) && (Math_Vec3f_DistXYZ(offset, &sLastOffset) < 50.0f);
        sLastFrame = frame;
        sLastOffset = *offset;
    }
    return sWasSmooth;
}

void FocusView_Begin(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    View* view = &play->view;
    Mtx* viewing;
    Vec3f offset;
    s32 isSmooth;

    if (sIsActive) {
        return;
    }
    sFocus = view->at;
    Math_Vec3f_Diff(&view->eye, &sFocus, &offset);
    isSmooth = IsSmooth(play, &offset);
    viewing = GRAPH_ALLOC(gfxCtx, sizeof(Mtx));
    guLookAt(viewing, offset.x, offset.y, offset.z, 0.0f, 0.0f, 0.0f, view->up.x, view->up.y, view->up.z);

    OPEN_DISPS(gfxCtx);
    POLY_OPA_DISP = PushView(POLY_OPA_DISP, view, viewing, isSmooth);
    POLY_XLU_DISP = PushView(POLY_XLU_DISP, view, viewing, isSmooth);
    CLOSE_DISPS(gfxCtx);
    sIsActive = true;
}

void FocusView_End(PlayState* play) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    View* view = &play->view;
    Mtx* viewing;

    if (!sIsActive) {
        return;
    }
    sIsActive = false;
    viewing = GRAPH_ALLOC(gfxCtx, sizeof(Mtx));
    *viewing = view->viewing;

    OPEN_DISPS(gfxCtx);
    POLY_OPA_DISP = PopView(POLY_OPA_DISP, view, viewing);
    POLY_XLU_DISP = PopView(POLY_XLU_DISP, view, viewing);
    CLOSE_DISPS(gfxCtx);
}

// Whether any of it can be on the screen. Leaves room for the widest screens, which show a lot more at the sides.
s32 Camera_CanSee(PlayState* play, Vec3f* pos, f32 radius, f32 maxDist) {
    static f32 sFovy;
    static f32 sZoom = 1.0f;
    const f32 widest = 2.7f; // 32:9, compared to 4:3
    const f32 highest = 1.5f;
    Vec3f projected;
    f32 depth;

    if (Math_Vec3f_DistXYZ(&play->view.eye, pos) > (maxDist + radius)) {
        return false;
    }
    if (sFovy != play->view.fovy) {
        f32 angle = CLAMP(play->view.fovy, 10.0f, 150.0f) * (M_PIf / 360.0f);

        sFovy = play->view.fovy;
        sZoom = Math_CosF(angle) / Math_SinF(angle);
    }
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, pos, &projected, &depth);
    return (depth > -radius) && (fabsf(projected.x) < ((depth * widest) + (radius * (sZoom + widest)))) &&
           (fabsf(projected.y) < ((depth * highest) + (radius * (sZoom + highest))));
}

// Only what is sent to the renderer moves along. The game keeps working with the real positions, for example of the sword.
void FocusView_BeforeMtx(void) {
    MtxF mtx;

    if (!sIsActive) {
        return;
    }
    Matrix_Get(&sSavedMtx);
    sIsSaved = true;
    mtx = sSavedMtx;
    mtx.xw -= sFocus.x;
    mtx.yw -= sFocus.y;
    mtx.zw -= sFocus.z;
    Matrix_Put(&mtx);
}

RECOMP_HOOK_RETURN("Matrix_ToMtx") void FocusView_AfterMtx(void) {
    Dismember_AfterLimbDrawn();
    if (sIsSaved) {
        sIsSaved = false;
        Matrix_Put(&sSavedMtx);
    }
}

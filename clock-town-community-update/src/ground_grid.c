#include "modding.h"
#include "ground_grid.h"

s32 CollisionPoly_CheckYIntersectApprox1(CollisionPoly* poly, Vec3s* vtxList, f32 x, f32 z, f32* yIntersect, f32 checkDist);
s32 CollisionPoly_LineVsPoly(BgLineVsPolyTest* test);

#define MAX_GRIDS 16
#define CELL_SHIFT 6 // 64 units
#define CELLS 16     // Along each side. After that it starts over, so there is no outside.
#define CELL_COUNT (CELLS * CELLS)
#define MAX_ITEMS 9000
#define MARGIN 4 // The game also finds triangles that are only just missed.
#define FARTHEST 32000.0f

typedef enum {
    LIST_FLOOR,
    LIST_WALL,
    LIST_CEILING,
    LIST_MAX,
} ListType;

typedef struct {
    CollisionHeader* header;
    s16 bgId;
    u8 isUsed;
    u8 isMade;
    u8 isFull; // Then it goes through all of them after all.
    u16 starts[LIST_MAX][CELL_COUNT + 1];
    u16 items[MAX_ITEMS]; // Counted from its first triangle, because where that is changes all the time
} Grid;

static Grid sGrids[MAX_GRIDS];
static s8 sGridOf[BG_ACTOR_MAX]; // Counted from 1

void GroundGrid_Set(s32 bgId, CollisionHeader* header) {
    s32 i;

    if ((bgId < 0) || (bgId >= BG_ACTOR_MAX)) {
        return;
    }
    if (sGridOf[bgId] == 0) {
        for (i = 0; (i < MAX_GRIDS) && sGrids[i].isUsed; i++) {}
        if (i == MAX_GRIDS) {
            return;
        }
        sGrids[i].isUsed = true;
        sGrids[i].bgId = bgId;
        sGridOf[bgId] = i + 1;
    }
    sGrids[sGridOf[bgId] - 1].header = header;
    sGrids[sGridOf[bgId] - 1].isMade = false;
}

void GroundGrid_Remove(s32 bgId) {
    if ((bgId >= 0) && (bgId < BG_ACTOR_MAX) && (sGridOf[bgId] != 0)) {
        sGrids[sGridOf[bgId] - 1].isUsed = false;
        sGridOf[bgId] = 0;
    }
}

void GroundGrid_RemoveAll(void) {
    s32 i;

    for (i = 0; i < BG_ACTOR_MAX; i++) {
        GroundGrid_Remove(i);
    }
}

static s32 GetCell(f32 value) {
    return (s32)(value + 32768.0f) >> CELL_SHIFT;
}

static ListType GetListType(CollisionPoly* poly) {
    if (poly->normal.y > COLPOLY_SNORMAL(0.5f)) {
        return LIST_FLOOR;
    }
    return (poly->normal.y < COLPOLY_SNORMAL(-0.8f)) ? LIST_CEILING : LIST_WALL;
}

// Once to count them, and once to put them in. From the last to the first, like the game's own lists.
static s32 VisitCells(DynaCollisionContext* dyna, Grid* grid, s32 isCounting) {
    BgActor* bgActor = &dyna->bgActors[grid->bgId];
    s32 total = 0;
    s32 n;

    for (n = bgActor->colHeader->numPolygons - 1; n >= 0; n--) {
        CollisionPoly* poly = &dyna->polyList[(u16)bgActor->dynaLookup.polyStartIndex + n];
        u16* starts = grid->starts[GetListType(poly)];
        Vec3s* a = &dyna->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIA)];
        Vec3s* b = &dyna->vtxList[COLPOLY_VTX_INDEX(poly->flags_vIB)];
        Vec3s* c = &dyna->vtxList[COLPOLY_VTX_INDEX(poly->vIC)];
        s32 minX = GetCell(MIN(MIN(a->x, b->x), c->x) - MARGIN);
        s32 maxX = GetCell(MAX(MAX(a->x, b->x), c->x) + MARGIN);
        s32 minZ = GetCell(MIN(MIN(a->z, b->z), c->z) - MARGIN);
        s32 maxZ = GetCell(MAX(MAX(a->z, b->z), c->z) + MARGIN);
        s32 x;
        s32 z;

        maxX = MIN(maxX, minX + CELLS - 1);
        maxZ = MIN(maxZ, minZ + CELLS - 1);
        total += (maxX - minX + 1) * (maxZ - minZ + 1);
        if (isCounting && (total > MAX_ITEMS)) {
            return false;
        }
        for (z = minZ; z <= maxZ; z++) {
            for (x = minX; x <= maxX; x++) {
                s32 cell = ((z % CELLS) * CELLS) + (x % CELLS);

                if (isCounting) {
                    starts[cell + 1]++;
                } else {
                    grid->items[starts[cell]++] = n;
                }
            }
        }
    }
    return true;
}

static void Make(DynaCollisionContext* dyna, Grid* grid) {
    s32 total = 0;
    s32 i;
    s32 k;

    grid->isMade = true;
    bzero(grid->starts, sizeof(grid->starts));
    grid->isFull = !VisitCells(dyna, grid, true);
    if (grid->isFull) {
        return;
    }
    for (i = 0; i < LIST_MAX; i++) {
        grid->starts[i][0] = total;
        for (k = 1; k <= CELL_COUNT; k++) {
            total += grid->starts[i][k];
            grid->starts[i][k] = total;
        }
    }
    VisitCells(dyna, grid, false);
    // Every start is now where the next one begins.
    for (i = LIST_MAX - 1; i >= 0; i--) {
        for (k = CELL_COUNT; k > 0; k--) {
            grid->starts[i][k] = grid->starts[i][k - 1];
        }
        grid->starts[i][0] = (i > 0) ? grid->starts[i - 1][CELL_COUNT - 1] : 0;
    }
}

static Grid* GetGrid(DynaCollisionContext* dyna, s32 bgId) {
    Grid* grid;

    if ((bgId < 0) || (bgId >= BG_ACTOR_MAX) || (sGridOf[bgId] == 0)) {
        return NULL;
    }
    grid = &sGrids[sGridOf[bgId] - 1];
    if ((dyna->bitFlag & DYNAPOLY_INVALIDATE_LOOKUP) || (dyna->bgActors[bgId].colHeader != grid->header)) {
        return NULL; // Its triangles aren't there yet, or this is a new area.
    }
    if (!grid->isMade) {
        Make(dyna, grid);
    }
    return grid->isFull ? NULL : grid;
}

static ListType GetListOf(DynaCollisionContext* dyna, s32 bgId, SSList* list) {
    DynaLookup* lookup = &dyna->bgActors[bgId].dynaLookup;

    return (list == &lookup->floor) ? LIST_FLOOR : ((list == &lookup->wall) ? LIST_WALL : LIST_CEILING);
}

static s32 IsIgnored(CollisionPoly* poly, u16 xpFlags, Actor* actor) {
    return COLPOLY_VIA_FLAG_TEST(poly->flags_vIA, xpFlags) ||
           (COLPOLY_VIA_FLAG_TEST(poly->flags_vIB, 4) &&
            (((actor != NULL) && (actor->category != ACTORCAT_PLAYER)) || ((actor == NULL) && (xpFlags != COLPOLY_IGNORE_CAMERA))));
}

// 2 and 4 stand for walls and ceilings in the game's own version.
static void TestFloor(DynaRaycast* ray, u32 listType, CollisionPoly* poly, f32* result) {
    f32 y;

    if (IsIgnored(poly, ray->xpFlags, ray->actor) ||
        ((ray->unk_24 & 0x20) && SurfaceType_IsSoft(ray->colCtx, poly, ray->unk1C)) ||
        ((listType & (2 | 4)) && (ray->unk_24 & 0x10) && (COLPOLY_GET_NORMAL(poly->normal.y) < 0.0f))) {
        return;
    }
    if (CollisionPoly_CheckYIntersectApprox1(poly, ray->dyna->vtxList, ray->pos->x, ray->pos->z, &y, ray->checkDist) &&
        (y < ray->pos->y) && (*result < y)) {
        *result = y;
        *ray->resultPoly = poly;
    }
}

RECOMP_PATCH f32 BgCheck_RaycastFloorDynaList(DynaRaycast* ray, u32 listType) {
    DynaCollisionContext* dyna = ray->dyna;
    f32 result = ray->yIntersect;
    Grid* grid;
    u16 index = ray->ssList->head;

    if (index == SS_NULL) {
        return result;
    }
    grid = (ray->checkDist < MARGIN) ? GetGrid(dyna, ray->unk1C) : NULL;
    if ((grid != NULL) && (fabsf(ray->pos->x) < FARTHEST) && (fabsf(ray->pos->z) < FARTHEST)) {
        CollisionPoly* polys = &dyna->polyList[(u16)dyna->bgActors[ray->unk1C].dynaLookup.polyStartIndex];
        u16* start = &grid->starts[GetListOf(dyna, ray->unk1C, ray->ssList)]
                                  [((GetCell(ray->pos->z) % CELLS) * CELLS) + (GetCell(ray->pos->x) % CELLS)];
        s32 i;

        for (i = start[0]; i < start[1]; i++) {
            TestFloor(ray, listType, &polys[grid->items[i]], &result);
        }
        return result;
    }
    while (index != SS_NULL) {
        SSNode* node = &dyna->polyNodes.tbl[index];

        TestFloor(ray, listType, &dyna->polyList[node->polyId], &result);
        index = node->next;
    }
    return result;
}

static s32 TestLine(DynaLineTest* line, BgLineVsPolyTest* test, CollisionPoly* poly) {
    f32 distSq;

    test->poly = poly;
    if (IsIgnored(poly, line->xpFlags, line->actor) || !CollisionPoly_LineVsPoly(test)) {
        return false;
    }
    distSq = Math3D_Vec3fDistSq(line->posA, test->planeIntersect);
    if (distSq >= *line->distSq) {
        return false;
    }
    *line->distSq = distSq;
    *line->posResult = *test->planeIntersect;
    *line->posB = *test->planeIntersect;
    *line->resultPoly = poly;
    return true;
}

// Which cells it goes through, one bit for each along a row
static void FindRows(const Vec3f* a, const Vec3f* b, u16* rows) {
    const Vec3f* first = (a->z < b->z) ? a : b;
    const Vec3f* last = (a->z < b->z) ? b : a;
    f32 slope = (last->z - first->z > 0.01f) ? (last->x - first->x) / (last->z - first->z) : 0.0f;
    s32 minZ = GetCell(first->z);
    s32 maxZ = GetCell(last->z);
    s32 z;
    s32 x;

    for (z = minZ; z <= maxZ; z++) {
        f32 fromX = first->x;
        f32 toX = last->x;
        s32 minX;
        s32 maxX;

        if (minZ != maxZ) {
            // Only the part that is in this row
            f32 rowZ = (z << CELL_SHIFT) - 32768.0f;

            if (z != minZ) {
                fromX = first->x + ((rowZ - first->z) * slope);
            }
            if (z != maxZ) {
                toX = first->x + ((rowZ + (1 << CELL_SHIFT) - first->z) * slope);
            }
        }
        minX = GetCell(MIN(fromX, toX) - 1.0f);
        maxX = GetCell(MAX(fromX, toX) + 1.0f);
        maxX = MIN(maxX, minX + CELLS - 1);
        for (x = minX; x <= maxX; x++) {
            rows[z % CELLS] |= 1 << (x % CELLS);
        }
    }
}

RECOMP_PATCH s32 BgCheck_CheckLineAgainstBgActorSSList(DynaLineTest* line) {
    DynaCollisionContext* dyna = line->dyna;
    u16 index = line->ssList->head;
    s32 result = false;
    Vec3f hit;
    BgLineVsPolyTest test;
    Grid* grid;

    if (index == SS_NULL) {
        return false;
    }
    test.vtxList = dyna->vtxList;
    test.posA = line->posA;
    test.posB = line->posB;
    test.planeIntersect = &hit;
    test.checkOneFace = line->checkOneFace;
    test.checkDist = line->checkDist;

    grid = (line->checkDist < MARGIN) ? GetGrid(dyna, line->bgId) : NULL;
    if ((grid != NULL) && (fabsf(line->posA->x) < FARTHEST) && (fabsf(line->posA->z) < FARTHEST) &&
        (fabsf(line->posB->x) < FARTHEST) && (fabsf(line->posB->z) < FARTHEST)) {
        CollisionPoly* polys = &dyna->polyList[(u16)dyna->bgActors[line->bgId].dynaLookup.polyStartIndex];
        u16* starts = grid->starts[GetListOf(dyna, line->bgId, line->ssList)];
        u16 rows[CELLS] = { 0 };
        s32 z;
        s32 x;
        s32 i;

        FindRows(line->posA, line->posB, rows);
        for (z = 0; z < CELLS; z++) {
            for (x = 0; (rows[z] >> x) != 0; x++) {
                if (rows[z] & (1 << x)) {
                    u16* start = &starts[(z * CELLS) + x];

                    for (i = start[0]; i < start[1]; i++) {
                        result |= TestLine(line, &test, &polys[grid->items[i]]);
                    }
                }
            }
        }
        return result;
    }
    while (index != SS_NULL) {
        SSNode* node = &dyna->polyNodes.tbl[index];

        result |= TestLine(line, &test, &dyna->polyList[node->polyId]);
        index = node->next;
    }
    return result;
}

// Whether a ball touches anything. The sparks of every explosion ask this, all of them in every update.
RECOMP_PATCH s32 BgCheck_SphVsFirstDynaPolyList(CollisionContext* colCtx, u16 xpFlags, CollisionPoly** outPoly, Vec3f* center,
                                                f32 radius, SSList* ssList, Actor* actor, s32 bgId) {
    DynaCollisionContext* dyna = &colCtx->dyna;
    u16 index = ssList->head;
    Grid* grid;

    if (index == SS_NULL) {
        return false;
    }
    grid = (radius < (CELLS << (CELL_SHIFT - 2))) ? GetGrid(dyna, bgId) : NULL;
    if ((grid != NULL) && (fabsf(center->x) < FARTHEST) && (fabsf(center->z) < FARTHEST)) {
        CollisionPoly* polys = &dyna->polyList[(u16)dyna->bgActors[bgId].dynaLookup.polyStartIndex];
        u16* starts = grid->starts[GetListOf(dyna, bgId, ssList)];
        s32 maxX = GetCell(center->x + radius);
        s32 maxZ = GetCell(center->z + radius);
        s32 x;
        s32 z;
        s32 i;

        for (z = GetCell(center->z - radius); z <= maxZ; z++) {
            for (x = GetCell(center->x - radius); x <= maxX; x++) {
                u16* start = &starts[((z % CELLS) * CELLS) + (x % CELLS)];

                for (i = start[0]; i < start[1]; i++) {
                    CollisionPoly* poly = &polys[grid->items[i]];

                    if (!IsIgnored(poly, xpFlags, actor) && CollisionPoly_SphVsPoly(poly, dyna->vtxList, center, radius)) {
                        *outPoly = poly;
                        return true;
                    }
                }
            }
        }
        return false;
    }
    while (index != SS_NULL) {
        SSNode* node = &dyna->polyNodes.tbl[index];
        CollisionPoly* poly = &dyna->polyList[node->polyId];

        if (!IsIgnored(poly, xpFlags, actor) && CollisionPoly_SphVsPoly(poly, dyna->vtxList, center, radius)) {
            *outPoly = poly;
            return true;
        }
        index = node->next;
    }
    return false;
}

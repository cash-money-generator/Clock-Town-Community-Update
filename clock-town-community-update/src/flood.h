// Water spreads into holes that reach it. Part of carve.c.
// A grid at the height of the water tells where a hole is empty below that. Everything there that is connected to the water
// gets the same surface, drawn along with that of the area itself, and the game gets to know that there is water.

#define FLOOD_SIZE 192
#define FLOOD_CELL 10
#define MAX_PONDS 3
#define MAX_WATER_TRIS 320
#define MAX_WATER_CMDS 96
#define MAX_SCENE_BOXES 40
#define MAX_FLOOD_BOXES 200
#define MAX_FLOOD_TRIS 2500
#define FLOOD_TIME (OS_CPU_COUNTER / 1000 * 2)

#define CELL_STATE 3
#define CELL_UNKNOWN 0
#define CELL_SOLID 1
#define CELL_HOLE 2
#define CELL_LOW 3 // Not a hole, but lower than the water. It would run away there.
#define CELL_WATER 4 // The area has water here by itself.
#define CELL_DONE 8
#define CELL_PART 0xF0 // Which connected part it belongs to, if that has water in it

typedef struct {
    s32 isUsed;
    s32 box;
    s16 y;
    s32 x; // The first corner, in cells
    s32 z;
    s32 numParts;
    s32 min[2]; // Where those are
    s32 max[2];
    s16 tris[16]; // What the water of every part looks like
    u8 cells[FLOOD_SIZE][FLOOD_SIZE];
} Pond;

typedef struct {
    Vec3f pos[3];
    s16 tc[3][2];
    u8 color[3][4];
    s16 cmd;
} WaterTri;

typedef struct {
    CARVE_CMD* cmd;
    Patch loaded; // Only what has to be loaded again afterwards
    s16 first;
    u8 count;
    u8 isLit;
} WaterCmd;

static s32 RoundDown(f32 value) {
    s32 result = (s32)value;

    return result - (result > value);
}

static Pond sPonds[MAX_PONDS];
static WaterTri sWaterTris[MAX_WATER_TRIS];
static s32 sNumWaterTris;
static WaterCmd sWaterCmds[MAX_WATER_CMDS];
static s32 sNumWaterCmds;
static s32 sHasFoundWater;
static WaterBox sBoxes[MAX_SCENE_BOXES + MAX_FLOOD_BOXES]; // Those of the area itself come first.
static WaterBox* sSceneBoxes;
static s32 sNumSceneBoxes;
static s32 sNumFloodBoxes;
static s32 sIsFloodDirty;
static u8 sIsCovered[FLOOD_SIZE][FLOOD_SIZE];
static u16 sFloodList[FLOOD_SIZE * FLOOD_SIZE];

// The water of the area itself, without what ran into the holes
s32 Carve_GetSceneWater(PlayState* play, f32 x, f32 z, f32* y) {
    CollisionHeader* header = play->colCtx.colHeader;
    u16 count = header->numWaterBoxes;
    WaterBox* waterBox;
    s32 result;

    if (header->waterBoxes == sBoxes) {
        header->numWaterBoxes = sNumSceneBoxes;
    }
    result = WaterBox_GetSurface1(play, &play->colCtx, x, z, y, &waterBox);
    header->numWaterBoxes = count;
    return result;
}

static void RemoveBoxes(PlayState* play) {
    CollisionHeader* header = play->colCtx.colHeader;
    s32 i;

    if ((header != NULL) && (header->waterBoxes == sBoxes)) {
        for (i = 0; i < sNumSceneBoxes; i++) {
            sSceneBoxes[i] = sBoxes[i];
        }
        header->waterBoxes = sSceneBoxes;
        header->numWaterBoxes = sNumSceneBoxes;
    }
    sNumFloodBoxes = 0;
}

static s32 PlaceBoxes(PlayState* play) {
    CollisionHeader* header = play->colCtx.colHeader;
    s32 i;

    if (header->waterBoxes != sBoxes) {
        if ((header->waterBoxes == NULL) || (header->numWaterBoxes > MAX_SCENE_BOXES)) {
            return false;
        }
        sSceneBoxes = header->waterBoxes;
        sNumSceneBoxes = header->numWaterBoxes;
        for (i = 0; i < sNumSceneBoxes; i++) {
            sBoxes[i] = sSceneBoxes[i];
        }
        header->waterBoxes = sBoxes;
    }
    header->numWaterBoxes = sNumSceneBoxes + sNumFloodBoxes;
    return true;
}

// Without play if the area is gone already
static void Flood_Forget(PlayState* play) {
    s32 i;

    for (i = 0; i < MAX_PONDS; i++) {
        sPonds[i].isUsed = false;
    }
    sHasFoundWater = false;
    sIsFloodDirty = false;
    if (play != NULL) {
        RemoveBoxes(play);
    }
    sNumFloodBoxes = 0;
}

static f32 GetSide(const Vec3f* a, const Vec3f* b, f32 x, f32 z) {
    return ((b->x - a->x) * (z - a->z)) - ((b->z - a->z) * (x - a->x));
}

static s32 FindWaterTri(const Pond* pond, f32 x, f32 z) {
    s32 i;

    for (i = 0; i < sNumWaterTris; i++) {
        const Vec3f* pos = sWaterTris[i].pos;
        f32 a;
        f32 b;
        f32 c;

        if (fabsf(pos[0].y - pond->y) > 9.0f) {
            continue;
        }
        a = GetSide(&pos[0], &pos[1], x, z);
        b = GetSide(&pos[1], &pos[2], x, z);
        c = GetSide(&pos[2], &pos[0], x, z);
        if (((a >= 0.0f) && (b >= 0.0f) && (c >= 0.0f)) || ((a <= 0.0f) && (b <= 0.0f) && (c <= 0.0f))) {
            return i;
        }
    }
    return -1;
}

static s32 IsWater(PlayState* play, const Vec3f pos[3]);

// Called for every command that draws something in this area
static void AddWater(PlayState* play, CARVE_CMD* cmd, const u32 words[2], s32 numTris) {
    WaterCmd* water = &sWaterCmds[sNumWaterCmds];
    s32 i;
    s32 k;

    if ((!sIsClear && !sIsCutout) || (sNumWaterCmds >= MAX_WATER_CMDS) || ((sNumWaterTris + 2) > MAX_WATER_TRIS)) {
        return;
    }
    for (i = 0; i < numTris; i++) {
        WaterTri* tri = &sWaterTris[sNumWaterTris + i];

        for (k = 0; k < 3; k++) {
            const Vtx* vtx = sLoaded[(((words[i] >> (16 - (k * 8))) & 0xFF) / 2) % 32].vtx;
            s32 n;

            if (vtx == NULL) {
                return;
            }
            tri->pos[k].x = vtx->v.ob[0];
            tri->pos[k].y = vtx->v.ob[1];
            tri->pos[k].z = vtx->v.ob[2];
            tri->tc[k][0] = vtx->v.tc[0];
            tri->tc[k][1] = vtx->v.tc[1];
            for (n = 0; n < 4; n++) {
                tri->color[k][n] = vtx->v.cn[n];
            }
        }
        tri->cmd = sNumWaterCmds;
        if ((fabsf(GetSide(&tri->pos[0], &tri->pos[1], tri->pos[2].x, tri->pos[2].z)) < 1.0f) ||
            (fabsf(tri->pos[0].y - tri->pos[1].y) > 1.0f) || (fabsf(tri->pos[0].y - tri->pos[2].y) > 1.0f) ||
            !IsWater(play, tri->pos)) {
            return;
        }
    }
    if (!RememberLoaded(&water->loaded, 0xFFFFFFFF) && !RememberLoaded(&water->loaded, FindUsedLater(cmd))) {
        return;
    }
    water->cmd = cmd;
    water->first = sNumWaterTris;
    water->count = numTris;
    water->isLit = (sMode & G_LIGHTING) != 0;
    sNumWaterTris += numTris;
    sNumWaterCmds++;
}

static void FindWater(PlayState* play) {
    if (sHasFoundWater) {
        return;
    }
    sHasFoundWater = true;
    sNumWaterTris = sNumWaterCmds = 0;
    sIsFindingWater = true;
    CutRoom(play, NULL);
    sIsFindingWater = false;
}

static f32 GetReach(const Blast* blast) {
    return blast->radius * 1.4f;
}

static void GetCells(const Pond* pond, const Blast* blast, s32 min[2], s32 max[2]) {
    f32 reach = GetReach(blast) + (FLOOD_CELL * 1.5f);

    min[0] = CLAMP(RoundDown((blast->center.x - reach) / FLOOD_CELL) - pond->x, 0, FLOOD_SIZE - 1);
    max[0] = CLAMP(RoundDown((blast->center.x + reach) / FLOOD_CELL) - pond->x, 0, FLOOD_SIZE - 1);
    min[1] = CLAMP(RoundDown((blast->center.z - reach) / FLOOD_CELL) - pond->z, 0, FLOOD_SIZE - 1);
    max[1] = CLAMP(RoundDown((blast->center.z + reach) / FLOOD_CELL) - pond->z, 0, FLOOD_SIZE - 1);
}

static s32 IsAtHeight(const Pond* pond, const Blast* blast) {
    return fabsf(pond->y - blast->center.y) < GetReach(blast);
}

// Something changed there. Also when a hole was filled up.
static void Flood_OnHole(PlayState* play, const Blast* blast) {
    CollisionHeader* header = play->colCtx.colHeader;
    WaterBox* boxes = header->waterBoxes;
    s32 count = (boxes == sBoxes) ? sNumSceneBoxes : header->numWaterBoxes;
    f32 reach = GetReach(blast);
    s32 i;
    s32 k;

    for (i = 0; (i < count) && (boxes != NULL); i++) {
        WaterBox* box = &boxes[i];
        s32 room = (box->properties >> 13) & 0x3F;
        Pond* pond = NULL;

        if (((room != play->roomCtx.curRoom.num) && (room != 0x3F)) || (box->properties & 0x80000) ||
            (fabsf(box->minPos.y - blast->center.y) >= reach) || (blast->center.x < (box->minPos.x - 900.0f)) ||
            (blast->center.x > (box->minPos.x + box->xLength + 900.0f)) || (blast->center.z < (box->minPos.z - 900.0f)) ||
            (blast->center.z > (box->minPos.z + box->zLength + 900.0f))) {
            continue;
        }
        for (k = 0; k < MAX_PONDS; k++) {
            if (!sPonds[k].isUsed) {
                pond = (pond == NULL) ? &sPonds[k] : pond;
            } else if ((sPonds[k].y == box->minPos.y) &&
                       (fabsf(blast->center.x - ((sPonds[k].x + (FLOOD_SIZE / 2)) * FLOOD_CELL)) < ((FLOOD_SIZE * FLOOD_CELL / 2) - reach - 20.0f)) &&
                       (fabsf(blast->center.z - ((sPonds[k].z + (FLOOD_SIZE / 2)) * FLOOD_CELL)) < ((FLOOD_SIZE * FLOOD_CELL / 2) - reach - 20.0f))) {
                break;
            }
        }
        if ((k == MAX_PONDS) && (pond != NULL)) {
            bzero(pond, sizeof(Pond));
            pond->isUsed = true;
            pond->box = i;
            pond->y = box->minPos.y;
            pond->x = RoundDown(blast->center.x / FLOOD_CELL) - (FLOOD_SIZE / 2);
            pond->z = RoundDown(blast->center.z / FLOOD_CELL) - (FLOOD_SIZE / 2);
        }
    }
    for (k = 0; k < MAX_PONDS; k++) {
        Pond* pond = &sPonds[k];
        s32 min[2];
        s32 max[2];
        s32 x;
        s32 z;

        if (!pond->isUsed || !IsAtHeight(pond, blast)) {
            continue;
        }
        GetCells(pond, blast, min, max);
        for (z = min[1]; z <= max[1]; z++) {
            for (x = min[0]; x <= max[0]; x++) {
                pond->cells[z][x] &= CELL_PART; // What is there stays until everything is known.
            }
        }
        sIsFloodDirty = true;
    }
}

static s32 IsHere(PlayState* play, const Blast* blast) {
    return blast->isDrawn && (blast->scene == play->sceneId) && (blast->room == play->roomCtx.curRoom.num);
}

static u8 LookAtCell(PlayState* play, const Pond* pond, s32 cellX, s32 cellZ) {
    Vec3f pos = { ((pond->x + cellX) * FLOOD_CELL) + (FLOOD_CELL * 0.5f), pond->y + 1.5f,
                  ((pond->z + cellZ) * FLOOD_CELL) + (FLOOD_CELL * 0.5f) };
    f32 tried[8];
    s32 numTried = 0;
    f32 floorY;
    f32 waterY;
    CollisionPoly* poly;
    u8 water = (FindWaterTri(pond, pos.x, pos.z) >= 0) ? CELL_WATER : 0;
    s32 isInHole = false;
    s32 i;
    s32 k;

    for (i = 0; i < sBlastCount; i++) {
        const Blast* blast = &sBlasts[i];

        if (IsHere(play, blast) && IsAtHeight(pond, blast) &&
            ((SQ(blast->center.x - pos.x) + SQ(blast->center.z - pos.z)) < SQ(GetReach(blast)))) {
            isInHole = true;
            // From the middle of every hole, or what is below the ground around it would count. What is left between two
            // of them can be in the way for only one.
            pos.y = MAX(pond->y + 1.5f, blast->center.y + 10.0f);
            for (k = 0; (k < numTried) && (fabsf(tried[k] - pos.y) > 6.0f); k++) {}
            if ((k < numTried) || (numTried == ARRAY_COUNT(tried))) {
                continue;
            }
            tried[numTried++] = pos.y;
            floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
            if ((floorY > BGCHECK_Y_MIN) && (floorY < (pond->y - 1.0f)) &&
                (floorY > (blast->center.y - (blast->radius * 1.5f)))) {
                return CELL_HOLE | water;
            }
        }
    }
    if (isInHole) {
        return CELL_SOLID | water;
    }
    pos.y += 250.0f;
    floorY = BgCheck_EntityRaycastFloor1(&play->colCtx, &poly, &pos);
    if ((floorY <= BGCHECK_Y_MIN) || (floorY > (pond->y - 1.0f))) {
        return CELL_SOLID | water;
    }
    // It can have water that isn't drawn up to the edge.
    if (Carve_GetSceneWater(play, pos.x, pos.z, &waterY) && (waterY > (pond->y - 2.0f))) {
        return CELL_SOLID | water;
    }
    return CELL_LOW | water;
}

// Returns false if it takes longer than there's time for.
static s32 LookAtCells(PlayState* play, Pond* pond, u32 start) {
    s32 i;

    for (i = 0; i < sBlastCount; i++) {
        s32 min[2];
        s32 max[2];
        s32 x;
        s32 z;

        if (!IsHere(play, &sBlasts[i]) || !IsAtHeight(pond, &sBlasts[i])) {
            continue;
        }
        GetCells(pond, &sBlasts[i], min, max);
        for (z = min[1]; z <= max[1]; z++) {
            for (x = min[0]; x <= max[0]; x++) {
                u8* cell = &pond->cells[z][x];

                if ((*cell & CELL_STATE) == CELL_UNKNOWN) {
                    *cell = (*cell & CELL_PART) | LookAtCell(play, pond, x, z);
                }
            }
            if ((osGetCount() - start) > FLOOD_TIME) {
                return false;
            }
        }
    }
    return true;
}

// Also over what is too thin to hold it back. Its edge would stick out on the other side.
static const s8 sBeside[][2] = {
    { 1, 0 }, { -1, 0 }, { 0, 1 },  { 0, -1 }, { 1, 1 },  { -1, 1 }, { 1, -1 },  { -1, -1 }, { 2, 0 },   { -2, 0 },
    { 0, 2 }, { 0, -2 }, { 2, 1 },  { 2, -1 }, { -2, 1 }, { -2, -1 }, { 1, 2 },  { -1, 2 },  { 1, -2 },  { -1, -2 },
};

static s32 IsDryHole(u8 cell) {
    return ((cell & CELL_STATE) == CELL_HOLE) && !(cell & CELL_WATER);
}

// Finds everything that is connected to the water. A part where it would run away stays dry.
static void Spread(Pond* pond) {
    s32 x;
    s32 z;
    s32 i;

    pond->numParts = 0;
    pond->min[0] = pond->min[1] = FLOOD_SIZE;
    pond->max[0] = pond->max[1] = 0;
    for (z = 0; z < FLOOD_SIZE; z++) {
        for (x = 0; x < FLOOD_SIZE; x++) {
            pond->cells[z][x] &= ~(CELL_PART | CELL_DONE);
        }
    }
    for (z = 1; z < (FLOOD_SIZE - 1); z++) {
        for (x = 1; x < (FLOOD_SIZE - 1); x++) {
            s32 tri = -1;
            s32 isLeaking = false;
            s32 count = 0;
            s32 at;

            if (!IsDryHole(pond->cells[z][x]) || (pond->cells[z][x] & CELL_DONE)) {
                continue;
            }
            sFloodList[count++] = (z * FLOOD_SIZE) + x;
            pond->cells[z][x] |= CELL_DONE;
            for (at = 0; at < count; at++) {
                s32 cellX = sFloodList[at] % FLOOD_SIZE;
                s32 cellZ = sFloodList[at] / FLOOD_SIZE;

                for (i = 0; i < ARRAY_COUNT(sBeside); i++) {
                    s32 nextX = cellX + sBeside[i][0];
                    s32 nextZ = cellZ + sBeside[i][1];
                    u8* next;

                    if ((nextX < 0) || (nextZ < 0) || (nextX >= FLOOD_SIZE) || (nextZ >= FLOOD_SIZE)) {
                        isLeaking = true;
                        continue;
                    }
                    next = &pond->cells[nextZ][nextX];
                    if (*next & CELL_WATER) {
                        if (tri < 0) {
                            tri = FindWaterTri(pond, ((pond->x + nextX) * FLOOD_CELL) + (FLOOD_CELL * 0.5f),
                                               ((pond->z + nextZ) * FLOOD_CELL) + (FLOOD_CELL * 0.5f));
                        }
                    } else if ((*next & CELL_STATE) == CELL_LOW) {
                        isLeaking = true;
                    } else if (IsDryHole(*next) && !(*next & CELL_DONE)) {
                        *next |= CELL_DONE;
                        sFloodList[count++] = (nextZ * FLOOD_SIZE) + nextX;
                    }
                }
            }
            if ((tri < 0) || isLeaking) {
                continue;
            }
            if (pond->numParts < 15) {
                pond->tris[++pond->numParts] = tri;
            }
            for (at = 0; at < count; at++) {
                s32 cellX = sFloodList[at] % FLOOD_SIZE;
                s32 cellZ = sFloodList[at] / FLOOD_SIZE;

                pond->cells[cellZ][cellX] |= pond->numParts << 4;
                pond->min[0] = MIN(pond->min[0], MAX(cellX - 1, 0));
                pond->min[1] = MIN(pond->min[1], MAX(cellZ - 1, 0));
                pond->max[0] = MAX(pond->max[0], MIN(cellX + 2, FLOOD_SIZE));
                pond->max[1] = MAX(pond->max[1], MIN(cellZ + 2, FLOOD_SIZE));
            }
        }
    }
}

// Also a bit further than where there is water, because the sides of a hole aren't straight. That part is in the ground.
static s32 IsPart(const Pond* pond, s32 x, s32 z, s32 part, s32 isWide) {
    s32 dx;
    s32 dz;

    if ((pond->cells[z][x] >> 4) == part) {
        return true;
    }
    if (!isWide || ((pond->cells[z][x] & CELL_STATE) == CELL_LOW)) {
        return false;
    }
    for (dz = -1; dz <= 1; dz++) {
        for (dx = -1; dx <= 1; dx++) {
            s32 nextX = x + dx;
            s32 nextZ = z + dz;

            if ((nextX >= 0) && (nextZ >= 0) && (nextX < FLOOD_SIZE) && (nextZ < FLOOD_SIZE) &&
                ((pond->cells[nextZ][nextX] >> 4) == part)) {
                return true;
            }
        }
    }
    return false;
}

// The next rectangle that isn't covered yet
static s32 FindRect(const Pond* pond, s32 part, s32 isWide, s32 rect[4]) {
    s32 x = rect[0];
    s32 z = rect[1];
    s32 i;

    for (; z < pond->max[1]; z++, x = pond->min[0]) {
        for (; x < pond->max[0]; x++) {
            s32 endX = x;
            s32 endZ = z + 1;

            while ((endX < pond->max[0]) && !sIsCovered[z][endX] && IsPart(pond, endX, z, part, isWide)) {
                endX++;
            }
            if (endX == x) {
                continue;
            }
            while (endZ < pond->max[1]) {
                for (i = x; (i < endX) && !sIsCovered[endZ][i] && IsPart(pond, i, endZ, part, isWide); i++) {}
                if (i < endX) {
                    break;
                }
                endZ++;
            }
            rect[0] = x;
            rect[1] = z;
            rect[2] = endX;
            rect[3] = endZ;
            for (i = z; i < endZ; i++) {
                s32 k;

                for (k = x; k < endX; k++) {
                    sIsCovered[i][k] = true;
                }
            }
            return true;
        }
    }
    return false;
}

static void AddWaterPiece(Patch* patch, const WaterTri* tri, s32 isLit, Shape* shape, s32* left) {
    const Vec3f* pos = tri->pos;
    f32 whole = GetSide(&pos[0], &pos[1], pos[2].x, pos[2].z);
    f32 shift[2];
    s32 start;
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < shape->count; i++) {
        Point* point = &shape->points[i];
        f32 weights[3];
        f32 near[3];
        f32 sum = 0.0f;

        weights[0] = GetSide(&pos[1], &pos[2], point->pos.x, point->pos.z) / whole;
        weights[1] = GetSide(&pos[2], &pos[0], point->pos.x, point->pos.z) / whole;
        weights[2] = GetSide(&pos[0], &pos[1], point->pos.x, point->pos.z) / whole;
        for (k = 0; k < 3; k++) {
            near[k] = CLAMP(weights[k], 0.0f, 1.0f);
            sum += near[k];
        }
        for (k = 0; k < 2; k++) {
            point->tc[k] = (tri->tc[0][k] * weights[0]) + (tri->tc[1][k] * weights[1]) + (tri->tc[2][k] * weights[2]);
            if (i == 0) {
                // The picture repeats itself, and can't go on forever.
                shift[k] = (fabsf(point->tc[k]) > 16384.0f) ? ((f32)RoundDown((point->tc[k] / 8192.0f) + 0.5f) * 8192.0f) : 0.0f;
            }
            point->tc[k] -= shift[k];
        }
        for (k = 0; k < 4; k++) {
            point->color[k] = 0.0f;
            for (n = 0; n < 3; n++) {
                point->color[k] += ((isLit && (k < 3)) ? (f32)(s8)tri->color[n][k] : (f32)tri->color[n][k]) * (near[n] / sum);
            }
        }
    }
    start = FindFanStart(shape);
    for (k = 2; (k < shape->count) && (*left > 0); k++) {
        s32 a = (start + k - 1) % shape->count;
        s32 b = (start + k) % shape->count;
        f32 side = GetSide(&shape->points[start].pos, &shape->points[a].pos, shape->points[b].pos.x, shape->points[b].pos.z);

        if (fabsf(side) < 0.5f) {
            continue;
        }
        // Facing the same way
        AddTri(patch, shape, start, ((side > 0.0f) == (whole > 0.0f)) ? a : b, ((side > 0.0f) == (whole > 0.0f)) ? b : a, false,
               isLit);
        (*left)--;
    }
}

// Everything in a rectangle that the area doesn't have water on by itself
static void AddWaterRect(Patch* patch, const Pond* pond, const WaterTri* look, s32 isLit, const s32 rect[4], s32* left) {
    static Shape sPieces[2][40];
    static Shape sUnder[2];
    f32 min[2] = { (pond->x + rect[0]) * FLOOD_CELL, (pond->z + rect[1]) * FLOOD_CELL };
    f32 max[2] = { (pond->x + rect[2]) * FLOOD_CELL, (pond->z + rect[3]) * FLOOD_CELL };
    s32 count = 1;
    s32 now = 0;
    s32 i;
    s32 k;
    s32 n;
    s32 e;

    sPieces[0][0].count = 4;
    for (i = 0; i < 4; i++) {
        Point* point = &sPieces[0][0].points[i];

        bzero(point, sizeof(Point));
        point->pos.x = ((i == 1) || (i == 2)) ? max[0] : min[0];
        point->pos.y = look->pos[0].y;
        point->pos.z = (i >= 2) ? max[1] : min[1];
    }
    for (i = 0; i < sNumWaterTris; i++) {
        const Vec3f* pos = sWaterTris[i].pos;
        f32 whole;
        s32 numNext = 0;

        if ((fabsf(pos[0].y - pond->y) > 9.0f) || (MAX(MAX(pos[0].x, pos[1].x), pos[2].x) <= min[0]) ||
            (MIN(MIN(pos[0].x, pos[1].x), pos[2].x) >= max[0]) || (MAX(MAX(pos[0].z, pos[1].z), pos[2].z) <= min[1]) ||
            (MIN(MIN(pos[0].z, pos[1].z), pos[2].z) >= max[1])) {
            continue;
        }
        whole = GetSide(&pos[0], &pos[1], pos[2].x, pos[2].z);
        for (k = 0; k < count; k++) {
            s32 under = 0;

            Copy(&sUnder[0], &sPieces[now][k]);
            for (e = 0; e < 3; e++) {
                const Vec3f* a = &pos[e];
                const Vec3f* b = &pos[(e + 1) % 3];
                f32 length = sqrtf(SQ(b->x - a->x) + SQ(b->z - a->z)) * ((whole > 0.0f) ? -1.0f : 1.0f);
                f32 dists[MAX_POINTS];
                s32 isOut = false;

                for (n = 0; n < sUnder[under].count; n++) {
                    dists[n] = GetSide(a, b, sUnder[under].points[n].pos.x, sUnder[under].points[n].pos.z) / length;
                    isOut |= dists[n] > EPSILON;
                }
                if (!isOut) {
                    continue;
                }
                if (numNext >= ARRAY_COUNT(sPieces[0])) {
                    break;
                }
                Split(&sUnder[under], dists, &sPieces[now ^ 1][numNext], &sUnder[under ^ 1]);
                numNext += sPieces[now ^ 1][numNext].count >= 3;
                under ^= 1;
                if (sUnder[under].count < 3) {
                    break; // All of it was outside
                }
            }
        }
        now ^= 1;
        count = numNext;
    }
    for (i = 0; i < count; i++) {
        AddWaterPiece(patch, look, isLit, &sPieces[now][i], left);
    }
}

static void ClearPatch(Patch* patch) {
    while (patch->first >= 0) {
        s16 next = sTris[patch->first].next;

        sTris[patch->first].next = sFreeTri;
        sFreeTri = patch->first;
        patch->first = next;
        sTrisLeft++;
    }
    patch->isDirty = true;
}

static void AddOwnWater(Patch* patch, const WaterCmd* water) {
    s32 i;
    s32 k;
    s32 n;

    for (i = 0; i < water->count; i++) {
        const WaterTri* tri = &sWaterTris[water->first + i];
        Shape shape;

        shape.count = 3;
        for (k = 0; k < 3; k++) {
            shape.points[k].pos = tri->pos[k];
            shape.points[k].tc[0] = tri->tc[k][0];
            shape.points[k].tc[1] = tri->tc[k][1];
            for (n = 0; n < 4; n++) {
                shape.points[k].color[n] = (water->isLit && (n < 3)) ? (f32)(s8)tri->color[k][n] : (f32)tri->color[k][n];
            }
        }
        AddTri(patch, &shape, 0, 1, 2, false, water->isLit);
    }
}

// It's drawn by the command that draws the water next to it, so that it moves and looks the same.
static Patch* GetWaterPatch(const WaterCmd* water) {
    Patch* patch = FindPatch(sWorld, water->cmd);

    if (patch != NULL) {
        return patch->isWater ? patch : NULL;
    }
    patch = NewPatch(water->cmd);
    if (patch != NULL) {
        patch->isWater = true;
        patch->isClear = true;
        patch->numRuns = water->loaded.numRuns;
        for (s32 i = 0; i < patch->numRuns; i++) {
            patch->addrs[i] = water->loaded.addrs[i];
            patch->firsts[i] = water->loaded.firsts[i];
            patch->counts[i] = water->loaded.counts[i];
        }
        AddOwnWater(patch, water);
    }
    return patch;
}

static void Flood_Make(PlayState* play) {
    Vec3f center = sCutter.center;
    s32 left = MIN(MAX_FLOOD_TRIS, sTrisLeft - 1500);
    s32 i;
    s32 k;

    bzero(&sCutter.center, sizeof(Vec3f));
    sNumFloodBoxes = 0;
    for (i = 0; i < sPatchCount; i++) {
        if (sPatches[i].isWater) {
            ClearPatch(&sPatches[i]);
            for (k = 0; k < sNumWaterCmds; k++) {
                if (sWaterCmds[k].cmd == sPatches[i].cmd) {
                    AddOwnWater(&sPatches[i], &sWaterCmds[k]);
                }
            }
        }
    }
    for (i = 0; i < MAX_PONDS; i++) {
        Pond* pond = &sPonds[i];
        s32 part;
        s32 isWide;

        if (!pond->isUsed || (pond->numParts == 0)) {
            continue;
        }
        for (isWide = 0; isWide < 2; isWide++) {
            bzero(sIsCovered, sizeof(sIsCovered));
            for (part = 1; part <= pond->numParts; part++) {
                const WaterTri* look = &sWaterTris[pond->tris[part]];
                Patch* patch = isWide ? GetWaterPatch(&sWaterCmds[look->cmd]) : NULL;
                s32 rect[4] = { pond->min[0], pond->min[1], 0, 0 };

                for (k = 0; isWide && (patch == NULL) && (k < sNumWaterTris); k++) {
                    if (fabsf(sWaterTris[k].pos[0].y - pond->y) < 9.0f) {
                        look = &sWaterTris[k];
                        patch = GetWaterPatch(&sWaterCmds[look->cmd]);
                    }
                }
                while (FindRect(pond, part, isWide, rect)) {
                    if (isWide) {
                        if (patch != NULL) {
                            AddWaterRect(patch, pond, look, sWaterCmds[look->cmd].isLit, rect, &left);
                        }
                    } else if (sNumFloodBoxes < MAX_FLOOD_BOXES) {
                        // A bit too large, because the game doesn't count the edge itself.
                        WaterBox* box = &sBoxes[MAX_SCENE_BOXES + sNumFloodBoxes++];

                        box->minPos.x = ((pond->x + rect[0]) * FLOOD_CELL) - 1;
                        box->minPos.y = pond->y;
                        box->minPos.z = ((pond->z + rect[1]) * FLOOD_CELL) - 1;
                        box->xLength = ((rect[2] - rect[0]) * FLOOD_CELL) + 2;
                        box->zLength = ((rect[3] - rect[1]) * FLOOD_CELL) + 2;
                        box->properties = play->colCtx.colHeader->waterBoxes[pond->box].properties;
                    }
                }
            }
        }
    }
    sCutter.center = center;
    i = sNumFloodBoxes;
    if (PlaceBoxes(play)) {
        for (k = 0; k < i; k++) {
            sBoxes[sNumSceneBoxes + k] = sBoxes[MAX_SCENE_BOXES + k];
        }
    }
    BuildAll(play);
}

// Every time something changed
static void Flood_Update(PlayState* play) {
    u32 start = osGetCount();
    s32 i;

    if (!sIsFloodDirty || !MakeRoom(play)) {
        return;
    }
    FindWater(play);
    if (sNumWaterTris == 0) {
        sIsFloodDirty = false;
        return;
    }
    for (i = 0; i < MAX_PONDS; i++) {
        if (sPonds[i].isUsed && !LookAtCells(play, &sPonds[i], start)) {
            return;
        }
    }
    for (i = 0; i < MAX_PONDS; i++) {
        if (sPonds[i].isUsed) {
            Spread(&sPonds[i]);
        }
    }
    sIsFloodDirty = false;
    Flood_Make(play);
}

// Whether water ran into a hole here
s32 Carve_IsFlooded(f32 x, f32 z) {
    s32 i;

    for (i = 0; i < MAX_PONDS; i++) {
        const Pond* pond = &sPonds[i];
        s32 cellX = RoundDown(x / FLOOD_CELL) - pond->x;
        s32 cellZ = RoundDown(z / FLOOD_CELL) - pond->z;

        if (pond->isUsed && (cellX >= 0) && (cellZ >= 0) && (cellX < FLOOD_SIZE) && (cellZ < FLOOD_SIZE) &&
            (pond->cells[cellZ][cellX] & CELL_PART)) {
            return true;
        }
    }
    return false;
}

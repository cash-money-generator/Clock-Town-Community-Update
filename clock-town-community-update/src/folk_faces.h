#ifndef FOLK_FACES_H
#define FOLK_FACES_H

#include "base.h"

// What is painted again instead of made larger
typedef enum {
    PAINT_NONE,
    PAINT_FACE,     // Half of it, the model mirrors it: 8 wide and 16 high
    PAINT_HAIRLINE, // Where the skin at the side of the head becomes hair: 8 by 8
    PAINT_HAND,     // The back of a finger on the left, the palm on the right: 8 by 8
    PAINT_HAIR,     // Only strands, repeats itself: 8 by 8
} PaintKind;

typedef struct {
    f32 skin[3];
    f32 hair[3];
    f32 shine[3]; // Or the nails of a hand
    f32 brow[3];
    f32 smile;
} FaceColors;

void FolkFaces_Paint(PaintKind kind, FaceColors* colors, f32 x, f32 y, f32* color);

#endif

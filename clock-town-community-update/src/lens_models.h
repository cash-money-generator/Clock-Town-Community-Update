#ifndef LENS_MODELS_H
#define LENS_MODELS_H

typedef enum {
    LENS_SHAPE_CROOKED,
    LENS_SHAPE_LONG,
    LENS_SHAPE_HUNCHED,
    LENS_SHAPE_JAW,
    LENS_SHAPE_CROUCHING,
    LENS_SHAPE_HANGING, // Feet up, below the ceiling
    LENS_SHAPE_BIG_HEAD,
    LENS_SHAPE_MAX,
} LensShapeId;

typedef struct {
    Gfx* body;
    Gfx* head;
    Vec3f headPos;
    Vec3f eyes[2]; // From the middle of the head
    f32 eyeSize;
} LensShape;

extern LensShape gLensShapes[LENS_SHAPE_MAX];

#endif

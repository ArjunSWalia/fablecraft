#pragma once
#include "world.h"

// vertex layout: x,y,z (chunk-local), u,v, sky(0..1), blk(0..1), brightness(face*ao)
#define VERT_FLOATS 8

typedef struct {
    float *v;
    int count;   // floats used
    int cap;     // floats allocated
} MeshBuf;

typedef struct {
    MeshBuf opq;   // opaque + cutout
    MeshBuf trn;   // translucent (water)
} MeshOut;

void mesh_chunk(World *w, Chunk *c, MeshOut *m);   // resets counts, reuses allocations
void mesh_free(MeshOut *m);

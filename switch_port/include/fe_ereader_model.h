#ifndef FE_EREADER_MODEL_H
#define FE_EREADER_MODEL_H
/*
 * The e-Reader menu's 3D: a handheld with a card reader on top, the folding
 * one that gets what the reader reads, the cable between them, and a card;
 * or the handheld with a cheat cartridge in it instead.
 * Our own shapes, made in code when first drawn (no file of their own), into
 * a picture the screen (fe_ereader.c) lays over its background.
 *
 * Lengths are millimetres of the real things. The machine's own space: x to
 * the right, y towards the reader, z out of the screen; the slot is along x,
 * and a card stands in it, out of the face. The folding one's space is alike,
 * its hinge along x at 0.
 */
#include <stdbool.h>
#include "nx_gfx.h"

enum
{
    FE_ER_CARD_W = 88,
    FE_ER_CARD_H = 63,
    FE_ER_SLOT_Y = 101,
    FE_ER_SLOT_Z = -2, /* the slot's floor: the card's lower edge in it */
};

typedef struct
{
    float at[3], yaw, pitch, roll;
} FeErPose;

typedef struct
{
    bool cheats;                /* the cheat cartridge in the machine: no reader, folding one or cable */
    FeErPose machine;           /* in the world */
    FeErPose folding;           /* in the world */
    FeErPose card;              /* in the machine's space */
    bool over;                  /* the card in front of the machine, wherever it is */
    float eye[3], look[3];      /* the camera, in the world */
    float slot;                 /* 0..1: how much the line along the slot is lit, or the cartridge's */
    float good;                 /* 0..1: its colour, from reading's to green */
    float flow;                 /* 0..1: how much light runs along the cable */
    float flowAt;               /* how far it has got: 1 is once from the reader to the other end */
    NxGfxTexture *screen;       /* 3:2, first row the bottom one */
    NxGfxTexture *foldingScreen; /* (the same) */
    NxGfxTexture *face;         /* the card's front at the left, its back at the right; NULL: no card */
} FeErScene;

/* Outside a FeDraw frame. */
void FeEreaderModel_Draw(int width, int height, const FeErScene *scene);
/* Premultiplied, its first row the bottom one; NULL before the first Draw. */
NxGfxTexture *FeEreaderModel_Picture(void);
/* Where a point of the machine's space is in it: 0..1 from its top left. */
void FeEreaderModel_Project(const float point[3], float out[2]);
/* How many picture heights a millimetre is there. */
float FeEreaderModel_Scale(const float point[3]);
/* How far from what it looks at the scene's eye is for a millimetre there to
 * be that many picture heights. */
float FeEreaderModel_Distance(int width, int height, float scale);
void FeEreaderModel_Shutdown(void);

#endif

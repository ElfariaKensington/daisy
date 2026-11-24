/* D3D9 shader bytecode -> MSL. */
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct {
    int8_t  attr_slot[16];   /* vs input v# -> Metal attribute index, -1 = not in the vertex declaration */
    uint8_t attr_int[16];    /* 1 = unsigned integer attribute, 2 = signed integer attribute */
    uint8_t samp_kind[16];   /* bound texture kind for ps1.x samplers: 2 = 2D, 3 = cube, 4 = volume */
    uint16_t depth_mask;     /* samplers bound to depth textures (shadow compare) */
    uint16_t proj_mask;      /* ps1.x: D3DTTFF_PROJECTED per stage */
    uint8_t num_rt;          /* color attachments */
    uint8_t points;          /* drawing a point list */
} shader_key;
typedef struct { int n; uint8_t usage[32], index[32]; } vlink;
typedef struct {
    int ps, major, minor;
    uint8_t vin_used[16], vin_usage[16], vin_index[16];
    uint32_t samp_used; uint8_t samp_type[16];
    vlink link;              /* ps: the varyings it reads */
    int max_const;
} shader_info_t;
int   shader_info(const uint32_t *tok, size_t ntok, shader_info_t *info, char *err, size_t errcap);
char *shader_to_msl(const uint32_t *tok, size_t ntok, const shader_key *key, const vlink *pslink, char *err, size_t errcap);
/* fixed function */
typedef struct {
    uint32_t fvf_pos;        /* 0 = untransformed xyz (world/view/proj), 1 = pre-transformed xyzrhw */
    uint8_t has_diffuse, has_specular, has_normal, ntex, texdim[8];
    int8_t  attr_pos, attr_diffuse, attr_specular, attr_normal, attr_tex[8];
    uint8_t lighting, nstages, num_rt, points;
    struct { uint8_t colorop, colorarg1, colorarg2, colorarg0, alphaop, alphaarg1, alphaarg2, alphaarg0, resultarg, texindex, samp_kind, projected; } st[8];
} ff_key;
char *ff_vs_msl(const ff_key *k, const vlink *pslink);
char *ff_ps_msl(const ff_key *k);

/* The editor view of a converted plug-in (editview.m), for the C shims */
#pragma once
#include "plugclient.h"
typedef void (*dv_note_fn)(void *ctx, const pipc_note *n);
void *dv_create(pclient *c, int w, int h, dv_note_fn note, void *ctx);   /* a retained NSView, w x h */
void dv_attach(void *view, void *parent);                                 /* into the host's NSView */
void dv_destroy(void *view);                                              /* off its parent and released */
void dv_detach_client(void *view);                                        /* the helper is going away */
void dv_set_gone(void *view, void (*gone)(void *ctx), void *ctx);        /* called once when the host releases the view */

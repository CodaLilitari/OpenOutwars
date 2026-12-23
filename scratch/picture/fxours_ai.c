#include "standalone/ow_ai.c"
const ow_unit_actors *fxours_actors(const ow_sim *s) { return &((const ow_ai_ctx *)s->ai_ctx)->actors; }

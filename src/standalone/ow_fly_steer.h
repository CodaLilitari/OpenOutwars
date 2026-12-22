/* The steering of all who fly, actor +0x188. The flight object uses the
 * Hydran mode setter and reset, but its heading getter (0x419A48) just
 * returns s->heading, even when the last probe ended near the actor. */
#ifndef OW_FLY_STEER_H
#define OW_FLY_STEER_H

#include "ow_hy_rules.h"

#ifdef __cplusplus
extern "C" {
#endif

/* As type 1060 has it; the others differ in the width of their probe. The
 * order rules set active and mode. */
void ow_fly_steer_init(ow_hy_steer *s);

/* 0x419248. target is the current point at +0x34. Mode 1 needs no target.
 * The optional draws counter accumulates only this object's rand() calls. */
void ow_fly_steer_tick(ow_hy_steer *s, const int32_t pos[3], int16_t yaw,
                       const int32_t *target, const ow_hy_world *w,
                       uint32_t *seed, int32_t *draws);

#ifdef __cplusplus
}
#endif

#endif /* OW_FLY_STEER_H */

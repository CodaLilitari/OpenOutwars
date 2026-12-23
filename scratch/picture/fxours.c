/* fxours TRACE : our pools after each update, in the words of fx.py */
#include "standalone/ow_game.h"
#include "standalone/ow_trace_replay.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_unit_actors.h"
#include <stdio.h>
#include <string.h>
static ow_game *g; static int k;
struct look { uint8_t kind,what,size,grows,any,puffs,puff,up,ribbon,bolt,thick,reach,light; };
const struct look *fxours_look(int w);
const ow_unit_actors *fxours_actors(const ow_sim *s);
#define V(p) (p)[0],(p)[1],(p)[2]
static void fr(void *u, const ow_trace_frame *f)
{
    ow_sim *s=ow_game_sim(g); const ow_effects *x=&s->effects; const ow_looks *l=&s->looks; int i,j; (void)u;(void)f; k++; const ow_unit_actors *ua=fxours_actors(s);
    printf("U %d\n",k);
    for(i=0;i<OW_FX_CLOUDS;i++){ const ow_fx_cloud *c=&x->clouds[i]; if(c->on) printf("P %d size %d grow %d loops %d count %d frame %d kind %d at %d %d %d by %d %d %d lamp %d own 0\n",i,c->size,c->grows,c->again,c->waited,c->picture,c->kind,V(c->pos),V(c->vel),c->lamp); }
    for(i=0;i<OW_UA_IMPACTS;i++){ const ow_ua_impact *p=&ua->impacts[i]; int n=ow_fx_pictures(x,OW_FX_CHIP,p->type); if(p->life>0) printf("I %d at %d %d %d by %d %d %d frame %d life %d type %d\n",i,V(p->pos),V(p->vel),n?p->age%n:0,p->life,p->type); }
    for(i=0;i<OW_FX_LAMPS;i++){ const ow_fx_lamp *p=&x->lamps[i]; if(p->on) printf("L %d kind 0 on 1 at %d %d %d shine %d 0 %d reach %d rgb ff\n",i,V(p->pos),p->level,p->bounded,p->reach); }
    for(i=0;i<OW_LOOKS_STREAKS;i++){ const ow_look_streak *b=&l->streaks[i]; const ow_sim_projectile *p=&s->projectiles[b->shot]; const struct look *q=fxours_look(p->weapon_id); if(b->on) printf("B %d from %d %d %d to %d %d %d rgb 0 0 0 kind %d frame %d wide %d\n",i,V(p->pos),V(p->prev_pos),q->what,b->picture,q->size); }
    for(i=0;i<OW_LOOKS_GLOWS;i++){ const ow_look_glow *b=&l->glows[i]; const ow_sim_projectile *p=&s->projectiles[b->shot]; const struct look *q=fxours_look(p->weapon_id); if(b->on) printf("F %d at %d %d %d rgb 0 0 0 kind %d frame %d wide %d high %d grow %d any %d\n",i,V(p->prev_pos),q->what,b->picture,b->size,b->size,q->grows,q->any); }
    for(i=0;i<OW_LOOKS_SMOKES;i++){ const ow_look_smoke *b=&l->smokes[i]; const ow_sim_projectile *p=&s->projectiles[b->shot]; const struct look *q=fxours_look(p->weapon_id); if(b->on) printf("S %d any 1 from %d %d %d to %d %d %d count %d kind %d up %d\n",i,V(p->pos),V(p->prev_pos),q->puffs,q->puff,q->up); }
    for(i=0;i<OW_LOOKS_RIBBONS;i++){ const ow_look_ribbon *b=&l->ribbons[i]; if(b->state){ printf("R %d state %d parts %d %d %d points",i,b->state,b->parts,b->longest,b->head); for(j=0;j<9;j++) printf(" %d %d %d",V(b->points[j])); printf(" z 10 turn %d 7 wide 24 kind 0\n",b->waited); } }
    for(i=0;i<OW_LOOKS_BOLTS;i++){ const ow_look_bolt *b=&l->bolts[i]; const struct look *q=fxours_look(s->projectiles[b->shot].weapon_id); if(b->on){ printf("Z %d points",i); for(j=0;j<17;j++) printf(" %d %d %d",V(b->points[j])); printf(" wide %d kind %d\n",q->thick,q->bolt-1); } }
    for(i=0;i<OW_SCRIPT_BOLTS&&(s->script_fx.lightning||s->script_fx.fields);i++){ const ow_script_bolt *b=&s->script_fx.bolts[i]; if(b->active){ printf("T %d points",i); for(j=0;j<17;j++) printf(" %d %d %d",V(b->points[j])); printf(" wide %d kind 1\n",b->width); } }
    for(i=0;i<OW_HY_SHATTERS;i++){ const ow_hy_shatter *w=&ua->shatters[i]; if(w->life>0){ printf("G %d left %d parts %d by",i,w->life,ua->pieces[i].count); for(j=0;j<8;j++) printf(" %d %d %d",V(w->velocity[j])); printf(" at"); for(j=0;j<8;j++) printf(" %d %d %d",V(w->offset[j])); printf(" where"); for(j=0;j<ua->pieces[i].count;j++) printf(" %d,%d,%d,%d",V(ua->pieces[i].all[j].at),ua->pieces[i].all[j].shift); printf("\n"); } }
    for(i=0;i<OW_LOOKS_MODELS;i++){ const ow_look_model *m=&l->models[i]; const ow_sim_projectile *p=&s->projectiles[m->shot]; const struct look *q=fxours_look(p->weapon_id); if(m->on){ const int16_t *a=p->move.mover==OW_PROJ_MOVER_MISSILE?p->move.ang:m->ang; printf("D %d shown 1 model %d at %d %d %d turned %d %d %d still %d\n",i,q->what,V(m->at),a[0],a[1],a[2],!q->size); } }
    printf("K %d",(int)s->pickup_count); for(i=0;i<(int)s->pickup_count;i++) printf(" %d",(s->pickups[i].active!=0)+2*(s->pickups[i].hidden!=0)); printf("\n");
}
int main(int c,char**v){ ow_game_config cfg; ow_trace_file t; ow_trace_diff_opts o; static ow_trace_diff_report rep; if(c<2||ow_trace_load_file(v[1],&t)) return 2;
 ow_game_config_defaults(&cfg); cfg.game_dir="/home/claude/ow_game"; cfg.offscreen=1; cfg.enable_audio=0; cfg.enable_input=0; cfg.visual_mode=0;
 if(ow_game_create(&cfg,&g)) return 3; if(ow_game_load_mission(g,t.mission,NULL,t.seed)) return 4;
 ow_trace_diff_opts_defaults(&o); o.pos_tol=o.angle_tol=o.vel_tol=o.stat_tol=o.unit_pos_tol=0; o.frame=fr;
 ow_trace_replay_diff(ow_game_sim(g),&t,&o,&rep); if(!rep.matched) printf("the recording is not the same\n"); ow_game_destroy(g); return 0; }

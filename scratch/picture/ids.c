#include "standalone/ow_game.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_dpc_walk.h"
#include <stdio.h>
#include <string.h>
static const char *M; static const ow_dpc_scene *S;
static void f(void *u,int32_t id,uint32_t n,const int32_t p[3],uint32_t g){ static const int w[]={3,0xBBA,0xBE1,0xBE2,0xC08,0xC09,0xC0A,0x67,0x1B58,0x1B89}; const uint8_t *r=S->raw_data+n; int i; (void)u;(void)g; for(i=0;i<10;i++) if(id==w[i]) printf("%-8s %4x node %6x kind %d children %d shows %d tells %d on %d at %d %d %d\n",M,id,n,r[0],r[6],r[7],r[8],r[9],p[0],p[1],p[2]); }
int main(int c,char**v){ int i; for(i=1;i<c;i++){ ow_game *g; ow_game_config cfg; ow_game_config_defaults(&cfg); cfg.game_dir="/home/claude/ow_game"; cfg.offscreen=1; cfg.enable_audio=0; cfg.enable_input=0; cfg.visual_mode=0; if(ow_game_create(&cfg,&g)) return 3; M=v[i]; if(ow_game_load_mission(g,v[i],NULL,1)==0){ S=&ow_game_sim(g)->dpc; ow_dpc_walk_level(S,f,NULL);} else printf("%s not loaded\n",v[i]); ow_game_destroy(g);} return 0; }

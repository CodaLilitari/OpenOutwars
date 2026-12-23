/* drawcmp [-v] TRACE SNAPPREFIX N[,N...]: what ow_scene.h says is in view, against the original's list */
#include "mem.h"
#include "standalone/ow_game.h"
#include "standalone/ow_trace_replay.h"
#include "standalone/ow_scene.h"
static ow_game *g; static int want[64], wants, k, verbose, worst; static const char *prefix; static ow_scene SC;
static uint32_t found[64]; static int founds;
static void models(void){ uint32_t a; founds=0; for(a=0x400000;a<0x4000000;a+=4) if(*(uint32_t*)(MEM+a)==0x4D504344u && founds<64) found[founds++]=a; }
static uint32_t where(const ow_mesh_model *m){ int i; for(i=0;i<founds;i++) if(!memcmp(MEM+found[i],m->raw,0x14)) return found[i]; return 0; }
static void fr(void *u, const ow_trace_frame *f)
{
    int i; char p[600]; (void)u; (void)f; k++;
    for (i=0;i<wants;i++) if (want[i]==k) {
        uint32_t n,j,o; int bad=0,q,only=0; uint32_t c;
        snprintf(p,sizeof p,"%s_%d.snap",prefix,k); if(!mem_open(p)) { printf("%s: cannot read\n",p); continue; }
        models(); n=U(0x12D6A1C); o=U(0xF90018);
        for(q=0;q<3;q++) if(SC.frame.at[q]!=I(o+0x18+4*q)) bad|=1;
        for(q=0;q<9;q++) if(SC.frame.turned[q]!=I(o+0x24+4*q)) bad|=2;
        for(q=0;q<2;q++) if(SC.frame.centre[q]!=F(0xF8D350+4*q)||SC.frame.scale[q]!=F(0xF8D358+4*q)) bad|=4;
        if(bad) printf("%s: the eye is not the same (%d): %d %d %d not %d %d %d\n",p,bad,SC.frame.at[0],SC.frame.at[1],SC.frame.at[2],I(o+0x18),I(o+0x1C),I(o+0x20));
        /* match by order, skipping what is not in the other */
        { uint32_t x=0,y=0; int miss=0,more=0,other=0,same=0;
          while(x<SC.mesh_count||y<n) {
            const ow_mesh_seen *m=x<SC.mesh_count?&SC.meshes[x]:NULL; uint32_t d=0x12BA6D8+y*0x20, D=m?where(m->model):0, own=y<n?U(d+0x14):0; const ow_mesh_owner *w=m?&SC.owners[m->owner]:NULL; char why[400]="";
            int eq=m&&y<n&&U(d)==D+m->node&&I(d+4)==m->at[0]&&I(d+8)==m->at[1]&&I(d+12)==m->at[2];
            if(eq){ int t=I(d+0x18); if(m->shift!=I(d+0x10)) strcat(why," shift"); for(q=0;q<9;q++) if(SC.turns[m->turn][q]!=I(0x12C23D8+t*0x30+4*q)) { strcat(why," turned"); break; }
                for(q=0;q<3;q++) if(w->at[q]!=I(own+0xEC+4*q)) { char z[120]; if(m->owner==0) break; sprintf(z," owner at %d %d %d not %d %d %d",w->at[0],w->at[1],w->at[2],I(own+0xEC),I(own+0xF0),I(own+0xF4)); strcat(why,z); break; }
                if(w->depth!=I(own)) strcat(why," depth"); if(w->behind!=I(own+4)) strcat(why," behind"); if(w->fog!=(int16_t)H(own+0x168)) strcat(why," fog"); if(w->shadow!=(H(own+0x16C)==101)) strcat(why," shadow"); if(w->sky!=(own==U(0x12D6CC8))) strcat(why," sky");
                if(*why) { other++; if(verbose&&other<12) printf("  mesh %u:%s (code %d kind %d)\n",y,why,I(own+0x15C),H(own+0x16C)); } else same++; x++; y++; continue; }
            /* look ahead */
            { uint32_t a,b; int done=0; for(a=y;a<n&&a<y+400&&m;a++) if(U(0x12BA6D8+a*0x20)==D+m->node&&I(0x12BA6D8+a*0x20+4)==m->at[0]&&I(0x12BA6D8+a*0x20+8)==m->at[1]) { if(verbose) for(b=y;b<a;b++){ uint32_t e=0x12BA6D8+b*0x20, ow=U(e+0x14); if(miss+b-y<40) printf("  missing mesh %u: node %x at %d %d %d, owner code %d kind %d at %d %d %d\n",b,U(e),I(e+4),I(e+8),I(e+12),I(ow+0x15C),H(ow+0x16C),I(ow+0xEC),I(ow+0xF0),I(ow+0xF4)); } miss+=(int)(a-y); y=a; done=1; break; }
              if(done) continue; }
            if(m){ if(verbose&&more<20) printf("  mine only: node %x+%x at %d %d %d owner %d at %d %d %d\n",D,m->node,m->at[0],m->at[1],m->at[2],m->owner,w->at[0],w->at[1],w->at[2]); more++; x++; }
            else { uint32_t e=0x12BA6D8+y*0x20, ow=U(e+0x14); if(verbose&&miss<40) printf("  missing mesh %u: node %x at %d %d %d, owner code %d kind %d at %d %d %d\n",y,U(e),I(e+4),I(e+8),I(e+12),I(ow+0x15C),H(ow+0x16C),I(ow+0xEC),I(ow+0xF0),I(ow+0xF4)); miss++; y++; }
          }
          printf("%s: %u meshes: %d the same, %d not quite, %d missing, %d too many\n",strrchr(p,'/')?strrchr(p,'/')+1:p,n,same,other,miss,more); if(miss+more+other) worst=1; }
        (void)only;(void)c;(void)j;
    }
}
int main(int c,char**v){ ow_game_config cfg; ow_trace_file t; ow_trace_diff_opts o; static ow_trace_diff_report rep; char *s;
 if(!strcmp(v[1],"-v")) { verbose=1; v++; c--; } if(c<4) return 1; prefix=v[2]; for(s=strtok(v[3],",");s;s=strtok(NULL,",")) want[wants++]=atoi(s);
 if(ow_trace_load_file(v[1],&t)) return 2;
 ow_game_config_defaults(&cfg); cfg.game_dir="/home/claude/ow_game"; cfg.offscreen=1; cfg.enable_audio=0; cfg.enable_input=0; cfg.visual_mode=0;
 if(ow_game_create(&cfg,&g)) return 3; if(ow_game_load_mission(g,t.mission,NULL,t.seed)) return 4;
 ow_game_sim(g)->picture.scene=&SC;
 ow_trace_diff_opts_defaults(&o); o.pos_tol=o.angle_tol=o.vel_tol=o.stat_tol=o.unit_pos_tol=0; o.frame=fr;
 ow_trace_replay_diff(ow_game_sim(g),&t,&o,&rep); if(!rep.matched) printf("the recording is not the same\n"); ow_game_destroy(g); return worst; }

/* piccmp [-v] [-p OUT] TRACE SNAPPREFIX N[,N...]: ow_classic.h against the original's polygons, textures and picture.
 * The frames are kept at 0x47AAA8, before buckets_draw. -p writes both pictures (never commit them). */
#include "mem.h"
#include "standalone/ow_game.h"
#include "standalone/ow_trace_replay.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_sim.h"
static ow_game *g; static int want[64], wants, k, verbose, worst; static const char *prefix, *out; static ow_classic *C;
static int MAP[4096]; /* the original's texture -> ours */
static ow_tiles_texture TX[4096]; static ow_poly *P; static uint32_t PN, PKEY[70000], PAT[70000];
static uint64_t the_time(int32_t a, int32_t b){ uint32_t n; for(n=0;n<1759464u;n++){ int32_t e=(int32_t)(n*100u); if(e/20%4095==a&&e/29%4095==b) return (uint64_t)n*2441u; } return 0; }
static void textures(const char *p)
{
    int i,j,n=0,bad=0,lists=0,flags=0; memset(TX,0,sizeof TX); for(i=0;i<4096;i++) MAP[i]=-1;
    for(i=0;i<512;i++){ uint32_t t=0x12888F8+i*0x30; int hit=-1, near_=-1; if(!U(t)) continue; n++;
        TX[i].dots=MEM+U(t); TX[i].plain=(uint16_t*)(MEM+U(t+0xC)); TX[i].width=U(t+4); TX[i].height=U(t+8);
        for(j=0;j<C->textures.count;j++){ const ow_mesh_texture *x=&C->textures.all[j]; if(x->picture.width!=TX[i].width||x->picture.height!=TX[i].height||memcmp(x->picture.dots,TX[i].dots,(size_t)TX[i].width*TX[i].height)) continue; near_=j;
            if(x->keyed!=(U(t+0x10)!=0)||memcmp(x->picture.plain-(x->lit?15*256:0),TX[i].plain-(x->lit?15*256:0),x->lit?31*512:512)) continue; hit=j; if(x->lit!=(U(t+0x14)!=0)) continue; break; }
        if(hit<0&&near_>=0){ int q,l=0,first=-1; const ow_mesh_texture *x=&C->textures.all[near_]; for(q=-15*256;q<16*256;q++) if(x->picture.plain[q]!=TX[i].plain[q]){ if(!l) first=q; l++; } lists++; if(verbose&&lists<6) printf("  texture %d (ours %d): %d colours not the same, first list %d number %d: %04x not %04x; keyed %d %u lit %d %u flag %x\n",i,near_,l,first>=0?first/256:-(-first+255)/256,first&255,x->picture.plain[first],TX[i].plain[first],x->keyed,U(t+0x10),x->lit,U(t+0x14),U(t+0x2C)); hit=near_; }
        else if(hit>=0&&C->textures.all[hit].lit!=(U(t+0x14)!=0)) flags++;
        if(hit<0) bad++; else MAP[i]=hit; }
    if(bad||lists||verbose) printf("%s: %d textures there, %d here; %d not found, %d with other colours, %d lit otherwise\n",p,n,C->textures.count,bad,lists,flags);
}
static int convert(uint32_t a, ow_poly *o)
{
    uint32_t q; int j,ch; static const int from[7]={0,1,2,3,4,6}; memset(o,0,sizeof *o); o->count=MEM[a+6];
    switch(MEM[a+7]&0xFD){
    case 0xA0: o->flags=H(a+4); o->texture=H(a+0xC); o->lamp=H(a+0xE); o->range=F(a+0x10); for(ch=0;ch<6;ch++){ o->plane[ch][1]=F(a+0x14+4*from[ch]); o->plane[ch][2]=F(a+0x30+4*from[ch]); o->plane[ch][0]=F(a+0x4C+4*from[ch]); } o->nearest=F(a+0x68); o->farthest=F(a+0x6C); o->from[0]=F(a+0x70); o->from[1]=F(a+0x74); q=a+0x78; break;
    case 0x90: o->flags=H(a+4); o->level=I(a+8); for(j=0;j<3;j++){ o->uv[j][0]=I(a+0xC+8*j); o->uv[j][1]=I(a+0x10+8*j); o->at[j][0]=I(a+0x24+8*j); o->at[j][1]=I(a+0x28+8*j);} o->texture=I(a+0x44); q=a+0x48; break;
    case 0xB0: o->colour=H(a+4); q=a+8; break;
    default: return 0; }
    for(j=0;j<o->count&&j<OW_POLY_CORNERS;j++){ o->corners[j][0]=I(q+8*j); o->corners[j][1]=I(q+8*j+4);} return 1;
}
static int same(const ow_poly *a, const ow_poly *b) /* theirs, ours */
{
    int j; if(a->count!=b->count||memcmp(a->corners,b->corners,8*(size_t)(a->count<16?a->count:16))) return 0;
    if(!(a->flags&1)) return !(b->flags&1)&&a->colour==b->colour; if((a->flags&0xFFFF)!=(b->flags&0xFFFF)) return 0;
    if(a->texture>=4096||MAP[a->texture]!=b->texture) return 0;
    if(a->flags&OW_POLY_DEEP) { for(j=0;j<6;j++) if((j<2||j==5||(a->flags&0x4000))&&memcmp(a->plane[j],b->plane[j],12)) return 0; return ((a->flags&OW_POLY_CLEAR)||a->range==b->range)&&a->nearest==b->nearest&&a->farthest==b->farthest; }
    return !memcmp(a->uv,b->uv,sizeof a->uv)&&!memcmp(a->at,b->at,sizeof a->at);
}
static void ppm(const char *n, const uint16_t *d){ char p[600]; FILE *f; int i; snprintf(p,sizeof p,"%s_%d_%s.ppm",out,k,n); f=fopen(p,"wb"); fprintf(f,"P6\n%d %d\n255\n",OW_SCENE_WIDTH,OW_SCENE_HEIGHT); for(i=0;i<OW_SCENE_WIDTH*OW_SCENE_HEIGHT;i++){ fputc((d[i]>>11)*255/31,f); fputc((d[i]>>5&63)*255/63,f); fputc((d[i]&31)*255/31,f);} fclose(f); }
static void fr(void *u, const ow_trace_frame *f)
{
    int i; char p[600]; (void)u; (void)f; k++;
    for(i=0;i<wants;i++) if(want[i]==k){
        uint32_t n,x,heads; int same_=0,miss=0,more=0; const uint16_t *mine; static uint16_t theirs[640*480]; static ow_tiles *T; ow_tiles_lamp L[16]; long bad=0; int fx=-1,fy=-1; char *taken; uint32_t from=0; char hist[4000]=""; struct { uint32_t kind,flags,tex,n; } cls[64]; int cn=0;
        snprintf(p,sizeof p,"%s_%d.snap",prefix,k); if(!mem_open(p)){ printf("%s: cannot read\n",p); continue; }
        mine=ow_classic_draw(C,ow_game_sim(g),the_time(I(0x1291D5C),I(0x1291D60)));
        if(!mine){ printf("no memory\n"); continue; }
        if(C->scene.frame.waves[0]!=I(0x1291D5C)||C->scene.frame.waves[1]!=I(0x1291D60)) printf("the waves are not there\n");
        if(C->scene.frame.end!=F(0x52D1D8)||C->scene.frame.fog!=F(0x52D414)||(C->scene.frame.foggy!=0)!=(U(0x52D410)!=0)||C->scene.frame.fog_colour!=U(0x52D2AC)) printf("%s: the air is not the same: %g %g %d %x not %g %g %d %x\n",p,C->scene.frame.end,C->scene.frame.fog,C->scene.frame.foggy,C->scene.frame.fog_colour,F(0x52D1D8),F(0x52D414),U(0x52D410),U(0x52D2AC));
        textures(p);
        if(!P) P=calloc(70000,sizeof *P); PN=0; heads=U(U(0x5299C4));
        for(x=0;x<4095;x++){ uint32_t a=heads+4*x, stop=a+4; while((a=U(a))!=stop&&a) if(PN<70000){ if(convert(a,&P[PN])) { PKEY[PN]=x; PAT[PN]=a; PN++; } else printf("kind %x\n",MEM[a+7]); } }
        taken=calloc(C->list.count+1,1); n=C->list.count;
        for(x=0;x<PN;x++){ uint32_t y; int hit=0; while(from<n&&C->list.depths[C->list.order[from]]<PKEY[x]) from++; for(y=from;y<n&&C->list.depths[C->list.order[y]]==PKEY[x];y++) if(!taken[y]&&same(&P[x],&C->list.polys[C->list.order[y]])){ taken[y]=1; hit=1; break; }
            if(hit) same_++; else { uint32_t kd=MEM[PAT[x]+7]&0xFD, tx=(P[x].flags&1)?(uint32_t)P[x].texture:0xFFFFu; int q; miss++; for(q=0;q<cn&&!(cls[q].kind==kd&&cls[q].flags==P[x].flags&&cls[q].tex==tx);q++); if(q<64){ if(q==cn){ cls[cn].kind=kd; cls[cn].flags=P[x].flags; cls[cn].tex=tx; cls[cn++].n=0; } cls[q].n++; }
                if(verbose>1&&miss<200) printf("  missing %u: key %u kind %x flags %x texture %u colour %x count %d at %d,%d %d,%d %d,%d\n",x,PKEY[x],kd,P[x].flags,tx,P[x].colour,P[x].count,P[x].corners[0][0]/32-16,P[x].corners[0][1]/32-16,P[x].corners[1][0]/32-16,P[x].corners[1][1]/32-16,P[x].corners[2][0]/32-16,P[x].corners[2][1]/32-16); } }
        if(verbose>1) for(x=0;x<n;x++) if(!taken[x]){ const ow_poly *b=&C->list.polys[C->list.order[x]]; uint32_t y; int j; static const char *W[]={"u","v","x","y","z","near"};
            for(y=0;y<PN;y++) if(PKEY[y]==C->list.depths[C->list.order[x]]&&P[y].count==b->count&&!memcmp(P[y].corners,b->corners,8*b->count)) { const ow_poly *a=&P[y]; printf("  against %u:",y); if((a->flags&0xFFFF)!=(b->flags&0xFFFF)) printf(" flags %x not %x",b->flags,a->flags); if(a->texture<4096&&MAP[a->texture]!=b->texture) printf(" texture"); if(a->range!=b->range) printf(" range %g not %g",b->range,a->range); if(a->nearest!=b->nearest) printf(" nearest %.9g not %.9g",b->nearest,a->nearest); if(a->farthest!=b->farthest) printf(" farthest %.9g not %.9g",b->farthest,a->farthest); if(a->lamp!=b->lamp) printf(" lamp %d not %d",b->lamp,a->lamp); if(a->colour!=b->colour) printf(" colour %x not %x",b->colour,a->colour);
                for(j=0;j<6;j++) if(memcmp(a->plane[j],b->plane[j],12)) printf(" %s %.9g %.9g %.9g not %.9g %.9g %.9g",W[j],b->plane[j][0],b->plane[j][1],b->plane[j][2],a->plane[j][0],a->plane[j][1],a->plane[j][2]); if(!(a->flags&OW_POLY_DEEP)){ for(j=0;j<3;j++) printf(" uv %d,%d not %d,%d at %d,%d not %d,%d",b->uv[j][0],b->uv[j][1],a->uv[j][0],a->uv[j][1],b->at[j][0],b->at[j][1],a->at[j][0],a->at[j][1]); } printf("\n"); break; } }
        for(x=0;x<n;x++) if(!taken[x]){ const ow_poly *q=&C->list.polys[C->list.order[x]]; more++; if(verbose&&more<30) printf("  mine only: key %u flags %x texture %d count %d at %d,%d %d,%d %d,%d\n",C->list.depths[C->list.order[x]],q->flags,q->texture,q->count,q->corners[0][0]/32-16,q->corners[0][1]/32-16,q->corners[1][0]/32-16,q->corners[1][1]/32-16,q->corners[2][0]/32-16,q->corners[2][1]/32-16); }
        if(verbose) for(x=0;x<(uint32_t)cn;x++) printf("  missing: %u of kind %x flags %x texture %u\n",cls[x].n,cls[x].kind,cls[x].flags,cls[x].tex);
        if(!T) T=ow_tiles_new(); { uint32_t under=U(0x52D2A8); (void)under; }
        for(x=0;x<16;x++){ L[x].reach=F(0x1329050+x*0x7C+0x6C); L[x].bright=F(0x1329050+x*0x7C+0x70); L[x].weaker=F(0x1329050+x*0x7C+0x78); }
        { uint32_t rgb=(U(0x12D6D60)&255)<<16|(U(0x12D6D64)&255)<<8|(U(0x12D6D68)&255); uint16_t e=(uint16_t)((rgb>>8&0xF800)|(rgb>>5&0x7E0)|(rgb>>3&31)); for(x=0;x<640*404;x++) theirs[x]=e; }
        ow_tiles_begin(T,theirs,640,640,404,0,639,0,403); ow_tiles_use(T,TX,4096,L,16); for(x=0;x<PN;x++) ow_tiles_draw(T,&P[x]);
        for(x=0;x<640*404;x++) if(mine[x]!=theirs[x]){ if(!bad){ fx=(int)(x%640); fy=(int)(x/640);} bad++; }
        if(out){ ppm("ours",mine); ppm("theirs",theirs); }
        printf("%s: %u polygons: %d the same, %d missing, %d too many; %ld dots not the same, first at %d,%d\n",strrchr(p,'/')?strrchr(p,'/')+1:p,PN,same_,miss,more,bad,fx,fy); if(miss+more||bad) worst=1; free(taken); (void)hist;
    }
}
int main(int c,char**v){ ow_game_config cfg; ow_trace_file t; ow_trace_diff_opts o; static ow_trace_diff_report rep; char *s;
 while(c>1&&v[1][0]=='-'){ if(!strcmp(v[1],"-v")) verbose++; else if(!strcmp(v[1],"-p")){ out=v[2]; v++; c--; } v++; c--; } if(c<4) return 1; prefix=v[2]; for(s=strtok(v[3],",");s;s=strtok(NULL,",")) want[wants++]=atoi(s);
 if(ow_trace_load_file(v[1],&t)) return 2;
 ow_game_config_defaults(&cfg); cfg.game_dir="/home/claude/ow_game"; cfg.offscreen=1; cfg.enable_audio=0; cfg.enable_input=0; cfg.visual_mode=0;
 if(ow_game_create(&cfg,&g)) return 3; if(ow_game_load_mission(g,t.mission,NULL,t.seed)) return 4;
 C=ow_classic_new(); ow_classic_watch(C,ow_game_sim(g));
 ow_trace_diff_opts_defaults(&o); o.pos_tol=o.angle_tol=o.vel_tol=o.stat_tol=o.unit_pos_tol=0; o.frame=fr;
 ow_trace_replay_diff(ow_game_sim(g),&t,&o,&rep); if(!rep.matched) printf("the recording is not the same\n"); ow_classic_leave(C,ow_game_sim(g)); ow_classic_free(C); ow_game_destroy(g); return worst; }

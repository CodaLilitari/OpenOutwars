/* meshcmp FRAME.snap... : ow_mesh.c against the polygons that the original made of the same meshes */
#include "mem.h"
#include "standalone/ow_mesh.h"
#include <math.h>
#include <time.h>
static ow_mesh_owner OW[1000]; static ow_mesh_seen SE[1000]; static int32_t TURN[1000][9]; static ow_mesh_texture TX[512];
static uint32_t PK[70000]; static uint16_t KEY[70000];
static int verbose;
static int fdiff(const char *n, float a, float b){ if (memcmp(&a,&b,4)==0) return 0; if (verbose) printf(" %s %.9g(%08x) not %.9g(%08x);",n,a,*(uint32_t*)&a,b,*(uint32_t*)&b); return 1; }
static int idiff(const char *n, int64_t a, int64_t b){ if (a==b) return 0; if (verbose) printf(" %s %lld not %lld;",n,(long long)a,(long long)b); return 1; }
int main(int c, char **v)
{
    int a, total = 0, wrong = 0, frames = 0; long fields[40] = {0};
    for (a = 1; a < c; a++) {
        ow_mesh_frame f; ow_mesh_model m; ow_mesh_list l; uint32_t n, i, j, np = 0, node, ctx, heads; int owners = 0, bad = 0; clock_t t0;
        if (!strcmp(v[a],"-v")) { verbose = 1; continue; }
        if (!mem_open(v[a])) { printf("%s: cannot read\n", v[a]); continue; }
        memset(&f,0,sizeof f); memset(&l,0,sizeof l); memset(TX,0,sizeof TX);
        m.raw = MEM; m.size = 0xF0000000u; m.base = 0; m.textures = 0;
        node = U(0xF90018);
        for (i=0;i<3;i++) f.at[i]=I(node+0x18+4*i);
        for (i=0;i<9;i++) f.turned[i]=I(node+0x24+4*i);
        f.longer[0]=(float)(I(0x12D6DA4)/4096.0); f.longer[1]=(float)(I(0x12D6DAC)/4096.0);
        for (i=0;i<2;i++) { f.centre[i]=F(0xF8D350+4*i); f.scale[i]=F(0xF8D358+4*i); }
        f.end=F(0x52D1D8); f.fog=F(0x52D414); f.foggy=(uint8_t)(U(0x52D410)!=0); f.fog_colour=U(0x52D2AC); f.lit=(uint8_t)(U(0x52D2A0)!=0);
        f.waves[0]=I(0x1291D5C); f.waves[1]=I(0x1291D60);
        for (i=0;i<512;i++) { uint32_t t=0x12888F8+i*0x30; if (!U(t)) continue; TX[i].picture.dots=MEM+U(t); TX[i].picture.plain=(uint16_t*)(MEM+U(t+0xC)); TX[i].picture.width=U(t+4); TX[i].picture.height=U(t+8); TX[i].keyed=U(t+0x10)!=0; TX[i].lit=U(t+0x14)!=0; }
        f.textures=TX; f.texture_count=512;
        for (i=0;i<16;i++) { uint32_t p=0x1329050+i*0x7C; ow_mesh_lamp *q=&f.lamps[i]; q->on=U(p+4)&&U(p+8)&&I(p+0x48)>0&&MEM[p]==0&&U(p+0xC); q->bounded=I(p+0x50)>0; for(j=0;j<3;j++)q->at[j]=F(p+0x54+4*j); q->shine.reach=F(p+0x6C); q->shine.bright=F(p+0x70); q->shine.weaker=F(p+0x78); }
        n=U(0x12D6A1C);
        for (i=0;i<n;i++) { uint32_t d=0x12BA6D8+i*0x20, o=U(d+0x14); SE[i].model=&m; SE[i].node=U(d); for(j=0;j<3;j++) SE[i].at[j]=I(d+4+4*j); SE[i].shift=I(d+0x10); SE[i].turn=(int32_t)i; for(j=0;j<9;j++) TURN[i][j]=I(0x12C23D8+I(d+0x18)*0x30+4*j);
            SE[i].owner=(int32_t)i; for(j=0;j<3;j++) OW[i].at[j]=I(o+0xEC+4*j); OW[i].depth=I(o); OW[i].behind=I(o+4); OW[i].fog=(int16_t)H(o+0x168); OW[i].shadow=H(o+0x16C)==101; OW[i].sky=o==U(0x12D6CC8); (void)owners; }
        f.turns=(const int32_t(*)[9])TURN; f.owners=OW;
        t0=clock();
        for (i=0;i<n;i++) if (!ow_mesh_draw(&f,&SE[i],&l)) return 3;
        ow_mesh_order(&l);
        t0=clock()-t0;
        ctx=U(0x5299C4); heads=U(ctx);
        for (i=0;i<4095;i++) { uint32_t p=heads+4*i, stop=p+4; while ((p=U(p))!=stop && p) { if (np<70000) { PK[np]=p; KEY[np++]=(uint16_t)i; } } }
        frames++;
        if (l.count!=np) { printf("%s: %u polygons, not %u\n", v[a], l.count, np); }
        for (i=0;i<np&&i<l.count;i++) {
            const ow_poly *p=&l.polys[l.order[i]]; uint32_t k=PK[i], q=k; int d=0, t=MEM[k+7]&0xFD, e; const char *w[]={"u","v","x","y","z","near"}; static const int ch[]={0,1,2,3,4,6};
            if (verbose&&bad<6) printf("%u key %u flags %x kind %x:",i,KEY[i],H(k+4),t); else if (verbose) verbose=2;
#define N(x,id) do { e=(x); d+=e; fields[id]+=e; } while (0)
            { int sv=verbose; if (verbose==2) verbose=0;
            N(idiff("key",l.depths[l.order[i]],KEY[i]),0); N(idiff("count",p->count,MEM[k+6]),1);
            if (t==0xA0) { N(idiff("flags",p->flags&0xFFFF,H(k+4)),2); N(idiff("texture",p->texture,H(k+0xC)),3); N(fdiff("range",p->range,F(k+0x10)),4); N(fdiff("nearest",p->nearest,F(k+0x68)),5); N(fdiff("farthest",p->farthest,F(k+0x6C)),6); N(fdiff("fromx",p->from[0],F(k+0x70)),7); N(fdiff("fromy",p->from[1],F(k+0x74)),8);
                for (j=0;j<6;j++) { if ((j>=2&&j<=4)&&!(p->flags&0x4000)) continue; N(fdiff(w[j],p->plane[j][1],F(k+0x14+4*ch[j])),10+3*j); N(fdiff(w[j],p->plane[j][2],F(k+0x30+4*ch[j])),11+3*j); N(fdiff(w[j],p->plane[j][0],F(k+0x4C+4*ch[j])),12+3*j); }
                if (p->flags&0x4000) N(idiff("lamp",p->lamp,H(k+0xE)),9); q=k+0x78; }
            else if (t==0x90) { N(idiff("flags",p->flags&0xFFFF,H(k+4)),2); N(idiff("texture",p->texture,I(k+0x44)),3); if (!(p->flags&0x40)) N(idiff("level",p->level,I(k+8)),28); for(j=0;j<3;j++){ N(idiff("u",p->uv[j][0],I(k+0xC+8*j)),29); N(idiff("v",p->uv[j][1],I(k+0x10+8*j)),30); N(idiff("sx",p->at[j][0],I(k+0x24+8*j)),31); N(idiff("sy",p->at[j][1],I(k+0x28+8*j)),32);} q=k+0x48; }
            else if (t==0xB0) { N(idiff("colour",p->colour,H(k+4)),33); N(idiff("textured",p->flags&1,0),34); q=k+8; }
            else { N(1,35); }
            for (j=0;j<(uint32_t)p->count&&j<16;j++) { N(idiff("cx",p->corners[j][0],I(q+8*j)),36); N(idiff("cy",p->corners[j][1],I(q+4+8*j)),37); }
            verbose=sv; }
            if (verbose==1) printf("%s\n", d?"":" ok");
            if (d) { bad++; }
        }
        total+=np; wrong+=bad+(l.count!=np);
        if (bad||c<12) printf("%s: %u meshes, %u polygons, %d wrong, %.2f ms\n", v[a], n, np, bad, t0/1000.0);
        ow_mesh_list_free(&l); if (verbose==2) verbose=1;
    }
    printf("%d frames, %d polygons, %d wrong; by field:", frames, total, wrong); for (a=0;a<40;a++) if (fields[a]) printf(" %d:%ld",a,fields[a]); printf("\n");
    return wrong!=0;
}

/* tilecmp FILE...: the captured polygons of the original through our renderer */
#include "../../home/claude/openoutwars/src/standalone/ow_tiles.c"
#include <stdio.h>
#include <time.h>
static uint32_t rd(FILE*f){ uint32_t v=0; if(fread(&v,4,1,f)!=1) exit(9); return v; }
static uint32_t u32(const uint8_t*p){ uint32_t v; memcpy(&v,p,4); return v; } static float f32(const uint8_t*p){ float v; memcpy(&v,p,4); return v; } static uint32_t u16(const uint8_t*p){ return p[0]|p[1]<<8; }
int main(int c,char**v){ int a; for(a=1;a<c;a++){ FILE*f=fopen(v[a],"rb"); uint32_t pitch,n,texs,w,h,i,k; uint32_t view[4]; static uint8_t before[1280*480],after[1280*480],raw[84*64*64],lamps[16*0x7C]; static uint16_t pic[640*480]; static ow_tiles_texture tx[0x1000]; ow_tiles_lamp L[16]; ow_poly *P; ow_tiles*t=ow_tiles_new(); long bad=0; int fx=-1,fy=-1; clock_t t0; int kinds[4]={0};
 if(!f||rd(f)!=0x46525750) return 1; memset(tx,0,sizeof tx); pitch=rd(f); n=rd(f); texs=rd(f); w=rd(f); h=rd(f); for(i=0;i<4;i++) view[i]=rd(f);
 if(fread(before,pitch*480,1,f)!=1||fread(after,pitch*480,1,f)!=1||fread(raw,sizeof raw,1,f)!=1||fread(lamps,sizeof lamps,1,f)!=1) return 2;
 for(i=0;i<16;i++){ L[i].reach=f32(lamps+i*0x7C+0x6C); L[i].bright=f32(lamps+i*0x7C+0x70); L[i].weaker=f32(lamps+i*0x7C+0x78);} 
 for(i=0;i<texs;i++){ uint32_t id=rd(f),tw=rd(f),th=rd(f); uint8_t*d; uint16_t*l; rd(f);rd(f);rd(f); d=malloc(tw*th); l=malloc(0x4000); if(fread(d,tw*th,1,f)!=1||fread(l,0x4000,1,f)!=1) return 3; tx[id].dots=d; tx[id].plain=l+0x1000; tx[id].width=tw; tx[id].height=th; }
 P=calloc(n,sizeof *P);
 for(i=0;i<n;i++){ uint32_t len=rd(f),j; uint8_t p[1024]; const uint8_t*q; ow_poly*o=&P[i]; if(fread(p,len,1,f)!=1) return 4; o->count=p[6]; k=p[7]&0xFD;
  if(k==0xA0){ static const int from[7]={0,1,2,3,4,6}; int ch; o->flags=u16(p+4); o->texture=(int)u16(p+0xC); o->lamp=(int)u16(p+0xE); o->range=f32(p+0x10); for(ch=0;ch<OW_PLANES;ch++){ o->plane[ch][1]=f32(p+0x14+4*from[ch]); o->plane[ch][2]=f32(p+0x30+4*from[ch]); o->plane[ch][0]=f32(p+0x4C+4*from[ch]); } o->nearest=f32(p+0x68); o->farthest=f32(p+0x6C); o->from[0]=f32(p+0x70); o->from[1]=f32(p+0x74); q=p+0x78; kinds[0]++; }
  else if(k==0x90){ o->flags=u16(p+4); o->level=(int)u32(p+8); for(j=0;j<3;j++){ o->uv[j][0]=(int)u32(p+0xC+8*j); o->uv[j][1]=(int)u32(p+0x10+8*j); o->at[j][0]=(int)u32(p+0x24+8*j); o->at[j][1]=(int)u32(p+0x28+8*j);} o->texture=(int)u32(p+0x44); q=p+0x48; kinds[1]++; }
  else if(k==0xB0){ o->colour=(uint16_t)u16(p+4); q=p+8; kinds[2]++; } else { printf("kind %x\n",k); continue; }
  for(j=0;j<(uint32_t)o->count&&j<OW_POLY_CORNERS;j++){ o->corners[j][0]=(int)u32(q+8*j); o->corners[j][1]=(int)u32(q+8*j+4);} }
 fclose(f); memcpy(pic,before,sizeof pic); ow_tiles_begin(t,pic,640,(int)w,(int)h,(int)view[0],(int)view[1],(int)view[2],(int)view[3]); ow_tiles_use(t,tx,0x1000,L,16);
 { int cov=0; for(i=0;i<TILES;i++){ const uint8_t*r=raw+i*64; if(!t->in_view[i]) continue; if(u32(r+8)!=ALL||u32(r+12)!=ALL||u32(r+0x28)||u32(r+0x2C)||u32(r+0x10)!=ALL||u32(r+0x14)!=ALL) cov++; t->tiles[i].open[0]=u32(r+8); t->tiles[i].open[1]=u32(r+12); t->tiles[i].shade[0]=u32(r+0x28); t->tiles[i].shade[1]=u32(r+0x2C); t->tiles[i].inside[0]=u32(r+0x10); t->tiles[i].inside[1]=u32(r+0x14);} printf("tiles taken before: %d; ",cov); }
 t0=clock(); for(i=0;i<n;i++) ow_tiles_draw(t,&P[i]); 
 for(i=0;i<640*480;i++) if(pic[i]!=(uint16_t)u16(after+2*i)){ if(!bad){fx=(int)(i%640);fy=(int)(i/640);} bad++; }
 printf("%s: %u polygons (%d deep, %d flat to the eye, %d plain), %ld dots not the same, first at %d,%d; %.2f ms\n",v[a],n,kinds[0],kinds[1],kinds[2],bad,fx,fy,1e3*(double)(clock()-t0)/CLOCKS_PER_SEC);
 ow_tiles_free(t); } return 0; }

#include "../layout.h"
#include <cstdio>
#include <random>
int main(){
  std::mt19937 rng(7); int fits=0,bad=0,total=0;
  for(int t=0;t<4000;t++){
    int n=1+rng()%(t%50==0?16:9); std::vector<int> c; for(int i=0;i<n;i++)c.push_back(1+rng()%14);
    double s=1+(rng()%5)*0.25; Metrics m{int(76*s),int(84*s),int(6*s),int(8*s),int(26*s),int(10*s)};
    Box a{int(rng()%200),int(rng()%100),int(150+rng()%1700),int(200+rng()%1100)};
    auto p=packGroups(c,a,m); total++; if(!p.fits)continue; fits++;
    std::vector<Box> cells;
    for(int i=0;i<n;i++){auto&g=p.groups[i]; if((int)g.cells.size()!=c[i])bad++;
      if(g.box.x<a.x||g.box.y<a.y||g.box.x+g.box.w>a.x+a.w||g.box.y+g.box.h>a.y+a.h)bad++;
      for(int j=0;j<i;j++){auto&o=p.groups[j].box; if(g.box.x<o.x+o.w&&o.x<g.box.x+g.box.w&&g.box.y<o.y+o.h&&o.y<g.box.y+g.box.h)bad++;}
      for(auto&q:g.cells){ if(q.x<g.box.x||q.x+m.cellW>g.box.x+g.box.w||q.y+m.cellH-m.trim>g.box.y+g.box.h)bad++;
        for(auto&o:cells) if(q.x<o.x+o.w&&o.x<q.x+m.cellW&&q.y<o.y+o.h&&o.y<q.y+m.cellH)bad++;
        cells.push_back({q.x,q.y,m.cellW,m.cellH});}}
  }
  printf("random layouts: %d, fit: %d, problems: %d\n",total,fits,bad);
  // moving one icon must not move boxes in other rows
  { Metrics k{76,84,6,8,27,8}; std::vector<int> c{9,4,7,6,6,8,3}; Box a{10,10,400,1012}; std::vector<int> none;
    auto p=packGroups(c,a,k); auto d=c; d[6]--; d[2]++; auto q=packGroups(d,a,k,none,p.shelves);
    int same=0; for(int i=0;i<7;i++) same+=p.groups[i].box.x==q.groups[i].box.x&&p.groups[i].box.y==q.groups[i].box.y;
    printf("one icon changes group: %d of 7 boxes stay in place\n",same); if(!q.fits||same<5)bad++; }
  Metrics m{76,84,6,8,26,10}; std::vector<int> sample{6,4,5,5,5,6,3};
  auto p=packGroups(sample,{10,10,5*76+32,820},m); printf("sample: fits=%d %dx%d\n",p.fits,p.usedW,p.usedH);
  for(auto&g:p.groups)printf("  box %d,%d %dx%d cols=%d\n",g.box.x,g.box.y,g.box.w,g.box.h,g.cols);
  return bad!=0;
}

#include "hex_state.h"
#include <cassert>
int main(){HexState h;assert(h.level()==1);for(int i=0;i<10;i++)h.reward();assert(h.level()==2&&h.mood==100);for(int i=0;i<200;i++)h.tick();assert(h.energy==0&&h.hunger==100&&h.mood==0);h.feed();assert(h.hunger==65);h.rest();assert(h.energy==30);for(int i=0;i<10;i++)h.rest();assert(h.energy==100);}

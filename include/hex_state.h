#pragma once
#include <stdint.h>
struct HexState {
  uint32_t xp=0;
  uint8_t mood=85, energy=80, hunger=20;
  uint32_t level() const { return 1+xp/100; }
  void reward(uint8_t n=10) { if(xp<1000000) xp+=n; mood=mood>95?100:mood+5; energy=energy>3?energy-3:0; }
  void feed(){ hunger=hunger>35?hunger-35:0; mood=mood>92?100:mood+8; }
  void rest(){ energy=energy>70?100:energy+30; }
  void tick(){ if(hunger<100) hunger++; if(energy>0) energy--; if(hunger>75&&mood>0) mood--; }
};

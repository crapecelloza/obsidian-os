#pragma once
// LilyGO T-Embed CC1101 v1.0, hardware reference: examples/utilities.h
namespace Board {
constexpr int Power=15, Backlight=21, DisplayCS=41, SDCS=13, RadioCS=12;
constexpr int EncA=4, EncB=5, EncKey=0, BackKey=6;
constexpr int SCK=11, MOSI=9, MISO=10, RadioGDO0=3, RadioGDO2=38, RF1=47, RF0=48;
constexpr int SDA=8,SCL=18, PNIRQ=17, PNReset=45, IRRx=1, IRTx=2, LED=14;
}

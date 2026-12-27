#pragma once
#include <cstring>
#include "sb_preprocess.h"
static bool trayPrepare(uint8_t* rgb,int w,int h,uint8_t* canvas,int size){
 if(w!=320 || h!=240)return false;
 int left=55,top=0,width=240,height=240;
 for(int y=0;y<height;y++) std::memmove(rgb+3*y*width,rgb+3*((y+top)*w+left),3*width);
 return sb::letterboxRgb(rgb,width,height,canvas,size);
}

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
void setup(){
 Serial.begin(115200);
 Wire.begin(21,22,100000);
 Wire.setTimeOut(30);
 delay(350);
 Serial.println("LCD bench 1602 / SDA21 SCL22");
}
void loop(){
 static LiquidCrystal_I2C *lcd=nullptr;
 static int address=0;
 static unsigned tick=0;
 int sda=digitalRead(21), scl=digitalRead(22);
 if(!sda||!scl){
   Serial.printf("I2C held LOW SDA=%d SCL=%d\n",sda,scl);
   address=0;delay(1500);return;
 }
 if(address){
   Wire.beginTransmission(address);
   if(Wire.endTransmission()!=0){address=0;Serial.println("LCD lost ACK");}
 }
 if(!address){
   Serial.print("I2C scan SDA=1 SCL=1 ");
   int found=0, candidate=0;
   for(int a=8;a<=119;a++){
     Wire.beginTransmission(a);
     if(Wire.endTransmission()==0){
       Serial.printf("0x%02X ",a);
       if((a>=0x20&&a<=0x27)||(a>=0x38&&a<=0x3F)){found++;candidate=a;}
     }
     delay(1);
   }
   Serial.println();
   if(found!=1){Serial.println("LCD no unique PCF8574 address");delay(1500);return;}
   address=candidate;
   delete lcd;
   lcd=new LiquidCrystal_I2C(address,16,2);
   lcd->init();lcd->backlight();lcd->clear();tick=0;
 }
 char msg[17];
 lcd->setCursor(0,0);lcd->print("SmartBin LCD1602");
 snprintf(msg,sizeof msg,"0x%02X  TEST %05u",address,tick%100000);
 lcd->setCursor(0,1);lcd->print(msg);
 Serial.printf("LCD ACK %s\n",msg);
 tick++;delay(1000);
}
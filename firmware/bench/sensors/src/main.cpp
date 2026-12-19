#include <Arduino.h>
#include <Wire.h>
const int trig[]={18,19,23},echoPin[]={34,35,39},led[]={4,13,14};
void setup(){
 Serial.begin(115200);
 pinMode(32,INPUT_PULLUP);
 for(int i=0;i<3;i++){pinMode(trig[i],OUTPUT);digitalWrite(trig[i],LOW);pinMode(echoPin[i],INPUT);pinMode(led[i],OUTPUT);digitalWrite(led[i],LOW);}
 Wire.begin(21,22,100000); Wire.setTimeOut(10);
 Serial.println("BENCH Ready2 USB only");
}
void loop(){
 static unsigned n=0;
 if(n%12==0){
  Serial.printf("I2C SDA=%d SCL=%d addr=",digitalRead(21),digitalRead(22));
  if(digitalRead(21)&&digitalRead(22))for(int a=8;a<=119;a++){
    Wire.beginTransmission(a);if(!Wire.endTransmission())Serial.printf("0x%02X ",a);delay(1);
  }
  Serial.println();
 }
 int light=(millis()/1500)%4;
 for(int i=0;i<3;i++)digitalWrite(led[i],i==light);
 int us[3];
 for(int i=0;i<3;i++){
  digitalWrite(trig[i],HIGH);delayMicroseconds(10);digitalWrite(trig[i],LOW);
  us[i]=pulseIn(echoPin[i],HIGH,24000);
  delay(65);
 }
 Serial.printf("HC %u A=%.1f B=%.1f C=%.1f IR=%d LED=%c\n",n++,us[0]*.01715,us[1]*.01715,us[2]*.01715,digitalRead(32),"ABC-"[light]);
}
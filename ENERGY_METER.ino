#include <WiFi.h>
#include <PZEM004Tv30.h>
#include <LiquidCrystal_I2C.h>
#include <ArduinoJson.h>
#include <AESLib.h>

#undef debug
#include <ESP_Mail_Client.h>

// ================= WIFI =================
const char* ssid = "ESP";
const char* password = "12345678";

// ================= EMAIL =================
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465

#define AUTHOR_EMAIL "author@gmail.com"
#define AUTHOR_PASSWORD "auth pass"
#define RECIPIENT_EMAIL "recipient 1 @gmail.com"
#define RECIPIENT_EMAIL_2 "recipient 2 @gmail.com"

SMTPSession smtp;

// ================= PINS =================
#define RELAY_PIN 5
#define RELAY2_PIN 18

#define BTN_NEXT 4
#define BTN_DAY 6
#define BTN_RESET 7

#define PZEM_RX 16
#define PZEM_TX 17

// ================= LIMITS =================
#define LOW_VOLT 210
#define HIGH_VOLT 250
#define MAX_POWER 2000
#define TARIFF 60.0
#define MAX_DAYS 60

float dailyHistory[MAX_DAYS];

// ================= OBJECTS =================
PZEM004Tv30 pzem(Serial2, PZEM_RX, PZEM_TX);
LiquidCrystal_I2C lcd(0x27, 16, 4);
AESLib aesLib;

// ================= VARIABLES =================
float voltage, current, power, energy, pf, freq;
float prevPower = 0;

float currentBill = 0;      // LCD bill (actual consumed)
float estimatedBill = 0;    // Email prediction

float predictedBill = 0;
float dailyEnergy = 0;

float lastDayEnergy = 0;

float firstMonthEnergy = 0;
float secondMonthEnergy = 0;

float firstMonthBill = 0;
float finalBill = 0;

String firstMonthTopAppliance = "";
String secondMonthTopAppliance = "";

int page = 0;
int day = 1;

String appliance = "None";
String emailStatus = "Waiting";

bool monthSent = false;
bool twoMonthSent = false;

// ===== DEMO ENERGY =====
float demoEnergy = 0;
unsigned long lastEnergyUpdate = 0;

// ===== Appliance energy tracking =====
float lightEnergy = 0;
float TBEnergy = 0;
float heaterEnergy = 0;

// ================= AES KEY =================
byte aes_key[16] = {
  0x31,0x32,0x33,0x34,
  0x35,0x36,0x37,0x38,
  0x39,0x30,0x31,0x32,
  0x33,0x34,0x35,0x36
};

byte aes_iv[16] = {0};

// =================================================

void setup(){

Serial.begin(115200);
Serial2.begin(9600, SERIAL_8N1, PZEM_RX, PZEM_TX);

pinMode(RELAY_PIN, OUTPUT);
pinMode(RELAY2_PIN, OUTPUT);

digitalWrite(RELAY_PIN, LOW);
digitalWrite(RELAY2_PIN, LOW);

pinMode(BTN_NEXT, INPUT_PULLUP);
pinMode(BTN_DAY, INPUT_PULLUP);
pinMode(BTN_RESET, INPUT_PULLUP);

lcd.init();
lcd.backlight();

startupLCD();
connectWiFi();

}

// =================================================

void loop(){

readEnergyData();

fastEnergyCalc();
trackApplianceEnergy();

voltageProtection();
overloadProtection();

nilmDetection();

predictBill();

float todayUsage = demoEnergy - lastDayEnergy;
dailyHistory[day-1] = todayUsage;
lastDayEnergy = demoEnergy;

buttonControl();

displayLCD();

checkEmail();

delay(500);

}

// ================= WIFI =================

void connectWiFi(){

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("Connecting WiFi");

  WiFi.begin(ssid, password);

  int dots = 0;

  while(WiFi.status() != WL_CONNECTED){

    delay(500);

    // Loading animation
    lcd.setCursor(0,1);
    lcd.print("Please wait");

    lcd.setCursor(dots,2);
    lcd.print(".");

    dots++;
    if(dots > 15){
      lcd.clear();
      lcd.setCursor(0,0);
      lcd.print("Connecting WiFi");
      dots = 0;
    }
  }

  // ✅ Connected screen
  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("WiFi Connected");

  lcd.setCursor(0,2);
  lcd.print(WiFi.localIP());

  delay(3000);
}

// ================= READ ENERGY =================

void readEnergyData(){

float v = pzem.voltage();
float c = pzem.current();
float p = pzem.power();
float e = pzem.energy();
float pfv = pzem.pf();
float f = pzem.frequency();

if(!isnan(v)) voltage = v;
if(!isnan(p)) power = p;
if(!isnan(e)) energy = e;
if(!isnan(pfv)) pf = pfv;
if(!isnan(f)) freq = f;

// current averaging
static float currentBuffer[5];
static int index = 0;
static float sum = 0;

sum -= currentBuffer[index];
currentBuffer[index] = c;
sum += currentBuffer[index];

index = (index + 1) % 5;
current = sum / 5;

}

// ================= FAST ENERGY =================

void fastEnergyCalc(){

unsigned long now = millis();
float hours = (now - lastEnergyUpdate) / 3600000.0;

demoEnergy += (power / 1000.0) * hours * 50;   // 50x faster

lastEnergyUpdate = now;

}

// ================= TRACK APPLIANCE ENERGY =================

void trackApplianceEnergy(){

static unsigned long lastUpdate = 0;
unsigned long now = millis();

// convert milliseconds to hours
float hours = (now - lastUpdate) / 3600000.0;

float energyUsed = (power / 1000.0) * hours;  // kWh

if(appliance == "L"){
  lightEnergy += energyUsed;
}

else if(appliance == "TB"){
  TBEnergy += energyUsed;
}

else if(appliance == "L+TB"){
  lightEnergy += energyUsed/2;
  TBEnergy += energyUsed/2;
}

lastUpdate = now;

}

// ================= VOLTAGE PROTECTION =================

void voltageProtection(){

if(voltage < LOW_VOLT || voltage > HIGH_VOLT){
digitalWrite(RELAY_PIN, HIGH);
digitalWrite(RELAY2_PIN, HIGH);
}
else{
digitalWrite(RELAY_PIN, LOW);
digitalWrite(RELAY2_PIN, LOW);
}

}

// ================= OVERLOAD =================

void overloadProtection(){

if(power > MAX_POWER){
digitalWrite(RELAY_PIN, HIGH);
digitalWrite(RELAY2_PIN, HIGH);
}

}

// ================= STARTUP SCREEN =================

void startupLCD(){

lcd.clear();
lcd.setCursor(0,0);
lcd.print("SMART ENERGY");

lcd.setCursor(0,1);
lcd.print("METER SYSTEM");

lcd.setCursor(0,2);
lcd.print("ESP32 START");

lcd.setCursor(0,3);
lcd.print("Connecting ");

delay(3000);

}

// ================= BILL PREDICTION =================

void predictBill(){

// 📺 CURRENT BILL (for LCD)
currentBill = demoEnergy * TARIFF;

// 📧 ESTIMATED BILL (for full month prediction)
int realDays = max(1, day / 5);   // convert your fake day → real day
dailyEnergy = demoEnergy / realDays;
float predictedUnits = dailyEnergy * 30;
estimatedBill = predictedUnits * TARIFF;

}

// ================= ML BILL =================

float predictMLBill(){

  int n = max(1, day / 5);

  if(n < 3){
    return estimatedBill;  // not enough data
  }

  float sum = 0;

  for(int i=0; i<n; i++){
    sum += dailyHistory[i];
  }

  float avgDaily = sum / n;

  float predictedEnergy = avgDaily * 30;

  float result = predictedEnergy * TARIFF;

  // safety (avoid 0 issue)
  if(result < 1){
    return estimatedBill;
  }

  return result;
}
// ================= NILM =================

void nilmDetection(){

// No load
if(power < 3){
  appliance = "N";
}

// Light only
else if(power >= 5 && power < 40){
  appliance = "L";
}

// Fan only
else if(power >= 40 && power < 80){
  appliance = "TB";
}

// Light + Fan
else if(power >= 80 && power < 90){
  appliance = "L+TB";
  
}

prevPower = power;

}
// ================= BUTTON CONTROL =================

void buttonControl(){

if(digitalRead(BTN_NEXT)==LOW){

page++;
delay(300);

if(page>2)
page=0;

}

if(digitalRead(BTN_DAY)==LOW){

  day += 5;   // increase 5 days per press

  if(day > 60){
    day = 60;   // limit to 60 days
  }

  delay(300);

}

if(digitalRead(BTN_RESET)==LOW){

demoEnergy=0;
day=1;

lightEnergy=0;
TBEnergy=0;
heaterEnergy=0;

monthSent=false;
twoMonthSent=false;

delay(500);

}

}

// ================= LCD =================

void displayLCD(){

static int lastPage=-1;

if(page!=lastPage){
lcd.clear();
lastPage=page;
}

switch(page){

case 0:

lcd.setCursor(0,0);
lcd.print("V:");
lcd.print(voltage,1);

lcd.setCursor(8,0);
lcd.print("I:");
lcd.print(current,2);

lcd.setCursor(0,1);
lcd.print("P:");
lcd.print(power,1);

lcd.setCursor(1,3);
lcd.print("Fr:");
lcd.print(freq,2);

lcd.setCursor(8,1);
lcd.print("Load:        "); 

lcd.setCursor(4,2);
lcd.print("        ");   // clear more space (safe)

lcd.setCursor(4,2);
lcd.print(appliance);



break;

case 1:

lcd.setCursor(0,0);
lcd.print("Energy:");
lcd.print(demoEnergy,3);
lcd.print("kWh");

lcd.setCursor(0,1);
lcd.print("Bill Rs:");
lcd.print(currentBill,2);
break;

case 2:

lcd.setCursor(0,0);
lcd.print("Day:");
lcd.print(day);

lcd.setCursor(0,1);
lcd.print("Email:");

lcd.setCursor(6,1);
lcd.print(emailStatus);

break;

}

}

// ================= EMAIL CHECK =================

void checkEmail(){

float secondMonthBill = secondMonthEnergy * TARIFF;

if(day>=30 && !monthSent){

firstMonthEnergy = demoEnergy;
firstMonthBill = estimatedBill;


// detect most used appliance
firstMonthTopAppliance = getMostUsedAppliance();

sendEmail("Monthly Bill");

monthSent=true;

}

if(day>=60 && !twoMonthSent){

secondMonthEnergy = demoEnergy - firstMonthEnergy;

// detect second month top appliance
secondMonthTopAppliance = getMostUsedAppliance();

finalBill = firstMonthBill + secondMonthBill;

sendEmail("Final Bill");

twoMonthSent=true;

day=1;

}

}

// ================= GET MOST USED APPLIANCE =================

String getMostUsedAppliance(){

String mostUsed="Light";
float maxEnergy=lightEnergy;

if(TBEnergy > maxEnergy){
maxEnergy = TBEnergy;
mostUsed = "TB";
}

return mostUsed;

}

// ================= EMAIL FUNCTION =================

void sendEmail(String subject){
predictBill();   // 🔥 ensure latest predicted values
float mlBill = predictMLBill();

emailStatus = "Sending...";

// update LCD immediately
displayLCD();
delay(500);

StaticJsonDocument<300> doc;

doc["voltage"]=voltage;
doc["current"]=current;
doc["power"]=power;
doc["energy"]=demoEnergy;
doc["bill"]=predictedBill;

doc["Light_kWh"]=lightEnergy;
doc["TB_kWh"]=TBEnergy;

String jsonOutput;
serializeJson(doc,jsonOutput);

// AES encryption

char encrypted[256];

aesLib.encrypt64(
(byte*)jsonOutput.c_str(),
jsonOutput.length(),
encrypted,
aes_key,
128,
aes_iv
);

SMTP_Message message;

message.sender.name="Smart Meter";
message.sender.email=AUTHOR_EMAIL;

message.subject=subject;

message.addRecipient("User1", RECIPIENT_EMAIL);
message.addRecipient("User2", RECIPIENT_EMAIL_2);

String textMsg="SMART ENERGY METER BILL REPORT\n";
textMsg+="--------------------------------------\n\n";

if(subject == "Monthly Bill"){

textMsg+="BILL TYPE        : FIRST MONTH BILL\n\n";


textMsg+="Energy Consumed    : "+String(demoEnergy,3)+" kWh\n";
textMsg+="Current Month Bill: Rs "+String(currentBill,2)+"\n";
textMsg+="Estimated Bill (Avg Method) : Rs "+String(estimatedBill,2)+"\n";
textMsg+="Prediction Method : Linear Regression (ML-Based)\n\n";
textMsg+="Most Used Appliance : "+firstMonthTopAppliance+"\n\n";

}

else{

textMsg+="BILL TYPE        : FINAL BILL\n\n";

textMsg+="First Month Energy : "+String(firstMonthEnergy,3)+" kWh\n";
textMsg+="Second Month Energy: "+String(secondMonthEnergy,3)+" kWh\n\n";

textMsg+="First Month Bill Amount : "+String(currentBill,3)+" kWh\n";
textMsg+="Final Bill Amount  : Rs "+String(finalBill,2)+"\n\n";

textMsg+="Most Used Appliance (Month1): "+firstMonthTopAppliance+"\n";
textMsg+="Most Used Appliance (Month2): "+secondMonthTopAppliance+"\n\n";

// predicted usage
if(firstMonthTopAppliance == secondMonthTopAppliance){

textMsg+="Prediction : Same appliance used heavily again.\n";
textMsg+="Future bill may increase.\n\n";

}

}

textMsg+="--------------------------------------\n";
textMsg+="Encrypted Data:\n";
textMsg+=String(encrypted);
textMsg+="\n\nGenerated by ESP32S3 Smart Energy Meter\n";

message.text.content=textMsg;

Session_Config config;

config.server.host_name=SMTP_HOST;
config.server.port=SMTP_PORT;

config.login.email=AUTHOR_EMAIL;
config.login.password=AUTHOR_PASSWORD;

smtp.connect(&config);

if(MailClient.sendMail(&smtp,&message)){
emailStatus="Sent";
}
else{
emailStatus="Failed";
}

displayLCD();        // update LCD
delay(2000);         // show result for a moment
emailStatus="nothing";

}
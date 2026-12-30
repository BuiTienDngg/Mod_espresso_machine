#include <Arduino.h>
#include <SPI.h>
#include <Preferences.h>
#include <algorithm>
#include <atomic>
#include "touch_cal.h"
#include <TFT_eSPI.h>
#include "sensors.h"
#include "heat_test.h"
#include "crema_ota.h"

namespace {
constexpr uint8_t pump = 25, led = 13, buzzer = 15;
constexpr uint16_t bg = 0x1083, panel = 0x2125, ink = 0xff9b, muted = 0xad75,
                   gold = 0xfcc8, mint = 0x66d6, line = 0x39e8, alarm = 0xfb48;
TFT_eSPI lcd;
TFT_eSprite tile(&lcd);
bool ready = false;

// Core 1 owns all outputs, sampling and OTA. Core 0 owns TFT and touch SPI.
// Only immutable string literals cross cores by pointer.
enum class Request { Idle, Monitor, Update, Heat, PumpOn, PumpOff };
struct View {
  inputs::Sample sample;
  const char *label;
  bool alert, running, pumping;
  const char *pumpLabel;
};
struct NetworkView {
  char ip[16], code[13];
  bool configured, failed;
  int percent;
  uint32_t opened;
};
QueueHandle_t requests, views, networkViews;
TaskHandle_t displayTask;
std::atomic<uint32_t> heartbeat{0};
bool pumping = false;
uint32_t pumpStart, pumpEpoch;
View shown{};

bool uiAlive() {
  const uint32_t last = heartbeat.load();
  return millis()-last<500;
}

void request(Request cmd) {
  heartbeat.store(millis());
  // Acknowledge after output changes, before drawing another page.
  xQueueSend(requests, &cmd, portMAX_DELAY);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

void setPump(bool on) {
  digitalWrite(pump, on ? HIGH : LOW);
  pumping = on;
}

void lockOutputs() {
  pumping = false;
  heat::stop("WAIT ZC OFF");
  if (!heat::available) {
    digitalWrite(heat::pin, LOW);
    pinMode(heat::pin, OUTPUT);
    digitalWrite(heat::pin, LOW);
  }
  for (uint8_t pin : {pump, led, buzzer}) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

// Match Firmware_BB_V6 PsuDisplay_Init. Keep CS low through command and data.
void panelCommand(uint8_t cmd, int data = -1) {
  auto &bus = lcd.getSPIinstance();
  bus.beginTransaction(SPISettings(SPI_FREQUENCY, MSBFIRST, SPI_MODE0));
  digitalWrite(TFT_CS, LOW);
  digitalWrite(TFT_DC, LOW);
  bus.write(cmd);
  digitalWrite(TFT_DC, HIGH);
  if (data >= 0) bus.write(uint8_t(data));
  digitalWrite(TFT_CS, HIGH);
  bus.endTransaction();
}

void initPanel() {
  // Establish TFT_eSPI's bus and landscape geometry before resetting the panel.
  lcd.init();
  lcd.setRotation(1);
  digitalWrite(TFT_CS, HIGH);
  digitalWrite(TFT_RST, LOW);
  delay(20);
  digitalWrite(TFT_RST, HIGH);
  delay(120);
  panelCommand(0x01); // software reset
  delay(120);
  panelCommand(0x11); // sleep out
  delay(120);
  panelCommand(0x3A, 0x55); // RGB565
  // MV swaps axes, so MY mirrors the landscape image left to right.
  panelCommand(0x36, TFT_MAD_MX | TFT_MAD_MV | TFT_MAD_MY | TFT_MAD_BGR);
  panelCommand(0x20); // inversion off
  panelCommand(0x13); // normal mode
  panelCommand(0x29); // display on
  delay(20);
}

const char *lastFooter = nullptr;
void header() {
  lastFooter = nullptr;
  lcd.fillScreen(bg);
  // Espresso cup and steam
  lcd.drawRoundRect(30, 16, 8, 8, 3, gold);
  lcd.fillRoundRect(12, 15, 20, 12, 4, gold);
  lcd.drawFastHLine(10, 29, 25, gold);
  for (int x : {18, 24}) lcd.drawLine(x, 12, x + 2, 7, gold);
  lcd.setTextColor(ink, bg);
  lcd.drawString("CREMA", 46, 6, 4);
  lcd.fillRoundRect(158, 8, 70, 22, 8, panel);
  lcd.setTextColor(mint, panel);
  lcd.drawCentreString("OTA", 193, 11, 2);
  lcd.fillRoundRect(240, 8, 70, 22, 8, panel);
  lcd.setTextColor(gold, panel);
  lcd.drawCentreString("TOUCH", 275, 11, 2);
  lcd.drawFastHLine(10, 206, 300, line);
}

void heatFooter() {
  static const char *lastPump;
  const char *label = shown.label;
  if (lastFooter == label && lastPump == shown.pumpLabel) return;
  lastPump = shown.pumpLabel;
  lastFooter = label;
  lcd.fillRect(0,207,320,33,bg);
  lcd.fillRoundRect(8,208,144,31,6,shown.pumping ? mint : panel);
  lcd.setTextColor(shown.pumping ? bg : mint);
  lcd.drawCentreString(shown.pumpLabel,80,215,2);
  const bool alert = shown.alert;
  lcd.fillRoundRect(160,208,152,31,6,alert ? alarm : panel);
  lcd.setTextColor(alert ? bg : (shown.running ? mint : gold));
  lcd.drawCentreString(label,236,215,2);
}

void text(const char *str, int x, int y, uint16_t color, int font = 2) {
  tile.setTextColor(color);
  tile.drawString(str, x, y, font);
}

void metric(bool thermal, const inputs::Sample &s) {
  const int x = thermal ? 8 : 163;
  const uint16_t color = thermal ? gold : mint;
  float value = thermal ? s.temperature : s.pressure;
  const bool valid = s.online && isfinite(value);
  tile.fillRoundRect(x, 0, 149, 108, 10, panel);
  text(thermal ? "THERMOBLOCK" : "PRESSURE", x + 10, 7, color);
  char buf[24];
  if (valid) {
    snprintf(buf, sizeof(buf), "%.1f", value);
    const int font = tile.textWidth(buf, 7) <= 108 ? 7 : 4;
    text(buf, x + 9, font == 7 ? 29 : 40, ink, font);
    text(thermal ? "C" : "bar", x + (thermal ? 124 : 120), 50, muted);
    if (thermal) tile.drawCircle(x + 121, 51, 2, muted);
  } else {
    text("--", x + 11, 39, muted, 4);
  }
  const char *error = nullptr;
  if (!s.online) error = "ADC OFFLINE";
  else if (!thermal && !valid) error = "CHECK LOOP";
  else if (!valid) error = s.volts[1] < 0.02f ? "NTC SHORT?" : "NTC OPEN?";
  else if (!thermal && s.current > 20.f) error = "OVER RANGE";
  snprintf(buf, sizeof(buf), "AIN%d   %.3f V", thermal ? 1 : 0, s.volts[thermal ? 1 : 0]);
  text(error ? error : buf, x + 10, 84, error ? alarm : muted);
}

void render(const inputs::Sample &s) {
  tile.fillSprite(bg);
  metric(true, s);
  metric(false, s);
  tile.pushSprite(0, 40);
  tile.fillSprite(bg);
  char buf[40];
  text("ADS1115", 12, 5, muted);
  text(s.online ? "OK" : "ERR", 77, 5, s.online ? mint : alarm);
  if (s.pulses) snprintf(buf, sizeof(buf), "ZC %u Hz", s.pulses);
  else snprintf(buf, sizeof(buf), "ZC LOST");
  text(buf, 115, 5, s.pulses ? ink : alarm);
  if (s.online) snprintf(buf, sizeof(buf), "AUX %.2f V", s.volts[2]);
  else snprintf(buf, sizeof(buf), "AUX --");
  text(buf, 220, 5, ink);
  snprintf(buf, sizeof(buf), "SW1 %d    SW2 %d    SW3 %d    DT %d    IRQ %d",
           s.sw[0], s.sw[1], s.sw[2], s.dtLevel, s.touch);
  text(buf, 12, 30, muted);
  tile.pushSprite(0, 148, 0, 0, 320, 56);
}
using touch::Point;
using touch::Calibration;
enum class Page { Monitor, Calibrate, Test, Update };
Page page = Page::Monitor;
Calibration activeCal{}, pending{};
bool calibrated = false;
int step = 0;
uint32_t lastTarget = 0;
constexpr char key[] = "landE8_v1";

void createBuffer() {
  ready = tile.createSprite(320, 108) != nullptr;
  if (!ready) lcd.drawString("Display buffer error", 12, 70, 2);
}

void monitor() {
  request(Request::Idle);
  page = Page::Monitor;
  header();
  if (!ready) createBuffer();
  if (ready) request(Request::Monitor);
}

void uploadProgress(int percent) {
  if (!percent) {
    lcd.fillScreen(bg);
    lcd.setTextColor(ink,bg);
    lcd.drawCentreString("Updating firmware",160,48,4);
    lcd.drawCentreString("Keep power on",160,156,2);
    lcd.fillRect(20,118,280,8,panel);
  }
  lcd.fillRect(20,118,280*percent/100,8,mint);
}

void drawOtaPage() {
  lcd.fillScreen(bg);
  lcd.setTextColor(ink,bg);
  lcd.drawCentreString("Wi-Fi update",160,12,4);
  lcd.fillRoundRect(10,191,300,40,8,panel);
  lcd.setTextColor(gold,panel);
  lcd.drawCentreString("BACK",160,202,2);
}

void otaPage() {
  request(Request::Idle);
  if (ready) {
    tile.deleteSprite();
    ready = false;
  }
  page = Page::Update;
  drawOtaPage();
  request(Request::Update);
}

int displayedProgress = -1;
void serviceOta() {
  static uint32_t lastDraw = 0;
  NetworkView net;
  if (!xQueuePeek(networkViews,&net,0)) return;
  if (net.percent>=0) {
    if (displayedProgress<0) uploadProgress(0);
    if (displayedProgress!=net.percent) uploadProgress(net.percent);
    displayedProgress=net.percent;
    return;
  }
  if (displayedProgress>=0) {
    displayedProgress=-1;
    drawOtaPage();
    lastDraw=millis()-1000;
  }
  const uint32_t elapsed = millis()-net.opened;
  if (elapsed>=300000) return monitor();
  if (millis()-lastDraw<1000) return;
  lastDraw=millis();
  lcd.fillRect(0,44,320,140,bg);
  lcd.setTextColor(mint,bg);
  if (net.ip[0]) {
    lcd.drawCentreString(net.ip,160,52,4);
    lcd.setTextColor(gold,bg);
    lcd.drawCentreString(net.code[0] ? net.code : "OTA ready",160,89,4);
    lcd.setTextColor(net.failed ? alarm : ink,bg);
    lcd.drawCentreString(net.failed ? "Update failed - retry" :
                         (net.code[0] ? "IP / OTA password" : "Waiting for PC"),160,126,2);
  } else {
    lcd.drawCentreString(net.configured ? "Connecting..." : "Set up Wi-Fi",160,58,4);
    lcd.setTextColor(ink,bg);
    lcd.drawCentreString("USB: python crema.py wifi COM11",160,106,2);
  }
  lcd.setTextColor(muted,bg);
  char msg[48];
  snprintf(msg,sizeof(msg),"Loads OFF   /   Close in %us",unsigned(300-elapsed/1000));
  lcd.drawCentreString(msg,160,158,2);
}

void target(bool retry = false) {
  page = Page::Calibrate;
  lastTarget = millis();
  lcd.fillScreen(bg);
  lcd.setTextColor(retry ? alarm : gold, bg);
  lcd.drawCentreString(retry ? "Try again" : "Calibration", 160, 48, 4);
  lcd.setTextColor(ink, bg);
  char label[32];
  snprintf(label, sizeof(label), "%d / 5     Tap + and release", step+1);
  lcd.drawCentreString(label, 160, 82, 2);
  lcd.setTextColor(muted, bg);
  lcd.drawCentreString("Idle 30s to skip", 160, 159, 2);
  const Point p = touch::targets[step];
  lcd.drawCircle(p.x,p.y,12,mint);
  lcd.drawFastHLine(p.x-16,p.y,33,mint);
  lcd.drawFastVLine(p.x,p.y-16,33,mint);
}

void testPage(const char *status) {
  request(Request::Idle);
  page = Page::Test;
  lcd.fillScreen(bg);
  lcd.setTextColor(mint, bg);
  lcd.drawCentreString(status,160,9,2);
  for (int x=20;x<320;x+=20)
    for (int y=40;y<180;y+=20) lcd.drawPixel(x,y,muted);
  lcd.fillRoundRect(8,192,148,40,8,panel);
  lcd.fillRoundRect(164,192,148,40,8,gold);
  lcd.setTextColor(ink,panel);
  lcd.drawCentreString("CALIBRATE",82,204,2);
  lcd.setTextColor(bg,gold);
  lcd.drawCentreString("MONITOR",238,204,2);
}

void startTouch() {
  Preferences nvs;
  if (nvs.begin("crema", false)) {
    calibrated = nvs.getBytesLength(key)==sizeof(activeCal) &&
                 nvs.getBytes(key,&activeCal,sizeof(activeCal))==sizeof(activeCal) &&
                 activeCal.valid();
    nvs.end();
  }
  if (calibrated) monitor();
  else target();
}

void tap(Point raw) {
  if (page == Page::Calibrate) {
    pending.p[step++] = raw;
    Serial.printf("Cal %d: raw %d %d\n",step,raw.x,raw.y);
    if (step < 5) return target();
    step = 0;
    if (!pending.valid()) return target(true);
    activeCal = pending;
    calibrated = true;
    Preferences nvs;
    bool saved = nvs.begin("crema",false) &&
                 nvs.putBytes(key,&activeCal,sizeof(activeCal))==sizeof(activeCal);
    nvs.end();
    testPage(saved ? "Saved   /   Tap to test" : "RAM only   /   Save failed");
    return;
  }
  if (!calibrated) { step=0; return target(); }
  Point p = activeCal.map(raw);
  p.x = constrain(p.x,0,319);
  p.y = constrain(p.y,0,239);
  if (page == Page::Monitor) {
    if (ready && p.y>=208 && p.x>=8 && p.x<152 && shown.label)
      return request(shown.pumping ? Request::PumpOff : Request::PumpOn);
    if (ready && p.x>=160 && p.x<312 && p.y>=208) return request(Request::Heat);
    if (p.x>=150 && p.x<232 && p.y<40) otaPage();
    else if (p.x>=232 && p.y<40) testPage("Touch test");
    return;
  }
  if (page==Page::Update) {
    if (p.y>=191) monitor();
    return;
  }
  if (p.y>=192 && p.x<=155) { step=0; return target(); }
  if (p.y>=192 && p.x>=164) return monitor();
  lcd.fillRect(0,0,320,30,bg);
  char xy[40];
  snprintf(xy,sizeof(xy),"X %d   Y %d    /    Raw %d  %d",p.x,p.y,raw.x,raw.y);
  lcd.setTextColor(mint,bg);
  lcd.drawCentreString(xy,160,8,2);
  lcd.drawCircle(p.x,p.y,5,gold);
  lcd.fillCircle(p.x,p.y,2,ink);
}

void pollTouch() {
  static bool held = false;
  static uint32_t lastDown = 0;
  if (page!=Page::Update && Serial.available() && Serial.read()=='c') {
    request(Request::Idle); step=0; target();
  }
  if (page==Page::Calibrate && millis()-lastTarget>=30000) monitor();
  // IRQ can lower the pressure threshold but cannot create a tap by itself.
  const uint16_t threshold = digitalRead(inputs::irq)==LOW ? 300 : 450;
  if (lcd.getTouchRawZ()<threshold) {
    if (millis()-lastDown>=60) held=false;
    return;
  }
  lastDown=millis();
  if (held) return;
  uint16_t x[5], y[5];
  for (int i=0;i<5;++i) lcd.getTouchRaw(&x[i],&y[i]);
  if (lcd.getTouchRawZ()<threshold) return;
  std::sort(x,x+5);
  std::sort(y,y+5);
  if (x[3]-x[1]>100 || y[3]-y[1]>100 ||
      !x[2] || !y[2] || x[2]>=4095 || y[2]>=4095) return;
  held=true;
  tap({x[2],y[2]});
}

void displayLoop(void *) {
  Serial.println("TFT init BB_V6 ST7789 mode 0, 10 MHz");
  delay(250);
  initPanel();
  Serial.println("TFT init returned");
  startTouch();
  for (;;) {
    heartbeat.store(millis());
    if (page==Page::Update) serviceOta();
    if (displayedProgress<0) pollTouch();
    if (ready && page==Page::Monitor && xQueueReceive(views,&shown,0)) {
      heatFooter();
      render(shown.sample);
    }
    delay(8);
  }
}

void publishNetwork(int percent) {
  NetworkView net{};
  net.percent = percent;
  net.opened = ota::opened;
  net.configured = ota::network.ssid[0]!=0;
  net.failed = ota::failed;
  if (ota::server && percent<0) {
    WiFi.localIP().toString().toCharArray(net.ip,sizeof(net.ip));
    memcpy(net.code,ota::code,sizeof(net.code));
  }
  xQueueOverwrite(networkViews,&net);
}

Request mode = Request::Idle;
inputs::Sample sample;
uint32_t sampledAt;
bool sampled = false;

const char *pumpBlock(heat::Crossing c) {
  if (!sampled || millis()-sampledAt>=250 || !uiAlive()) return "PUMP / WAIT";
  if (!heat::synchronized(c)) return "PUMP / NO ZC";
  if (heat::fault || !heat::validTemp(sample)) return "PUMP / FAULT";
  if (!isfinite(sample.pressure) || sample.current>20.f) return "PUMP / SENSOR";
  return nullptr;
}

void publish() {
  const char *block = pumpBlock(heat::crossing());
  View view{sample,heat::message,heat::demand || heat::fault,heat::running,pumping,
            pumping ? "PUMP ON" : block ? block : "PUMP OFF"};
  xQueueOverwrite(views,&view);
}

void handle(Request cmd) {
  if (cmd==Request::Idle || cmd==Request::Monitor || cmd==Request::Update) {
    lockOutputs();
    if (mode==Request::Update) ota::close();
    mode=cmd;
    sampled=false;
    xQueueReset(views);
    if (mode==Request::Update) {
      ota::open();
      publishNetwork(-1);
    }
  } else if (mode==Request::Monitor) {
    if (cmd==Request::Heat) heat::togglePause();
    if (cmd==Request::PumpOff) setPump(false);
    if (cmd==Request::PumpOn && !pumping) {
      const auto c=heat::crossing();
      if (!pumpBlock(c)) {
        pumpEpoch=c.faults;
        pumpStart=millis();
        setPump(true);
      }
    }
    publish();
  }
  xTaskNotifyGive(displayTask);
}
} // namespace

static_assert(ARDUINO_RUNNING_CORE == 1, "Controller requires Arduino loop on core 1");

void setup() {
  lockOutputs();
  heat::begin();
  digitalWrite(TOUCH_CS, HIGH);
  pinMode(TOUCH_CS, OUTPUT);
  digitalWrite(TOUCH_CS, HIGH);
  Serial.begin(115200);
  Serial.printf("Boot: reset=%d, brownout=%d, panic=%d\n",
                int(esp_reset_reason()), int(ESP_RST_BROWNOUT), int(ESP_RST_PANIC));
  ota::seedNetwork();
  inputs::begin();
  requests=xQueueCreate(1,sizeof(Request));
  views=xQueueCreate(1,sizeof(View));
  networkViews=xQueueCreate(1,sizeof(NetworkView));
  if (!requests || !views || !networkViews ||
      xTaskCreatePinnedToCore(displayLoop,"display",8192,nullptr,1,&displayTask,0)!=pdPASS) {
    Serial.println("UI startup failed - outputs locked");
  }
}

void loop() {
  static uint32_t lastLog=0, nextSample=0, lastNetwork=0;
  Request cmd;
  if (requests && xQueueReceive(requests,&cmd,0)) handle(cmd);
  if (mode==Request::Update) {
    ota::receive(lockOutputs,publishNetwork);
    if (millis()-lastNetwork>=200) {
      publishNetwork(ota::progress);
      lastNetwork=millis();
    }
  } else if (mode==Request::Monitor) {
    if (!uiAlive()) {
      lockOutputs();
      mode=Request::Idle;
      publish();
    } else {
      const uint32_t now=millis();
      if (!sampled || int32_t(now-nextSample)>=0) {
        nextSample=now+100;
        sample=inputs::read();
        sampledAt=millis();
        sampled=true;
        heat::update(sample);
        if (now-lastLog>=1000) {
          lastLog=now;
          Serial.printf("ZC %u Hz raw=%u valid=%u | %.2f C %.2f bar | Pump %s Heat %s\n",
            sample.pulses,sample.rawHz,sample.validHz,sample.temperature,sample.pressure,
            pumping?"ON":"OFF",heat::message);
        }
        publish();
      }
      if (pumping) {
        const auto c=heat::crossing();
        if (pumpBlock(c) || c.faults!=pumpEpoch || millis()-pumpStart>=30000) {
          setPump(false);
          publish();
        }
      }
    }
  }
  delay(2);
}

/*
  CrystalFS  v1.0   |  CYD (ESP32-2432S028)
  Library: LovyanGFX   (SD, LittleFS, WiFi, WebServer are core)
  A file manager you run from your phone browser: manage LittleFS and
  the SD card (browse / upload / download / delete / mkdir).
  The screen shows status (so it also confirms your panel works).

  >>> IF THE SCREEN STAYS BLACK: change CYD_VARIANT below (1 <-> 2). <<<
     1 = ILI9341, backlight GPIO21     2 = ST7789, backlight GPIO27
*/
#define CYD_VARIANT 1

#define AP_SSID "Crystal-FS"
#define AP_PASS "12345678"

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <WebServer.h>
#include <FS.h>
#include <LittleFS.h>
#include <SD.h>
#include <SPI.h>

// ---- display (TFT on VSPI; no touch here so SD can use HSPI) ----
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _p1;
  lgfx::Panel_ST7789  _p2;
  lgfx::Bus_SPI       _bus;
  lgfx::Light_PWM     _light;
public:
  LGFX() {
    { auto c = _bus.config();
      c.spi_host = VSPI_HOST; c.spi_mode = 0;
      c.freq_write = 40000000; c.freq_read = 16000000;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_dc = 2;
      _bus.config(c); }
#if CYD_VARIANT == 2
    { _p2.setBus(&_bus);
      auto c = _p2.config();
      c.pin_cs = 15; c.pin_rst = -1; c.panel_width = 240; c.panel_height = 320;
      c.invert = true;
      _p2.config(c);
      { auto l = _light.config(); l.pin_bl = 27; l.freq = 44100; l.pwm_channel = 7; _light.config(l); }
      _p2.setLight(&_light); setPanel(&_p2); }
#else
    { _p1.setBus(&_bus);
      auto c = _p1.config();
      c.pin_cs = 15; c.pin_rst = -1; c.panel_width = 240; c.panel_height = 320;
      _p1.config(c);
      { auto l = _light.config(); l.pin_bl = 21; l.freq = 44100; l.pwm_channel = 7; _light.config(l); }
      _p1.setLight(&_light); setPanel(&_p1); }
#endif
  }
};
LGFX lcd;

// ---- SD on HSPI ----
SPIClass sdSPI(HSPI);
bool sdOK = false;

WebServer server(80);
int W, H;

fs::FS* pickFS(const String& name) {
  if (name == "sd") return sdOK ? (fs::FS*)&SD : nullptr;
  return (fs::FS*)&LittleFS;
}
String mimeOf(const String& p) {
  if (p.endsWith(".htm") || p.endsWith(".html")) return "text/html";
  if (p.endsWith(".txt") || p.endsWith(".ino") || p.endsWith(".csv")) return "text/plain";
  if (p.endsWith(".json")) return "application/json";
  if (p.endsWith(".png")) return "image/png";
  if (p.endsWith(".jpg") || p.endsWith(".jpeg")) return "image/jpeg";
  if (p.endsWith(".gcode")) return "text/plain";
  return "application/octet-stream";
}

// ---- web page ----
const char PAGE[] PROGMEM = R"HTML(
<!doctype html><html lang="ar" dir="rtl"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>CrystalFS</title>
<style>
 body{background:#0b0f14;color:#e8edf2;font-family:system-ui,Arial;margin:0;padding:14px}
 h1{color:#5cf;font-size:19px;margin:0 0 8px}
 .bar{display:flex;gap:8px;align-items:center;margin-bottom:10px}
 select,input{padding:9px;border-radius:8px;border:1px solid #2a3a46;background:#0e151c;color:#fff}
 .path{color:#9ab;font-size:12px;margin:6px 0;word-break:break-all}
 .li{display:flex;align-items:center;gap:8px;background:#121a22;border:1px solid #1e2a35;border-radius:10px;padding:10px;margin:6px 0}
 .nm{flex:1}.sz{color:#789;font-size:12px}
 .ic{width:22px;text-align:center}
 a.dl,.del{cursor:pointer;text-decoration:none}
 .del{color:#f66}.dl{color:#6cf}
 button{background:#1b6ef3;color:#fff;border:0;border-radius:10px;padding:10px 14px;font-size:14px}
 .tools{display:flex;gap:8px;flex-wrap:wrap;margin:8px 0}
</style></head><body>
<h1>💎 CrystalFS</h1>
<div class="bar">
  <select id="fs" onchange="go('/')"><option value="lfs">LittleFS</option><option value="sd">SD Card</option></select>
  <button onclick="up()">⬆ رفع</button>
  <button onclick="mkd()">📁 مجلد</button>
</div>
<div class="path" id="path">/</div>
<div id="list"></div>
<input type="file" id="file" style="display:none" onchange="doUp()">
<script>
let cur='/';
function fsv(){return document.getElementById('fs').value;}
async function go(p){cur=p;document.getElementById('path').textContent=p;
 let j=await(await fetch('/list?fs='+fsv()+'&path='+encodeURIComponent(p))).json();
 let h='';
 if(p!=='/'){let up=p.replace(/\/[^/]*\/?$/,'')||'/';h+=`<div class="li"><span class="ic">↩</span><span class="nm" onclick="go('${up}')">.. رجوع</span></div>`;}
 j.forEach(e=>{let fp=(p==='/'?'':p)+'/'+e.name;
  if(e.dir)h+=`<div class="li"><span class="ic">📁</span><span class="nm" onclick="go('${fp}')">${e.name}</span><span class="del" onclick="rm('${fp}',1)">🗑</span></div>`;
  else h+=`<div class="li"><span class="ic">📄</span><span class="nm">${e.name}</span><span class="sz">${e.size}B</span><a class="dl" href="/dl?fs=${fsv()}&path=${encodeURIComponent(fp)}">⬇</a><span class="del" onclick="rm('${fp}',0)">🗑</span></div>`;});
 document.getElementById('list').innerHTML=h||'<div class="path">فارغ</div>';}
function rm(p,d){if(!confirm('حذف '+p+'؟'))return;fetch('/rm?fs='+fsv()+'&path='+encodeURIComponent(p)).then(()=>go(cur));}
function mkd(){let n=prompt('اسم المجلد');if(!n)return;let fp=(cur==='/'?'':cur)+'/'+n;fetch('/mkdir?fs='+fsv()+'&path='+encodeURIComponent(fp)).then(()=>go(cur));}
function up(){document.getElementById('file').click();}
function doUp(){let f=document.getElementById('file').files[0];if(!f)return;
 let fd=new FormData();fd.append('f',f);
 fetch('/up?fs='+fsv()+'&path='+encodeURIComponent(cur),{method:'POST',body:fd}).then(()=>{alert('تم الرفع');go(cur);});}
go('/');
</script>
</body></html>
)HTML";

void handleRoot() { server.send_P(200, "text/html", PAGE); }

void handleList() {
  fs::FS* fs = pickFS(server.arg("fs"));
  if (!fs) { server.send(200, "application/json", "[]"); return; }
  String path = server.arg("path"); if (path == "") path = "/";
  File dir = fs->open(path);
  String j = "[";
  if (dir && dir.isDirectory()) {
    File f = dir.openNextFile();
    bool first = true;
    while (f) {
      String nm = String(f.name()); int sl = nm.lastIndexOf('/'); if (sl >= 0) nm = nm.substring(sl + 1);
      if (!first) j += ","; first = false;
      j += "{\"name\":\"" + nm + "\",\"dir\":" + (f.isDirectory() ? "true" : "false") + ",\"size\":" + String((uint32_t)f.size()) + "}";
      f = dir.openNextFile();
    }
  }
  j += "]";
  server.send(200, "application/json", j);
}
void handleDl() {
  fs::FS* fs = pickFS(server.arg("fs")); if (!fs) { server.send(404); return; }
  String path = server.arg("path");
  File f = fs->open(path, FILE_READ);
  if (!f || f.isDirectory()) { server.send(404, "text/plain", "not found"); return; }
  server.streamFile(f, mimeOf(path));
  f.close();
}
void handleRm() {
  fs::FS* fs = pickFS(server.arg("fs")); if (!fs) { server.send(404); return; }
  String path = server.arg("path");
  File f = fs->open(path);
  bool dir = f && f.isDirectory(); if (f) f.close();
  bool ok = dir ? fs->rmdir(path) : fs->remove(path);
  server.send(200, "text/plain", ok ? "ok" : "fail");
}
void handleMkdir() {
  fs::FS* fs = pickFS(server.arg("fs")); if (!fs) { server.send(404); return; }
  server.send(200, "text/plain", fs->mkdir(server.arg("path")) ? "ok" : "fail");
}
File upFile;
void handleUpload() {
  HTTPUpload& u = server.upload();
  fs::FS* fs = pickFS(server.arg("fs")); if (!fs) return;
  String base = server.arg("path"); if (base == "" ) base = "/";
  if (u.status == UPLOAD_FILE_START) {
    String full = (base == "/" ? "" : base) + "/" + u.filename;
    upFile = fs->open(full, FILE_WRITE);
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (upFile) upFile.write(u.buf, u.currentSize);
  } else if (u.status == UPLOAD_FILE_END) {
    if (upFile) upFile.close();
  }
}

// ---- screen status ----
void drawStatus() {
  lcd.fillScreen(lcd.color565(6, 10, 24));
  lcd.setTextColor(0x5CFF); lcd.setTextSize(3); lcd.setCursor(10, 14); lcd.print("CrystalFS");
  lcd.setTextSize(2); lcd.setTextColor(0xFFFF);
  int y = 64, dy = 30;
  lcd.setCursor(10, y); lcd.printf("Variant: %d", CYD_VARIANT); y += dy;
  lcd.setCursor(10, y); lcd.print("AP: " AP_SSID); y += dy;
  lcd.setCursor(10, y); lcd.print(WiFi.softAPIP().toString()); y += dy;
  lcd.setTextColor(sdOK ? 0x2FEC : 0xF800);
  lcd.setCursor(10, y); lcd.print(sdOK ? "SD: OK" : "SD: none"); y += dy;
  if (sdOK) { lcd.setTextColor(0x9CF); lcd.setCursor(10, y); lcd.printf("SD %lluMB", SD.cardSize() / (1024ULL * 1024ULL)); y += dy; }
  lcd.setTextColor(0x9CF); lcd.setCursor(10, y);
  lcd.printf("LFS %u/%uKB", (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024)); y += dy;
  lcd.setTextColor(0x8CA); lcd.setTextSize(1); lcd.setCursor(10, H - 16);
  lcd.print("open 192.168.4.1 in phone");
}

void setup() {
  lcd.init(); lcd.setRotation(0); lcd.setBrightness(200);
  W = lcd.width(); H = lcd.height();
  LittleFS.begin(true);
  sdSPI.begin(18, 19, 23, 5);
  sdOK = SD.begin(5, sdSPI);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  server.on("/", handleRoot);
  server.on("/list", handleList);
  server.on("/dl", handleDl);
  server.on("/rm", handleRm);
  server.on("/mkdir", handleMkdir);
  server.on("/up", HTTP_POST, []() { server.send(200, "text/plain", "ok"); }, handleUpload);
  server.begin();
  drawStatus();
}

unsigned long last = 0;
void loop() {
  server.handleClient();
  if (millis() - last > 5000) { last = millis(); drawStatus(); }
}

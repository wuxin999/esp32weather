#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#define LED 2

WebServer server(80);
Preferences prefs;

bool ledState = false;
bool isApMode = false;

String savedSsid = "";
String savedPassword = "";

String weatherDesc = "加载中...";
String weatherIcon = "🌤️";
String tempStr = "--";
String humidityStr = "--";
String windStr = "--";
String tempMaxStr = "--";
String tempMinStr = "--";

unsigned long lastWeatherFetch = 0;
const unsigned long WEATHER_INTERVAL = 30UL * 60 * 1000;

const char* WEATHER_URL = "http://api.open-meteo.com/v1/forecast?latitude=22.54&longitude=114.06&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m&daily=temperature_2m_max,temperature_2m_min&timezone=Asia%2FShanghai";

const char* AP_SSID = "ESP32-控制面板";
const char* AP_PASSWORD = "12345678";

struct WmoWeather {
  int code;
  const char* desc;
  const char* icon;
};

WmoWeather wmoMap[] = {
  {0, "晴", "☀️"},
  {1, "晴间多云", "🌤️"},
  {2, "多云", "⛅"},
  {3, "阴", "☁️"},
  {45, "雾", "🌫️"},
  {48, "雾凇", "🌫️"},
  {51, "毛毛雨", "🌦️"},
  {53, "小雨", "🌦️"},
  {55, "大雨", "🌧️"},
  {56, "冻毛毛雨", "🌦️"},
  {57, "冻雨", "🌧️"},
  {61, "小雨", "🌧️"},
  {63, "中雨", "🌧️"},
  {65, "大雨", "🌧️"},
  {66, "冻小雨", "🌧️"},
  {67, "冻大雨", "🌧️"},
  {71, "小雪", "🌨️"},
  {73, "中雪", "🌨️"},
  {75, "大雪", "🌨️"},
  {77, "雪粒", "🌨️"},
  {80, "小阵雨", "🌦️"},
  {81, "中阵雨", "🌧️"},
  {82, "强阵雨", "⛈️"},
  {85, "小阵雪", "🌨️"},
  {86, "大阵雪", "🌨️"},
  {95, "雷暴", "⛈️"},
  {96, "雷暴伴冰雹", "⛈️"},
  {99, "强雷暴伴冰雹", "⛈️"},
};

int wmoCount = sizeof(wmoMap) / sizeof(wmoMap[0]);

void lookupWeather(int code, String& desc, String& icon) {
  for (int i = 0; i < wmoCount; i++) {
    if (wmoMap[i].code == code) {
      desc = wmoMap[i].desc;
      icon = wmoMap[i].icon;
      return;
    }
  }
  desc = "未知";
  icon = "🌤️";
}

void loadWifiCreds() {
  prefs.begin("esp32ctrl", true);
  savedSsid = prefs.getString("ssid", "");
  savedPassword = prefs.getString("password", "");
  prefs.end();
  Serial.printf("已保存的SSID: '%s'\n", savedSsid.c_str());
}

void saveWifiCreds(const String& ssid, const String& password) {
  prefs.begin("esp32ctrl", false);
  prefs.putString("ssid", ssid);
  prefs.putString("password", password);
  prefs.end();
  Serial.println("WiFi凭据已保存");
}

bool connectWifi() {
  Serial.printf("正在连接WiFi '%s'...\n", savedSsid.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.begin(savedSsid.c_str(), savedPassword.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("✅ WiFi 已连接! IP: %s\n", WiFi.localIP().toString().c_str());
    return true;
  } else {
    Serial.println("❌ WiFi 连接超时");
    return false;
  }
}

void startApMode() {
  Serial.println("📡 启动AP配置模式...");
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  isApMode = true;
  Serial.printf("请连接 WiFi: '%s', 密码: '%s'\n", AP_SSID, AP_PASSWORD);
  Serial.println("然后在浏览器打开 http://192.168.4.1");
}

void fetchWeather() {
  if (isApMode) return;

  Serial.println("-------- 开始获取天气 --------");

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("错误: WiFi 未连接");
    weatherDesc = "WiFi 未连接";
    return;
  }

  HTTPClient http;
  http.begin(WEATHER_URL);
  http.setTimeout(15000);

  Serial.print("正在连接 Open-Meteo...");
  int httpCode = http.GET();
  Serial.printf(" HTTP 状态码: %d\n", httpCode);

  if (httpCode != 200) {
    Serial.printf("请求失败: %d\n", httpCode);
    http.end();
    weatherDesc = "请求失败";
    return;
  }

  String payload = http.getString();
  http.end();

  Serial.printf("收到数据长度: %d 字节\n", payload.length());

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload);

  if (err) {
    Serial.printf("JSON 解析失败: %s\n", err.c_str());
    weatherDesc = "解析失败";
    return;
  }

  Serial.println("JSON 解析成功");

  int code = doc["current"]["weather_code"] | -1;
  float temp = doc["current"]["temperature_2m"] | -999.0f;
  int humidity = doc["current"]["relative_humidity_2m"] | -1;
  float wind = doc["current"]["wind_speed_10m"] | -1.0f;

  String maxTemp = doc["daily"]["temperature_2m_max"][0].as<String>();
  String minTemp = doc["daily"]["temperature_2m_min"][0].as<String>();

  lookupWeather(code, weatherDesc, weatherIcon);

  char buf[16];
  snprintf(buf, sizeof(buf), "%.1f", temp);
  tempStr = String(buf);

  snprintf(buf, sizeof(buf), "%.0f", wind);
  windStr = String(buf);

  humidityStr = String(humidity);
  tempMaxStr = maxTemp;
  tempMinStr = minTemp;

  lastWeatherFetch = millis();

  Serial.printf("天气代码: %d -> %s %s\n", code, weatherIcon.c_str(), weatherDesc.c_str());
  Serial.printf("温度: %s°C, 湿度: %s%%, 风速: %s km/h\n",
    tempStr.c_str(), humidityStr.c_str(), windStr.c_str());
  Serial.printf("今天: %s°C ~ %s°C\n", tempMinStr.c_str(), tempMaxStr.c_str());
  Serial.println("-------- 天气获取完成 --------");
}

String getWifiConfigHtml(String errorMsg = "") {
  String html = "<!DOCTYPE html><html><head><meta charset='utf-8'>";
  html += "<meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>ESP32 WiFi 配置</title>";
  html += "<style>";
  html += "body{font-family:'Segoe UI',Arial,sans-serif;margin:0;padding:20px;";
  html += "background:linear-gradient(135deg,#667eea 0%,#764ba2 100%);min-height:100vh;";
  html += "display:flex;align-items:center;justify-content:center;color:#333}";
  html += ".card{background:white;border-radius:20px;padding:30px;max-width:400px;width:100%;";
  html += "box-shadow:0 8px 24px rgba(0,0,0,0.15)}";
  html += "h1{margin:0 0 5px 0;font-size:24px;color:#444;text-align:center}";
  html += "p.subtitle{margin:0 0 25px 0;color:#999;text-align:center;font-size:14px}";
  html += ".form-group{margin-bottom:15px}";
  html += "label{display:block;margin-bottom:5px;font-size:14px;color:#666}";
  html += "input[type=text],input[type=password]{width:100%;padding:12px;border:2px solid #e0e0e0;";
  html += "border-radius:10px;font-size:16px;box-sizing:border-box;transition:border-color 0.2s}";
  html += "input[type=text]:focus,input[type=password]:focus{outline:none;border-color:#667eea}";
  html += "button{width:100%;padding:14px;background:linear-gradient(135deg,#667eea,#764ba2);";
  html += "color:white;border:none;border-radius:10px;font-size:16px;cursor:pointer;font-weight:bold;";
  html += "margin-top:10px;transition:transform 0.15s}";
  html += "button:active{transform:scale(0.98)}";
  html += ".error{background:#fee;border:1px solid #fcc;color:#c00;padding:10px;";
  html += "border-radius:8px;margin-bottom:15px;font-size:14px}";
  html += ".info{background:#e8f4fd;border:1px solid #bee5eb;color:#0c5460;padding:10px;";
  html += "border-radius:8px;margin-bottom:15px;font-size:13px;text-align:center}";
  html += "</style></head><body>";
  html += "<div class='card'>";
  html += "<h1>📶 WiFi 配置</h1>";
  html += "<p class='subtitle'>ESP32 控制面板</p>";

  if (errorMsg.length() > 0) {
    html += "<div class='error'>" + errorMsg + "</div>";
  }

  html += "<div class='info'>🔐 AP模式 · 连接密码: <b>" + String(AP_PASSWORD) + "</b></div>";

  html += "<form method='POST' action='/savewifi'>";
  html += "<div class='form-group'>";
  html += "<label>WiFi 名称 (SSID)</label>";
  html += "<input type='text' name='ssid' required placeholder='例如: MyWiFi' autocomplete='off'>";
  html += "</div>";
  html += "<div class='form-group'>";
  html += "<label>WiFi 密码</label>";
  html += "<input type='password' name='password' placeholder='WiFi密码'>";
  html += "</div>";
  html += "<button type='submit'>保存并连接</button>";
  html += "</form>";
  html += "</div></body></html>";
  return html;
}

void handleApRoot() {
  server.send(200, "text/html", getWifiConfigHtml());
}

void handleSaveWifi() {
  String ssid = server.arg("ssid");
  String password = server.arg("password");

  ssid.trim();

  if (ssid.length() == 0) {
    server.send(200, "text/html", getWifiConfigHtml("❌ WiFi 名称不能为空"));
    return;
  }

  Serial.printf("收到WiFi配置: SSID=%s\n", ssid.c_str());

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) {
    delay(300);
  }

  if (WiFi.status() == WL_CONNECTED) {
    saveWifiCreds(ssid, password);
    server.send(200, "text/html",
      "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<style>body{font-family:'Segoe UI',Arial,sans-serif;margin:0;padding:40px;"
      "background:linear-gradient(135deg,#43e97b,#38f9d7);min-height:100vh;display:flex;"
      "align-items:center;justify-content:center;color:#333}"
      ".card{background:white;border-radius:20px;padding:40px;text-align:center;"
      "box-shadow:0 8px 24px rgba(0,0,0,0.15);max-width:360px}"
      "h1{margin:0 0 10px 0;font-size:22px;color:#333}"
      "p{color:#666;font-size:15px;line-height:1.6}"
      ".ip{font-size:18px;font-weight:bold;color:#43e97b;margin:10px 0}"
      "</style></head><body><div class='card'>"
      "<h1>✅ 连接成功!</h1>"
      "<p>ESP32 已连接到 <b>" + ssid + "</b></p>"
      "<p class='ip'>IP地址: " + WiFi.localIP().toString() + "</p>"
      "<p>请用手机/电脑连接同一个WiFi<br>然后访问上面的IP地址</p>"
      "<p style='color:#999;font-size:12px;margin-top:20px'>ESP32 将自动重启...</p>"
      "</div></body></html>");
    delay(2000);
    Serial.println("WiFi配置成功, 重启中...");
    ESP.restart();
  } else {
    WiFi.softAP(AP_SSID, AP_PASSWORD);
    server.send(200, "text/html", getWifiConfigHtml("❌ 连接失败，请检查WiFi名称和密码"));
  }
}

String getMainHtml() {
  String html = "<!DOCTYPE html><html><head><meta charset='utf-8'>";
  html += "<meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>ESP32 控制面板</title>";
  html += "<style>";
  html += "body{font-family:'Segoe UI',Arial,sans-serif;margin:0;padding:20px;";
  html += "background:linear-gradient(135deg,#667eea 0%,#764ba2 100%);min-height:100vh;color:#333}";
  html += ".container{max-width:480px;margin:0 auto}";
  html += ".card{background:white;border-radius:20px;padding:25px;margin-bottom:20px;";
  html += "box-shadow:0 8px 24px rgba(0,0,0,0.15)}";
  html += "h2{font-size:18px;margin:0 0 15px 0;color:#666;text-align:center}";
  html += ".btn{display:inline-block;padding:15px 30px;font-size:18px;margin:8px;";
  html += "border:none;border-radius:12px;cursor:pointer;color:white;text-decoration:none;";
  html += "font-weight:bold;transition:transform 0.15s}";
  html += ".btn:active{transform:scale(0.95)}";
  html += ".btn-on{background:linear-gradient(135deg,#43e97b,#38f9d7)}";
  html += ".btn-off{background:linear-gradient(135deg,#fa709a,#fee140)}";
  html += ".status{text-align:center;margin-top:15px;font-size:16px;color:#888}";
  html += ".led-dot{display:inline-block;width:12px;height:12px;border-radius:50%;";
  html += "margin-right:6px;vertical-align:middle}";
  html += ".led-on{background:#43e97b;box-shadow:0 0 10px #43e97b}";
  html += ".led-off{background:#ddd}";
  html += ".weather{text-align:center}";
  html += ".weather-icon{font-size:64px;margin:10px 0}";
  html += ".weather-desc{font-size:18px;color:#555;margin:5px 0}";
  html += ".weather-temp{font-size:48px;font-weight:bold;color:#333;margin:5px 0}";
  html += ".weather-detail{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:15px}";
  html += ".detail-item{background:#f8f9fa;border-radius:10px;padding:10px}";
  html += ".detail-label{font-size:12px;color:#999}";
  html += ".detail-value{font-size:16px;font-weight:bold;color:#333}";
  html += ".refresh-btn{display:block;margin-top:15px;text-align:center;font-size:14px;color:#666;";
  html += "text-decoration:none}";
  html += ".footer{text-align:center;margin-top:20px;font-size:12px;color:rgba(255,255,255,0.6)}";
  html += ".footer a{color:rgba(255,255,255,0.8);text-decoration:underline}";
  html += "</style></head><body><div class='container'>";

  html += "<div class='card'>";
  html += "<h2>💡 LED 控制</h2>";
  html += "<div style='text-align:center'>";
  html += "<a class='btn btn-on' href='/LEDON'>打开 LED</a>";
  html += "<a class='btn btn-off' href='/LEDOFF'>关闭 LED</a>";
  html += "</div>";
  html += "<div class='status'><span class='led-dot " + String(ledState ? "led-on" : "led-off") + "'></span>";
  html += "当前: " + String(ledState ? "已打开" : "已关闭") + "</div>";
  html += "</div>";

  html += "<div class='card'>";
  html += "<h2>🌤️ 深圳天气</h2>";
  html += "<div class='weather'>";
  html += "<div class='weather-icon'>" + weatherIcon + "</div>";
  html += "<div class='weather-desc'>" + weatherDesc + "</div>";
  html += "<div class='weather-temp'>" + tempStr + "°C</div>";
  html += "</div>";
  html += "<div class='weather-detail'>";
  html += "<div class='detail-item'><div class='detail-label'>湿度</div><div class='detail-value'>" + humidityStr + "%</div></div>";
  html += "<div class='detail-item'><div class='detail-label'>风速</div><div class='detail-value'>" + windStr + " km/h</div></div>";
  html += "<div class='detail-item'><div class='detail-label'>最高温</div><div class='detail-value'>" + tempMaxStr + "°C</div></div>";
  html += "<div class='detail-item'><div class='detail-label'>最低温</div><div class='detail-value'>" + tempMinStr + "°C</div></div>";
  html += "</div>";
  html += "<a class='refresh-btn' href='/REFRESH'>🔄 点击刷新天气</a>";
  html += "</div>";

  html += "<div class='footer'><a href='/resetwifi'>🔧 重新配置WiFi</a></div>";
  html += "</div></body></html>";
  return html;
}

void handleRoot() {
  server.send(200, "text/html", getMainHtml());
}

void handleLedOn() {
  digitalWrite(LED, HIGH);
  ledState = true;
  Serial.println("LED turned ON");
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

void handleLedOff() {
  digitalWrite(LED, LOW);
  ledState = false;
  Serial.println("LED turned OFF");
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

void handleRefresh() {
  Serial.println("用户手动刷新天气...");
  fetchWeather();
  server.sendHeader("Location", "/");
  server.send(302, "text/plain", "");
}

void handleCmd() {
  if (server.hasArg("plain")) {
    String cmd = server.arg("plain");
    cmd.trim();
    cmd.toUpperCase();

    if (cmd == "LEDON") {
      digitalWrite(LED, HIGH);
      ledState = true;
      server.send(200, "text/plain", "OK: LED is ON");
    } else if (cmd == "LEDOFF") {
      digitalWrite(LED, LOW);
      ledState = false;
      server.send(200, "text/plain", "OK: LED is OFF");
    } else {
      server.send(400, "text/plain", "Unknown command");
    }
  } else {
    server.send(400, "text/plain", "No command received");
  }
}

void handleStatus() {
  String status = ledState ? "ON" : "OFF";
  server.send(200, "text/plain", status);
}

void handleResetWifi() {
  prefs.begin("esp32ctrl", false);
  prefs.clear();
  prefs.end();
  Serial.println("WiFi凭据已清除, 重启进入配置模式...");
  server.send(200, "text/html",
    "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>body{font-family:'Segoe UI',Arial,sans-serif;margin:0;padding:40px;"
    "background:linear-gradient(135deg,#fa709a,#fee140);min-height:100vh;display:flex;"
    "align-items:center;justify-content:center;color:#333}"
    ".card{background:white;border-radius:20px;padding:30px;text-align:center;"
    "box-shadow:0 8px 24px rgba(0,0,0,0.15);max-width:340px}"
    "h1{margin:0 0 10px 0;font-size:20px;color:#333}"
    "p{color:#666;font-size:14px;line-height:1.6}"
    "</style></head><body><div class='card'>"
    "<h1>🔧 WiFi 已重置</h1>"
    "<p>ESP32 将重启并进入配置模式<br>"
    "请连接热点 <b>ESP32-控制面板</b><br>"
    "密码 <b>12345678</b></p>"
    "</div></body></html>");
  delay(1500);
  ESP.restart();
}

void handleNotFound() {
  server.send(404, "text/plain", "Not Found");
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.setDebugOutput(true);

  pinMode(LED, OUTPUT);
  digitalWrite(LED, LOW);

  Serial.println("\n==================================");
  Serial.println("  ESP32 LED + Weather 启动中...");
  Serial.println("==================================\n");

  loadWifiCreds();

  if (savedSsid.length() > 0) {
    if (connectWifi()) {
      isApMode = false;
    } else {
      Serial.println("连接失败, 进入AP配置模式");
      startApMode();
    }
  } else {
    Serial.println("未找到保存的WiFi, 进入AP配置模式");
    startApMode();
  }

  if (!isApMode) {
    fetchWeather();

    server.on("/", handleRoot);
    server.on("/LEDON", HTTP_GET, handleLedOn);
    server.on("/LEDOFF", HTTP_GET, handleLedOff);
    server.on("/REFRESH", HTTP_GET, handleRefresh);
    server.on("/cmd", HTTP_POST, handleCmd);
    server.on("/status", HTTP_GET, handleStatus);
    server.on("/resetwifi", HTTP_GET, handleResetWifi);
    server.onNotFound(handleNotFound);

    server.begin();
    Serial.println("🌐 HTTP 服务器已启动 (端口 80)");
    Serial.println("📱 访问: http://" + WiFi.localIP().toString());
  } else {
    server.on("/", handleApRoot);
    server.on("/savewifi", HTTP_POST, handleSaveWifi);
    server.onNotFound(handleNotFound);

    server.begin();
    Serial.println("🌐 AP配置服务器已启动");
    Serial.println("📱 访问: http://192.168.4.1");
  }
}

void loop() {
  server.handleClient();

  if (!isApMode && WiFi.status() == WL_CONNECTED) {
    if (millis() - lastWeatherFetch >= WEATHER_INTERVAL) {
      fetchWeather();
    }
  }
}
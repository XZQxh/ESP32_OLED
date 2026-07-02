#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <U8g2lib.h>
#include <Wire.h>
#include "time.h"
#include "ArduinoUZlib.h"
#define BUTTON_PIN 15
int currentPage = 0;           // 当前页面索引：0-时钟天气页，1-空气质量与车机页（举例）
const int totalPages = 2;      // 总共有多少个页面

// 初始化 1.3寸 SH1106 OLED 屏幕 (SDA=21, SCL=22)
U8G2_SH1106_128X64_NONAME_1_HW_I2C u8g2(U8G2_R0, /* reset=*/ U8X8_PIN_NONE, /* clock=*/ 22, /* data=*/ 21);

// 🌐 1. 【填写你的 Wi-Fi 信息】
const char* ssid     = "QHome";
const char* password = "xqzpscg874";

// 🌤️ 2. 【填写和风天气信息】
const char* weatherKey = "3bc6b7f01e83424d9fe0c6fb6e8eef69"; // 替换为你的实际 API KEY
const char* location   = "101020100";     // 推荐直接用城市ID，上海是 101020100，北京是 101010100

// 全局变量
String weather_text = "Wait..";
String weather_temp = "--";
String feels_like; // 体感温度
String humidity;  // 湿度
int air_aqi = 0;       // 存放 AQI 数字
String air_cat = "--"; // 存放 "优"、"良"
float air_pm25 = 0;      // 存放 PM2.5 浓度
unsigned long lastOLEDRefresh = 0;

// 按键消抖相关变量
bool lastBtnState = HIGH;      // 上一次的按键状态（默认高电平）
unsigned long lastDebounceTime = 0;
unsigned long debounceDelay = 50; // 消抖等待 50 毫秒
bool btnStableState = HIGH;     // 去抖后的稳定按键状态

// NTP 服务器
const char* ntpServer = "ntp.aliyun.com";
const long  gmtOffset_sec = 8 * 3600;
const int   daylightOffset_sec = 0;

unsigned long lastWeatherCheck = 0;
const unsigned long weatherInterval = 15 * 60 * 1000; // 15分钟更新一次


void getWeatherData() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    String url = "https://pc5ctwuk4w.re.qweatherapi.com/v7/weather/now?location="+String(location);
    String grid_url = "https://pc5ctwuk4w.re.qweatherapi.com/v7/grid-weather/now?location=121.65,31.27";
    
    http.begin(url);
    http.addHeader("X-QW-Api-Key", weatherKey);
    http.addHeader("Accept-Encoding", "gzip"); 
    
    int httpCode = http.GET(); 
    
    if (httpCode == HTTP_CODE_OK) {
      WiFiClient *stream = http.getStreamPtr();
      size_t size_avail = stream->available();
      uint8_t buffer[1024];
      size_t size_in = stream->readBytes(buffer, size_avail);
      
      
      uint8_t *outbuf = (uint8_t *)malloc(sizeof(uint8_t) * 2048);
      uint32_t sizeout = 0;
      if(ArduinoUZlib::decompress(buffer, size_in, outbuf, sizeout))
      {
        Serial.println("outbuff");
        Serial.println(sizeout);
        Serial.write(outbuf, sizeout);
      }
      DynamicJsonDocument doc(1024);

      // 🛠️ 核心修正：显式传入长度，ArduinoJson 就会精准地只解析这部分内存
      DeserializationError error = deserializeJson(doc, outbuf, sizeout);

      if (!error) {
          // 后面就可以愉快地提取你想要的隐藏数据了：
          weather_text = doc["now"]["text"].as<String>();
          weather_temp = doc["now"]["temp"].as<String>();
          feels_like   = doc["now"]["feelsLike"].as<String>(); // 体感温度
          humidity     = doc["now"]["humidity"].as<String>();  // 湿度
          
      } 
      
      free(outbuf);
    }

    http.end();
  }
  }


void getAQI() { 
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    String url = "https://pc5ctwuk4w.re.qweatherapi.com/airquality/v1/current/31/121";
    
    http.begin(url);
    http.addHeader("X-QW-Api-Key", weatherKey);
    http.addHeader("Accept-Encoding", "gzip"); 
    int httpCode = http.GET(); 
    
    if (httpCode == HTTP_CODE_OK) {
      WiFiClient *stream = http.getStreamPtr();
      size_t size_avail = stream->available();
      uint8_t buffer[1024];
      size_t size_in = stream->readBytes(buffer, size_avail);
      
      
      uint8_t *outbuf = (uint8_t *)malloc(sizeof(uint8_t) * 2048);
      uint32_t sizeout = 0;
      if(ArduinoUZlib::decompress(buffer, size_in, outbuf, sizeout))
      {
        Serial.println("outbuff");
        Serial.println(sizeout);
        Serial.write(outbuf, sizeout);
      }

      DynamicJsonDocument doc(2048);

      // 🛠️ 核心修正：显式传入长度，ArduinoJson 就会精准地只解析这部分内存
      DeserializationError error = deserializeJson(doc, outbuf, sizeout);
      Serial.println("测试1");
      if (!error) {
          // 后面就可以愉快地提取你想要的隐藏数据了：
          Serial.println("测试2");
          air_aqi = doc["indexes"][0]["aqi"].as<int>();             
          air_cat = doc["indexes"][0]["category"].as<String>();
          air_pm25 = doc["pollutants"][0]["concentration"]["value"].as<float>(); 

          
      } 
      free(outbuf);
    }
    http.end();
  }
}
void setup() {
  Serial.begin(9600);
  u8g2.begin();

  // 连网提示
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    u8g2.firstPage();
    do {
      u8g2.setFont(u8g2_font_6x10_tf);
      u8g2.drawStr(15, 35, "Connecting WiFi...");
    } while (u8g2.nextPage());
    delay(500);
  }
  Serial.println("WiFi Connected!");

  // 配置网络时间
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  
  // 开机立刻获取一次天气
  getWeatherData();
  getAQI();
  lastWeatherCheck = millis();
}



void loop() {
  unsigned long currentMillis = millis();

  // =================【策略 1：定时网络同步天气】=================
  // 这部分你写得很好，继续保持！
  if (currentMillis - lastWeatherCheck > weatherInterval) {
    getWeatherData();
    delay(1000);
    getAQI();
    lastWeatherCheck = currentMillis; // 建议用当前的 currentMillis 更新，更精准
  }

// =================【2. 核心按键状态机（请完全复制这段）】=================
  int reading = digitalRead(BUTTON_PIN);
  if (reading != lastBtnState) {
    lastDebounceTime = currentMillis;
  }
  if ((currentMillis - lastDebounceTime) > debounceDelay) {
    if (reading == LOW && btnStableState == HIGH) {
      currentPage++;
      Serial.println("Button pressed!");
      if (currentPage >= totalPages) {
        currentPage = 0;
      }
    }
    btnStableState = reading;
  }
  lastBtnState = reading;


  // =================【策略 2：严格的 1 秒截断刷新（丝滑核心）】=================
  // 丢弃 delay(500)，只有当时间过去整整 1000 毫秒时，才允许进入刷屏逻辑
  if (currentMillis - lastOLEDRefresh >= 1000) {
    lastOLEDRefresh = currentMillis; // 锁定当前刷新时间戳

    struct tm timeinfo;
    char timeStr[9] = "00:00:00";
    char dateStr[12] = "2026-00-00";
    char weekStr[10] = "Sun";

    // 此时 getLocalTime 读取的是本地 RTC 晶振，0延时
    if (getLocalTime(&timeinfo)) {
      strftime(timeStr, sizeof(timeStr), "%H:%M:%S", &timeinfo);
      strftime(dateStr, sizeof(dateStr), "%Y-%m-%d", &timeinfo);
      strftime(weekStr, sizeof(weekStr), "%a", &timeinfo);
    }
  //currentPage = 1;
    // 执行 OLED 画面渲染（1秒只进来严格执行1次）
    u8g2.firstPage();
    do {
      if (currentPage == 0) {
      // ----------------【第一行：日期与星期】----------------
      u8g2.setFont(u8g2_font_6x10_tf); 
      String fullDate = String(dateStr) + "  " + String(weekStr);
      u8g2.drawStr(0, 11, fullDate.c_str());
      
      u8g2.drawHLine(0, 14, 126); // 上分割线

      // ----------------【中间层：时间 VS 温度】----------------
      // 左侧：显示时间
      u8g2.setFont(u8g2_font_t0_22b_tf); 
      u8g2.drawStr(0, 35, timeStr); 

      // 右侧：显示温度（这里涉及 °C 符号）
      // 💡 优化提示：既然用了 wqy12 中文字体，直接画 "\xb0C" 就能出漂亮的 °C 符号
      u8g2.setFont(u8g2_font_wqy12_t_gb2312);
      String TempStr = "  "+weather_temp + "°C";  
      u8g2.drawUTF8(85, 33, TempStr.c_str()); // 统一用 drawUTF8 避免特殊符号乱码

      u8g2.drawHLine(0, 44, 126); // 下分割线

      // ----------------【底端行：天气状况与湿度】----------------
      u8g2.enableUTF8Print(); 
      u8g2.setFont(u8g2_font_wqy12_t_gb2312); 
      
      // 底部左侧：绘制中文天气
      u8g2.drawUTF8(0, 58, weather_text.c_str()); 
      
      // 底部右侧：绘制汉字“湿度”与百分比数值
      u8g2.drawUTF8(75, 58, "湿度:");
      String humiShow = humidity + "%";
      u8g2.drawUTF8(105, 58, humiShow.c_str());
      }
      else if(currentPage == 1){
        u8g2.enableUTF8Print();
        u8g2.setFont(u8g2_font_wqy12_t_gb2312);
        String aqiShow = "空气质量: " + String(air_aqi);
        u8g2.drawUTF8(0, 10, aqiShow.c_str());
        String catShow = String(air_cat);
        u8g2.drawUTF8(0, 27, catShow.c_str());
        String pm25Show = "PM2.5: " + String(air_pm25);
        u8g2.drawUTF8(0, 44, pm25Show.c_str());

      }
    } while (u8g2.nextPage());
  }
  
  // ⚠️ 注意：这里千万不要再加任何 delay 了！
  // 让 loop 以微秒级的速度疯狂空转，去频繁试探有没有到下一个 1000 毫秒。
}
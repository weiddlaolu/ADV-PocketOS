#pragma once
#include <Arduino.h>

namespace AppTime    { void enter(); bool loop(); }
namespace AppMusic   { void enter(); bool loop(); }
namespace AppWifi    { void enter(); bool loop(); }
namespace AppIr      { void enter(); bool loop(); }
namespace AppIChing  { void enter(); bool loop(); }
namespace AppGames   { void enter(); bool loop(); }
namespace AppWeather { void enter(); bool loop(); }
namespace AppChat    { void enter(); bool loop(); }
namespace AppFiles   { void enter(); bool loop(); }
namespace AppSettings{ void enter(); bool loop(); }
namespace AppNews    { void enter(); bool loop(); }
namespace AppStock   { void enter(); bool loop(); }
namespace AppStepSafe{ void enter(); bool loop(); }

struct AppDef {
  const char* name;
  uint8_t     icon;
  void      (*enter)();
  bool      (*loop)();
};

extern const AppDef APPS[];
extern const uint8_t APP_COUNT_N;

// 公共小工具
void  uiWaitMs(uint32_t ms);          // 带刷新的延时
bool  sdReady();
// 简易文本输入框，返回 true 表示确认，false 表示取消
bool  uiInputText(const char* title, const char* hint, String& out, int maxLen);

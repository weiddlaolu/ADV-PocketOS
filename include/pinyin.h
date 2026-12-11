#pragma once
#include <stdint.h>

#define PY_CAND_MAX 4

typedef struct {
  uint8_t  cnt;                       // 本页候选数
  uint16_t total;                     // 该拼音总字数（翻页用）
  char     list[PY_CAND_MAX][4];      // UTF-8 汉字，3 字节 + 0
} PinyinResult;

void pinyin_search(const char *py, int page, PinyinResult *out);

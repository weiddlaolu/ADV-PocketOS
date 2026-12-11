#include "pinyin.h"
#include "pinyin_data.h"
#include <string.h>

// GB2312 全字库（9185 条 拼音→汉字），支持前缀匹配与翻页
static int syl_lower(const char *py) {
  int lo = 0, hi = (int)PY_SYL_N - 1, ans = (int)PY_SYL_N;
  while (lo <= hi) {
    int m = (lo + hi) >> 1;
    if (strcmp(PY_SYL[m], py) >= 0) { ans = m; hi = m - 1; } else lo = m + 1;
  }
  return ans;
}

static int ent_lower(int syl) {
  int lo = 0, hi = (int)PY_ENT_N - 1, ans = (int)PY_ENT_N;
  while (lo <= hi) {
    int m = (lo + hi) >> 1;
    if ((int)PY_ENT[m].syl >= syl) { ans = m; hi = m - 1; } else lo = m + 1;
  }
  return ans;
}

void pinyin_search(const char *py, int page, PinyinResult *out) {
  out->cnt = 0; out->total = 0;
  if (!py || !*py) return;
  size_t len = strlen(py);
  int skip = (page > 0) ? page * PY_CAND_MAX : 0;
  int seen = 0;
  for (int i = syl_lower(py); i < (int)PY_SYL_N && strncmp(PY_SYL[i], py, len) == 0; ++i) {
    for (int k = ent_lower(i); k < (int)PY_ENT_N && (int)PY_ENT[k].syl == i; ++k) {
      if (seen++ >= skip && out->cnt < PY_CAND_MAX) {
        memcpy(out->list[out->cnt], PY_ENT[k].u, 3);
        out->list[out->cnt][3] = 0;
        out->cnt++;
      }
      out->total++;
    }
  }
}

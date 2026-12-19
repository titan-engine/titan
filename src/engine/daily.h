#ifndef TITAN_DAILY_H
#define TITAN_DAILY_H

#include <stdint.h>
#include <string.h>
#include <time.h>

// UTC only. Resolve once before creating the game, never during a step.
static inline uint32_t daily_utc(time_t now) {
  struct tm utc;
  if (now == (time_t)-1 || !gmtime_r(&now, &utc))
    return 0;
  if (utc.tm_year < 1-1900 || utc.tm_year > 9999-1900)
    return 0;
  return (utc.tm_year + 1900)*10000 + (utc.tm_mon + 1)*100 + utc.tm_mday;
}

// Parse the exact shared form without locale, timezone or time_t range limits.
static inline uint32_t daily_parse(const char *text) {
  if (strlen(text) != 10 || text[4] != '-' || text[7] != '-')
    return 0;
  uint32_t date = 0;
  for (int i = 0; i < 10; i++) {
    if (i == 4 || i == 7)
      continue;
    if (text[i] < '0' || text[i] > '9')
      return 0;
    date = date*10 + (text[i] - '0');
  }
  unsigned year = date/10000, month = date/100%100, day = date%100;
  if (!year || !month || month > 12 || !day)
    return 0;
  static const unsigned days[] = {0,31,28,31,30,31,30,31,31,30,31,30,31};
  int leap = year%4 == 0 && (year%100 != 0 || year%400 == 0);
  return day <= days[month] + (month == 2 && leap) ? date : 0;
}

#endif

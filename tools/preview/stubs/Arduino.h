// Host stub: the minimum that Adafruit GFX needs.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "pgmspace.h"
#include "Print.h"
typedef bool boolean;
#define radians(deg) ((deg) * 0.017453292519943295)
class __FlashStringHelper;
class String
{
public:
  String(const char *s = "") : s_(s) {}
  const char *c_str() const { return s_; }
  unsigned int length() const { return (unsigned int)strlen(s_); }

private:
  const char *s_;
};

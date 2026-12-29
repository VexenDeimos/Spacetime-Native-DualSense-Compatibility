#pragma once
#include "Controls.h"
namespace spacetime {
void message(const char* fmt, ...);
Sample sample();
void requestUsbLamp(unsigned value);
bool startReader();
}

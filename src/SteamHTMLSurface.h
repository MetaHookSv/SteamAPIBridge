#pragma once
#include "Platform.h"
namespace html
{
platform::Module Runtime();
void*            FindSurface();
bool             Dispatching();
bool             Stopping();
void             Retire();
void             Shutdown();
} // namespace html

#pragma once
#include <iostream>
#include <sstream>
#define RUNTIME_ERROR(x) do { std::ostringstream s_; s_ << x; std::cerr << s_.str(); } while(0)

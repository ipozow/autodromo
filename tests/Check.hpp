#pragma once
#include <cstdio>
#include <cstdlib>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%s:%d failed: %s\n", __FILE__, __LINE__, #expr); std::exit(1); } } while(false)

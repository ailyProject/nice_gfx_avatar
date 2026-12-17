#pragma once
#include <stdint.h>
struct Blob { const uint8_t *data; unsigned length; };
extern const Blob scenes[3];
extern const uint8_t * const labels[5];

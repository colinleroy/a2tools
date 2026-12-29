/*
   QKTK (QuickTake 100) decoding algorithm
   Copyright 2023, Colin Leroy-Mira <colin@colino.net>

   Heavily based on dcraw.c -- Dave Coffin's raw photo decoder
   Copyright 1997-2018 by Dave Coffin, dcoffin a cybercom o net

   Welcome to pointer arithmetic hell - you can refer to dcraw's
   quicktake_100_load_raw() is you prefer array hell
 */

/* Handle pic by horizontal bands for memory constraints reasons.
 * Bands need to be a multiple of 4px high for compression reasons
 * on QT 150/200 pictures,
 * and a multiple of 5px for nearest-neighbor scaling reasons.
 * (480 => 192 = *0.4, 240 => 192 = *0.8)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include "progress_bar.h"
#include "../qt-conv.h"

/* Shared with qt-conv.c */
char decoder_name[] = "TIFF";

uint8 cache[CACHE_SIZE];
uint8 *cache_start = cache;

uint8 raw_image[BAND_HEIGHT * RAW_WIDTH];

/* Pointer arithmetic helpers */
static uint16 pgbar_state;

uint8 qt_load_raw(uint16 top)
{
  uint16 out;
  for (out = 0; out < BAND_HEIGHT*RAW_WIDTH; out++) {
    raw_image[out] = *cur_cache_ptr;
    cur_cache_ptr+=3;
    if (cur_cache_ptr >= cache_end) {
      read(ifd, cur_cache_ptr = cache, CACHE_SIZE);
    }
  }
  return 0;
}

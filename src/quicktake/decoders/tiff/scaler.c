/*
 * Quicktake for Apple II - scaler
 * Copyright 2023, Colin Leroy-Mira <colin@colino.net>
 *
 * Scaler code - builds scales tables both column and rows at start,
 * picks pixels from 8bpp buffer according to scaling, and writes
 * them out to output file.
 * Handles picture by horizontal bands for memory constraints reasons.
 * Bands need to be a multiple of 4px high for file format reasons
 * on QT 150 and 200 pictures.
 * Bands also needs to a multiple of 5px for scaling reasons.
 * (480 => 192 = *0.4, 240 => 192 = *0.8)
 *
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

#include "hgr.h"
#include "extrazp.h"
#include "clrzone.h"
#include "../qt-conv.h"
#include "platform.h"
#include "path_helper.h"
#include "progress_bar.h"
#include "check_floppy.h"
#include "a2_features.h"

#define BPP 3

#ifdef __CC65__
  #pragma static-locals(push, on)
#endif

#ifndef __CC65__
extern uint16 histogram[256] = {0};
#else
extern uint8 histogram_low[256] = {0};
extern uint8 histogram_high[256] = {0};
#endif

uint16 crop_start_x, crop_start_y, crop_end_x, crop_end_y;
uint16 effective_width;

extern int ifd;
extern int ofd;
void reload_menu(const char *filename);

uint8 row, col;
uint16 xoff, prev_xoff;
unsigned char *offset;
uint8 scaling_factor;

uint8 orig_x_offset[256];
uint8 special_x_orig_offset[256];

void __fastcall__ build_scale_table(const char *ofname) {
  effective_width = 321; /* Make sure we can't crop */
  switch (width) {
    case 640:  scaling_factor = 80; break;
    case 1024: scaling_factor = 50; break;
    case 1280: scaling_factor = 40; break;
    case 1600: scaling_factor = 32; break;
    case 2048: scaling_factor = 25; break;

    default:
      cputs("Unsupported width.\r\n");
      cgetc();
      reload_menu(ofname);
      break;
  }

  col = 0;
  prev_xoff = 0;
  do {
    /* X cropping is handled in orig_y table */
    xoff = ((col*200) / scaling_factor) * BPP;
    printf("col %d xoff %u\n", col, xoff);
    if ((prev_xoff >> 8) != (xoff >> 8)) {
      orig_x_offset[col] = 0;
      special_x_orig_offset[col] = (uint8)xoff;
    } else {
      orig_x_offset[col] = (uint8)xoff;
    }
    prev_xoff = xoff;
    col++;
  } while (col); /* FILE_WIDTH == 256 */
}

void __fastcall__ write_raw(uint16 h)
{
  write(ofd, raw_image, 256*BAND_HEIGHT*192UL/480);
}

#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include "../qt-conv.h"

#define BPP 3

#define EXIF_ENTRY_SIZE 12

#ifndef __CC65__
#define READ32(value, offset) do { value = ((cache[offset+3]<<24)|(cache[offset+2]<<16)|(cache[offset+1]<<8)|(cache[offset])); } while (0)
#define READ16(value, offset) do { value = ((cache[offset+1]<<8)|(cache[offset])); } while (0)
#else
#define READ32(value, offset) do {                \
  ((unsigned char *)&value)[0] = cache[offset+0]; \
  ((unsigned char *)&value)[1] = cache[offset+1]; \
  ((unsigned char *)&value)[2] = cache[offset+2]; \
  ((unsigned char *)&value)[3] = cache[offset+3]; \
} while (0)

#define READ16(value, offset) do {                \
  ((unsigned char *)&value)[0] = cache[offset+0]; \
  ((unsigned char *)&value)[1] = cache[offset+1]; \
} while (0)
#endif

static uint16 data_offset;
extern uint16 read_size;
extern uint16 skip_sequence[4];

static void tiff_get_parameters(void) {
  uint32 ifd_offset;
  uint16 num_entries;
  uint16 cur_entry;
  uint8 found_subifd = 0;
  uint8 found_width = 0, found_height = 0;

  /* Default values */
  width = 0;
  height = 0;

  READ32(ifd_offset, 4);
  READ16(num_entries, 8);

  printf("IFD 0x%04X entries 0x%04X\n", ifd_offset, num_entries);

  for (cur_entry = 0; cur_entry < num_entries; cur_entry++) {
    uint16 entry_offset = ifd_offset + sizeof(num_entries) + (EXIF_ENTRY_SIZE*cur_entry);
    uint16 tag;

    READ16(tag, entry_offset);
    printf("tag 0x%04X\n", tag);
    switch(tag) {
      case 0x0100: READ16(width, entry_offset+8);
                   printf("Width %d\n", width);
                   break;
      case 0x0101: READ16(height, entry_offset+8);
                   printf("Height %d\n", height);
                   break;
      case 0x0111: READ32(data_offset, entry_offset+8);
                   printf("StripOffsets 0x%04x\n", data_offset);
                   break;
    }
  }
}

char qt_setup_decode(void) {
  if (!memcmp (cache_start, TIFF_MAGIC, 4)) {
    tiff_get_parameters();

    read_size = width*BPP;

    /* Compute which rows to read, and which to skip. */
    switch(width) {
      case 640:   skip_sequence[0] = 640*BPP;
                  skip_sequence[1] = 1280*BPP;
                  skip_sequence[2] = 640*BPP;
                  skip_sequence[3] = 1280*BPP;
                  break;

      case 1024:  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] = 3072*BPP;
                  break;

      case 1280:  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] = 5120*BPP;
                  break;

      case 1600:  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] = 8000*BPP;
                  skip_sequence[3] = 9600*BPP;
                  break;

      case 2048:  skip_sequence[0] =
                  skip_sequence[1] =
                  skip_sequence[2] =
                  skip_sequence[3] = (uint16)14336*BPP;
                  break;
      default:    goto err_out;
    }
  } else {
err_out:
    cputs("Unsupported file.\r\n");
    return -1;
  }
  lseek(ifd, data_offset, SEEK_SET);

  return 0;
}

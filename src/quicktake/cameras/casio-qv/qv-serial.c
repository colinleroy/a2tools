#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "a2_features.h"
#include "platform.h"
#include "extended_conio.h"
#include "progress_bar.h"
#include "simple_serial.h"
#include "qv.h"
#include "../pc-debug.h"
#include "../qt-serial.h"
#include "../../decoders/qt-conv.h"
#include "../../ui/ui.h"

#pragma code-name(push, "CQV")
#pragma rodata-name(push, "CQV")
#pragma data-name(push, "CQV")
#pragma bss-name(push, "CQV")

/* Camera features */
#define casio_qv_features 0b0000000010000000
//                                  ||||||||_ SET_CAMERA_NAME
//                                  |||||||__ SET_CAMERA_TIME
//                                  ||||||___ SET_QUALITY,
//                                  |||||____ SET_FLASH,
//                                  ||||_____ TAKE_PICTURE,
//                                  |||______ GET_THUMBNAIL,
//                                  ||_______ DELETE_PICTURES,
//                                  |________ RESERVED,

/* Camera callbacks definitions */
static uint8 casio_qv_wakeup(CamSpeed speed);
static uint8 casio_qv_set_speed(CamSpeed speed);

/* Camera settings functions */
static uint8 casio_qv_get_information(void);

/* Camera pictures functions */
static uint8 casio_qv_get_picture(uint8 n_pic, int fd, off_t avail);
static uint8 casio_qv_get_thumbnail(uint8 n_pic, int fd);
static void casio_qv_get_filename(uint8 n_pic, char *dirname, char *filename);

/* Other functions, that this driver doesn't implement
 * but must exist and return -1
 */
static uint8 casio_qv_set_camera_name(const char *name);
static uint8 casio_qv_set_camera_time(uint8 day, uint8 month, uint8 year, uint8 hour, uint8 minute, uint8 second);
static uint8 casio_qv_set_quality(uint8 quality);
static uint8 casio_qv_set_flash(uint8 mode);
static uint8 casio_qv_take_picture(void);
static uint8 casio_qv_delete_pictures(void);

/* Camera thumbnail functions */
void casio_qv_thumb_histogram(void);
void casio_qv_load_thumb_data(uint8 line);

/* Modes strings */
static const char *casio_qv_get_quality_str(uint8 is_pic, uint8 mode);
static const char *casio_qv_get_flash_str(uint8 is_pic, uint8 mode);

/* Camera callbacks */
void *casio_qv_callbacks[] = {
  /* FEATURES */        (void *)casio_qv_features,
  /* WAKEUP */          casio_qv_wakeup,
  /* SET_SPEED */       casio_qv_set_speed,
  /* SET_CAMERA_NAME */ casio_qv_set_camera_name,
  /* SET_CAMERA_TIME */ casio_qv_set_camera_time,
  /* GET_INFORMATION */ casio_qv_get_information,
  /* SET_QUALITY */     casio_qv_set_quality,
  /* SET_FLASH */       casio_qv_set_flash,
  /* TAKE_PICTURE */    casio_qv_take_picture,
  /* GET_PICTURE */     casio_qv_get_picture,
  /* GET_THUMBNAIL */   casio_qv_get_thumbnail,
  /* DELETE_PICTURES */ casio_qv_delete_pictures,
  /* GET_FILENAME */    casio_qv_get_filename,
  /* THUMB_HISTOGRAM */ casio_qv_thumb_histogram,
  /* THUMB_LOAD_DATA */ casio_qv_load_thumb_data,
  /* GET_QUALITY_STR */ casio_qv_get_quality_str,
  /* GET_FLASH_STR */   casio_qv_get_flash_str,
};

extern camera_info cam_info;
extern thumb_info th_info;

unsigned char cmd_buffer[6];

#define STX 0x02
#define ETX 0x03
#define ENQ 0x05
#define ACK 0x06
#define DC2 0x12
#define NAK 0x15
#define ETB 0x17

struct {
  const char *model;
  uint32 revision;
} qv_models[] = {
  {"Casio QV-10",  0x00538b8f},
  {"Casio QV-10",  0x00531719},
  {"Casio QV-10A", 0x00800003},
  {"Casio QV-70",  0x00835321},
  {"Casio QV-100", 0x0103ba90},
  {"Casio QV-300", 0x01048dc0},
  {"Casio QV-700", 0x01a0e081},
  {"Casio QV-770", 0x01a10000},
  {"Casio QV-780", 0x01a00000},
  {NULL,          0}
};

#pragma warn(unused-param, push, off)

static uint8 ping(void) {
  uint8 tries = 6, c;

again:
  simple_serial_putc(ENQ);
  if (simple_serial_read_no_irq((char *)&c, 1) == EOF) {
    goto again;
  }
  switch(c) {
    case ACK:
    case ENQ:
      PC_DEBUG_PRINTF("ping success\n");
      return 0;
    case NAK:
      goto again;
    default:
      while (simple_serial_read_no_irq((char *)&c, 1) != EOF);
      if (tries--) {
        goto again;
      }
      PC_DEBUG_PRINTF("ping error\n");
      return -1;
  }
}
/* Wakeup and detect a Casio QV camera
 * Returns 0 if successful, -1 otherwise
 */
static uint8 casio_qv_wakeup(CamSpeed speed) {
  uint8 c;
  cputs("Pinging Casio QV camera... ");

  simple_serial_set_speed(SER_BAUD_9600);
  simple_serial_set_parity(SER_PAR_NONE);

  /* Flush shit */
  while (simple_serial_read_no_irq((char *)&c, 1) != EOF);

#ifdef __CC65__
  if (!is_iigs) {
    // simple_serial_slot_dtr_onoff(ser_params.printer_slot, 1);
    // sleep(1);
    // simple_serial_slot_dtr_onoff(ser_params.printer_slot, 0);
  } else
#endif
  {
    /* Well that's gonna be annoying on the //c */
    simple_serial_rts_onoff(0);
  }

  if (ping() == 0) {
    return QT_MODEL_CASIO_QV;
  }
  return QT_MODEL_UNKNOWN;
}
#pragma warn(unused-param, pop)

static uint8 send_packet(unsigned char len) {
  uint8 checksum = 0, i;

  PC_DEBUG_BUFFER("CMD", cmd_buffer, len);

  for (i = 0; i < len; i++) {
    checksum += cmd_buffer[i];
  }

  if (ping() != 0) {
    return -1;
  }

  simple_serial_write(cmd_buffer, len);

  /* Get ~checksum from camera */
  if (simple_serial_read_no_irq((char *)&i, 1) != 0) {
    PC_DEBUG_PRINTF("No response\n");
    return -1;
  }
  checksum = ~checksum;
  if (checksum != i) {
    PC_DEBUG_PRINTF("Wrong checksum %02X, should be %02X\n", i, checksum);
    return -1;
  }

  /* Send ACK */
  simple_serial_putc(ACK);
  return 0;
}

CamSpeed my_speed = SER_BAUD_9600;

/* Send the speed upgrade command */
static uint8 qv_set_speed_internal(CamSpeed speed) {
  cmd_buffer[0] = 'C';
  cmd_buffer[1] = 'B';

  switch (speed) {
    case SER_BAUD_9600:   cmd_buffer[2] = 46; break;
    case SER_BAUD_115200: cmd_buffer[2] =  3; break;
  }
  if (send_packet(3) != 0) {
    return -1;
  }

  platform_msleep(500);
  /* Toggle speed */
  simple_serial_set_speed(speed);

  /* Verify communication by getting info from the camera */
  return ping();
}

/* We keep communication at 9600 by default, because we have to exit
 * high speed manually at the end of sessions; otherwise a new session
 * will fail. Instead, we'll toggle ourselves to 115200 during transfers.
 */
static uint8 casio_qv_set_speed(CamSpeed speed) {
  my_speed = speed;
  return 0;
}

/* Get information from the camera */
static uint8 casio_qv_get_information(void) {
  uint8 c;
  uint32 rev;

  /* Battery */
  cmd_buffer[0] = 'R';
  cmd_buffer[1] = 'B';
  cmd_buffer[2] = ENQ;
  cmd_buffer[3] = 0xFF;
  cmd_buffer[4] = 0xFE;
  cmd_buffer[5] = 0xE6;
  if (send_packet(6) != 0) {
    return -1;
  }
  simple_serial_read_no_irq((char *)&c, 1);
  switch (c >> 4) {
    case 7:
    case 6: cam_info.battery_level = 90; break;
    case 5: cam_info.battery_level = 50; break;
    default: cam_info.battery_level = 10; break;
  }

  /* Revision */
  cmd_buffer[0] = 'S';
  cmd_buffer[1] = 'U';
  if (send_packet(2) != 0) {
    return -1;
  }
  simple_serial_read_no_irq(buffer, 4);
  rev = (buffer[0] << 24) | (buffer[1] << 16) | (buffer[2] << 8) | buffer[3];
  PC_DEBUG_BUFFER("revision", buffer, 4);
  for (c = 0; qv_models[c].model; c++) {
    if (qv_models[c].revision == rev) {
      strcpy(cam_info.name, qv_models[c].model);
      break;
    }
  }

  /* Number of pictures */
  cmd_buffer[0] = 'M';
  cmd_buffer[1] = 'P';
  if (send_packet(2) != 0) {
    return -1;
  }
  simple_serial_read_no_irq(&cam_info.num_pics, 1);

  return 0;
}

static void casio_qv_get_filename(uint8 n_pic, char *dirname, char *filename) {
  sprintf(filename, "%s%sIMAGE%d.JPG",
        IS_NOT_NULL(dirname)?dirname:"",
        IS_NOT_NULL(dirname)?"/":"", n_pic);
}

static uint8 casio_qv_get_attr(uint8 n_pic) {
  cmd_buffer[0] = 'D';
  cmd_buffer[1] = 'Y';
  cmd_buffer[2] = STX;
  cmd_buffer[3] = n_pic;
  if (ping()) {
    PC_DEBUG_PRINTF("No reply\n");
    return -1;
  }
  if (send_packet(4) != 0) {
    return -1;
  }
  return simple_serial_read_no_irq(buffer, 1) == EOF ? -1 : 0;
}


static uint8 casio_qv_show_thumb(uint8 n_pic) {
  cmd_buffer[0] = 'D';
  cmd_buffer[1] = 'A';
  cmd_buffer[2] = n_pic;
  return send_packet(3);
}

static uint8 casio_qv_set_pic(void) {
  cmd_buffer[0] = 'D';
  cmd_buffer[1] = 'L';
  return send_packet(2);
}

/* JPEG headers to rebuild from CAM format */
static uint8 soi_app_dqt[] = {
  /* SOI */
  0xff, 0xd8,
  /* APP */
  0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46,
  0x00, 0x01, 0x01, 0x01, 0x01, 0x2c, 0x01, 0x2c,
  0x00, 0x00,
  /* DQT */
  0xff, 0xdb, 0x00, 0x84, 0x00
};
/* then 64 bytes of cam data, literal 1, and 64 bytes of cam data */
static uint8 sof_dht_sos[] = {
  /* SOF */
  0xff, 0xc0, 0x00, 0x11, 0x08, 0x01, 0xe0, 0x02,
  0x80, 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01,
  0x03, 0x11, 0x01,
  /* DHT */
  0xff, 0xc4, 0x01, 0xa2, 0x00, 0x00, 0x01, 0x05,
  0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02,
  0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a,
  0x0b, 0x01, 0x00, 0x03, 0x01, 0x01, 0x01, 0x01,
  0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
  0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x10, 0x00,
  0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05,
  0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7d, 0x01,
  0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21,
  0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22,
  0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23,
  0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24,
  0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17,
  0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29,
  0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
  0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a,
  0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a,
  0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a,
  0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
  0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a,
  0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
  0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8,
  0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7,
  0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6,
  0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5,
  0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3,
  0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1,
  0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9,
  0xfa, 0x11, 0x00, 0x02, 0x01, 0x02, 0x04, 0x04,
  0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01,
  0x02, 0x77, 0x00, 0x01, 0x02, 0x03, 0x11, 0x04,
  0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07,
  0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14,
  0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33,
  0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16,
  0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19,
  0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36,
  0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46,
  0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56,
  0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66,
  0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76,
  0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85,
  0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94,
  0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
  0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2,
  0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba,
  0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9,
  0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8,
  0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7,
  0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6,
  0xf7, 0xf8, 0xf9, 0xfa,
  /* SOS */
  0xff, 0xda, 0x00, 0x0c, 0x03, 0x01, 0x00, 0x02,
  0x11, 0x03, 0x11, 0x00, 0x3f, 0x00
};
/* Then SIZE bytes of cam data */
static uint8 eoi[] = {
  0xff, 0xd9
};

static uint8 casio_qv_get_pic_data(int fd, uint8 thumb) {
  uint8 checksum, first_block;
  uint16 y_size, u_size, v_size;
  uint16 block_size, i;
  uint32 bytes_to_save;
  off_t done_size = 0, pic_size;
  uint8 retries = 5;

  /* No JPEG headers to add on thumbs */
  first_block = !thumb;

  cmd_buffer[0] = 'M';
  cmd_buffer[1] = thumb ? 'K':'g';
  if (send_packet(2)) {
    return -1;
  }

  simple_serial_putc(DC2);
  while (1) {
    /* Read STX */
    if (simple_serial_read_no_irq(buffer, 1) == EOF
     || buffer[0] != STX) {
send_nak:
      simple_serial_putc(NAK);
      if (retries--) {
        continue;
      } else {
        goto io_err;
      }
    }

    /* Read sector size */
    if (simple_serial_read_no_irq(buffer, 2) == EOF) {
io_err:
      errno = EIO;
      return -1;
    }
    i = block_size = (buffer[0] << 8) | buffer[1];
    checksum = buffer[0] + buffer[1];

    /* Get one sector */
    if (simple_serial_read_no_irq(buffer, block_size) == EOF) {
      goto io_err;
    }

    /* Compute checksum */
    while (i--) {
      checksum += buffer[i];
    }

    /* Get either ETB or ETX, plus checksum
     * Get it in cmd_buffer to avoid overwriting buffer
     */
    if (simple_serial_read_no_irq(cmd_buffer, 2) == EOF) {
      goto io_err;
    }
    checksum += cmd_buffer[0];
    checksum = ~checksum;
    if (cmd_buffer[1] != checksum) {
      goto send_nak;
    }

    if (first_block) {
      uint16 written;

      pic_size = ((buffer[4] << 24)
                 | (buffer[5] << 16)
                 | (buffer[6] << 8)
                 | (buffer[7]))
                 + sizeof(soi_app_dqt)
                 + 129
                 + sizeof(sof_dht_sos)
                 + sizeof(eoi);

      ui_get_image_str(640, 480, pic_size);

      /* Write the JPEG headers */
      written =  write(fd, soi_app_dqt, sizeof(soi_app_dqt));
      /* 64 bytes of data */
      written += write(fd, buffer + 8, 64);
      /* A literal one */
      written += write(fd, &first_block, 1);
      /* 64 bytes of data */
      written += write(fd, buffer + 8 + 64, 64);

      written += write(fd, sof_dht_sos, sizeof(sof_dht_sos));
      written += write(fd, buffer + 8 + 64 + 64, block_size - (8 + 64 + 64));
      if (written != sizeof(soi_app_dqt)
                     + 1 /* the literal one */
                     + sizeof(sof_dht_sos)
                     - 8 /* skipped from the buffer start */
                     + block_size) {
        errno = ENOSPC;
      }
      first_block = 0;
    } else {
    /* Write the data before ACKing */
      if (write(fd, buffer, block_size) < block_size) {
        errno = ENOSPC;
        /* Write error. But keep reading from serial,
         * otherwise we'll crash the camera. */
      }
    }
    done_size += block_size;
    progress_bar(-1, -1, scrw - 2, done_size, pic_size);

    /* Ack the packet */
    simple_serial_putc(ACK);
    if (cmd_buffer[0] == ETB) {
      continue;
    } else if (cmd_buffer[0] == ETX) {
      /* Finally write the end of the file */
      write(fd, eoi, sizeof(eoi));
      return 0;
    } else {
      goto io_err;
    }
  }
  /* Unreachable */
  goto io_err;
}

static uint8 qv_set_sector_size(void) {
  cmd_buffer[0] = 'P';
  cmd_buffer[1] = 'P';
  cmd_buffer[2] = (2048 >> 8);
  cmd_buffer[3] = (2048 & 0xFF);

  if (ping()) {
    return -1;
  }

  if (send_packet(4) != 0) {
    return -1;
  }
  simple_serial_putc(ACK);
  return 0;
}

#define DATA_SIZE_THUMB   (4L  * 1024L)
#define DATA_SIZE_JPG     (90L * 1024L)

static uint8 casio_qv_get_picture(uint8 n_pic, int fd, off_t avail) {
  uint8 r = -1;
  uint8 vga;
  off_t pic_size;

  ui_get_image_header_str();

  if (qv_set_speed_internal(SER_BAUD_115200)) {
    return -1;
  }

  if (qv_set_sector_size() || casio_qv_get_attr(n_pic)) {
    goto out;
  }

  vga = buffer[0] & 2;
  if (!vga) {
    cputs("Unsupported image format.\r\n");
    goto out;
  }

  if (DATA_SIZE_JPG > avail) {
    errno = ENOSPC;
    goto out;
  }

  if (casio_qv_show_thumb(n_pic)
   || casio_qv_set_pic()) {
    goto out;
  }

  r = casio_qv_get_pic_data(fd, 0);
out:
  qv_set_speed_internal(SER_BAUD_9600);
  return r;
}

static uint8 casio_qv_get_thumbnail(uint8 n_pic, int fd) {
  ui_get_thumbnail_str(n_pic);
  th_info.flash_mode   = 0xFF;
  th_info.quality_mode = 0xFF;
  return -1;
}

#pragma warn(unused-param, push, off)
static uint8 casio_qv_set_camera_name(const char *name) {
  return -1;
}

static uint8 casio_qv_set_camera_time(uint8 day, uint8 month, uint8 year, uint8 hour, uint8 minute, uint8 second) {
  return -1;
}

static uint8 casio_qv_set_quality(uint8 quality) {
  return -1;
}

static uint8 casio_qv_set_flash(uint8 mode) {
  return -1;
}

static uint8 casio_qv_take_picture(void) {
  return -1;
}

static uint8 casio_qv_delete_pictures(void) {
  return -1;
}

static const char *casio_qv_get_quality_str(uint8 is_pic, uint8 mode) {
  return "unknown";
}

static const char *casio_qv_get_flash_str(uint8 is_pic, uint8 mode) {
  return "unknown";
}

#pragma warn(unused-param, pop)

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

static uint8 casio_qv_get_picture(uint8 n_pic, int fd, off_t avail) {
  ui_get_image_header_str();
  ui_get_image_str(640, 480, 0UL);

  return -1;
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

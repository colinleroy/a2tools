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
#include "fuji.h"
#include "fuji-read-response.h"
#include "../pc-debug.h"
#include "../qt-serial.h"
#include "../../decoders/qt-conv.h"
#include "../../ui/ui.h"

#pragma code-name(push, "FUJI")
#pragma rodata-name(push, "FUJI")
#pragma data-name(push, "FUJI")
#pragma bss-name(push, "FUJI")

/* Camera features */
#define fuji_features 0b0000000010100000
//                              ||||||||_ SET_CAMERA_NAME
//                              |||||||__ SET_CAMERA_TIME
//                              ||||||___ SET_QUALITY,
//                              |||||____ SET_FLASH,
//                              ||||_____ TAKE_PICTURE,
//                              |||______ GET_THUMBNAIL,
//                              ||_______ DELETE_PICTURES,
//                              |________ RESERVED,

/* Camera callbacks definitions */
static uint8 fuji_wakeup(CamSpeed speed);
static uint8 fuji_set_speed(CamSpeed speed);

/* Camera settings functions */
static uint8 fuji_get_information(void);

/* Camera pictures functions */
static uint8 fuji_get_picture(uint8 n_pic, int fd, off_t avail);
static uint8 fuji_get_thumbnail(uint8 n_pic, int fd);
static void fuji_get_filename(uint8 n_pic, char *dirname, char *filename);

/* Other functions, that this driver doesn't implement
 * but must exist and return -1
 */
static uint8 fuji_set_camera_name(const char *name);
static uint8 fuji_set_camera_time(uint8 day, uint8 month, uint8 year, uint8 hour, uint8 minute, uint8 second);
static uint8 fuji_set_quality(uint8 quality);
static uint8 fuji_set_flash(uint8 mode);
static uint8 fuji_take_picture(void);
static uint8 fuji_delete_pictures(void);

/* Camera thumbnail functions */
void fuji_thumb_histogram(void);
void fuji_load_thumb_data(uint8 line);

/* Modes strings */
static const char *fuji_get_quality_str(uint8 is_pic, uint8 mode);
static const char *fuji_get_flash_str(uint8 is_pic, uint8 mode);

/* Camera callbacks */
void *fuji_callbacks[] = {
  /* FEATURES */        (void *)fuji_features,
  /* WAKEUP */          fuji_wakeup,
  /* SET_SPEED */       fuji_set_speed,
  /* SET_CAMERA_NAME */ fuji_set_camera_name,
  /* SET_CAMERA_TIME */ fuji_set_camera_time,
  /* GET_INFORMATION */ fuji_get_information,
  /* SET_QUALITY */     fuji_set_quality,
  /* SET_FLASH */       fuji_set_flash,
  /* TAKE_PICTURE */    fuji_take_picture,
  /* GET_PICTURE */     fuji_get_picture,
  /* GET_THUMBNAIL */   fuji_get_thumbnail,
  /* DELETE_PICTURES */ fuji_delete_pictures,
  /* GET_FILENAME */    fuji_get_filename,
  /* THUMB_HISTOGRAM */ fuji_thumb_histogram,
  /* THUMB_LOAD_DATA */ fuji_load_thumb_data,
  /* GET_QUALITY_STR */ fuji_get_quality_str,
  /* GET_FLASH_STR */   fuji_get_flash_str,
};

#define FUJI_QT200    0x00
#define FUJI_DS7      0x01
#define FUJI_DX8      0x02
#define FUJI_UNKNOWN  0xFF

uint8 ack_timeout;
uint8 fuji_model;

#define STD_WAIT 20
#define SHORT_WAIT 5

uint16 response_len;
uint8 response_continues;

static uint8 fuji_send_ping(uint8 wait);
static void end_session(void);

extern camera_info cam_info;
extern thumb_info th_info;

#pragma warn(unused-param, push, off)
/* Wakeup and detect a Fuji camera
 * Returns 0 if successful, -1 otherwise
 */
static uint8 fuji_wakeup(CamSpeed speed) {
  uint8 tries = 2, c;

  cputs("Pinging Fuji camera... ");

  simple_serial_set_speed(SER_BAUD_9600);
  simple_serial_set_parity(SER_PAR_EVEN);

  /* Flush shit */
  while (simple_serial_read_no_irq((char *)&c, 1) != EOF);

  /* Speed unused there */
again:
  end_session();

  if (fuji_send_ping(SHORT_WAIT) == 0) {
    cputs("Done.");
    PC_DEBUG_PRINTF("Getting information\n");
    fuji_get_information();
    return QT_MODEL_FUJI;
  } else {
    if (--tries) {
      goto again;
    }
    cputs("Timeout.");
    return QT_MODEL_UNKNOWN;
  }
}
#pragma warn(unused-param, pop)

/* End of session */
static void end_session(void) {
  simple_serial_putc(EOT);
}

static char command_packet[32];

#define FUJI_CMD_IDX 1
#define FUJI_LEN_IDX 2
#define FUJI_ARG_IDX 4

static void fuji_prepare_packet(uint8 command_code) {
  bzero(command_packet, sizeof command_packet);
  command_packet[FUJI_CMD_IDX] = command_code;
}
#define fuji_packet_set_numargs(n) do { command_packet[FUJI_LEN_IDX] = n; } while (0)

/* Send a command to the camera */
static uint8 send_command(uint8 send_ack) {
  uint8 header[] = {ESC, STX}, footer[] = {ESC, ETX};
  uint8 i, len, checksum = 0x00;

  len = command_packet[FUJI_LEN_IDX] + 4;

  switch(command_packet[FUJI_CMD_IDX]) {
    case FUJI_CMD_DELETE_PIC: ack_timeout = 20; break;
    default:                  ack_timeout = 1;
  }

  PC_DEBUG_PRINTF("Sending data: ");
  PC_DEBUG_PRINTF("%02X ", header[0]);
  PC_DEBUG_PRINTF("%02X | ", header[1]);

  simple_serial_write((char *)header, sizeof header);

  for (i = 0; i < len; i++) {
    uint8 c = command_packet[i];
    checksum ^= c;
    simple_serial_putc(c);
    PC_DEBUG_PRINTF("%02X ", c);
    if (c == ESC) {
      /* Escape escapes */
      simple_serial_putc(c);
      PC_DEBUG_PRINTF("%02X ", c);
    }
  }
  checksum ^= ETX;
  simple_serial_write((char *)footer, sizeof footer);
  PC_DEBUG_PRINTF("| %02X ", footer[0]);
  PC_DEBUG_PRINTF("%02X | ", footer[1]);
  simple_serial_putc(checksum);
  PC_DEBUG_PRINTF("%02X \n", checksum);

  response_len = 0;
  while (ack_timeout--) {
    if (simple_serial_read_no_irq((char *)&i, 1) == 0) {
      break;
    }
    platform_msleep(100);
  }
  if (i != ACK) {
    PC_DEBUG_PRINTF("Did not read ack, got %02X\n", i);
    return -1;
  } else {
    PC_DEBUG_PRINTF("Got ack\n");
  }

  if (fuji_read_response() != 0) {
    return -1;
  }
  if (send_ack) {
    simple_serial_putc(ACK);
  }
  return 0;
}

static CamSpeed my_speed = SER_BAUD_9600;

/* Ping the camera */
static uint8 fuji_send_ping(uint8 wait) {
  char c = 0xFF;
  simple_serial_putc(ENQ);
  PC_DEBUG_PRINTF("Sending %02X\n", ENQ);
  while (wait--) {
    if (simple_serial_read_no_irq((char *)&c, 1) == 0)
      break;
    if (kbhit() && cgetc() == CH_ESC) {
      break;
    }
  }
  PC_DEBUG_PRINTF("Received %02X\n", c);
  if (c != ACK) {
    PC_DEBUG_PRINTF("Ping failed\n");
    return -1;
  }
  return 0;
}

/* Send the speed upgrade command */
static uint8 fuji_set_speed(CamSpeed speed) {
  fuji_prepare_packet(FUJI_CMD_SPEED);
  command_packet[0] = 0x01;   /* Only command with a 0x01 prefix. */
  fuji_packet_set_numargs(1);

  /* Don't even try 115200 on QT200/DS7 */
  if (speed == SER_BAUD_115200 && fuji_model < FUJI_DX8) {
    speed = is_iigs ? SER_BAUD_57600:SER_BAUD_19200;
  }

downgrade:
  switch(speed) {
    case SER_BAUD_9600:
      command_packet[FUJI_ARG_IDX] = 0x00;
      break;

    case SER_BAUD_19200:
      command_packet[FUJI_ARG_IDX] = 0x04;
      break;

    case SER_BAUD_57600:
      command_packet[FUJI_ARG_IDX] = 0x07;
      break;

    case SER_BAUD_115200:
      command_packet[FUJI_ARG_IDX] = 0x08;
      break;
  }

  if (send_command(1) != 0) {
    cputs("Speed set command failed.\r\n");
    return -1;
  }
  if (buffer[0] != 0) {
    if (speed == SER_BAUD_115200) {
      speed = is_iigs ? SER_BAUD_57600:SER_BAUD_19200;
      goto downgrade;
    }
  }
  /* End session */
  end_session();

  platform_msleep(50);

  /* Toggle speed */
  simple_serial_set_speed(speed);

  /* ping again */
  if (fuji_send_ping(STD_WAIT) != 0) {
    return -1;
  }

  PC_DEBUG_PRINTF("Success.\n");
  if (speed != SER_BAUD_9600) {
    my_speed = speed;
  }
  return 0;
}

static uint8 fuji_start(void) {
  if (fuji_send_ping(STD_WAIT) == 0) {
    return fuji_set_speed(my_speed);
  }
  return -1;
}

static uint8 fuji_stop(void) {
  return fuji_set_speed(SER_BAUD_9600);
}

static void trim_spaces(char *str) {
  int8 len = strlen(str) - 1;
  while (len >= 0 && str[len] == ' ') {
    str[len--] = '\0';
  }
}

/* Get information from the camera */
static uint8 fuji_get_information(void) {
  uint16 available_features = 0;
  uint8 i;

  fuji_start();

  fuji_prepare_packet(FUJI_CMD_PIC_COUNT);
  if (send_command(1) != 0) {
    return -1;
  }
  cam_info.num_pics = buffer[0];
  PC_DEBUG_PRINTF("Num pics %d\n", cam_info.num_pics);

  fuji_prepare_packet(FUJI_CMD_GET_INFO);
  if (send_command(1) != 0) {
    PC_DEBUG_PRINTF("Error getting info\n");
    fuji_stop();
    return -1;
  }
  PC_DEBUG_BUFFER("cmd", buffer, response_len);
  buffer[response_len] = '\0';
  trim_spaces((char *)buffer+6);
  strcpy(cam_info.name, (char *)(buffer + 6));

  fuji_model = FUJI_UNKNOWN;
  PC_DEBUG_PRINTF("Camera is %s\n", cam_info.name);
  if (!strcmp(cam_info.name, "QT-200")) {
    fuji_model = FUJI_QT200;
  } else if (!strncmp(cam_info.name, "DS-7", 4)) {
    fuji_model = FUJI_DS7;
  } else if (!strncmp(cam_info.name, "DX-8", 4)) {
    fuji_model = FUJI_DX8;
  }

#ifdef __CC65__
  fuji_callbacks[CAM_FEATURES] &= ~(CAM_CAN_SET_CAMERA_TIME|
                                    CAM_CAN_SET_CAMERA_NAME|
                                    CAM_CAN_SET_FLASH|
                                    CAM_CAN_TAKE_PICTURE|
                                    CAM_CAN_DELETE_PICTURES|
                                    CAM_CAN_GET_THUMBNAIL);
#endif
  switch (fuji_model) {
    case FUJI_QT200:
    case FUJI_DS7:
      available_features = CAM_CAN_GET_THUMBNAIL;
      break;
    default:
      fuji_prepare_packet(FUJI_CMD_GET_CMDS);
      if (send_command(1) != 0) {
        return -1;
      }
      for (i = 0; i < response_len; i++) {
        switch(buffer[i]) {
          case FUJI_CMD_DELETE_PIC:
            available_features |= CAM_CAN_DELETE_PICTURES;
            PC_DEBUG_PRINTF("- can delete\n");
            break;
          case FUJI_CMD_TAKE_PIC:
            available_features |= CAM_CAN_TAKE_PICTURE;
            PC_DEBUG_PRINTF("- can take picture\n");
            break;
          case FUJI_CMD_SET_FLASH:
            available_features |= CAM_CAN_SET_FLASH;
            PC_DEBUG_PRINTF("- can set flash mode\n");
            break;
          case FUJI_CMD_CHARGE_FLASH:
            available_features |= CAM_CAN_SET_CAMERA_NAME;
            PC_DEBUG_PRINTF("- can set cam name\n");
            break;
          case FUJI_CMD_SET_DATE:
            available_features |= CAM_CAN_SET_CAMERA_TIME;
            PC_DEBUG_PRINTF("- can set cam date\n");
            break;
        }
      }
      break;
  }

#ifdef __CC65__
    fuji_callbacks[CAM_FEATURES] |= available_features;
#endif
  PC_DEBUG_PRINTF("Found features: %16B\n", available_features);

  if (available_features & CAM_CAN_SET_FLASH) {
    fuji_prepare_packet(FUJI_CMD_GET_FLASH);
    if (send_command(1) != 0) {
      return -1;
    }
    cam_info.flash_mode = buffer[0];
    PC_DEBUG_PRINTF("Flash mode: %d\n", cam_info.flash_mode);
  }

  if (available_features & CAM_CAN_SET_CAMERA_NAME) {
    fuji_prepare_packet(FUJI_CMD_GET_CAM_ID);
    if (send_command(1) != 0) {
      return -1;
    }
    buffer[response_len] = '\0';
    trim_spaces((char *)buffer);
    strcpy(cam_info.name, (char *)(buffer));
  }

  if (available_features & CAM_CAN_SET_CAMERA_TIME) {
    fuji_prepare_packet(FUJI_CMD_GET_DATE);
    if (send_command(1) != 0) {
      return -1;
    }
    buffer[12] = '\0';
    cam_info.date.minute = atoi((char *)buffer+10);
    buffer[10] = '\0';
    cam_info.date.hour = atoi((char *)buffer+8);
    buffer[8] = '\0';
    cam_info.date.day = atoi((char *)buffer+6);
    buffer[6] = '\0';
    cam_info.date.month = atoi((char *)buffer+4);
    buffer[4] = '\0';
    cam_info.date.year = atoi((char *)buffer);
  }

  cam_info.left_pics     = 0;
  cam_info.battery_level = 0;
  cam_info.charging      = 0;

  fuji_stop();
  return 0;
}

static void fuji_get_filename(uint8 n_pic, char *dirname, char *filename) {
  fuji_start();

  fuji_prepare_packet(FUJI_CMD_PIC_NAME);
  fuji_packet_set_numargs(2);
  command_packet[FUJI_ARG_IDX] = n_pic;

  if (send_command(1) != 0) {
    sprintf(filename, "%s%sIMAGE%d.JPG",
          IS_NOT_NULL(dirname)?dirname:"",
          IS_NOT_NULL(dirname)?"/":"", n_pic);
  } else {
    buffer[response_len] = '\0';
    sprintf(filename, "%s%s%s",
          IS_NOT_NULL(dirname)?dirname:"",
          IS_NOT_NULL(dirname)?"/":"",
          buffer);
  }
  fuji_stop();
}

static uint8 fuji_get_image_data(uint8 n_pic, int fd, off_t picture_size, uint8 cmd) {
  uint16 blocks_read;
  uint16 num_blocks;
  uint8 err = 0;

  fuji_prepare_packet(cmd);
  fuji_packet_set_numargs(2);
  command_packet[FUJI_ARG_IDX] = n_pic;

  blocks_read = 0;
  num_blocks = (uint16)(picture_size / BLOCK_SIZE);

  progress_bar(2, wherey(), scrw - 2, 0, num_blocks);

  PC_DEBUG_BUFFER("cmd", command_packet, 6);
  if (send_command(0) != 0) {
    errno = EIO;
    return -1;
  }
  if (write(fd, buffer,response_len) < response_len) {
    errno = EIO;
    err = -1;
  }

  while (response_continues) {
    blocks_read++;
    progress_bar(-1, -1, scrw - 2, blocks_read, num_blocks);

    simple_serial_putc(ACK);
    if (fuji_read_response() != 0) {
      errno = EIO;
      err = -1;
      break;
    }
    if (write(fd, buffer, response_len) < response_len) {
      errno = EIO;
      err = -1;
    }
  }
  simple_serial_putc(ACK);

  progress_bar(-1, -1, scrw - 2, num_blocks, num_blocks);

  fuji_stop();

  return err;
}

static uint8 fuji_get_picture(uint8 n_pic, int fd, off_t avail) {
  unsigned long picture_size;

  if (fuji_start() != 0) {
    errno = EIO;
    return -1;
  }

  bzero(buffer, BLOCK_SIZE);

  ui_get_image_header_str();

  fuji_prepare_packet(FUJI_CMD_PIC_SIZE);
  fuji_packet_set_numargs(2);
  command_packet[FUJI_ARG_IDX] = n_pic;

  if (send_command(1) != 0) {
    fuji_stop();
    errno = EIO;
    return -1;
  }

#ifndef __CC65__
  picture_size = buffer[0] + (buffer[1] << 8) + (buffer[2] << 16) + (buffer[3] << 24);
#else
  ((unsigned char *)&picture_size)[0] = buffer[0];
  ((unsigned char *)&picture_size)[1] = buffer[1];
  ((unsigned char *)&picture_size)[2] = buffer[2];
  ((unsigned char *)&picture_size)[3] = buffer[3];
#endif

  if (picture_size > avail) {
    errno = ENOSPC;
    return -1;
  }

  ui_get_image_str(640, 480, picture_size);

  return fuji_get_image_data(n_pic, fd, picture_size, FUJI_CMD_PIC_GET_DATA);
}

static uint8 fuji_get_thumbnail(uint8 n_pic, int fd) {
  ui_get_thumbnail_str(n_pic);
  th_info.flash_mode   = 0xFF;
  th_info.quality_mode = 0xFF;

  if (fuji_start() != 0) {
    errno = EIO;
    return -1;
  }
  return fuji_get_image_data(n_pic, fd, 60*175, FUJI_CMD_PIC_GET_THUMB);
}

static uint8 fuji_exec_simple_command(void) {
  uint8 r = 0;

  if (send_command(1) != 0) {
    r = -1;
  }

  fuji_stop();
  return r;
}

static uint8 fuji_set_camera_name(const char *name) {
  uint8 len = strlen(name);

  if (len > 10) {
    len = 10;
  }

  fuji_start();

  fuji_prepare_packet(FUJI_CMD_SET_CAM_ID);
  fuji_packet_set_numargs(len);
  memcpy(command_packet + FUJI_ARG_IDX, name, len);

  return fuji_exec_simple_command();
}

#pragma warn(unused-param, push, off)
static uint8 fuji_set_camera_time(uint8 day, uint8 month, uint8 year, uint8 hour, uint8 minute, uint8 second) {
  fuji_start();

  fuji_prepare_packet(FUJI_CMD_SET_DATE);
  fuji_packet_set_numargs(14);
  sprintf(command_packet + FUJI_ARG_IDX, "%04d%02d%02d%02d%02d00",
          year, month, day, hour, minute);
  return fuji_exec_simple_command();
}

static uint8 fuji_set_quality(uint8 quality) {
  return -1;
}

static uint8 fuji_set_flash(uint8 mode) {
  fuji_start();

  fuji_prepare_packet(FUJI_CMD_SET_FLASH);
  fuji_packet_set_numargs(1);
  command_packet[FUJI_ARG_IDX] = mode % 4;
  return fuji_exec_simple_command();

}

static uint8 fuji_take_picture(void) {
  fuji_start();

  fuji_prepare_packet(FUJI_CMD_TAKE_PIC);
  fuji_packet_set_numargs(0);
  return fuji_exec_simple_command();
}

static uint8 fuji_delete_pictures(void) {
  uint8 r = 0;

  fuji_start();

  fuji_prepare_packet(FUJI_CMD_DELETE_PIC);
  fuji_packet_set_numargs(2);

  for (command_packet[FUJI_ARG_IDX] = cam_info.num_pics;
       command_packet[FUJI_ARG_IDX] > 0;
       command_packet[FUJI_ARG_IDX]--) {
    if (send_command(1) != 0) {
      r = -1;
      break;
    }
  }

  fuji_stop();
  return r;
}

static const char *fuji_get_quality_str(uint8 is_pic, uint8 mode) {
  return "unknown";
}

static const char *fuji_get_flash_str(uint8 is_pic, uint8 mode) {
  if (mode == 0xFF) {
    return "unknown";
  }
  switch (mode % 4) {
    case 0:  return "disabled";
    case 1:  return "forced";
    case 2:  return "strobe";
    case 3:  return "automatic";
  }
  #ifndef __CC65__
  return "unknown";
  #endif
}

#pragma warn(unused-param, pop)

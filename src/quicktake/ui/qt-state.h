#ifndef __QT_STATE_H__
#define __QT_STATE_H__

#include "platform.h"

typedef enum _qt_state_kind {
  STATE_GET      = 0,
  STATE_PREVIEW
} qt_state_kind;

uint8 state_load(uint8 state_num, uint16 *num);
uint8 state_set(uint8 state_num, uint16 num);
void state_unlink(void);

#endif

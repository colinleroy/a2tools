#include <conio.h>
#include <device.h>

#include "citoa.h"
#include "smartport.h"

smartport_status_response status_buf;
void main(void) {
  unsigned char slot, unit_count, unit;
  smartport_error response;
  slot = getfirstsmartportslot();
  while (slot != INVALID_DEVICE) {
    cputs("Slot ");
    cutoa(slot);
    cputs(": SmartPort device, ");
    unit_count = smartportgetunitcount(slot);
    cutoa(unit_count);
    cputs(" units:\r\n");
    for (unit = 1; unit <= unit_count; unit++) {
      response = smartport_get_status(slot, unit, SP_DEVICE_INFORMATION_BLOCK, &status_buf);
      cputs(" Unit ");
      cutoa(unit);
      if (response == SP_OK) {
        cputs(" (");
        cputs(smartport_unit_name(&status_buf));
        cputs("):\r\n         ");
        cutoa(smartport_unit_size(&status_buf)/1024);
        cputs("kB, type ");
        cutoa(status_buf.device_information_block.type);
        cputc('/');
        cutoa(status_buf.device_information_block.subtype);
        cputs(" - ");
        cputc(status_buf.device_information_block.flags & SP_IS_BLOCK_DEVICE  ? 'B':'C');
        cputc(status_buf.device_information_block.flags & SP_WRITE_ALLOWED    ? 'W':'.');
        cputc(status_buf.device_information_block.flags & SP_READ_ALLOWED     ? 'R':'.');
        cputc(status_buf.device_information_block.flags & SP_IS_ONLINE        ? 'O':'.');
        cputc(status_buf.device_information_block.flags & SP_FORMAT_ALLOWED   ? 'F':'.');
        cputc(status_buf.device_information_block.flags & SP_WRITE_PROTECTED  ? 'P':'.');
        cputc(status_buf.device_information_block.flags & SP_INTERRUPTING     ? 'I':'.');
        cputc(status_buf.device_information_block.flags & SP_IS_OPEN          ? 'O':'.');
      } else {
        cputs(" - error ");
        cutoa(response);
      }
      cputs("\r\n");
    }
    slot = getnextsmartportslot(slot);
  }
  cgetc();
}

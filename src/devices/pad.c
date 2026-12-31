#include "devices/pad.h"
#include "devices/devices.h"
#include "dprintf.h"
#include <kernel.h>
#include <libpad.h>
#include <librm.h>
#include <stdint.h>

static unsigned char padBuffer[3][256] ALIGNED(64);
static unsigned int prevInputs[3] = {0, 0, 0};

static int isRMEnabled = 0;
static int isInitialized = 0;

// Initializes gamepad input drivers
void initPad() {
  if (isInitialized)
    return;

  DPRINTF("devices/pad: initializing libpad");
  padInit(0);
  padPortOpen(0, 0, padBuffer[0]);
  padPortOpen(1, 0, padBuffer[1]);

  isRMEnabled = isDeviceLoaded(Device_Remote);
  if (isRMEnabled) {
    DPRINTF("devices/pad: initializing rmman");
    int res = RMMan_Init();
    if (res > 0)
      if ((res = RMMan_Open(1, 0, padBuffer[2])) == 0)
        RMMan_End();

    isRMEnabled = res > 0;
    if (!isRMEnabled)
      DPRINTF("devices/pad: error: failed to init rmman");
  }

  prevInputs[0] = 0;
  prevInputs[1] = 0;
  prevInputs[2] = 0;
  isInitialized = 1;
}

// Closes gamepad gamepad input driver
void closePad() {
  if (!isInitialized)
    return;

  DPRINTF("devices/pad: closing libpad");
  padPortClose(0, 0);
  padPortClose(1, 0);
  padEnd();
  if (isRMEnabled) {
    DPRINTF("devices/pad: closing rmman");
    RMMan_Close(1, 0);
    RMMan_End();
  }
  isRMEnabled = 0;
  isInitialized = 0;
}

// Polls the gamepad and returns currently pressed buttons
int pollPad(int port, int slot) {
  struct padButtonStatus buttons;
  if (padRead(port, slot, &buttons)) {
    prevInputs[port] = 0xffff ^ buttons.btns;
    return prevInputs[port];
  }

  return 0;
}

// Polls the gamepad and returns only changed inputs
int readPad(int port, int slot) {
  struct padButtonStatus buttons = {};
  uint32_t curInput, padData;

  curInput = 0;
  if (padRead(port, slot, &buttons)) {
    padData = 0xffff ^ buttons.btns;

    curInput = padData & ~prevInputs[port];
    prevInputs[port] = padData;
  }

  return curInput;
}

// Gets rmman button output and maps it into libpad data
int pollRM() {
  struct remote_data rmdata = {};
  RMMan_Read(1, 0, &rmdata);

  if (rmdata.status != RM_KEYPRESSED) {
    prevInputs[2] = 0;
    return 0;
  }

  // Support all PSX remote modes
  if ((rmdata.button & 0xff) == RM_DESR_MODE_2 || (rmdata.button & 0xff) == RM_DESR_MODE_3)
    rmdata.button = (rmdata.button & ~0xffu) | RM_DESR_MODE_1;

  int res = 0;
  switch (rmdata.button) {
  case RM_PS2_START:
  case RM_DESR_START:
    res |= PAD_START;
    break;
  case RM_PS2_SELECT:
  case RM_DESR_SELECT:
    res |= PAD_SELECT;
    break;
  case RM_PS2_CROSS:
  case RM_DESR_CROSS_BACK:
    res |= PAD_CROSS;
    break;
  case RM_PS2_CIRCLE:
  case RM_DVD_ENTER:
  case RM_DESR_ENTER:
  case RM_DESR_CIRCLE:
    res |= PAD_CIRCLE;
    break;
  case RM_PS2_SQUARE:
  case RM_DESR_SQUARE_VIEW:
    res |= PAD_SQUARE;
    break;
  case RM_PS2_TRIANGLE:
  case RM_DVD_RETURN:
  case RM_DESR_RETURN:
  case RM_DESR_TRIANGLE_OPTION:
    res |= PAD_TRIANGLE;
    break;
  case RM_PS2_UP:
  case RM_DESR_UP:
    res |= PAD_UP;
    break;
  case RM_PS2_LEFT:
  case RM_DESR_LEFT:
    res |= PAD_LEFT;
    break;
  case RM_PS2_RIGHT:
  case RM_DESR_RIGHT:
    res |= PAD_RIGHT;
    break;
  case RM_PS2_DOWN:
  case RM_DESR_DOWN:
    res |= PAD_DOWN;
    break;
  case RM_PS2_L1:
  case RM_DESR_L1_PREV:
    res |= PAD_L1;
    break;
  case RM_PS2_R1:
  case RM_DESR_R1_NEXT:
    res |= PAD_R1;
    break;
  case RM_PS2_L2:
  case RM_DESR_L2_SCAN_BACK:
    res |= PAD_L2;
    break;
  case RM_PS2_R2:
  case RM_DESR_R2_SCAN_FORW:
    res |= PAD_R2;
    break;
  case RM_PS2_L3:
  case RM_DESR_L3:
    res |= PAD_L3;
    break;
  case RM_PS2_R3:
  case RM_DESR_R3:
    res |= PAD_R3;
    break;
  }

  prevInputs[2] = res;
  return res;
}

// Reads the and returns only changed inputs
int readRM() {
  int prevInput = prevInputs[2];
  int curInput = pollRM();
  return curInput & ~prevInput;
}

// Blocks until input changes on any of the two gamepads.
// To capture press of any button, pass -1.
int waitForInput(int button) {
  int curInputs;
  while (1) {
    curInputs = (readPad(0, 0) | readPad(1, 0));
    if (isRMEnabled)
      curInputs |= readRM();
    if (curInputs & button)
      return curInputs;
  }
}

// Returns inputs on both gamepads
int pollInput() {
  int curInputs = pollPad(0, 0) | pollPad(1, 0);
  if (isRMEnabled)
    curInputs |= pollRM();
  return curInputs;
}

// Returns input changes
int readInput() {
  int curInputs = readPad(0, 0) | readPad(1, 0);
  if (isRMEnabled)
    curInputs |= readRM();
  return curInputs;
}

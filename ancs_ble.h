#ifndef ANCS_BLE_H
#define ANCS_BLE_H

#include <stdint.h>

#define ANCS_DEVICE_NAME "Watchy 7SEG"

struct AncsCounts {
  uint16_t calls;
  uint16_t messages;
  uint16_t alerts;
};

bool ancsBleStart(bool requireBond = false);
bool ancsBleHasBond();
void ancsBleSleep();
void ancsBleProcess();
bool ancsBleConnected();
bool ancsBleSubscribed();
uint32_t ancsBlePasskey();
void ancsBleCounts(AncsCounts &counts);
bool ancsBleBusy();

#define ANCS_PREVIEW_MAX 3

struct AncsPreviewItem {
  char label[13];
  char title[41];
  char time[6];
};

int ancsBlePreview(AncsPreviewItem *out, int max);

#endif

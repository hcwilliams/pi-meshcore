#pragma once

#include <stdio.h>
#include "LinuxSX1262.h"
#include "RadioLibWrappers.h"

class LinuxSX1262Wrapper : public RadioLibWrapper {
public:
  LinuxSX1262Wrapper(LinuxSX1262& radio, mesh::MainBoard& board) : RadioLibWrapper(radio, board) { }

  void setParams(float freq, float bw, uint8_t sf, uint8_t cr) override {
    ((LinuxSX1262 *)_radio)->setFrequency(freq);
    ((LinuxSX1262 *)_radio)->setSpreadingFactor(sf);
    ((LinuxSX1262 *)_radio)->setBandwidth(bw);
    ((LinuxSX1262 *)_radio)->setCodingRate(cr);
    updatePreamble(sf);
  }

  // Diagnostic: one line per reception, good or corrupted, with the frequency offset the chip
  // measured for it. A large or drifting offset makes packets fail their checksum on this narrow channel.
  int recvRaw(uint8_t* bytes, int sz) override {
    uint32_t errs = getPacketsRecvErrors();
    int len = RadioLibWrapper::recvRaw(bytes, sz);
    bool bad = getPacketsRecvErrors() != errs;
#ifdef LINUX_RADIO_DIAG
    if (len > 0 || bad) {
      LinuxSX1262* r = (LinuxSX1262 *)_radio;
      printf("RXDIAG %s len=%d snr=%.2f rssi=%.0f ferr=%.0f\n", bad ? "crc" : "ok", len, r->getSNR(), r->getRSSI(), r->getFrequencyError());
      fflush(stdout);
    }
#else
    (void)bad;
#endif
    return len;
  }

  bool isReceivingPacket() override {
    return ((LinuxSX1262 *)_radio)->isReceiving();
  }
  float getCurrentRSSI() override {
    return ((LinuxSX1262 *)_radio)->getRSSI(false);
  }
  float getLastRSSI() const override { return ((LinuxSX1262 *)_radio)->getRSSI(); }
  float getLastSNR() const override { return ((LinuxSX1262 *)_radio)->getSNR(); }

  float packetScore(float snr, int packet_len) override {
    int sf = ((LinuxSX1262 *)_radio)->spreadingFactor;
    return packetScoreInt(snr, sf, packet_len);
  }
  uint8_t getSpreadingFactor() const override { return ((LinuxSX1262 *)_radio)->spreadingFactor; }

  bool setRxBoostedGainMode(bool en) override {
    return ((LinuxSX1262 *)_radio)->setRxBoostedGainMode(en) == RADIOLIB_ERR_NONE;
  }
  bool getRxBoostedGainMode() const override {
    return ((LinuxSX1262 *)_radio)->getRxBoostedGainMode();
  }
};

#pragma once

// The repeater daemon's `radio_driver`. By default it forwards everything to the SPI SX1262
// wrapper, exactly as before. When meshcored.ini sets `radio_modem`, it forwards to a
// KissModemRadio (USB modem) instead, and the SPI radio is never initialised or touched.
//
// The choice is made once, in radio_init(), by selectModem().

#include <helpers/linux/KissModemRadio.h>

template <class SpiWrapper>
class LinuxRadioSwitch : public mesh::Radio {
  SpiWrapper* _spi;
  KissModemRadio _modem;
  bool _use_modem;

public:
  explicit LinuxRadioSwitch(SpiWrapper& spi) : _spi(&spi), _use_modem(false) { }

  void selectModem(const char* path, int baud, int max_power) {
    _modem.setDevice(path, baud);
    _modem.setMaxPower(max_power);
    _use_modem = true;
  }
  bool usingModem() const { return _use_modem; }
  KissModemRadio& modem() { return _modem; }

#define SWITCH_CALL(call) (_use_modem ? _modem.call : _spi->call)

  // mesh::Radio
  void begin() override { SWITCH_CALL(begin()); }
  int recvRaw(uint8_t* bytes, int sz) override { return SWITCH_CALL(recvRaw(bytes, sz)); }
  uint32_t getEstAirtimeFor(int len_bytes) override { return SWITCH_CALL(getEstAirtimeFor(len_bytes)); }
  float packetScore(float snr, int packet_len) override { return SWITCH_CALL(packetScore(snr, packet_len)); }
  bool startSendRaw(const uint8_t* bytes, int len) override { return SWITCH_CALL(startSendRaw(bytes, len)); }
  bool isSendComplete() override { return SWITCH_CALL(isSendComplete()); }
  void onSendFinished() override { SWITCH_CALL(onSendFinished()); }
  void loop() override { SWITCH_CALL(loop()); }
  int getNoiseFloor() const override { return SWITCH_CALL(getNoiseFloor()); }
  void triggerNoiseFloorCalibrate(int threshold) override { SWITCH_CALL(triggerNoiseFloorCalibrate(threshold)); }
  void setCADEnabled(bool enable) override { SWITCH_CALL(setCADEnabled(enable)); }
  void resetAGC() override { SWITCH_CALL(resetAGC()); }
  bool isInRecvMode() const override { return SWITCH_CALL(isInRecvMode()); }
  bool isReceiving() override { return SWITCH_CALL(isReceiving()); }
  float getLastRSSI() const override { return SWITCH_CALL(getLastRSSI()); }
  float getLastSNR() const override { return SWITCH_CALL(getLastSNR()); }

  // the RadioLibWrapper surface the repeater code calls on `radio_driver`
  void setParams(float freq, float bw, uint8_t sf, uint8_t cr) { SWITCH_CALL(setParams(freq, bw, sf, cr)); }
  void setTxPower(int8_t dbm) { SWITCH_CALL(setTxPower(dbm)); }
  bool setRxBoostedGainMode(bool en) { return SWITCH_CALL(setRxBoostedGainMode(en)); }
  bool getRxBoostedGainMode() const { return SWITCH_CALL(getRxBoostedGainMode()); }
  bool configSideDetectors(const uint8_t sideDetSFs[], uint8_t num, float bw) {
    return SWITCH_CALL(configSideDetectors(sideDetSFs, num, bw));
  }
  uint8_t getSpreadingFactor() const { return SWITCH_CALL(getSpreadingFactor()); }
  uint32_t getPacketsRecv() const { return SWITCH_CALL(getPacketsRecv()); }
  uint32_t getPacketsSent() const { return SWITCH_CALL(getPacketsSent()); }
  uint32_t getPacketsRecvErrors() const { return SWITCH_CALL(getPacketsRecvErrors()); }
  void resetStats() { SWITCH_CALL(resetStats()); }
  // In modem mode the seed comes from the kernel: the SPI radio must not be touched.
  uint32_t getRngSeed() { return _use_modem ? _modem.getRngSeed() : _spi->getRngSeed(); }

#undef SWITCH_CALL
};

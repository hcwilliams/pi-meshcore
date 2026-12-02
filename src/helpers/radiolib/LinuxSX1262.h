#pragma once

#include <RadioLib.h>

#define SX126X_IRQ_HEADER_VALID                     0b0000010000  //  4     4     valid LoRa header received
#define SX126X_IRQ_PREAMBLE_DETECTED           0x04
#define SX126X_PREAMBLE_LENGTH 16

extern LinuxBoard board;

class LinuxSX1262 : public SX1262 {
  public:
    LinuxSX1262(Module *mod) : SX1262(mod) { }

    bool std_init(SPIClass* spi = NULL)
    {
      LinuxConfig config = board.config;

      Serial.printf("Radio begin %f %f %d %d %f\n", config.lora_freq, config.lora_bw, config.lora_sf, config.lora_cr, config.lora_tcxo);
      int status = begin(config.lora_freq, config.lora_bw, config.lora_sf, config.lora_cr, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, config.lora_tx_power, SX126X_PREAMBLE_LENGTH, config.lora_tcxo);
      // if radio init fails with -707/-706, try again with tcxo voltage set to 0.0f
      if (status == RADIOLIB_ERR_SPI_CMD_FAILED || status == RADIOLIB_ERR_SPI_CMD_INVALID) {
        status = begin(config.lora_freq, config.lora_bw, config.lora_sf, config.lora_cr, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, config.lora_tx_power, SX126X_PREAMBLE_LENGTH, 0.0f);
      }
      if (status != RADIOLIB_ERR_NONE) {
        Serial.print("ERROR: radio init failed: ");
        Serial.println(status);
        return false;  // fail
      }

      setCRC(1);

      setCurrentLimit(config.current_limit);
      setDio2AsRfSwitch(config.dio2_as_rf_switch);
      setRxBoostedGainMode(config.rx_boosted_gain);
      if (config.lora_rxen_pin != RADIOLIB_NC || config.lora_txen_pin != RADIOLIB_NC) {
        setRfSwitchPins(config.lora_rxen_pin, config.lora_txen_pin);
      }

      return true;
    }

    // The same bring-up as std_init(), but from explicit settings instead of board.config: for a second
    // radio in a process whose board.config describes the first (the companion's Yagi radio).
    bool init_custom(float freq, float bw, uint8_t sf, uint8_t cr, int8_t tx_power, float tcxo, float current_limit,
                     bool dio2_as_rf_switch, bool rx_boosted_gain, uint32_t rxen_pin, uint32_t txen_pin)
    {
      int status = begin(freq, bw, sf, cr, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, tx_power, SX126X_PREAMBLE_LENGTH, tcxo);
      if (status == RADIOLIB_ERR_SPI_CMD_FAILED || status == RADIOLIB_ERR_SPI_CMD_INVALID) {
        status = begin(freq, bw, sf, cr, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, tx_power, SX126X_PREAMBLE_LENGTH, 0.0f);
      }
      if (status != RADIOLIB_ERR_NONE) {
        init_status = status;
        return false;
      }
      setCRC(1);
      setCurrentLimit(current_limit);
      setDio2AsRfSwitch(dio2_as_rf_switch);
      setRxBoostedGainMode(rx_boosted_gain);
      if (rxen_pin != RADIOLIB_NC || txen_pin != RADIOLIB_NC) {
        setRfSwitchPins(rxen_pin, txen_pin);
      }
      return true;
    }
    int init_status = 0;   // RadioLib status of the last failed init_custom()

    bool isReceiving() {
      uint16_t irq = getIrqFlags();
      bool detected = (irq & SX126X_IRQ_HEADER_VALID) || (irq & SX126X_IRQ_PREAMBLE_DETECTED);
      return detected;
    }

    bool getRxBoostedGainMode() {
      uint8_t rxGain = 0;
      readRegister(RADIOLIB_SX126X_REG_RX_GAIN, &rxGain, 1);
      return (rxGain == RADIOLIB_SX126X_RX_GAIN_BOOSTED);
    }
};

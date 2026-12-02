#include <Arduino.h>
#include "target.h"

#ifdef LINUX_SHARED_RADIO_CLIENT

#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <string>

LinuxBoard board;
SharedRadioClient radio_shared;
LinuxRTCClock rtc_clock;
SensorManager sensors;

// The optional second radio. Nothing here is touched unless yagi_spidev is set in companion.ini.
class YagiHal : public ArduinoHal {
public:
  YagiHal(SPIClass &spi, SPISettings spiSettings) : ArduinoHal(spi, spiSettings) { }
  void spiTransfer(uint8_t *out, size_t len, uint8_t *in) {
    memcpy(in, out, len);
    spi->transfer(in, len);
  }
};
static LinuxSX1262* yagi_chip = NULL;
static LinuxSX1262Wrapper* yagi_wrapper = NULL;

static DualRadio::Hooks makeHooks() {
  DualRadio::Hooks h;
  h.main_loopback = []() { return radio_shared.lastRxWasLoopback(); };   // from the co-hosted repeater
  h.hub_params = [](float& f, float& bw, uint8_t& sf, uint8_t& cr, int8_t& tx) { return radio_shared.getHubParams(f, bw, sf, cr, tx); };
  h.main_connected = []() { return radio_shared.isConnected(); };
  h.rng_seed = []() { return radio_shared.getRngSeed(); };
  h.yagi_set_params = [](float f, float bw, uint8_t sf, uint8_t cr) {
    if (yagi_chip == NULL || yagi_wrapper == NULL) return false;
    int st = yagi_chip->setFrequency(f);
    st |= yagi_chip->setBandwidth(bw);
    st |= yagi_chip->setSpreadingFactor(sf);
    st |= yagi_chip->setCodingRate(cr);
    if (st != RADIOLIB_ERR_NONE) {
      printf("Yagi radio: refused %.3f MHz BW %.1f SF%d CR%d (RadioLib status %d)\n", f, bw, sf, cr, st);
      return false;
    }
    yagi_wrapper->updatePreamble(sf);
    yagi_wrapper->resetAGC();   // back to receiving on the new settings
    printf("Yagi radio: now %.3f MHz BW %.1f SF%d CR%d (the shared radio's settings)\n", f, bw, sf, cr);
    return true;
  };
  return h;
}

DualRadio radio_driver(radio_shared, makeHooks());

// Identity keys come from the kernel's RNG (there is no radio to listen to).
class UrandomRNG : public mesh::RNG {
public:
  void random(uint8_t* dest, size_t sz) override {
    int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    size_t got = 0;
    while (fd >= 0 && got < sz) {
      ssize_t n = ::read(fd, dest + got, sz - got);
      if (n <= 0) break;
      got += n;
    }
    if (fd >= 0) ::close(fd);
    if (got < sz) {
      printf("FATAL: cannot read /dev/urandom\n");
      exit(1);
    }
  }
};

extern int initGPIOPin(uint8_t pinNum, const std::string gpioChipName, uint8_t line);   // LinuxBoard.cpp

// Bring up the Yagi radio if companion.ini configures one. Any failure is reported (status, log) and leaves
// the companion running on the shared radio alone.
static void yagi_init() {
  const LinuxConfig& c = board.config;
  radio_driver.setYagiConfigured(c.yagiConfigured());
  if (!c.yagiConfigured()) return;   // the usual case: no SPI, no GPIO

  auto fail = [](const char* why) {
    printf("Yagi radio: NOT available (%s); the companion runs on the shared radio only\n", why);
    radio_driver.setYagiFailed(why);
  };
#ifndef ARDULINUX_HARDWARE
  fail("this build has no libgpiod/spidev support");
  return;
#else
  static char why[128];
  // Opening the device is checked here first: SPI.begin() would quietly fall back to a simulator.
  int fd = ::open(c.yagi_spidev, O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    snprintf(why, sizeof(why), "cannot open %s: %s", c.yagi_spidev, strerror(errno));
    fail(why);
    return;
  }
  ::close(fd);
  // yagi_nss_pin is optional: on the RAK6421 HAT the chip select belongs to the kernel's SPI driver
  // (spidev0.0 = CS0), as it does for the repeater daemon's lora_nss_pin, and claiming it would fail.
  if (c.yagi_irq_pin == RADIOLIB_NC || c.yagi_busy_pin == RADIOLIB_NC) {
    fail("yagi_irq_pin and yagi_busy_pin must both be set");
    return;
  }
  printf("Yagi radio: %s, pins NSS=%d BUSY=%d IRQ=%d RESET=%d\n", c.yagi_spidev, (int)c.yagi_nss_pin, (int)c.yagi_busy_pin,
         (int)c.yagi_irq_pin, (int)c.yagi_reset_pin);

  std::string chip = c.yagi_gpiochip[0] ? c.yagi_gpiochip : c.lora_gpiochip;
  uint32_t pins[6 + LinuxConfig::MAX_ENABLE_PINS];
  int n = 0, failures = 0;
  pins[n++] = c.yagi_busy_pin; pins[n++] = c.yagi_irq_pin;
  if (c.yagi_nss_pin != RADIOLIB_NC) pins[n++] = c.yagi_nss_pin;
  if (c.yagi_reset_pin != RADIOLIB_NC) pins[n++] = c.yagi_reset_pin;
  if (c.yagi_rxen_pin != RADIOLIB_NC) pins[n++] = c.yagi_rxen_pin;
  if (c.yagi_txen_pin != RADIOLIB_NC) pins[n++] = c.yagi_txen_pin;
  for (int i = 0; i < c.num_yagi_enable_pins; i++) pins[n++] = c.yagi_enable_pins[i];
  for (int i = 0; i < n; i++) failures += initGPIOPin(pins[i], chip, pins[i]);   // a line another process holds fails here
  if (failures > 0) {
    snprintf(why, sizeof(why), "%d GPIO line(s) could not be claimed (held by another process, or wrong pins)", failures);
    fail(why);
    return;
  }
  for (int i = 0; i < c.num_yagi_enable_pins; i++) {
    printf("Yagi radio: enable pin %d -> HIGH\n", (int)c.yagi_enable_pins[i]);
    pinMode(c.yagi_enable_pins[i], OUTPUT);
    digitalWrite(c.yagi_enable_pins[i], HIGH);
  }
  if (c.num_yagi_enable_pins > 0) delay(100);   // let the module's supply rail settle before the radio is probed

  SPI.begin(c.yagi_spidev, 2000000);
  static SPISettings spiSettings(2000000, MSBFIRST, SPI_MODE0);
  static YagiHal hal(SPI, spiSettings);
  Module* mod = new Module(&hal, c.yagi_nss_pin, c.yagi_irq_pin, c.yagi_reset_pin, c.yagi_busy_pin);
  yagi_chip = new LinuxSX1262(mod);
  // Starts on the build's default settings; the hub's are applied as soon as they are known (DualRadio::loop).
  if (!yagi_chip->init_custom(c.lora_freq, c.lora_bw, c.lora_sf, c.lora_cr, c.yagi_tx_power, c.yagi_tcxo, c.current_limit,
                              c.yagi_dio2_as_rf_switch, c.yagi_rx_boost, c.yagi_rxen_pin, c.yagi_txen_pin)) {
    snprintf(why, sizeof(why), "the SX1262 did not answer (RadioLib status %d): wrong pins or wiring, or the SPI device is in use", yagi_chip->init_status);
    delete yagi_chip; yagi_chip = NULL;
    fail(why);
    return;
  }
  yagi_wrapper = new LinuxSX1262Wrapper(*yagi_chip, board);
  yagi_wrapper->begin();
  yagi_wrapper->setTxPower(c.yagi_tx_power);
  radio_driver.attachYagi(yagi_wrapper);
  printf("Yagi radio: up, TX power %d dBm, RX boost %s. It takes the shared radio's frequency, BW, SF and CR once the hub reports them.\n",
         (int)c.yagi_tx_power, c.yagi_rx_boost ? "on" : "off");
#endif
}

bool radio_init() {
  rtc_clock.begin();
  if (radio_shared.connectTo(board.config.radio_share_path)) {
    printf("Shared radio: connected to %s\n", board.config.radio_share_path);
  } else {
    printf("Shared radio: %s not available yet (is meshcored running with radio_share_path set?), will keep trying\n",
           board.config.radio_share_path);
  }
  yagi_init();
  return true;   // the repeater daemon may start later
}

uint32_t radio_get_rng_seed() {
  return radio_driver.getRngSeed();
}

// radio settings belong to the repeater daemon
void radio_set_params(float freq, float bw, uint8_t sf, uint8_t cr) { }
void radio_set_tx_power(uint8_t dbm) { }

mesh::LocalIdentity radio_new_identity() {
  UrandomRNG rng;
  return mesh::LocalIdentity(&rng);
}

#else

#include <fcntl.h>
#include <unistd.h>

class ArduLinuxHal : public ArduinoHal
{
public:
  ArduLinuxHal(SPIClass &spi, SPISettings spiSettings) : ArduinoHal(spi, spiSettings){};
  void spiTransfer(uint8_t *out, size_t len, uint8_t *in) {
    memcpy(in, out, len);
    spi->transfer(in, len);
  }
};

LinuxBoard board;

SPISettings spiSettings = SPISettings(2000000, MSBFIRST, SPI_MODE0);
ArduinoHal *hal = new ArduLinuxHal(SPI, spiSettings);
RADIO_CLASS radio = new Module(hal, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC);
WRAPPER_CLASS spi_radio_driver(radio, board);
LinuxRadioSwitch<WRAPPER_CLASS> radio_driver(spi_radio_driver);

LinuxRTCClock rtc_clock;
EnvironmentSensorManager sensors;

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true);
#endif

// Identity keys come from the kernel's RNG when there is no SPI radio to listen to (modem mode).
class ModemUrandomRNG : public mesh::RNG {
public:
  void random(uint8_t* dest, size_t sz) override {
    int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    size_t got = 0;
    while (fd >= 0 && got < sz) {
      ssize_t n = ::read(fd, dest + got, sz - got);
      if (n <= 0) break;
      got += n;
    }
    if (fd >= 0) ::close(fd);
    if (got < sz) {
      printf("FATAL: cannot read /dev/urandom\n");
      exit(1);
    }
  }
};

bool radio_init() {
  rtc_clock.begin();

  if (board.config.radio_modem[0]) {
    // USB KISS modem instead of the SPI radio. The SPI radio is left completely alone (another
    // process may own that device); the modem is opened (and re-opened if unplugged) by loop().
    radio_driver.selectModem(board.config.radio_modem, board.config.radio_modem_baud, board.config.radio_modem_max_power);
    printf("Radio: KISS modem on %s (max tx power %d)\n", board.config.radio_modem, board.config.radio_modem_max_power);
    return true;
  }

  radio = new Module(hal, board.config.lora_nss_pin, board.config.lora_irq_pin, board.config.lora_reset_pin, board.config.lora_busy_pin);
  return radio.std_init(&SPI);
}

uint32_t radio_get_rng_seed() {
  if (radio_driver.usingModem()) return radio_driver.getRngSeed();
  return radio.random(0x7FFFFFFF);
}

void radio_set_params(float freq, float bw, uint8_t sf, uint8_t cr) {
  if (radio_driver.usingModem()) { radio_driver.setParams(freq, bw, sf, cr); return; }
  radio.setFrequency(freq);
  radio.setSpreadingFactor(sf);
  radio.setBandwidth(bw);
  radio.setCodingRate(cr);
}

void radio_set_tx_power(uint8_t dbm) {
  if (radio_driver.usingModem()) { radio_driver.setTxPower((int8_t)dbm); return; }
  radio.setOutputPower(dbm);
}

mesh::LocalIdentity radio_new_identity() {
  if (radio_driver.usingModem()) {
    ModemUrandomRNG urng;
    return mesh::LocalIdentity(&urng);
  }
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);  // create new random identity
}

#endif

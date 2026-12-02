#pragma once

#include <MeshCore.h>
#include <Arduino.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <errno.h>
#include <unistd.h>
#include <RadioLib.h>
#include <helpers/KeyValueStore.h>

class LinuxConfig {
public:
  float lora_freq = LORA_FREQ;
  float lora_bw = LORA_BW;
  uint8_t lora_sf = LORA_SF;
#ifdef LORA_CR
  uint8_t lora_cr = LORA_CR;
#else
  uint8_t lora_cr = 5;
#endif

  uint32_t lora_irq_pin = RADIOLIB_NC;
  uint32_t lora_reset_pin = RADIOLIB_NC;
  uint32_t lora_nss_pin = RADIOLIB_NC;
  uint32_t lora_busy_pin = RADIOLIB_NC;
  uint32_t lora_rxen_pin = RADIOLIB_NC;
  uint32_t lora_txen_pin = RADIOLIB_NC;

  // Extra GPIOs driven HIGH before radio init, e.g. the module power/enable
  // lines on the RAK6421 WisBlock Pi HAT ("lora_enable_pins = 12,13").
  static const int MAX_ENABLE_PINS = 4;
  uint32_t lora_enable_pins[MAX_ENABLE_PINS];
  int num_enable_pins = 0;

  int8_t lora_tx_power = 22;
  float current_limit = 140;
  bool dio2_as_rf_switch = false;
  bool rx_boosted_gain = true;

  char* spidev = "/dev/spidev0.0";
  char* lora_gpiochip = "gpiochip0";

  // Local CLI console path. Empty => a per-user default
  // ($XDG_RUNTIME_DIR/meshcore/console, else /tmp/meshcore-<uid>/console).
  // Connect with `meshcore-cli -r -s <path>`.
  char* console_path = "";

  // Unix socket used to share the radio with a companion daemon (see
  // helpers/linux/SharedRadio.h). In the repeater, empty => sharing off. The
  // companion daemon always needs it and defaults to /run/meshcored/radio.
#ifdef LINUX_SHARED_RADIO_CLIENT
  char* radio_share_path = "/run/meshcored/radio";
#else
  char* radio_share_path = "";
#endif

  // Repeater only: use a MeshCore KISS USB modem (examples/kiss_modem) as the radio instead of
  // the SPI SX1262. Empty => SPI, exactly as before. When set, the SPI device and the LoRa GPIOs
  // are never opened. See helpers/linux/KissModemRadio.h.
  char* radio_modem = "";
  int radio_modem_baud = 115200;       // nominal; USB CDC ignores it
  // The modem board's amplifier adds about 8 dB to the SX1262 setting, so every power value sent
  // to the modem (lora_tx_power, "set tx") is clamped to this.
  int radio_modem_max_power = 16;

  // Companion daemon only: the web page / WebSocket listener.
  char* web_bind = "0.0.0.0";
  int web_port = 8080;
  char* web_password = "";

  // Companion daemon only: the public node directory behind the online map, fetched once a day so
  // the page can name and place repeaters it has no advert from. Off unless the INI names an address:
  // the daemon makes no outside connection that was not asked for.
  char* directory_url = "off";
  int directory_km = 700;          // keep the nodes within this distance of the node's own position
  char* observer_url = "off";      // the analyzers asked which observers heard this node's packets; "off" (the default): never
  char* directory_center = "";     // "lat,lon" to use instead of the node's own position

  // Companion daemon only: how many unacknowledged direct-message tries along a stored route before
  // the route is removed and the message floods (0: never remove it, give up after 3). 0, 3, 4 or 5.
  // The page's Settings can override it (kept in web_prefs.json); this is the default.
  int web_route_tries = 4;

  float lora_tcxo = 1.8f;

  // Companion daemon only: an optional second radio of its own, on a directional (Yagi) antenna. It is
  // configured by yagi_spidev: with that empty (the default) the companion never touches SPI or GPIO.
  // The radio's frequency, bandwidth, SF and CR are not set here: they follow what the repeater
  // daemon's shared radio uses. See "Yagi radio" in README.md.
  char* yagi_spidev = "";
  char* yagi_gpiochip = "";          // empty => lora_gpiochip
  uint32_t yagi_irq_pin = RADIOLIB_NC;
  uint32_t yagi_reset_pin = RADIOLIB_NC;
  uint32_t yagi_busy_pin = RADIOLIB_NC;
  uint32_t yagi_nss_pin = RADIOLIB_NC;
  uint32_t yagi_rxen_pin = RADIOLIB_NC;
  uint32_t yagi_txen_pin = RADIOLIB_NC;
  uint32_t yagi_enable_pins[MAX_ENABLE_PINS];
  int num_yagi_enable_pins = 0;
  float yagi_tcxo = 1.8f;
  bool yagi_dio2_as_rf_switch = false;
  bool yagi_rx_boost = true;
  int8_t yagi_tx_power = 22;         // clamped to 22 dBm (the SX1262's limit)
  bool yagiConfigured() const { return yagi_spidev != NULL && yagi_spidev[0] != 0; }

  // "12,13" or "12 13" -> pins[]; returns how many (at most max). Shared by lora_enable_pins and yagi_enable_pins.
  static int parsePinList(char* value, uint32_t* pins, int max, const char* key);

  char *advert_name = "Linux Repeater";
  char *admin_password = "password";
  float lat = 0.0f;
  float lon = 0.0f;

  int load(const char *filename);
};

class LinuxBoard : public mesh::MainBoard {
protected:
  uint8_t startup_reason;
  uint8_t btn_prev_state;

public:
  void begin();

  uint16_t getBattMilliVolts() override {
    return 0;
  }

  uint8_t getStartupReason() const override { return startup_reason; }

  const char* getManufacturerName() const override {
#ifdef LINUX_SHARED_RADIO_CLIENT
    return "Linux Companion";
#else
    return "Linux";
#endif
  }

  int buttonStateChanged() {
    return 0;
  }

  void powerOff() override {
    exit(0);
  }

  void reboot() override {
    exit(3);   // not 0: the systemd units restart the daemon on failure only, and a clean exit would leave it stopped
  }

  // Upstream attaches variant-specific prefs to the 'custom' Json object; the
  // linux target carries its runtime config in meshcored.ini instead, so this
  // is a no-op, matching ESP32Board/NRF52Board/STM32Board.
  void attachDynamicPrefs(KeyValueStore* prefs) { }

  void sleep(uint32_t secs) override {
    // A daemon has nothing to gain from a long sleep, and nothing would wake it for a packet or the
    // companion's socket: whatever was asked for, only yield briefly so the loop does not spin.
    usleep(secs > 0 ? 50000 : 10000);
  }

  LinuxConfig config;
};

class LinuxRTCClock : public mesh::RTCClock {
public:
  LinuxRTCClock() { }
  void begin() {
  }
  uint32_t getCurrentTime() override {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec;
  }
  void setCurrentTime(uint32_t time) override {
    struct timeval tv;
    tv.tv_sec = time;
    tv.tv_usec = 0;
    settimeofday(&tv, NULL);
  }
};

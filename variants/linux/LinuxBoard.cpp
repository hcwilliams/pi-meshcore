#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <exception>
#ifdef ARDULINUX_HARDWARE
#include "linux/gpio/LinuxGPIOPin.h"
#endif
#include "LinuxBoard.h"
#include "AppInfo.h"

#ifdef LINUX_SHARED_RADIO_CLIENT
// A different app name gives the companion its own default data directory
// (~/.local/share/meshcored-companion), so it never shares an identity with
// the repeater daemon.
const char *ardulinuxAppName        = "meshcored-companion";
const char *ardulinuxAppDescription = "a meshcore companion node for linux, sharing the repeater daemon's radio";
#else
const char *ardulinuxAppName        = "meshcored";
const char *ardulinuxAppDescription = "a meshcore daemon for linux";
#endif
const char *ardulinuxAppBugAddress  = "https://github.com/meshcore-dev/MeshCore";

int initGPIOPin(uint8_t pinNum, const std::string gpioChipName, uint8_t line)
{
#ifdef ARDULINUX_HARDWARE
  char gpio_name[32];
  snprintf(gpio_name, sizeof(gpio_name), "GPIO%d", pinNum);

  try {
    GPIOPin *csPin;
    csPin = new LinuxGPIOPin(pinNum, gpioChipName.c_str(), line, gpio_name);
    csPin->setSilent();
    gpioBind(csPin);
    return 0;
  } catch (const std::exception& e) {
    printf("ERROR: cannot claim GPIO line %d on %s for pin %d: %s\n",
           (int)line, gpioChipName.c_str(), (int)pinNum, e.what());
    return 1;
  } catch (...) {
    printf("ERROR: cannot claim GPIO line %d on %s for pin %d (unknown exception)\n",
           (int)line, gpioChipName.c_str(), (int)pinNum);
    return 1;
  }
#else
  return 0;
#endif
}

void ardulinuxSetup() {
}

extern bool realHardware;   // ArduLinux core (ArduLinuxGPIO.h)

#ifdef LINUX_SHARED_RADIO_CLIENT
// The companion daemon has no hardware of its own: the repeater daemon owns the
// SPI device and GPIO lines, and the radio is reached through its socket.

void LinuxBoard::begin() {
  // The core sleeps 100 ms after every loop() unless a GPIO pin has been bound.
  // This daemon binds none, but must still service its sockets promptly; its own
  // loop() does the pacing.
  realHardware = true;

  const char* path = getenv("MESHCORED_CONFIG");   // override, e.g. to run a second instance
  if (path == NULL || *path == 0) path = "/etc/meshcored/companion.ini";
  if (config.load(path) != 0) {
    printf("No %s, using defaults\n", path);
  }
}
#else
void LinuxBoard::begin() {
#ifndef ARDULINUX_HARDWARE
  printf("FATAL: meshcored was built without libgpiod support; all GPIO/I2C\n"
         "       operations would be simulated and the radio cannot be driven.\n"
         "       Install pkg-config and libgpiod-dev on the build machine, clear\n"
         "       the PlatformIO cache, and rebuild:\n"
         "         sudo apt install -y pkg-config libgpiod-dev\n"
         "         rm -rf ~/.platformio/platforms/ardulinux* .pio\n"
         "         pio run -e linux_repeater\n");
  exit(1);
#endif

  const char* path = getenv("MESHCORED_CONFIG");   // override the config file location
  if (path == NULL || *path == 0) path = "/etc/meshcored/meshcored.ini";
  config.load(path);

  if (config.radio_modem[0]) {
    // The radio is a USB modem: the SPI device and the LoRa GPIOs belong to someone else.
    // No GPIO pin is bound in this mode, so the core would sleep 100 ms after every loop():
    // longer than the modem's polls and too slow for the companion's socket.
    realHardware = true;
    printf("Radio: KISS modem %s (SPI and LoRa GPIOs not used)\n", config.radio_modem);
    return;
  }

  printf("SPI begin %s\n", config.spidev);
  SPI.begin(config.spidev, 2000000);

  printf("LoRa pins NSS=%d BUSY=%d IRQ=%d RESET=%d TX=%d RX=%d\n",
         (int)config.lora_nss_pin,
         (int)config.lora_busy_pin,
         (int)config.lora_irq_pin,
         (int)config.lora_reset_pin,
         (int)config.lora_rxen_pin,
         (int)config.lora_txen_pin);

  int failures = 0;
  if (config.lora_nss_pin != RADIOLIB_NC) {
    failures += initGPIOPin(config.lora_nss_pin, config.lora_gpiochip, config.lora_nss_pin);
  }
  if (config.lora_busy_pin != RADIOLIB_NC) {
    failures += initGPIOPin(config.lora_busy_pin, config.lora_gpiochip, config.lora_busy_pin);
  }
  if (config.lora_irq_pin != RADIOLIB_NC) {
    failures += initGPIOPin(config.lora_irq_pin, config.lora_gpiochip, config.lora_irq_pin);
  }
  if (config.lora_reset_pin != RADIOLIB_NC) {
    failures += initGPIOPin(config.lora_reset_pin, config.lora_gpiochip, config.lora_reset_pin);
  }
  if (config.lora_rxen_pin != RADIOLIB_NC) {
    failures += initGPIOPin(config.lora_rxen_pin, config.lora_gpiochip, config.lora_rxen_pin);
  }
  if (config.lora_txen_pin != RADIOLIB_NC) {
    failures += initGPIOPin(config.lora_txen_pin, config.lora_gpiochip, config.lora_txen_pin);
  }

  for (int i = 0; i < config.num_enable_pins; i++) {
    failures += initGPIOPin(config.lora_enable_pins[i], config.lora_gpiochip, config.lora_enable_pins[i]);
  }

  if (failures > 0) {
    printf("FATAL: %d GPIO pin(s) failed to bind; cannot start radio.\n", failures);
    exit(1);
  }

  if (config.num_enable_pins > 0) {
    for (int i = 0; i < config.num_enable_pins; i++) {
      printf("LoRa enable pin %d -> HIGH\n", (int)config.lora_enable_pins[i]);
      pinMode(config.lora_enable_pins[i], OUTPUT);
      digitalWrite(config.lora_enable_pins[i], HIGH);
    }
    delay(100);   // let the module's supply rail settle before the radio is probed
  }
}
#endif

void trim(char *str) {
  char *end;
  while (isspace((unsigned char)*str)) str++;
  if (*str == 0) { *str = 0; return; }
  end = str + strlen(str) - 1;
  while (end > str && isspace((unsigned char)*end)) end--;
  end[1] = '\0';
}

char *safe_copy(char *value, size_t maxlen) {
  char *retval;
  size_t length = strlen(value) + 1;
  if (length > maxlen) length = maxlen;

  retval = (char *)malloc(length);
  strncpy(retval, value, length - 1);
  retval[length - 1] = '\0';
  return retval;
}

int LinuxConfig::parsePinList(char *value, uint32_t *pins, int max, const char *key) {
  // comma/space separated list of BCM GPIO numbers
  int n = 0;
  char *tok = strtok(value, ", \t");
  while (tok) {
    if (n >= max) {
      printf("WARNING: %s: at most %d pins supported, ignoring the rest\n", key, max);
      break;
    }
    pins[n++] = atoi(tok);
    tok = strtok(NULL, ", \t");
  }
  return n;
}

int LinuxConfig::load(const char *filename) {
  FILE *f = fopen(filename, "r");
  if (!f) return -1;

  char line[512];
  while (fgets(line, sizeof(line), f)) {
    char *p = line;
    // skip whitespace
    while (isspace(*p)) p++;
    // skip empty lines and comments
    if (*p == '\0' || *p == '#' || *p == ';') continue;

    char *key = p;
    while (*p && !isspace(*p) && *p != '=') p++;
    if (*p == '\0') continue;
    *p++ = '\0';

    while (*p && (isspace(*p) || *p == '=')) p++;
    char *value = p;
    p = value;
    while (*p && *p != '\n' && *p != '\r' && *p != '#' && *p != ';') p++;
    *p = '\0';

    trim(key);
    trim(value);

    // strip optional surrounding quotes from string values
    {
      size_t vlen = strlen(value);
      if (vlen >= 2 && (value[0] == '"' || value[0] == '\'') && value[vlen-1] == value[0]) {
        value[vlen-1] = '\0';
        value++;
      }
    }

    if (strcmp(key, "spidev") == 0)         spidev = safe_copy(value, 32);
    else if (strcmp(key, "lora_gpiochip") == 0) lora_gpiochip = safe_copy(value, 32);
    else if (strcmp(key, "console_path") == 0) console_path = safe_copy(value, 108);
    else if (strcmp(key, "radio_share_path") == 0) radio_share_path = safe_copy(value, 108);
    else if (strcmp(key, "radio_modem") == 0)      radio_modem = safe_copy(value, 200);
    else if (strcmp(key, "radio_modem_baud") == 0) radio_modem_baud = atoi(value);
    else if (strcmp(key, "radio_modem_max_power") == 0) radio_modem_max_power = atoi(value);
    else if (strcmp(key, "web_bind") == 0)     web_bind = safe_copy(value, 64);
    else if (strcmp(key, "web_port") == 0)     web_port = atoi(value);
    else if (strcmp(key, "web_password") == 0) web_password = safe_copy(value, 128);
    else if (strcmp(key, "directory_url") == 0) directory_url = safe_copy(value, 256);
    else if (strcmp(key, "directory_km") == 0) directory_km = atoi(value);
    else if (strcmp(key, "observer_url") == 0) observer_url = safe_copy(value, 256);
    else if (strcmp(key, "directory_center") == 0) directory_center = safe_copy(value, 64);
    else if (strcmp(key, "web_route_tries") == 0) web_route_tries = atoi(value);
    else if (strcmp(key, "lora_freq") == 0) lora_freq = atof(value);
    else if (strcmp(key, "lora_bw") == 0)   lora_bw = atof(value);
    else if (strcmp(key, "lora_sf") == 0)   lora_sf = (uint8_t)atoi(value);
    else if (strcmp(key, "lora_cr") == 0)   lora_cr = (uint8_t)atoi(value);
    else if (strcmp(key, "lora_tcxo") == 0) lora_tcxo = atof(value);
    else if (strcmp(key, "lora_tx_power") == 0)   lora_tx_power = atoi(value);
    else if (strcmp(key, "current_limit") == 0)  current_limit = atof(value);
    else if (strcmp(key, "dio2_as_rf_switch") == 0)  dio2_as_rf_switch = atoi(value) != 0;
    else if (strcmp(key, "rx_boosted_gain") == 0)  rx_boosted_gain = atoi(value) != 0;

    else if (strcmp(key, "lora_irq_pin") == 0)   lora_irq_pin = atoi(value);
    else if (strcmp(key, "lora_reset_pin") == 0) lora_reset_pin = atoi(value);
    else if (strcmp(key, "lora_nss_pin") == 0)   lora_nss_pin = atoi(value);
    else if (strcmp(key, "lora_busy_pin") == 0)  lora_busy_pin = atoi(value);
    else if (strcmp(key, "lora_rxen_pin") == 0)  lora_rxen_pin = atoi(value);
    else if (strcmp(key, "lora_txen_pin") == 0)  lora_txen_pin = atoi(value);
    else if (strcmp(key, "lora_enable_pins") == 0) num_enable_pins = parsePinList(value, lora_enable_pins, MAX_ENABLE_PINS, key);

    // the companion's optional second (Yagi) radio
    else if (strcmp(key, "yagi_spidev") == 0)    yagi_spidev = safe_copy(value, 32);
    else if (strcmp(key, "yagi_gpiochip") == 0)  yagi_gpiochip = safe_copy(value, 32);
    else if (strcmp(key, "yagi_irq_pin") == 0)   yagi_irq_pin = atoi(value);
    else if (strcmp(key, "yagi_reset_pin") == 0) yagi_reset_pin = atoi(value);
    else if (strcmp(key, "yagi_nss_pin") == 0)   yagi_nss_pin = atoi(value);
    else if (strcmp(key, "yagi_busy_pin") == 0)  yagi_busy_pin = atoi(value);
    else if (strcmp(key, "yagi_rxen_pin") == 0)  yagi_rxen_pin = atoi(value);
    else if (strcmp(key, "yagi_txen_pin") == 0)  yagi_txen_pin = atoi(value);
    else if (strcmp(key, "yagi_enable_pins") == 0) num_yagi_enable_pins = parsePinList(value, yagi_enable_pins, MAX_ENABLE_PINS, key);
    else if (strcmp(key, "yagi_tcxo") == 0)      yagi_tcxo = atof(value);
    else if (strcmp(key, "yagi_dio2_as_rf_switch") == 0) yagi_dio2_as_rf_switch = atoi(value) != 0;
    else if (strcmp(key, "yagi_rx_boost") == 0)  yagi_rx_boost = atoi(value) != 0;
    else if (strcmp(key, "yagi_tx_power") == 0) {
      int v = atoi(value);
      yagi_tx_power = v > 22 ? 22 : v < -9 ? -9 : v;   // the SX1262 takes -9..22 dBm
    }

    else if (strcmp(key, "advert_name") == 0)    advert_name = safe_copy(value, 100);
    else if (strcmp(key, "admin_password") == 0) admin_password = safe_copy(value, 100);
    else if (strcmp(key, "lat") == 0)            lat = atof(value);
    else if (strcmp(key, "lon") == 0)            lon = atof(value);
  }
  fclose(f);
  return 0;
}

#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>
#include "MyMesh.h"

// Believe it or not, this std C function is busted on some platforms!
static uint32_t _atoi(const char* sp) {
  uint32_t n = 0;
  while (*sp && *sp >= '0' && *sp <= '9') {
    n *= 10;
    n += (*sp++ - '0');
  }
  return n;
}

// interface manager
#include <helpers/MultiSerialInterface.h>
MultiSerialInterface interface_manager;

// include bluetooth interface
#if defined(BLE_PIN_CODE)
  #ifdef ESP32
    // include esp32 bluetooth interface
    #include <helpers/esp32/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #elif defined(NRF52_PLATFORM)
    // include nrf52 bluetooth interface
    #include <helpers/nrf52/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #elif defined(RP2040_PLATFORM)
    // include rp2040 (Pico W / CYW43) bluetooth interface
    #include <helpers/rp2040/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #else
    #error "SerialBLEInterface is not defined for this platform"
  #endif
#endif

// include wifi interface
#ifdef ENABLE_WIFI_INTERFACE
  #ifndef WIFI_SSID
    #define WIFI_SSID ""
  #endif
  #ifndef WIFI_PWD
    #define WIFI_PWD ""
  #endif
  #ifndef TCP_PORT
    #define TCP_PORT 5000
  #endif
  #ifndef WIFI_RETRY_INTERVAL
    #if defined(RP2040_PLATFORM)
      #define WIFI_RETRY_INTERVAL 30000   // each attempt blocks loop(), so retry less often
    #else
      #define WIFI_RETRY_INTERVAL 10000   // millis between reconnect attempts
    #endif
  #endif
  #ifndef WIFI_RETRY_TIMEOUT
    #define WIFI_RETRY_TIMEOUT 5000     // RP2040: cap on how long one join may block loop()
  #endif
  #if defined(ESP32) || defined(RP2040_PLATFORM)
    #include <helpers/wifi/SerialWifiInterface.h>
    SerialWifiInterface wifi_interface;
  #else
    #error "SerialWifiInterface is not defined for this platform"
  #endif
#endif

// include web (HTTP + WebSocket) interface, linux only
#if defined(ENABLE_WEB_INTERFACE)
  #include <helpers/linux/WebCompanionInterface.h>
  WebCompanionInterface web_interface;
#endif

// include usb interface
#if defined(ENABLE_USB_INTERFACE)
  #include <helpers/ArduinoSerialInterface.h>
  ArduinoSerialInterface usb_serial_interface;
#endif

// include ethernet interface
#if defined(ETHERNET_ENABLED)
  #include <helpers/ethernet/EthernetInterface.h>
  ETHERNET_CLASS ethernet_interface;
#endif

// include hardware serial interface
#if defined(SERIAL_RX)
  #include <helpers/ArduinoSerialInterface.h>
  ArduinoSerialInterface hardware_serial_interface;
  HardwareSerial companion_serial(1);
#endif

// platform file system
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  #include <InternalFileSystem.h>
  #if defined(QSPIFLASH)
    #include <CustomLFS_QSPIFlash.h>
    DataStore store(InternalFS, QSPIFlash, rtc_clock);
  #else
    #if defined(EXTRAFS)
      #include <CustomLFS.h>
      CustomLFS ExtraFS(0xD4000, 0x19000, 128);
      DataStore store(InternalFS, ExtraFS, rtc_clock);
    #else
      DataStore store(InternalFS, rtc_clock);
    #endif
  #endif
#elif defined(RP2040_PLATFORM)
  #include <LittleFS.h>
  DataStore store(LittleFS, rtc_clock);
#elif defined(ESP32)
  #include <SPIFFS.h>
  DataStore store(SPIFFS, rtc_clock);
#elif defined(ARDULINUX_PLATFORM)
  // the VFS root is established by the ArduLinux core from --fsdir
  DataStore store(ArduLinuxFS, rtc_clock);
#endif

/* GLOBAL OBJECTS */
#ifdef DISPLAY_CLASS
  #include "UITask.h"
  UITask ui_task(&board, &interface_manager);
#endif

StdRNG fast_rng;
SimpleMeshTables tables;
MyMesh the_mesh(radio_driver, fast_rng, rtc_clock, tables, store);

#if defined(ENABLE_WEB_INTERFACE)
// called by MyMesh for each received message it queues: lets the page show the route it took
void webNoteMessagePath(const uint8_t frame[], int len, const mesh::Packet *pkt) {
  // (pkt->_rx_*: which antenna(s) of a dual-antenna radio heard this very packet, set by the Dispatcher when it was
  // received: the message may be handed on some time after that, so the radio's "last" figures would be another packet's)
  RxSourceInfo rx = { pkt->_rx_src, pkt->_rx_main_snr, 0, pkt->_rx_yagi_snr, pkt->_rx_yagi_rssi };
  web_interface.notePath(frame, len, pkt->isRouteFlood() ? pkt->path_len : 0, pkt->path, &rx);
}
// called by MyMesh for each packet it has sent: remembered so observers can be asked about it
void webNoteOwnTx(const mesh::Packet *pkt) {
  uint8_t raw[MAX_TRANS_UNIT + 8];
  uint8_t n = pkt->writeTo(raw);
  web_interface.noteOwnTx(raw, n);
}
// called by MyMesh when it stops watching a packet of ours for its first hop
void webNoteHop(uint8_t type, uint8_t dest, bool passed, uint8_t sends) {
  web_interface.noteHop(type, dest, passed, sends);
}
// called by MyMesh for each advert it accepts, with the repeaters the advert came through
void webNoteAdvertPath(const uint8_t* pub_key, uint8_t path_len, const uint8_t* path) {
  web_interface.noteAdvertPath(pub_key, path_len, path);
}
#endif

/* END GLOBAL OBJECTS */

void halt() {
  while (1) ;
}

// Diagnostic: record the last boot/loop stage reached in a retained register (GPREGRET2) and
// arm the watchdog, so a hard hang resets the board and the next boot shows where it stopped.
#if defined(BOOT_STAGE_TRACE) && defined(NRF52_PLATFORM)
  #include <nrf_sdm.h>
  #include <nrf_soc.h>
  #include <nrf_wdt.h>
  static uint8_t trace_loop_base = 0x10;   // 0x1n = first loop pass, 0x2n = later passes
  static void bootTrace(uint8_t stage) {
    uint8_t sd_enabled = 0;
    sd_softdevice_is_enabled(&sd_enabled);
    if (sd_enabled) {
      sd_power_gpregret_clr(1, 0xFF);
      sd_power_gpregret_set(1, stage);
    } else {
      NRF_POWER->GPREGRET2 = stage;
    }
  }
  static void bootTraceArmWatchdog() {
    NRF_WDT->CONFIG = WDT_CONFIG_SLEEP_Run << WDT_CONFIG_SLEEP_Pos;
    NRF_WDT->CRV = 32768 * 10;   // 10 seconds
    NRF_WDT->RREN = WDT_RREN_RR0_Enabled << WDT_RREN_RR0_Pos;
    NRF_WDT->TASKS_START = 1;
  }
  #define BOOT_TRACE(n)  bootTrace(n)
  #define LOOP_TRACE(n)  bootTrace(trace_loop_base + (n))
#else
  #define BOOT_TRACE(n)
  #define LOOP_TRACE(n)
#endif

/* WIFI RECONNECT TRACKERS */
#ifdef ENABLE_WIFI_INTERFACE
  bool wifi_needs_reconnect = false;
  unsigned long last_wifi_reconnect_attempt = 0;
  char wifi_ssid[33] = WIFI_SSID;   // replaced by stored prefs at boot, if set
  char wifi_pwd[64] = WIFI_PWD;
  bool wifi_was_connected = false;
  bool wifi_enabled = false;   // set at boot from prefs; false also when the effective SSID is blank
#endif

void setup() {
  Serial.begin(115200);
#if defined(BOOT_STAGE_TRACE) && defined(NRF52_PLATFORM)
  uint8_t last_stage = NRF_POWER->GPREGRET2;     // read before board.begin() clears it
  uint32_t last_reset = NRF_POWER->RESETREAS;
#endif
  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#ifdef DISPLAY_CLASS
  DisplayDriver* disp = NULL;
  if (display.begin()) {
    disp = &display;
    disp->startFrame();
  #ifdef ST7789
    disp->setTextSize(2);
  #endif
    disp->drawTextCentered(disp->width() / 2, 28, "Loading...");
  #if defined(BOOT_STAGE_TRACE) && defined(NRF52_PLATFORM)
    char trace_txt[32];
    sprintf(trace_txt, "last=%02X rst=%lX", last_stage, (unsigned long)last_reset);
    disp->drawTextCentered(disp->width() / 2, 44, trace_txt);
    disp->endFrame();
    delay(8000);   // time to read it
  #else
    disp->endFrame();
  #endif
  }
#endif
  BOOT_TRACE(1);

  if (!radio_init()) { halt(); }

  fast_rng.begin(radio_driver.getRngSeed());

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  InternalFS.begin();
  #if defined(QSPIFLASH)
    if (!QSPIFlash.begin()) {
      // debug output might not be available at this point, might be too early. maybe should fall back to InternalFS here?
      MESH_DEBUG_PRINTLN("CustomLFS_QSPIFlash: failed to initialize");
    } else {
      MESH_DEBUG_PRINTLN("CustomLFS_QSPIFlash: initialized successfully");
    }
  #else
  #if defined(EXTRAFS)
      ExtraFS.begin();
  #endif
  #endif
#if defined(FORMAT_FS_ON_BOOT)
  // One-off recovery image: wipe both filesystems (identity, prefs, contacts, channels), then stop.
  {
    bool ok = store.formatFileSystem();
    Serial.println(ok ? "FORMAT: OK" : "FORMAT: FAILED");
  #ifdef DISPLAY_CLASS
    if (disp != NULL) {
      disp->startFrame();
      disp->drawTextCentered(disp->width() / 2, 20, ok ? "Storage erased" : "Erase FAILED");
      disp->drawTextCentered(disp->width() / 2, 40, "Flash firmware now");
      disp->endFrame();
    }
  #endif
    while (1) { Serial.println(ok ? "FORMAT: OK" : "FORMAT: FAILED"); delay(1000); }
  }
#endif
  BOOT_TRACE(2);
  store.begin();
  BOOT_TRACE(3);
  the_mesh.begin();
  BOOT_TRACE(4);
#elif defined(RP2040_PLATFORM)
  LittleFS.begin();
  store.begin();
  the_mesh.begin();
#elif defined(ESP32)
  SPIFFS.begin(true);
  store.begin();
  the_mesh.begin();
#elif defined(ARDULINUX_PLATFORM)
  store.begin();
  the_mesh.begin();
#else
  #error "need to define filesystem"
#endif

#ifdef BLE_PIN_CODE // 123456 by default
  if (the_mesh.getNodePrefs()->ble_pin == 0) {
#ifdef DISPLAY_CLASS
    if (disp != NULL && BLE_PIN_CODE == 123456) {
      StdRNG rng;
      the_mesh.setBLEPin(rng.nextInt(100000, 999999)); // random pin each session
    } else {
      the_mesh.setBLEPin(BLE_PIN_CODE); // otherwise static pin
    }
#else
    the_mesh.setBLEPin(BLE_PIN_CODE); // otherwise static pin
#endif
  } else {
    the_mesh.setBLEPin(the_mesh.getNodePrefs()->ble_pin);
  }
#else
  the_mesh.setBLEPin(0);
#endif

// add bluetooth interface
#if defined(BLE_PIN_CODE)
  bluetooth_interface.begin(BLE_NAME_PREFIX, the_mesh.getNodePrefs()->node_name, the_mesh.getBLEPin());
  interface_manager.addInterface(InterfaceType::Bluetooth, &bluetooth_interface);
#endif

// add wifi interface
#ifdef ENABLE_WIFI_INTERFACE
  // use wifi ssid and password from prefs if ssid is not empty, otherwise use the build flag defaults
  if (the_mesh.getNodePrefs()->wifi_ssid[0]) {
    strcpy(wifi_ssid, the_mesh.getNodePrefs()->wifi_ssid);
    strcpy(wifi_pwd, the_mesh.getNodePrefs()->wifi_pwd);
  }
  // only start wifi if enabled and ssid is not empty
  wifi_enabled = the_mesh.getNodePrefs()->wifi_enabled;
  if (wifi_enabled && wifi_ssid[0]) {
#if defined(ESP32)
    board.setInhibitSleep(true);   // prevent sleep when WiFi is active
    WiFi.setAutoReconnect(true);

    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info){
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            WIFI_DEBUG_PRINTLN("WiFi disconnected (reason=%s). Flagging for reconnect...",
              WiFi.disconnectReasonName((wifi_err_reason_t)info.wifi_sta_disconnected.reason));
            wifi_needs_reconnect = true;
        } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            WIFI_DEBUG_PRINTLN("WiFi connected successfully!");
            wifi_needs_reconnect = false;
        }
    });
#endif

    WIFI_DEBUG_PRINTLN("connecting to %s", wifi_ssid);

#if defined(RP2040_PLATFORM)
    // the join itself blocks inside the core (CYW43::begin busy-waits for the
    // association), so every attempt stalls the mesh loop. beginNoBlock() only skips the
    // extra DHCP wait. Give the first connect a full window, then bound the retries below.
    WiFi.beginNoBlock(wifi_ssid, wifi_pwd);
    last_wifi_reconnect_attempt = millis();   // let DHCP finish before the poll can retry
#else
    WiFi.begin(wifi_ssid, wifi_pwd);
#endif
    wifi_interface.begin(TCP_PORT);
    interface_manager.addInterface(InterfaceType::WiFi, &wifi_interface);
  } else {
    WIFI_DEBUG_PRINTLN("wifi disabled");
  }
#endif

// add web interface
#if defined(ENABLE_WEB_INTERFACE)
  web_interface.setDataDir(ardulinuxVFS->mountpoint());   // message history is kept next to the node's own files
#if defined(LINUX_SHARED_RADIO_CLIENT)
  web_interface.setLoopbackProbe([]() { return radio_driver.lastRxWasLoopback(); });   // packets from the co-hosted repeater
  web_interface.setYagiRxProbe([](RxSourceInfo& i) {   // which antenna(s) heard the packet just received
    return radio_driver.getLastRxSource(i.src, i.main_snr4, i.main_rssi, i.yagi_snr4, i.yagi_rssi);
  });
#endif
  web_interface.setDirectory(board.config.directory_url, board.config.directory_km, board.config.directory_center);
  web_interface.setObserver(board.config.observer_url);
  web_interface.setRouteTriesDefault(board.config.web_route_tries);
  if (web_interface.begin(board.config.web_bind, board.config.web_port, board.config.web_password)) {
    Serial.printf("Web interface on http://%s:%d/%s\n", board.config.web_bind, board.config.web_port,
                  board.config.web_password[0] ? " (password required)" : " (NO PASSWORD: anyone who can reach this port controls the node)");
    interface_manager.addInterface(InterfaceType::WiFi, &web_interface);
  } else {
    Serial.println("Web interface: unavailable (see stderr)");
  }
#endif

// add usb interface
#if defined(ENABLE_USB_INTERFACE)
  usb_serial_interface.begin(Serial);
  interface_manager.addInterface(InterfaceType::USB, &usb_serial_interface);
#endif

// add ethernet interface
#if defined(ETHERNET_ENABLED)
  ethernet_interface.begin();
  interface_manager.addInterface(InterfaceType::Ethernet, &ethernet_interface);
#endif

// add hardware serial interface
#if defined(SERIAL_RX)
  companion_serial.setPins(SERIAL_RX, SERIAL_TX);
  companion_serial.begin(115200);
  hardware_serial_interface.begin(companion_serial);
  interface_manager.addInterface(InterfaceType::HardwareSerial, &hardware_serial_interface);
#endif

  BOOT_TRACE(5);
  the_mesh.startInterface(interface_manager);
  BOOT_TRACE(6);
  sensors.begin();
  BOOT_TRACE(7);

#if ENV_INCLUDE_GPS == 1
  the_mesh.applyGpsPrefs();
#endif

#ifdef DISPLAY_CLASS
  ui_task.begin(disp, &sensors, the_mesh.getNodePrefs());  // still want to pass this in as dependency, as prefs might be moved
  the_mesh.setListener(&ui_task);
#endif

  board.onBootComplete();
  BOOT_TRACE(8);
#if defined(BOOT_STAGE_TRACE) && defined(NRF52_PLATFORM)
  bootTraceArmWatchdog();
#endif
}

void loop() {
#if defined(BOOT_STAGE_TRACE) && defined(NRF52_PLATFORM)
  NRF_WDT->RR[0] = WDT_RR_RR_Reload;
#endif
  LOOP_TRACE(1);
#if defined(LINUX_SHARED_RADIO_CLIENT)
  {
    // Radio settings belong to the repeater daemon that owns the hardware. Mirror
    // them into prefs so the app is shown what is really in use (not saved).
    float freq, bw; uint8_t sf, cr; int8_t tx_power;
    if (radio_driver.getHubParams(freq, bw, sf, cr, tx_power)) {
      NodePrefs* p = the_mesh.getNodePrefs();
      p->freq = freq; p->bw = bw; p->sf = sf; p->cr = cr; p->tx_power_dbm = tx_power;
    }
  #if defined(ENABLE_WEB_INTERFACE)
    web_interface.setRadioConnected(radio_driver.isConnected());
    // "Yagi mode" is a setting of the web page, kept on the node; the radio reads it when a send starts
    radio_driver.setYagiMode(web_interface.yagiMode());
    web_interface.setYagiState(radio_driver.yagiConfigured(), radio_driver.yagiInitialised(), radio_driver.yagiActive(),
                               radio_driver.yagiError()[0] ? radio_driver.yagiError() : NULL);
  #endif
  }
#endif
  the_mesh.loop();
  LOOP_TRACE(2);
  interface_manager.loop();
  LOOP_TRACE(3);
  sensors.loop();
  LOOP_TRACE(4);
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  LOOP_TRACE(5);
  rtc_clock.tick();
  LOOP_TRACE(6);
  board.loop();
  LOOP_TRACE(7);
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif

  if (!the_mesh.hasPendingWork()) {
#if defined(NRF52_PLATFORM)
    board.sleep(0); // nrf ignores seconds param, sleeps whenever possible
#endif
  }
#if defined(ARDULINUX_PLATFORM)
  delay(1);   // don't spin a CPU core
#endif
#if defined(BOOT_STAGE_TRACE) && defined(NRF52_PLATFORM)
  LOOP_TRACE(8);
  trace_loop_base = 0x20;
#endif

#ifdef ENABLE_WIFI_INTERFACE
  if (wifi_enabled) {
    // RP2040 has no WiFi event callbacks, so poll the link state instead
  #if defined(RP2040_PLATFORM)
      wifi_needs_reconnect = (WiFi.status() != WL_CONNECTED);
      if (wifi_was_connected == wifi_needs_reconnect) {   // link state changed
        wifi_was_connected = !wifi_needs_reconnect;
        if (wifi_was_connected) {
          WIFI_DEBUG_PRINTLN("connected, listening on %s:%d", WiFi.localIP().toString().c_str(), TCP_PORT);
        } else {
          WIFI_DEBUG_PRINTLN("link lost");
        }
      }
  #endif

    // Safely attempt to reconnect if flagged. On RP2040 each attempt blocks the mesh loop
    // for up to WIFI_RETRY_TIMEOUT, so retry less often and cap how long a join may stall.
    if (wifi_needs_reconnect && (millis() - last_wifi_reconnect_attempt > WIFI_RETRY_INTERVAL)) {
      WIFI_DEBUG_PRINTLN("Attempting manual WiFi reconnect to %s (status %d)...", wifi_ssid, WiFi.status());
    #if defined(RP2040_PLATFORM)
        WiFi.setTimeout(WIFI_RETRY_TIMEOUT);
        WiFi.beginNoBlock(wifi_ssid, wifi_pwd);   // no reconnect() on this platform
    #else
        WiFi.disconnect();
        WiFi.reconnect();
    #endif
      last_wifi_reconnect_attempt = millis();
    }
  }
#endif
}

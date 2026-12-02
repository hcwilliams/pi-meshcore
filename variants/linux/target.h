#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <LinuxBoard.h>

#ifdef LINUX_SHARED_RADIO_CLIENT
  // Companion daemon: no radio hardware of its own by default. The "radio driver" is a
  // client of the repeater daemon's shared-radio socket, plus (only if yagi_spidev is
  // set in companion.ini) a second SX1262 of its own on a directional antenna.
  #include <helpers/linux/SharedRadio.h>
  #include <helpers/linux/DualRadio.h>
  #include <helpers/radiolib/RadioLibWrappers.h>
  #include <helpers/radiolib/LinuxSX1262Wrapper.h>
  #include <helpers/SensorManager.h>

  extern LinuxBoard board;
  extern SharedRadioClient radio_shared;   // the shared radio (the hub's)
  extern DualRadio radio_driver;           // what the mesh uses: radio_shared + the optional Yagi radio
  extern LinuxRTCClock rtc_clock;
  extern SensorManager sensors;
#else
  #include <helpers/radiolib/RadioLibWrappers.h>
  #include <helpers/radiolib/CustomSX1276Wrapper.h>
  #include <helpers/sensors/EnvironmentSensorManager.h>
  #ifdef DISPLAY_CLASS
    #include <helpers/ui/SSD1306Display.h>
    #include <helpers/ui/MomentaryButton.h>
  #endif

  #if (USE_CUSTOM_SX1262_WRAPPER)
  #include <helpers/radiolib/LinuxSX1262Wrapper.h>
  #endif

  extern LinuxBoard board;
  // radio_driver forwards to the SPI wrapper, or to the USB KISS modem when `radio_modem` is set
  #include "LinuxRadioSwitch.h"
  extern LinuxRadioSwitch<WRAPPER_CLASS> radio_driver;
  extern LinuxRTCClock rtc_clock;
  extern EnvironmentSensorManager sensors;

  #ifdef DISPLAY_CLASS
    extern DISPLAY_CLASS display;
    extern MomentaryButton user_btn;
  #endif
#endif

bool radio_init();
uint32_t radio_get_rng_seed();
void radio_set_params(float freq, float bw, uint8_t sf, uint8_t cr);
void radio_set_tx_power(uint8_t dbm);
mesh::LocalIdentity radio_new_identity();

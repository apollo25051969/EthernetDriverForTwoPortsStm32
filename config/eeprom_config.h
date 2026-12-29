/*
 * eeprom_config.h - AT25640B SPI EEPROM wiring and speed. Every value can be
 * overridden with a -D compiler flag.
 */
#ifndef EEPROM_CONFIG_H
#define EEPROM_CONFIG_H

/* Chip select, software driven, active low. */
#ifndef EEPROM_CS_PORT
#define EEPROM_CS_PORT      GPIOK
#endif
#ifndef EEPROM_CS_PIN
#define EEPROM_CS_PIN       5u
#endif

/* SPI1 pins (all AF5). CHECK AGAINST YOUR SCHEMATIC. Alternatives:
 *   SCK  PA5, PB3, PG11     MISO  PA6, PB4, PG9     MOSI  PA7, PB5, PD7
 * PA7 and PG11 are used by Ethernet RMII (CRS_DV, TX_EN): do not use them.
 * PB3/PB4 are SWO/NJTRST after reset: SWD debugging still works, SWO trace
 * and 5-wire JTAG do not. */
#ifndef EEPROM_SCK_PORT
#define EEPROM_SCK_PORT     GPIOB
#endif
#ifndef EEPROM_SCK_PIN
#define EEPROM_SCK_PIN      3u
#endif
#ifndef EEPROM_MISO_PORT
#define EEPROM_MISO_PORT    GPIOB
#endif
#ifndef EEPROM_MISO_PIN
#define EEPROM_MISO_PIN     4u
#endif
#ifndef EEPROM_MOSI_PORT
#define EEPROM_MOSI_PORT    GPIOB
#endif
#ifndef EEPROM_MOSI_PIN
#define EEPROM_MOSI_PIN     5u
#endif

/* SCK upper limit. The chip allows 20 MHz at VCC >= 4.5 V, 10 MHz at
 * VCC >= 2.5 V and 5 MHz at VCC >= 1.8 V. SCK is 64 MHz / 2^n, so this
 * default gives 8 MHz. */
#ifndef EEPROM_SPI_MAX_HZ
#define EEPROM_SPI_MAX_HZ   10000000u
#endif

#endif /* EEPROM_CONFIG_H */

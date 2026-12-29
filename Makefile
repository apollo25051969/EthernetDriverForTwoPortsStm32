# Bare-metal build of the eth0 two-port example for the STM32H7x3I-EVAL2
# board (MB1246 RevE).
#
#   make CUBE_H7=/path/to/STM32Cube_FW_H7_V1.x.y              # STM32H743I-EVAL2
#   make CUBE_H7=/path/to/STM32Cube_FW_H7_V1.x.y DEVICE=753   # STM32H753I-EVAL2
#
# CUBE_H7 provides CMSIS (device + core headers, startup, system file), the
# HAL (used for the EEPROM on SPI1) and lwIP.

CUBE_H7 ?= $(HOME)/STM32Cube/Repository/STM32Cube_FW_H7_V1.11.2
PREFIX  ?= arm-none-eabi-

CC      = $(PREFIX)gcc
OBJCOPY = $(PREFIX)objcopy
SIZE    = $(PREFIX)size

BUILD   = build
TARGET  = $(BUILD)/two_port_lwip

CMSIS_DEV = $(CUBE_H7)/Drivers/CMSIS/Device/ST/STM32H7xx
HAL_DIR   = $(CUBE_H7)/Drivers/STM32H7xx_HAL_Driver
LWIP_DIR  = $(CUBE_H7)/Middlewares/Third_Party/LwIP

MCU     = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard

# MCU on the board: 743 (STM32H743XIH6) or 753 (STM32H753XIH6)
DEVICE ?= 743
DEFS    = -DSTM32H$(DEVICE)xx -DUSE_HAL_DRIVER

INCS    = -Iconfig -Iinc \
          -Idrivers/stm32h7_eth -Idrivers/phy -Idrivers/at25640b \
          -Ibsp -Iapp -Ilwip_port \
          -I$(CUBE_H7)/Drivers/CMSIS/Include -I$(CMSIS_DEV)/Include \
          -I$(HAL_DIR)/Inc \
          -I$(LWIP_DIR)/src/include

CFLAGS  = $(MCU) $(DEFS) $(INCS) -std=c11 -O2 -g3 -Wall -Wextra \
          -ffunction-sections -fdata-sections

LWIP_CFLAGS = $(MCU) $(DEFS) $(INCS) -std=c11 -O2 -g3 -w \
          -ffunction-sections -fdata-sections

LDFLAGS = $(MCU) -Tlinker/STM32H7X3XIHX_FLASH.ld -Wl,--gc-sections \
          -Wl,-Map=$(TARGET).map --specs=nano.specs --specs=nosys.specs -Wl,--no-warn-rwx-segments

SRCS = src/eth_port.c \
       drivers/stm32h7_eth/stm32h7_eth.c \
       drivers/phy/eth_phy.c \
       drivers/at25640b/at25640b.c \
       bsp/bsp_eth.c \
       bsp/bsp_eeprom.c \
       app/net_ports.c \
       lwip_port/ethernetif.c \
       examples/two_port_lwip/main.c

LWIP_SRCS = $(wildcard $(LWIP_DIR)/src/core/*.c) \
            $(wildcard $(LWIP_DIR)/src/core/ipv4/*.c) \
            $(LWIP_DIR)/src/netif/ethernet.c

HAL_MODULES = hal hal_cortex hal_dma hal_gpio hal_rcc hal_rcc_ex hal_spi hal_spi_ex

CMSIS_SRCS = $(CMSIS_DEV)/Source/Templates/system_stm32h7xx.c
STARTUP    = $(CMSIS_DEV)/Source/Templates/gcc/startup_stm32h$(DEVICE)xx.s

OBJS      = $(addprefix $(BUILD)/,$(SRCS:.c=.o))
LWIP_OBJS = $(addprefix $(BUILD)/lwip/,$(notdir $(LWIP_SRCS:.c=.o)))
HAL_OBJS  = $(addprefix $(BUILD)/hal/stm32h7xx_,$(addsuffix .o,$(HAL_MODULES)))
SYS_OBJS  = $(BUILD)/cmsis/system_stm32h7xx.o $(BUILD)/cmsis/startup.o

vpath %.c $(sort $(dir $(LWIP_SRCS)))

all: $(TARGET).elf $(TARGET).bin

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/lwip/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(LWIP_CFLAGS) -c $< -o $@

$(BUILD)/hal/%.o: $(HAL_DIR)/Src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(LWIP_CFLAGS) -c $< -o $@

$(BUILD)/cmsis/system_stm32h7xx.o: $(CMSIS_SRCS)
	@mkdir -p $(dir $@)
	$(CC) $(LWIP_CFLAGS) -c $< -o $@

$(BUILD)/cmsis/startup.o: $(STARTUP)
	@mkdir -p $(dir $@)
	$(CC) $(MCU) -x assembler-with-cpp -c $< -o $@

$(TARGET).elf: $(OBJS) $(LWIP_OBJS) $(HAL_OBJS) $(SYS_OBJS)
	$(CC) $^ $(LDFLAGS) -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

# Host test of the EEPROM driver (native compiler, no hardware or Cube needed)
HOSTCC ?= gcc
test:
	@mkdir -p $(BUILD)
	$(HOSTCC) -std=c11 -O1 -g -Wall -Wextra -Idrivers/at25640b \
	    tests/test_at25640b.c drivers/at25640b/at25640b.c -o $(BUILD)/test_at25640b
	$(BUILD)/test_at25640b

clean:
	rm -rf $(BUILD)

.PHONY: all test clean

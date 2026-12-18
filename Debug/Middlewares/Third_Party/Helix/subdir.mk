################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Middlewares/Third_Party/Helix/mp3dec.c \
../Middlewares/Third_Party/Helix/mp3tabs.c 

OBJS += \
./Middlewares/Third_Party/Helix/mp3dec.o \
./Middlewares/Third_Party/Helix/mp3tabs.o 

C_DEPS += \
./Middlewares/Third_Party/Helix/mp3dec.d \
./Middlewares/Third_Party/Helix/mp3tabs.d 


# Each subdirectory must supply rules for building sources it contributes
Middlewares/Third_Party/Helix/%.o Middlewares/Third_Party/Helix/%.su Middlewares/Third_Party/Helix/%.cyclo: ../Middlewares/Third_Party/Helix/%.c Middlewares/Third_Party/Helix/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F446xx -c -I../FATFS/Target -I../FATFS/App -I../Core/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy -I../Middlewares/Third_Party/FatFs/src -I../Drivers/CMSIS/Device/ST/STM32F4xx/Include -I../Drivers/CMSIS/Include -I"/home/tanvu/STM32CubeIDE/embedded-software/embedded-mp3-player/Middlewares/Third_Party/Helix/pub" -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F -I"/home/tanvu/STM32CubeIDE/embedded-software/embedded-mp3-player/Drivers/u8g2" -O2 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Middlewares-2f-Third_Party-2f-Helix

clean-Middlewares-2f-Third_Party-2f-Helix:
	-$(RM) ./Middlewares/Third_Party/Helix/mp3dec.cyclo ./Middlewares/Third_Party/Helix/mp3dec.d ./Middlewares/Third_Party/Helix/mp3dec.o ./Middlewares/Third_Party/Helix/mp3dec.su ./Middlewares/Third_Party/Helix/mp3tabs.cyclo ./Middlewares/Third_Party/Helix/mp3tabs.d ./Middlewares/Third_Party/Helix/mp3tabs.o ./Middlewares/Third_Party/Helix/mp3tabs.su

.PHONY: clean-Middlewares-2f-Third_Party-2f-Helix


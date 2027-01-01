#!/bin/sh
# Compiles every source once with arm-none-eabi-gcc, for the settings given in the
# environment. CI calls it for each core, RTOS, output and input.
#
#   CPU=cortex-m4 RTOS=NONE OUTPUT=I2S BITS=16 INPUT=ADC IN_BITS=12 sh test/arm_build.sh
#
# osal is taken from OSAL, by default the folder osal at the top of this repository,
# where CI puts it.
set -e

root=$(cd "$(dirname "$0")/.." && pwd)
osal=$(cd "${OSAL:-$root/osal}" && pwd)

out=$(mktemp -d)
trap 'cd "$root" && rm -rf "$out"' EXIT

cd "$out"
# shellcheck disable=SC2086 # MORE is a list of defines.
arm-none-eabi-gcc -c "$root"/src/*.c \
    -mthumb -mcpu="${CPU:-cortex-m4}" -std=c11 "${OPT:--O2}" \
    -Wall -Wextra -Wpedantic -Werror -Wundef \
    -I"$root/test/stub" -I"$osal/src" -I"$osal/test/stub" \
    -DOSAL_CONFIG_H -DOSAL_RTOS=OSAL_RTOS_"${RTOS:-NONE}" \
    -DMP3_CONFIG_H -DMP3_OUTPUT=MP3_OUTPUT_"${OUTPUT:-I2S}" -DMP3_BITS="${BITS:-16}U" \
    -DMP3_BUFFER="${BUFFER:-1}U" -DMP3_I2S=hi2s1 -DMP3_SAI=hsai_BlockA1 -DMP3_DAC=hdac1 \
    -DMP3_TIMER=htim6 -DMP3_TIMER_MHZ=170U \
    -DMP3_INPUT=MP3_INPUT_"${INPUT:-NONE}" -DMP3_INPUT_BITS="${IN_BITS:-16}U" \
    -DMP3_INPUT_GAIN="${GAIN:-1}U" -DMP3_INPUT_BUFFER=1U -DMP3_I2S_IN=hi2s2 \
    -DMP3_SAI_IN=hsai_BlockB1 -DMP3_ADC=hadc1 -DMP3_ADC_TIMER=htim3 \
    -DMP3_ADC_TIMER_MHZ=170U $MORE

if [ -n "$SIZE" ]; then
    arm-none-eabi-size -t ./*.o
fi

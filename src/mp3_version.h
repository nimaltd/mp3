/**
 * @file        mp3_version.h
 * @brief       The version of mp3, written by libNIMA from libnima.yml.
 *
 * Change version: in libnima.yml, not this file. libNIMA writes it again on every
 * install, and its editor whenever it saves libnima.yml.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef MP3_VERSION_H
#define MP3_VERSION_H

#define MP3_VERSION_MAJOR      1
#define MP3_VERSION_MINOR      0
#define MP3_VERSION_PATCH      0

/** The version as one number, for #if MP3_VERSION >= MP3_VERSION_OF(1, 2, 0). */
#define MP3_VERSION_OF(major, minor, patch)  ((major) * 65536UL + (minor) * 256UL + (patch))
#define MP3_VERSION            MP3_VERSION_OF(MP3_VERSION_MAJOR, MP3_VERSION_MINOR, MP3_VERSION_PATCH)

/** The version as text, such as "1.2.0", made from the three numbers. */
#define MP3_VERSION_STRING     MP3_VERSION_TEXT(MP3_VERSION_MAJOR) "." \
                               MP3_VERSION_TEXT(MP3_VERSION_MINOR) "." \
                               MP3_VERSION_TEXT(MP3_VERSION_PATCH)
#define MP3_VERSION_TEXT(x)    MP3_VERSION_TEXT_(x)
#define MP3_VERSION_TEXT_(x)   #x

#endif /* MP3_VERSION_H */

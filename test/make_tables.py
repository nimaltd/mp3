"""Makes src/mp3_tables.c, and checks the numbers of the standard that it is made from.

    python test/make_tables.py          writes the file
    python test/make_tables.py --check  only says whether it is up to date

The codes and lengths are those of ISO/IEC 11172-3, one list for each Huffman table,
row by row. A typing error in them cannot pass: every code has to be used, and used once.
"""
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Table: values in a row, codes, lengths.
HUFFMAN = {
    1: (2, "1 1 1 0", "1 3 2 3"),
    2: (3, "1 2 1 3 1 1 3 2 0", "1 3 6 3 3 5 5 5 6"),
    3: (3, "3 2 1 1 1 1 3 2 0", "2 2 6 3 2 5 5 5 6"),
    5: (4, "1 2 6 5 3 1 4 4 7 5 7 1 6 1 1 0", "1 3 6 7 3 3 6 7 6 6 7 8 7 6 7 8"),
    6: (4, "7 3 5 1 6 2 3 2 5 4 4 1 3 3 2 0", "3 3 5 7 3 2 4 5 4 4 5 6 6 5 6 7"),
    7: (6, "1 2 10 19 16 10 3 3 7 10 5 3 11 4 13 17 8 4 12 11 18 15 11 2 7 6 9 14 3 1 6 4 5 3 2 0",
        "1 3 6 8 8 9 3 4 6 7 7 8 6 5 7 8 8 9 7 7 8 9 9 9 7 7 8 9 9 10 8 8 9 10 10 10"),
    8: (6, "3 4 6 18 12 5 5 1 2 16 9 3 7 3 5 14 7 3 19 17 15 13 10 4 13 5 8 11 5 1 12 4 4 1 1 0",
        "2 3 6 8 8 9 3 2 4 8 8 8 6 4 6 8 8 9 8 8 8 9 9 10 8 7 8 9 10 10 9 8 9 9 11 11"),
    9: (6, "7 5 9 14 15 7 6 4 5 5 6 7 7 6 8 8 8 5 15 6 9 10 5 1 11 7 9 6 4 1 14 4 6 2 6 0",
        "3 3 5 6 8 9 3 3 4 5 6 8 4 4 5 6 7 8 6 5 6 7 7 8 7 6 7 7 8 9 8 7 8 8 9 9"),
    10: (8, "1 2 10 23 35 30 12 17 3 3 8 12 18 21 12 7 11 9 15 21 32 40 19 6 14 13 22 34 46 23 18 7 "
            "20 19 33 47 27 22 9 3 31 22 41 26 21 20 5 3 14 13 10 11 16 6 5 1 9 8 7 8 4 4 2 0",
         "1 3 6 8 9 9 9 10 3 4 6 7 8 9 8 8 6 6 7 8 9 10 9 9 7 7 8 9 10 10 9 10 "
         "8 8 9 10 10 10 10 10 9 9 10 10 11 11 10 11 8 8 9 10 10 10 11 11 9 8 9 10 10 11 11 11"),
    11: (8, "3 4 10 24 34 33 21 15 5 3 4 10 32 17 11 10 11 7 13 18 30 31 20 5 25 11 19 59 27 18 12 5 "
            "35 33 31 58 30 16 7 5 28 26 32 19 17 15 8 14 14 12 9 13 14 9 4 1 11 4 6 6 6 3 2 0",
         "2 3 5 7 8 9 8 9 3 3 4 6 8 8 7 8 5 5 6 7 8 9 8 8 7 6 7 9 8 10 8 9 "
         "8 8 8 9 9 10 9 10 8 8 9 10 10 11 10 11 8 7 7 8 9 10 10 10 8 7 8 9 10 10 10 10"),
    12: (8, "9 6 16 33 41 39 38 26 7 5 6 9 23 16 26 11 17 7 11 14 21 30 10 7 17 10 15 12 18 28 14 5 "
            "32 13 22 19 18 16 9 5 40 17 31 29 17 13 4 2 27 12 11 15 10 7 4 1 27 12 8 12 6 3 1 0",
         "4 3 5 7 8 9 9 9 3 3 4 5 7 7 8 8 5 4 5 6 7 8 7 8 6 5 6 6 7 8 8 8 "
         "7 6 7 7 8 8 8 9 8 7 8 8 8 9 8 9 8 7 7 8 8 9 9 10 9 8 8 9 9 9 9 10"),
    13: (16, "1 5 14 21 34 51 46 71 42 52 68 52 67 44 43 19 3 4 12 19 31 26 44 33 31 24 32 24 31 35 22 14 "
             "15 13 23 36 59 49 77 65 29 40 30 40 27 33 42 16 22 20 37 61 56 79 73 64 43 76 56 37 26 31 25 14 "
             "35 16 60 57 97 75 114 91 54 73 55 41 48 53 23 24 58 27 50 96 76 70 93 84 77 58 79 29 74 49 41 17 "
             "47 45 78 74 115 94 90 79 69 83 71 50 59 38 36 15 72 34 56 95 92 85 91 90 86 73 77 65 51 44 43 42 "
             "43 20 30 44 55 78 72 87 78 61 46 54 37 30 20 16 53 25 41 37 44 59 54 81 66 76 57 54 37 18 39 11 "
             "35 33 31 57 42 82 72 80 47 58 55 21 22 26 38 22 53 25 23 38 70 60 51 36 55 26 34 23 27 14 9 7 "
             "34 32 28 39 49 75 30 52 48 40 52 28 18 17 9 5 45 21 34 64 56 50 49 45 31 19 12 15 10 7 6 3 "
             "48 23 20 39 36 35 53 21 16 23 13 10 6 1 4 2 16 15 17 27 25 20 29 11 17 12 16 8 1 1 0 1",
         "1 4 6 7 8 9 9 10 9 10 11 11 12 12 13 13 3 4 6 7 8 8 9 9 9 9 10 10 11 12 12 12 "
         "6 6 7 8 9 9 10 10 9 10 10 11 11 12 13 13 7 7 8 9 9 10 10 10 10 11 11 11 11 12 13 13 "
         "8 7 9 9 10 10 11 11 10 11 11 12 12 13 13 14 9 8 9 10 10 10 11 11 11 11 12 11 13 13 14 14 "
         "9 9 10 10 11 11 11 11 11 12 12 12 13 13 14 14 10 9 10 11 11 11 12 12 12 12 13 13 13 14 16 16 "
         "9 8 9 10 10 11 11 12 12 12 12 13 13 14 15 15 10 9 10 10 11 11 11 13 12 13 13 14 14 14 16 15 "
         "10 10 10 11 11 12 12 13 12 13 14 13 14 15 16 17 11 10 10 11 12 12 12 12 13 13 13 14 15 15 15 16 "
         "11 11 11 12 12 13 12 13 14 14 15 15 15 16 16 16 12 11 12 13 13 13 14 14 14 14 14 15 16 15 16 16 "
         "13 12 12 13 13 13 15 14 14 17 15 15 15 17 16 16 12 12 13 14 14 14 15 14 15 15 16 16 19 18 19 16"),
    15: (16, "7 12 18 53 47 76 124 108 89 123 108 119 107 81 122 63 13 5 16 27 46 36 61 51 42 70 52 83 65 41 59 36 "
             "19 17 15 24 41 34 59 48 40 64 50 78 62 80 56 33 29 28 25 43 39 63 55 93 76 59 93 72 54 75 50 29 "
             "52 22 42 40 67 57 95 79 72 57 89 69 49 66 46 27 77 37 35 66 58 52 91 74 62 48 79 63 90 62 40 38 "
             "125 32 60 56 50 92 78 65 55 87 71 51 73 51 70 30 109 53 49 94 88 75 66 122 91 73 56 42 64 44 21 25 "
             "90 43 41 77 73 63 56 92 77 66 47 67 48 53 36 20 71 34 67 60 58 49 88 76 67 106 71 54 38 39 23 15 "
             "109 53 51 47 90 82 58 57 48 72 57 41 23 27 62 9 86 42 40 37 70 64 52 43 70 55 42 25 29 18 11 11 "
             "118 68 30 55 50 46 74 65 49 39 24 16 22 13 14 7 91 44 39 38 34 63 52 45 31 52 28 19 14 8 9 3 "
             "123 60 58 53 47 43 32 22 37 24 17 12 15 10 2 1 71 37 34 30 28 20 17 26 21 16 10 6 8 6 2 0",
         "3 4 5 7 7 8 9 9 9 10 10 11 11 11 12 13 4 3 5 6 7 7 8 8 8 9 9 10 10 10 11 11 "
         "5 5 5 6 7 7 8 8 8 9 9 10 10 11 11 11 6 6 6 7 7 8 8 9 9 9 10 10 10 11 11 11 "
         "7 6 7 7 8 8 9 9 9 9 10 10 10 11 11 11 8 7 7 8 8 8 9 9 9 9 10 10 11 11 11 12 "
         "9 7 8 8 8 9 9 9 9 10 10 10 11 11 12 12 9 8 8 9 9 9 9 10 10 10 10 10 11 11 11 12 "
         "9 8 8 9 9 9 9 10 10 10 10 11 11 12 12 12 9 8 9 9 9 9 10 10 10 11 11 11 11 12 12 12 "
         "10 9 9 9 10 10 10 10 10 11 11 11 11 12 13 12 10 9 9 9 10 10 10 10 11 11 11 11 12 12 12 13 "
         "11 10 9 10 10 10 11 11 11 11 11 11 12 12 13 13 11 10 10 10 10 11 11 11 11 12 12 12 12 12 13 13 "
         "12 11 11 11 11 11 11 11 12 12 12 12 13 13 12 13 12 11 11 11 11 11 11 12 12 12 12 12 13 13 13 13"),
    16: (16, "1 5 14 44 74 63 110 93 172 149 138 242 225 195 376 17 3 4 12 20 35 62 53 47 83 75 68 119 201 107 207 9 "
             "15 13 23 38 67 58 103 90 161 72 127 117 110 209 206 16 45 21 39 69 64 114 99 87 158 140 252 212 199 387 365 26 "
             "75 36 68 65 115 101 179 164 155 264 246 226 395 382 362 9 66 30 59 56 102 185 173 265 142 253 232 400 388 378 445 16 "
             "111 54 52 100 184 178 160 133 257 244 228 217 385 366 715 10 98 48 91 88 165 157 148 261 248 407 397 372 380 889 884 8 "
             "85 84 81 159 156 143 260 249 427 401 392 383 727 713 708 7 154 76 73 141 131 256 245 426 406 394 384 735 359 710 352 11 "
             "139 129 67 125 247 233 229 219 393 743 737 720 885 882 439 4 243 120 118 115 227 223 396 746 742 736 721 712 706 223 436 6 "
             "202 224 222 218 216 389 386 381 364 888 443 707 440 437 1728 4 747 211 210 208 370 379 734 723 714 1735 883 877 876 3459 865 2 "
             "377 369 102 187 726 722 358 711 709 866 1734 871 3458 870 434 0 12 10 7 11 10 17 11 9 13 12 10 7 5 3 1 3",
         "1 4 6 8 9 9 10 10 11 11 11 12 12 12 13 9 3 4 6 7 8 9 9 9 10 10 10 11 12 11 12 8 "
         "6 6 7 8 9 9 10 10 11 10 11 11 11 12 12 9 8 7 8 9 9 10 10 10 11 11 12 12 12 13 13 10 "
         "9 8 9 9 10 10 11 11 11 12 12 12 13 13 13 9 9 8 9 9 10 11 11 12 11 12 12 13 13 13 14 10 "
         "10 9 9 10 11 11 11 11 12 12 12 12 13 13 14 10 10 9 10 10 11 11 11 12 12 13 13 13 13 15 15 10 "
         "10 10 10 11 11 11 12 12 13 13 13 13 14 14 14 10 11 10 10 11 11 12 12 13 13 13 13 14 13 14 13 11 "
         "11 11 10 11 12 12 12 12 13 14 14 14 15 15 14 10 12 11 11 11 12 12 13 14 14 14 14 14 14 13 14 11 "
         "12 12 12 12 12 13 13 13 13 15 14 14 14 14 16 11 14 12 12 12 13 13 14 14 14 16 15 15 15 17 15 11 "
         "13 13 11 12 14 14 13 14 14 15 16 15 17 15 14 11 9 8 8 9 9 10 10 10 11 11 11 11 11 11 11 8"),
    24: (16, "15 13 46 80 146 262 248 434 426 669 653 649 621 517 1032 88 14 12 21 38 71 130 122 216 209 198 327 345 319 297 279 42 "
             "47 22 41 74 68 128 120 221 207 194 182 340 315 295 541 18 81 39 75 70 134 125 116 220 204 190 178 325 311 293 271 16 "
             "147 72 69 135 127 118 112 210 200 188 352 323 306 285 540 14 263 66 129 126 119 114 214 202 192 180 341 317 301 281 262 12 "
             "249 123 121 117 113 215 206 195 185 347 330 308 291 272 520 10 435 115 111 109 211 203 196 187 353 332 313 298 283 531 381 17 "
             "427 212 208 205 201 193 186 177 169 320 303 286 268 514 377 16 335 199 197 191 189 181 174 333 321 305 289 275 521 379 371 11 "
             "668 184 183 179 175 344 331 314 304 290 277 530 383 373 366 10 652 346 171 168 164 318 309 299 287 276 263 513 375 368 362 6 "
             "648 322 316 312 307 302 292 284 269 261 512 376 370 364 359 4 620 300 296 294 288 282 273 266 515 380 374 369 365 361 357 2 "
             "1033 280 278 274 267 264 259 382 378 372 367 363 360 358 356 0 43 20 19 17 15 13 11 9 7 6 4 7 5 3 1 3",
         "4 4 6 7 8 9 9 10 10 11 11 11 11 11 12 9 4 4 5 6 7 8 8 9 9 9 10 10 10 10 10 8 "
         "6 5 6 7 7 8 8 9 9 9 9 10 10 10 11 7 7 6 7 7 8 8 8 9 9 9 9 10 10 10 10 7 "
         "8 7 7 8 8 8 8 9 9 9 10 10 10 10 11 7 9 7 8 8 8 8 9 9 9 9 10 10 10 10 10 7 "
         "9 8 8 8 8 9 9 9 9 10 10 10 10 10 11 7 10 8 8 8 9 9 9 9 10 10 10 10 10 11 11 8 "
         "10 9 9 9 9 9 9 9 9 10 10 10 10 11 11 8 10 9 9 9 9 9 9 10 10 10 10 10 11 11 11 8 "
         "11 9 9 9 9 10 10 10 10 10 10 11 11 11 11 8 11 10 9 9 9 10 10 10 10 10 10 11 11 11 11 8 "
         "11 10 10 10 10 10 10 10 10 10 11 11 11 11 11 8 11 10 10 10 10 10 10 10 11 11 11 11 11 11 11 8 "
         "12 10 10 10 10 10 10 11 11 11 11 11 11 11 11 8 8 7 7 7 7 7 7 7 7 7 7 8 8 8 8 4"),
    # Four values of 0 or 1, not two larger ones: the table A.
    32: (4, "1 5 4 5 6 5 4 4 7 3 6 0 7 2 3 1", "1 4 4 5 4 6 5 6 4 5 5 6 5 6 6 6"),
}

# The first half of the synthesis window, times 65536. The other half mirrors it.
WINDOW = [int(n) for n in """
0 -1 -1 -1 -1 -1 -1 -2 -2 -2 -2 -3 -3 -4 -4 -5 -5 -6 -7 -7 -8 -9 -10 -11 -13 -14 -16 -17 -19 -21 -24 -26
-29 -31 -35 -38 -41 -45 -49 -53 -58 -63 -68 -73 -79 -85 -91 -97 -104 -111 -117 -125 -132 -139 -147 -154
-161 -169 -176 -183 -190 -196 -202 -208
213 218 222 225 227 228 228 227 224 221 215 208 200 189 177 163 146 127 106 83 57 29 -2 -36
-72 -111 -153 -197 -244 -294 -347 -401 -459 -519 -581 -645 -711 -779 -848 -919 -991 -1064 -1137 -1210
-1283 -1356 -1428 -1498 -1567 -1634 -1698 -1759 -1817 -1870 -1919 -1962 -2001 -2032 -2057 -2075 -2085
-2087 -2080 -2063
2037 2000 1952 1893 1822 1739 1644 1535 1414 1280 1131 970 794 605 402 185 -45 -288 -545 -814 -1095 -1388
-1692 -2006 -2330 -2663 -3004 -3351 -3705 -4063 -4425 -4788 -5153 -5517 -5879 -6237 -6589 -6935 -7271
-7597 -7910 -8209 -8491 -8755 -8998 -9219 -9416 -9585 -9727 -9838 -9916 -9959 -9966 -9935 -9863 -9750
-9592 -9389 -9139 -8840 -8492 -8092 -7640 -7134
6574 5959 5288 4561 3776 2935 2037 1082 70 -998 -2122 -3300 -4533 -5818 -7154 -8540 -9975 -11455 -12980
-14548 -16155 -17799 -19478 -21189 -22929 -24694 -26482 -28289 -30112 -31947 -33791 -35640 -37489 -39336
-41176 -43006 -44821 -46617 -48390 -50137 -51853 -53534 -55178 -56778 -58333 -59838 -61289 -62684 -64019
-65290 -66494 -67629 -68692 -69679 -70590 -71420 -72169 -72835 -73415 -73908 -74313 -74630 -74856 -74992
75038""".split()]


# How narrow the filters of the equalizer are.
EQUALIZER_Q = 0.8

# The encoder takes the loudest sine there is for one of this many decibels in the room. What an ear
# does not hear at that volume gets no bits.
FULL_SCALE_DB = 100


def quiet(hz):
    """The softest tone an ear hears at a frequency, in decibels: Terhardt's formula."""
    khz = max(hz, 20) / 1000
    return (3.64 * khz ** -0.8) - (6.5 * math.exp(-0.6 * (khz - 3.3) ** 2)) + (0.001 * khz ** 4)


def codes_of(table):
    """The codes of a table as {(length, code): value}. Stops when one is wrong."""
    row, codes, lengths = HUFFMAN[table]
    codes, lengths = [int(n) for n in codes.split()], [int(n) for n in lengths.split()]
    assert len(codes) == len(lengths) == (16 if table == 32 else row * row), f"table {table}: count"
    found = {}
    for index, key in enumerate(zip(lengths, codes)):
        assert key not in found and key[1] < (1 << key[0]), f"table {table}: value {index} {key}"
        found[key] = index if table == 32 else (((index // row) << 4) | (index % row))
    # Every string of bits begins with one code and no more than one.
    longest = max(lengths)
    used = [0] * (1 << longest)
    for length, code in found:
        for bits in range(code << (longest - length), (code + 1) << (longest - length)):
            used[bits] += 1
    wrong = [f"{b:0{longest}b}:{n}" for b, n in enumerate(used) if n != 1]
    assert not wrong, f"table {table}: {len(wrong)} wrong, {wrong[:6]}"
    return found


# The bits of a PDM microphone, 64 for a sample. Both filters are the same from their middle to both
# sides, and this is one side. The first one takes the last 64 bits, at 4 times the rate, and keeps
# what would fold onto the sound away. The second one is the edge at half the rate, and makes up for
# the little the first one takes from the top. Found by least squares, then rounded.
PDM_FIRST = [1154, 1139, 1113, 1077, 1033, 981, 923, 859, 791, 721, 649, 576, 504, 434, 368, 305, 250, 203,
             162, 127, 97, 72, 51, 34, 21, 12, 5, 0, -2, -3, -2, -1]
PDM_SECOND = [9579, 7751, 4726, 1498, -969, -2108, -1915, -874, 317, 1068, 1125, 614, -98, -619, -730, -454,
              -1, 369, 485, 336, 46, -214, -318, -244, -62, 115, 200, 170, 62, -54, -119, -112, -53, 18, 63, 68,
              40, 1, -28, -37, -27, -8, 8, 15, 15, 10, 5, 1]


def check_pdm():
    """Both together are flat up to 0.42 of the rate, let nothing through from 0.58 on, and fit."""
    first, second = 2 * sum(PDM_FIRST), 2 * sum(PDM_SECOND)
    assert abs(first * second / (1 << 30) - 1) < 0.0001
    assert 4 * sum(map(abs, PDM_FIRST)) < 65536
    assert first * 2 * sum(map(abs, PDM_SECOND)) < (1 << 31)

    def loss(hz, per_sample):
        total = 1.0
        for half, rate, whole in ((PDM_FIRST, 16 * per_sample, first), (PDM_SECOND, 4, second)):
            total *= 2 * sum(c * math.cos(2 * math.pi * hz / rate * (n + 0.5)) for n, c in enumerate(half)) / whole
        if per_sample == 8:
            total *= math.cos(math.pi * hz / 8) ** 6
        return 20 * math.log10(max(abs(total), 1e-9))

    for per_sample, flat in ((4, 0.1), (8, 0.35)):
        for n in range(43):
            assert abs(loss(n / 100, per_sample)) < flat, f"{n / 100}: {loss(n / 100, per_sample)}"
        for n in range(1, 400 * per_sample):
            assert loss(0.58 + (n / 50), per_sample) < -70, f"{0.58 + n / 50}"


def pdm_sums(byte, bits):
    """What 8 bits of a PDM microphone add to four sums of the first filter, as one number of 64 bits.

    16 new bits are the newest in the sum that ends with them, the 17th and on in the next one, and so
    on. Byte 0 has the newer 8 of them, and bit 0 is the newest one. Nothing may be below 0, or a sum
    would take from the one above it: so all that a bit could take off is added to it before.
    """
    whole = PDM_FIRST[::-1] + PDM_FIRST
    sums = 0
    for at in range(4):
        part = whole[(16 * at) + byte:][:8]
        sums |= sum(abs(c) + (c if (bits >> n) & 1 else -c) for n, c in enumerate(part)) << (16 * at)
    return sums


def check_window():
    """The window is smooth, and a signal comes through the filters as loud as it went in."""
    assert len(WINDOW) == 257
    whole = [w if ((n // 64) % 2) == 0 else -w for n, w in enumerate(WINDOW)]
    whole += whole[255:0:-1]
    for n in range(3, 512):
        bend = whole[n] - (3 * whole[n - 1]) + (3 * whole[n - 2]) - whole[n - 3]
        assert abs(bend) <= 8, f"window {n}: {bend}"
    for n in range(32):
        power = sum((whole[n + (32 * k)] / 65536) ** 2 for k in range(16))
        assert abs(power - 2.0) < 0.001, f"window {n}: {power}"
    return [w if ((n // 64) % 2) == 0 else -w for n, w in enumerate(whole)]


def lookup(found, width, deeper):
    """A table to look codes up in, width bits at a time, then deeper bits.

    An entry is 0x8000 | bits << 12 | place for what is longer, or length << 8 | value.
    """
    table = []

    def fill(codes, bits):
        place = len(table)
        table.extend([None] * (1 << bits))
        longer = {}
        for (length, code), value in codes.items():
            if length <= bits:
                for n in range(code << (bits - length), (code + 1) << (bits - length)):
                    table[place + n] = (length << 8) | value
            else:
                rest = length - bits
                longer.setdefault(code >> rest, {})[(rest, code & ((1 << rest) - 1))] = value
        for start, rest in longer.items():
            next_bits = min(deeper, max(length for length, _ in rest))
            at = fill(rest, next_bits)
            assert at < 4096 and next_bits < 8
            table[place + start] = 0x8000 | (next_bits << 12) | at
        return place

    fill(found, width)
    assert None not in table
    # Every code leads to its value.
    for (length, code), value in found.items():
        at, bits, left, used = 0, width, length, 0
        while True:
            left -= bits
            part = (code >> left if left >= 0 else code << -left) & ((1 << bits) - 1)
            entry = table[at + part]
            if not entry & 0x8000:
                break
            used += bits
            bits, at = (entry >> 12) & 7, entry & 0xFFF
        assert (used + (entry >> 8), entry & 0xFF) == (length, value)
    return table


def q31(value):
    """A number up to 1 in units of 2^-31."""
    return min(round(value * (1 << 31)), (1 << 31) - 1)


def array(brief, kind, name, sizes, numbers):
    """One table in C, as many numbers in a line as fit."""
    numbers = list(numbers)
    wide = max(len(str(n)) for n in numbers)
    count = (100 - 4) // (wide + 2)
    lines = ["    " + ", ".join(str(n).rjust(wide) for n in numbers[at:at + count]) + ","
             for at in range(0, len(numbers), count)]
    return f"/* {brief} */\nconst {kind} {name}{sizes} =\n{{\n" + "\n".join(lines) + "\n};\n"


def tables():
    """All of src/mp3_tables.c."""
    window = check_window()
    parts, codes, places = [], [], {0: (0, 0)}
    for number in HUFFMAN:
        found = codes_of(number)
        width = min(6, max(length for length, _ in found))
        places[number] = (len(codes), width)
        codes += lookup(found, width, 3)

    # Tables 16 to 23 and 24 to 31 are one each, with more bits behind a value of 15.
    more = [1, 2, 3, 4, 6, 8, 10, 13, 4, 5, 6, 7, 8, 9, 11, 13]
    rows = []
    for number in range(33):
        same = number if (number < 16 or number == 32) else (16 if number < 24 else 24)
        start, width = places.get(same, (0, 0))
        rows.append(f"    {{{start:4}U, {width}U, {more[number - 16] if 16 <= number < 32 else 0:2}U}},")
    parts.append(array("Huffman codes to look up, see mp3_huffman_t.", "uint16_t", "mp3_codes",
                       f"[{len(codes)}]", (f"0x{n:04X}U" for n in codes)))
    lengths, values, starts = [], [], {0: (0, 0)}
    for number, (row, text, sizes) in HUFFMAN.items():
        starts[number] = (len(values), row)
        for index, (code, size) in enumerate(zip(text.split(), sizes.split())):
            # A sign follows each value that is not 0, and is counted with the code.
            signs = bin(index).count("1") if number == 32 else (index // row > 0) + (index % row > 0)
            lengths.append(int(size) + signs)
            values.append(int(code))
    parts.append("/* The 32 tables a frame picks from. 0 is all zeros, and 4 and 14 are not used. The last one\n"
                 "   is of four small values. */\nconst mp3_huffman_t mp3_huffman[33] =\n{\n"
                 + "\n".join(rows) + "\n};\n")

    # The same tables once more, for the encoder.
    parts.append(array("The encoder's: bits of each code and the signs behind it.", "uint8_t", "mp3_lengths",
                       f"[{len(lengths)}]", (f"{n}U" for n in lengths)))
    parts.append(array("And the codes themselves.", "uint16_t", "mp3_values", f"[{len(values)}]",
                       (f"{n}U" for n in values)))
    parts.append(array("Where each of the 33 tables begins in those two.", "uint16_t", "mp3_starts", "[33]",
                       (f"{starts.get(n if (n < 16 or n == 32) else (16 if n < 24 else 24), (0, 0))[0]}U"
                        for n in range(33))))

    # The two halves of the window are each other backwards, and one is enough.
    parts.append(array("The synthesis window x 2^16: 16 of it for each of 17 samples.", "int32_t", "mp3_window",
                       "[17 * 16]", (window[(32 * n) + j] * (1 if (n % 2) == 0 else -1)
                                     for j in range(17) for n in range(16))))
    parts.append(array("The cosines of mp3_dct32(), x 2^31: its steps of 16, 8, 4, 2 and 1.", "int32_t",
                       "mp3_cos32", "[341]",
                       (q31(math.cos(((2 * r) + 1) * ((2 * k) + 1) * math.pi / (4 * half)))
                        for half in (16, 8, 4, 2, 1) for r in range(half) for k in range(half))))
    parts.append(array("The cosines of a long block, x 2^31. The other 18 rows mirror these.", "int32_t",
                       "mp3_cos36", "[18 * 18]",
                       (q31(math.cos(((2 * i) + 19) * ((2 * k) + 1) * math.pi / 72))
                        for i in [*range(9), *range(18, 27)] for k in range(18))))
    parts.append(array("The cosines of a short block, x 2^31.", "int32_t", "mp3_cos12", "[6 * 6]",
                       (q31(math.cos(((2 * i) + 7) * ((2 * k) + 1) * math.pi / 24))
                        for i in (0, 1, 2, 6, 7, 8) for k in range(6))))

    long = [math.sin(math.pi / 36 * (i + 0.5)) for i in range(36)]
    short = [math.sin(math.pi / 12 * (i + 0.5)) for i in range(12)]
    start = long[:18] + [1.0] * 6 + short[6:] + [0.0] * 6
    parts.append(array("The windows of the four kinds of block, x 2^31. The short one has 12.", "int32_t",
                       "mp3_blocks", "[4][36]",
                       (q31(n) for n in long + start + short + [0.0] * 24 + start[::-1]))
                 .replace("[4][36] =\n{\n", "[4 * 36] =\n{\n"))
    c = [0.6, 0.535, 0.33, 0.185, 0.095, 0.041, 0.0142, 0.0037]
    parts.append(array("What goes over from one band to the next, x 2^31: 8 cosines and 8 sines.", "int32_t",
                       "mp3_alias", "[16]", [q31(1 / math.sqrt(1 + (n * n))) for n in c]
                       + [q31(n / math.sqrt(1 + (n * n))) for n in c]))
    parts.append(array("n^(4/3) x 2^21.", "int32_t", "mp3_powers", "[131]",
                       (round((n ** (4 / 3)) * (1 << 21)) for n in range(131))))
    parts.append(array("2^(n/4) x 2^30.", "int32_t", "mp3_quarters", "[4]",
                       (round((2 ** (n / 4)) * (1 << 30)) for n in range(4))))
    parts.append(array("How much of a line goes left by its direction, x 2^31. Right is the same backwards.",
                       "int32_t", "mp3_directions", "[7]",
                       (q31(math.tan(n * math.pi / 12) / (1 + math.tan(n * math.pi / 12))) if n < 6 else q31(1)
                        for n in range(7))))

    # The encoder takes the power 3/4 of each line, and for that of its first bits.
    parts.append(array("(1 + n/64)^(3/4) x 2^30.", "uint32_t", "mp3_three_quarters", "[65]",
                       (f"{round(((1 + (n / 64)) ** 0.75) * (1 << 30))}U" for n in range(65))))
    parts.append(array("The root of 1 + (n + 1/2)/64, and then of twice that, x 2^14.", "uint16_t", "mp3_roots",
                       "[128]", (f"{round(math.sqrt(k * (1 + ((n + 0.5) / 64))) * (1 << 14))}U"
                                 for k in (1, 2) for n in range(64))))
    parts.append(array("2^(-n/16) x 2^31.", "uint32_t", "mp3_sixteenths", "[16]",
                       (f"{round((2 ** (-n / 16)) * (1 << 31))}U" for n in range(16))))

    # The equalizer: an octave is 6 dB, and the five bands are two of them apart.
    parts.append(array("2^(-n/12) x 2^30: half a decibel each.", "int32_t", "mp3_halves", "[12]",
                       (round((2 ** (-n / 12)) * (1 << 30)) for n in range(12))))
    parts.append(array("10^(n/40) x 2^29, for -12 to 12 decibels.", "int32_t", "mp3_decibels", "[25]",
                       (round((10 ** (n / 40)) * (1 << 29)) for n in range(-12, 13))))
    parts.append(array("The cosine and the width of each filter of the equalizer, x 2^29, by the rate as above.\n"
                       "   0 and 0 is a band this rate does not reach.", "int32_t", "mp3_filters", "[9 * 5 * 2]",
                       (round(n * (1 << 29)) for rate in (44100, 48000, 32000, 22050, 24000, 16000, 11025, 12000, 8000)
                        for hz in (60, 230, 910, 3600, 14000)
                        for n in ((math.cos(2 * math.pi * hz / rate), math.sin(2 * math.pi * hz / rate) / (2 * EQUALIZER_Q))
                                  if hz < (0.45 * rate) else (0, 0)))))

    # Where each band begins: 44.1, 48 and 32 kHz, then their halves and quarters.
    l22 = "0 6 12 18 24 30 36 44 54 66 80 96 116 140 168 200 238 284 336 396 464 522 576"
    s16 = "0 4 8 12 18 26 36 48 62 80 104 134 174 192"
    longs = ["0 4 8 12 16 20 24 30 36 44 52 62 74 90 110 134 162 196 238 288 342 418 576",
             "0 4 8 12 16 20 24 30 36 42 50 60 72 88 106 128 156 190 230 276 330 384 576",
             "0 4 8 12 16 20 24 30 36 44 54 66 82 102 126 156 194 240 296 364 448 550 576",
             l22, "0 6 12 18 24 30 36 44 54 66 80 96 114 136 162 194 232 278 332 394 464 540 576", l22,
             l22, l22, "0 12 24 36 48 60 72 88 108 132 160 192 232 280 336 400 476 566 568 570 572 574 576"]
    shorts = ["0 4 8 12 16 22 30 40 52 66 84 106 136 192", "0 4 8 12 16 22 28 38 50 64 80 100 126 192",
              "0 4 8 12 16 22 30 42 58 78 104 138 180 192", "0 4 8 12 18 24 32 42 56 74 100 132 174 192",
              "0 4 8 12 18 26 36 48 62 80 104 136 180 192", s16, s16, s16,
              "0 8 16 24 36 52 72 96 124 160 162 164 166 192"]
    # By the rate, as they are.
    rates = [44100, 48000, 32000, 22050, 24000, 16000, 11025, 12000, 8000]
    for lists, count, name, brief in ((longs, 22, "mp3_long_bands", "Lines in each band of a long block."),
                                      (shorts, 13, "mp3_short_bands", "Lines in each band of a short block.")):
        rows = []
        for one in lists:
            edges = [int(n) for n in one.split()]
            widths = [b - a for a, b in zip(edges, edges[1:])]
            assert len(widths) == count and edges[-1] in (576, 192) and all((w % 2) == 0 for w in widths)
            rows.append("    {" + ", ".join(str(w) for w in widths) + "},")
        parts.append(f"/* {brief} By rate: 44.1, 48 and 32 kHz, then halves and quarters. */\n"
                     f"const uint8_t {name}[9][{count}] =\n{{\n" + "\n".join(rows) + "\n};\n")

        # What is not heard in each of them: how far below full scale, in quarters of a power of 2.
        rows = []
        for one, rate in zip(lists, rates):
            edges = [int(n) * rate / (2 * (576 if count == 22 else 192)) for n in one.split()]
            soft = [min(quiet(low + ((high - low) * n / 20)) for n in range(21))
                    for low, high in zip(edges, edges[1:])]
            soft = [min(255, max(0, round((FULL_SCALE_DB - db) * 4 / (10 * math.log10(2))))) for db in soft]
            half = (count + 1) // 2
            rows.append("    {" + ", ".join(f"{n:3}" for n in soft[:half]) + ",\n     "
                        + ", ".join(f"{n:3}" for n in soft[half:]) + "},")
        parts.append(f"/* What an ear does not hear in each of those bands: as an energy, n/4 powers of 2 below the\n"
                     f"   loudest sine. */\n"
                     f"const uint8_t {name.replace('bands', 'quiet')}[9][{count}] =\n{{\n" + "\n".join(rows) + "\n};\n")

    parts.append("/* MPEG-1: how many bits a scale factor has, by the number in the frame. For the lower bands and\n"
                 "   for the upper ones. */\nconst uint8_t mp3_scale_bits[2][16] =\n{\n"
                 "    {0U, 0U, 0U, 0U, 3U, 1U, 1U, 1U, 2U, 2U, 2U, 3U, 3U, 3U, 4U, 4U},\n"
                 "    {0U, 1U, 2U, 3U, 0U, 1U, 2U, 3U, 1U, 2U, 3U, 1U, 2U, 3U, 2U, 3U},\n};\n")
    parts.append("/* Added to the scale factors of the highest bands when a granule says so. */\n"
                 "const uint8_t mp3_raise[22] =\n{\n"
                 "    0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 1U, 1U, 1U, 2U, 2U, 3U, 3U, 3U, 2U, 0U,\n};\n")

    check_pdm()
    parts.append("#if (MP3_INPUT == MP3_INPUT_PDM)\n"
                 + array("The first filter of a PDM microphone: what 8 bits add to four sums, the upper 8 of 16 and\n"
                         "   then the lower ones.", "uint64_t", "mp3_pdm_bits", "[2 * 256]",
                         (f"0x{pdm_sums(byte, bits):016X}ULL" for byte in (8, 0) for bits in range(256)))
                 + "\n" + array("And its second one, from the middle to one side.", "int16_t", "mp3_pdm_taps",
                                "[MP3_PDM_TAPS]", PDM_SECOND) + "#endif\n")
    return "\n".join(parts)


if __name__ == "__main__":
    path = ROOT / "src" / "mp3_tables.c"
    stars = " * " + ("*" * 100)
    head = re.match(r"/\*\*.*?\*/", (ROOT / "src" / "mp3_stream.c").read_text(), re.S).group(0)
    head = head.replace("mp3_stream.c", "mp3_tables.c")
    head = re.sub(r"@brief .*", "@brief       The numbers of the MP3 standard. Made by test/make_tables.py.", head)
    text = (f"{head}\n\n/*\n{stars}\n * Includes\n{stars}\n*/\n\n#include \"mp3_priv.h\"\n\n"
            f"/*\n{stars}\n * Constants\n{stars}\n*/\n\n{tables()}")
    if "--check" in sys.argv:
        if path.read_text() != text:
            sys.exit("src/mp3_tables.c is not what test/make_tables.py makes")
    else:
        path.write_text(text, newline="\n")

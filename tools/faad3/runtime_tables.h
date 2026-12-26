/* Maintenance snapshot of the 51655ef runtime initializers. */
/*
 * FAAD - Freeware Advanced Audio Decoder
 * Copyright (C) 2026 Nils Schimmelmann
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 */

#include "faad_internal.h"
#include "fft.h"
#define POW_4_3_LUT_SIZE 128
static float pow_4_3_lut[POW_4_3_LUT_SIZE];
static float sf_scale_lut[256];

void init_dequant_tables(void)
{
    for (int i = 0; i < POW_4_3_LUT_SIZE; i++) {
        pow_4_3_lut[i] = powf((float)i, 4.0f / 3.0f);
    }
    for (int i = 0; i < 256; i++) {
        sf_scale_lut[i] = powf(2.0f, 0.25f * (i - 100));
    }
}


typedef struct { uint16_t sym : 9; uint16_t len : 5; } HuffDesc;
_Static_assert(sizeof(HuffDesc) == 2, "Huffman descriptor size");
/* Symbol order and code length per book; the lookup tables are rebuilt from
 * them as canonical codes, so full codewords never sit in decoder ROM. */
static const HuffDesc huff_desc[] = {
    /* Book 1 */
    {40, 1}, {67, 5}, {13, 5}, {39, 5}, {49, 5}, {41, 5}, {37, 5}, {43, 5},
    {31, 5}, {58, 7}, {22, 7}, {38, 7}, {46, 7}, {34, 7}, {42, 7}, {76, 7},
    {36, 7}, {4, 7}, {28, 7}, {64, 7}, {48, 7}, {16, 7}, {44, 7}, {70, 7},
    {32, 7}, {52, 7}, {50, 7}, {10, 7}, {68, 7}, {12, 7}, {66, 7}, {14, 7},
    {30, 7}, {73, 9}, {19, 9}, {61, 9}, {51, 9}, {47, 9}, {35, 9}, {33, 9},
    {55, 9}, {65, 9}, {45, 9}, {25, 9}, {15, 9}, {7, 9}, {29, 9}, {59, 9},
    {57, 9}, {21, 9}, {1, 9}, {27, 9}, {53, 9}, {69, 9}, {77, 9}, {23, 9},
    {79, 9}, {5, 10}, {9, 10}, {75, 10}, {63, 10}, {11, 10}, {3, 10}, {17, 10},
    {71, 10}, {60, 11}, {20, 11}, {24, 11}, {56, 11}, {80, 11}, {8, 11}, {72, 11},
    {6, 11}, {0, 11}, {74, 11}, {62, 11}, {26, 11}, {18, 11}, {2, 11}, {54, 11},
    {78, 11},
    /* Book 2 */
    {40, 3}, {67, 4}, {13, 5}, {41, 5}, {37, 5}, {39, 5}, {31, 5}, {43, 5},
    {49, 5}, {34, 6}, {22, 6}, {46, 6}, {42, 6}, {48, 6}, {38, 6}, {12, 6},
    {58, 6}, {64, 6}, {4, 6}, {36, 6}, {70, 6}, {68, 6}, {32, 6}, {16, 6},
    {50, 6}, {28, 6}, {14, 6}, {30, 6}, {10, 6}, {76, 6}, {52, 6}, {44, 6},
    {66, 6}, {47, 7}, {65, 7}, {19, 7}, {33, 7}, {61, 7}, {75, 7}, {71, 7},
    {25, 7}, {29, 7}, {79, 7}, {15, 7}, {1, 7}, {11, 7}, {55, 7}, {73, 7},
    {59, 8}, {21, 8}, {7, 8}, {17, 8}, {5, 8}, {3, 8}, {27, 8}, {69, 8},
    {63, 8}, {45, 8}, {53, 8}, {23, 8}, {9, 8}, {51, 8}, {57, 8}, {35, 8},
    {77, 8}, {60, 8}, {20, 8}, {56, 9}, {0, 9}, {24, 9}, {26, 9}, {80, 9},
    {6, 9}, {62, 9}, {18, 9}, {8, 9}, {72, 9}, {54, 9}, {2, 9}, {74, 9},
    {78, 9},
    /* Book 3 */
    {0, 1}, {27, 4}, {1, 4}, {9, 4}, {3, 4}, {36, 5}, {4, 5}, {12, 6},
    {10, 6}, {30, 6}, {13, 6}, {28, 6}, {39, 6}, {40, 7}, {31, 7}, {37, 7},
    {54, 8}, {2, 8}, {5, 8}, {63, 8}, {48, 8}, {7, 9}, {16, 9}, {45, 9},
    {14, 9}, {66, 9}, {6, 9}, {21, 9}, {15, 9}, {18, 9}, {11, 9}, {57, 9},
    {49, 9}, {22, 9}, {42, 9}, {43, 9}, {46, 10}, {33, 10}, {34, 10}, {19, 10},
    {67, 10}, {41, 10}, {64, 10}, {32, 10}, {8, 10}, {17, 10}, {75, 10}, {51, 10},
    {29, 10}, {55, 10}, {25, 10}, {72, 11}, {52, 11}, {38, 11}, {58, 11}, {44, 11},
    {76, 11}, {24, 11}, {23, 11}, {35, 12}, {73, 12}, {69, 12}, {78, 12}, {26, 12},
    {79, 12}, {70, 12}, {50, 12}, {53, 12}, {20, 13}, {60, 13}, {47, 13}, {61, 14},
    {68, 14}, {65, 14}, {80, 15}, {77, 15}, {71, 15}, {59, 15}, {56, 15}, {74, 16},
    {62, 16},
    /* Book 4 */
    {40, 4}, {13, 4}, {37, 4}, {39, 4}, {31, 4}, {27, 4}, {36, 4}, {0, 4},
    {4, 4}, {30, 4}, {28, 5}, {12, 5}, {1, 5}, {10, 5}, {3, 5}, {9, 5},
    {67, 7}, {43, 7}, {49, 7}, {41, 7}, {66, 7}, {64, 7}, {48, 7}, {58, 7},
    {16, 7}, {14, 8}, {42, 8}, {22, 8}, {32, 8}, {46, 8}, {38, 8}, {34, 8},
    {63, 8}, {57, 8}, {45, 8}, {55, 8}, {11, 8}, {21, 8}, {5, 8}, {15, 8},
    {19, 8}, {29, 8}, {7, 8}, {33, 8}, {54, 8}, {2, 8}, {18, 9}, {6, 9},
    {52, 9}, {76, 9}, {70, 9}, {44, 9}, {50, 9}, {68, 9}, {51, 10}, {75, 10},
    {69, 10}, {25, 10}, {17, 10}, {73, 10}, {23, 10}, {61, 10}, {35, 10}, {79, 10},
    {47, 10}, {59, 10}, {65, 10}, {53, 10}, {71, 11}, {77, 11}, {24, 11}, {72, 11},
    {8, 11}, {60, 11}, {20, 11}, {56, 11}, {80, 11}, {26, 11}, {78, 11}, {74, 12},
    {62, 12},
    /* Book 5 */
    {40, 1}, {31, 4}, {49, 4}, {41, 4}, {39, 4}, {48, 5}, {32, 5}, {30, 5},
    {50, 5}, {22, 7}, {42, 7}, {58, 7}, {38, 7}, {21, 8}, {59, 8}, {29, 8},
    {51, 8}, {23, 8}, {57, 8}, {33, 8}, {47, 8}, {13, 8}, {67, 8}, {37, 8},
    {43, 8}, {12, 9}, {52, 9}, {68, 9}, {28, 9}, {14, 9}, {66, 9}, {46, 9},
    {34, 9}, {24, 9}, {60, 9}, {20, 9}, {56, 9}, {11, 10}, {65, 10}, {25, 10},
    {55, 10}, {69, 10}, {61, 10}, {15, 10}, {19, 10}, {36, 10}, {4, 10}, {77, 10},
    {76, 10}, {3, 11}, {44, 11}, {75, 11}, {27, 11}, {53, 11}, {35, 11}, {5, 11},
    {45, 11}, {64, 11}, {10, 11}, {16, 11}, {26, 11}, {2, 11}, {78, 11}, {54, 11},
    {62, 11}, {70, 11}, {6, 11}, {18, 12}, {74, 12}, {63, 12}, {1, 12}, {7, 12},
    {71, 12}, {17, 12}, {79, 12}, {73, 12}, {9, 12}, {72, 13}, {8, 13}, {80, 13},
    {0, 13},
    /* Book 6 */
    {40, 4}, {49, 4}, {39, 4}, {41, 4}, {31, 4}, {50, 4}, {32, 4}, {48, 4},
    {30, 4}, {57, 6}, {59, 6}, {23, 6}, {21, 6}, {22, 6}, {33, 6}, {58, 6},
    {47, 6}, {51, 6}, {38, 6}, {29, 6}, {42, 6}, {56, 6}, {24, 6}, {20, 6},
    {60, 6}, {14, 7}, {68, 7}, {66, 7}, {34, 7}, {12, 7}, {52, 7}, {46, 7},
    {28, 7}, {67, 7}, {13, 7}, {37, 7}, {43, 7}, {69, 7}, {11, 8}, {25, 8},
    {61, 8}, {65, 8}, {55, 8}, {19, 8}, {15, 8}, {70, 8}, {64, 9}, {10, 9},
    {16, 9}, {45, 9}, {27, 9}, {77, 9}, {5, 9}, {3, 9}, {53, 9}, {75, 9},
    {35, 9}, {36, 9}, {6, 9}, {2, 9}, {62, 9}, {18, 9}, {4, 9}, {78, 9},
    {74, 9}, {26, 9}, {76, 9}, {54, 9}, {44, 9}, {9, 10}, {17, 10}, {63, 10},
    {73, 10}, {71, 10}, {79, 10}, {7, 10}, {1, 10}, {80, 11}, {8, 11}, {0, 11},
    {72, 11},
    /* Book 7 */
    {0, 1}, {8, 3}, {1, 3}, {9, 4}, {17, 6}, {10, 6}, {16, 6}, {2, 6},
    {25, 7}, {11, 7}, {18, 7}, {24, 7}, {3, 7}, {19, 8}, {26, 8}, {12, 8},
    {33, 8}, {13, 8}, {41, 8}, {27, 8}, {20, 8}, {4, 8}, {32, 8}, {34, 9},
    {21, 9}, {42, 9}, {5, 9}, {49, 9}, {40, 9}, {14, 9}, {35, 9}, {29, 9},
    {28, 9}, {43, 9}, {22, 9}, {50, 9}, {15, 9}, {30, 10}, {6, 10}, {48, 10},
    {36, 10}, {57, 10}, {37, 10}, {58, 10}, {44, 10}, {51, 10}, {23, 10}, {59, 10},
    {52, 10}, {45, 10}, {38, 10}, {31, 10}, {56, 11}, {7, 11}, {53, 11}, {46, 11},
    {60, 11}, {39, 11}, {47, 11}, {61, 11}, {62, 12}, {54, 12}, {55, 12}, {63, 12},
    /* Book 8 */
    {9, 3}, {17, 4}, {8, 4}, {10, 4}, {1, 4}, {18, 4}, {0, 5}, {16, 5},
    {2, 5}, {25, 5}, {11, 5}, {26, 5}, {19, 5}, {27, 6}, {33, 6}, {12, 6},
    {34, 6}, {20, 6}, {24, 6}, {3, 6}, {35, 6}, {28, 6}, {42, 6}, {41, 7},
    {21, 7}, {13, 7}, {43, 7}, {29, 7}, {36, 7}, {44, 7}, {4, 7}, {37, 7},
    {32, 7}, {22, 7}, {50, 7}, {49, 7}, {14, 7}, {30, 8}, {51, 8}, {45, 8},
    {40, 8}, {52, 8}, {5, 8}, {38, 8}, {57, 8}, {58, 8}, {23, 8}, {53, 8},
    {59, 8}, {15, 8}, {46, 8}, {31, 8}, {54, 9}, {60, 9}, {48, 9}, {39, 9},
    {6, 9}, {61, 9}, {62, 9}, {55, 9}, {47, 10}, {56, 10}, {7, 10}, {63, 10},
    /* Book 9 */
    {0, 1}, {13, 3}, {1, 3}, {14, 4}, {27, 6}, {15, 6}, {26, 6}, {2, 6},
    {40, 7}, {28, 7}, {16, 7}, {39, 8}, {3, 8}, {29, 8}, {41, 8}, {17, 8},
    {53, 8}, {30, 8}, {18, 8}, {54, 9}, {42, 9}, {4, 9}, {52, 9}, {66, 9},
    {31, 9}, {19, 9}, {43, 9}, {67, 9}, {79, 9}, {55, 9}, {5, 10}, {32, 10},
    {65, 10}, {20, 10}, {44, 10}, {21, 10}, {105, 10}, {56, 10}, {68, 10}, {80, 10},
    {92, 10}, {6, 10}, {106, 10}, {34, 10}, {45, 10}, {33, 10}, {57, 10}, {118, 10},
    {22, 10}, {93, 10}, {78, 11}, {69, 11}, {81, 11}, {107, 11}, {7, 11}, {119, 11},
    {47, 11}, {58, 11}, {46, 11}, {8, 11}, {131, 11}, {82, 11}, {35, 11}, {70, 11},
    {104, 11}, {91, 11}, {94, 11}, {132, 11}, {120, 11}, {108, 11}, {23, 11}, {95, 11},
    {83, 11}, {71, 11}, {60, 11}, {59, 11}, {48, 11}, {144, 11}, {73, 11}, {117, 11},
    {109, 11}, {133, 12}, {36, 12}, {9, 12}, {145, 12}, {121, 12}, {84, 12}, {157, 12},
    {61, 12}, {110, 12}, {24, 12}, {122, 12}, {134, 12}, {72, 12}, {96, 12}, {37, 12},
    {25, 12}, {158, 12}, {146, 12}, {49, 12}, {74, 12}, {85, 12}, {111, 12}, {147, 12},
    {10, 12}, {97, 12}, {159, 12}, {130, 12}, {135, 12}, {62, 12}, {86, 12}, {38, 12},
    {123, 12}, {124, 12}, {63, 12}, {143, 12}, {87, 12}, {50, 12}, {75, 12}, {112, 13},
    {99, 13}, {161, 13}, {51, 13}, {148, 13}, {98, 13}, {160, 13}, {149, 13}, {136, 13},
    {64, 13}, {100, 13}, {76, 13}, {11, 13}, {162, 13}, {88, 13}, {156, 13}, {137, 13},
    {77, 13}, {101, 13}, {125, 13}, {12, 13}, {150, 13}, {113, 13}, {126, 13}, {138, 13},
    {102, 13}, {163, 13}, {89, 13}, {115, 13}, {151, 13}, {103, 13}, {90, 13}, {114, 14},
    {139, 14}, {116, 14}, {127, 14}, {128, 14}, {129, 14}, {141, 14}, {165, 14}, {140, 14},
    {152, 14}, {164, 14}, {153, 14}, {166, 14}, {167, 14}, {142, 15}, {154, 15}, {155, 15},
    {168, 15},
    /* Book 10 */
    {14, 4}, {15, 4}, {27, 4}, {28, 5}, {13, 5}, {1, 5}, {16, 5}, {41, 5},
    {40, 5}, {29, 5}, {42, 5}, {26, 6}, {2, 6}, {30, 6}, {54, 6}, {17, 6},
    {53, 6}, {0, 6}, {55, 6}, {43, 6}, {39, 6}, {3, 6}, {56, 6}, {31, 6},
    {67, 6}, {18, 7}, {66, 7}, {68, 7}, {44, 7}, {69, 7}, {57, 7}, {80, 7},
    {32, 7}, {81, 7}, {52, 7}, {79, 7}, {4, 7}, {19, 7}, {45, 7}, {70, 7},
    {82, 7}, {58, 7}, {83, 8}, {93, 8}, {46, 8}, {33, 8}, {71, 8}, {106, 8},
    {94, 8}, {65, 8}, {92, 8}, {5, 8}, {105, 8}, {20, 8}, {107, 8}, {95, 8},
    {59, 8}, {34, 8}, {84, 8}, {96, 8}, {21, 8}, {47, 8}, {108, 8}, {60, 8},
    {72, 8}, {109, 8}, {73, 8}, {97, 9}, {85, 9}, {119, 9}, {78, 9}, {86, 9},
    {120, 9}, {48, 9}, {118, 9}, {35, 9}, {6, 9}, {110, 9}, {121, 9}, {61, 9},
    {132, 9}, {22, 9}, {98, 9}, {111, 9}, {122, 9}, {99, 9}, {133, 9}, {74, 9},
    {134, 9}, {36, 9}, {131, 9}, {49, 9}, {123, 9}, {87, 9}, {104, 9}, {62, 9},
    {91, 9}, {145, 9}, {100, 10}, {146, 10}, {136, 10}, {23, 10}, {144, 10}, {124, 10},
    {7, 10}, {112, 10}, {135, 10}, {50, 10}, {75, 10}, {113, 10}, {148, 10}, {8, 10},
    {147, 10}, {37, 10}, {101, 10}, {88, 10}, {137, 10}, {63, 10}, {24, 10}, {158, 10},
    {125, 10}, {159, 10}, {149, 10}, {76, 10}, {160, 10}, {150, 10}, {161, 10}, {51, 10},
    {89, 10}, {117, 10}, {138, 10}, {130, 10}, {157, 10}, {9, 10}, {64, 10}, {126, 10},
    {162, 10}, {38, 10}, {114, 10}, {127, 11}, {25, 11}, {151, 11}, {163, 11}, {102, 11},
    {77, 11}, {90, 11}, {139, 11}, {115, 11}, {164, 11}, {10, 11}, {103, 11}, {143, 11},
    {140, 11}, {152, 11}, {153, 11}, {11, 11}, {154, 11}, {128, 11}, {141, 11}, {156, 11},
    {116, 11}, {165, 12}, {142, 12}, {129, 12}, {155, 12}, {167, 12}, {12, 12}, {166, 12},
    {168, 12},
    /* Book 11 */
    {0, 4}, {18, 4}, {288, 5}, {17, 5}, {1, 5}, {35, 5}, {19, 5}, {36, 5},
    {20, 6}, {52, 6}, {53, 6}, {34, 6}, {37, 6}, {2, 6}, {54, 6}, {69, 7},
    {21, 7}, {70, 7}, {38, 7}, {71, 7}, {55, 7}, {51, 7}, {3, 7}, {86, 7},
    {87, 7}, {39, 7}, {72, 7}, {22, 7}, {88, 7}, {56, 7}, {89, 7}, {73, 8},
    {104, 8}, {40, 8}, {103, 8}, {105, 8}, {57, 8}, {23, 8}, {84, 8}, {67, 8},
    {277, 8}, {275, 8}, {276, 8}, {106, 8}, {278, 8}, {68, 8}, {74, 8}, {4, 8},
    {50, 8}, {90, 8}, {101, 8}, {279, 8}, {274, 8}, {280, 8}, {41, 8}, {121, 8},
    {58, 8}, {107, 8}, {91, 8}, {118, 8}, {282, 8}, {122, 8}, {120, 8}, {281, 8},
    {135, 8}, {33, 8}, {24, 8}, {75, 8}, {283, 8}, {123, 8}, {284, 8}, {152, 8},
    {273, 8}, {108, 8}, {169, 8}, {42, 8}, {92, 8}, {186, 8}, {285, 8}, {139, 8},
    {138, 8}, {59, 8}, {85, 8}, {286, 8}, {203, 8}, {124, 8}, {76, 8}, {109, 8},
    {125, 8}, {5, 8}, {140, 9}, {287, 9}, {220, 9}, {25, 9}, {137, 9}, {254, 9},
    {93, 9}, {237, 9}, {60, 9}, {141, 9}, {126, 9}, {43, 9}, {142, 9}, {155, 9},
    {156, 9}, {271, 9}, {77, 9}, {110, 9}, {102, 9}, {157, 9}, {94, 9}, {143, 9},
    {127, 9}, {26, 9}, {173, 9}, {6, 9}, {172, 9}, {154, 9}, {158, 9}, {78, 9},
    {44, 9}, {159, 9}, {61, 9}, {111, 9}, {174, 9}, {144, 9}, {175, 9}, {160, 9},
    {190, 9}, {27, 9}, {119, 9}, {176, 9}, {128, 9}, {62, 9}, {95, 9}, {171, 9},
    {79, 9}, {189, 9}, {223, 9}, {112, 9}, {224, 9}, {45, 9}, {272, 9}, {96, 9},
    {192, 9}, {191, 10}, {161, 10}, {129, 10}, {145, 10}, {16, 10}, {81, 10}, {7, 10},
    {64, 10}, {193, 10}, {222, 10}, {225, 10}, {207, 10}, {47, 10}, {226, 10}, {146, 10},
    {113, 10}, {178, 10}, {177, 10}, {240, 10}, {208, 10}, {28, 10}, {80, 10}, {188, 10},
    {63, 10}, {30, 10}, {206, 10}, {130, 10}, {65, 10}, {97, 10}, {98, 10}, {242, 10},
    {82, 10}, {194, 10}, {241, 10}, {209, 10}, {227, 10}, {210, 10}, {136, 10}, {195, 10},
    {46, 10}, {162, 10}, {243, 10}, {115, 10}, {180, 10}, {257, 10}, {147, 10}, {163, 10},
    {244, 10}, {179, 10}, {99, 10}, {196, 10}, {239, 10}, {48, 10}, {114, 10}, {29, 10},
    {229, 10}, {8, 10}, {228, 10}, {131, 10}, {211, 10}, {132, 10}, {258, 10}, {205, 10},
    {116, 10}, {49, 10}, {260, 10}, {259, 10}, {31, 10}, {164, 10}, {83, 10}, {245, 10},
    {149, 10}, {230, 10}, {148, 10}, {100, 10}, {66, 10}, {181, 10}, {197, 10}, {212, 10},
    {261, 10}, {262, 10}, {150, 10}, {256, 10}, {133, 10}, {153, 10}, {9, 10}, {166, 10},
    {165, 10}, {213, 10}, {246, 10}, {183, 10}, {247, 10}, {214, 10}, {117, 10}, {134, 10},
    {167, 11}, {263, 11}, {198, 11}, {201, 11}, {32, 11}, {182, 11}, {184, 11}, {232, 11},
    {231, 11}, {200, 11}, {199, 11}, {151, 11}, {249, 11}, {233, 11}, {217, 11}, {264, 11},
    {248, 11}, {170, 11}, {215, 11}, {168, 11}, {10, 11}, {216, 11}, {187, 11}, {218, 11},
    {185, 11}, {234, 11}, {13, 11}, {250, 11}, {265, 11}, {266, 11}, {202, 11}, {251, 11},
    {221, 11}, {11, 11}, {235, 11}, {267, 11}, {268, 11}, {219, 11}, {238, 11}, {252, 11},
    {236, 11}, {204, 11}, {253, 11}, {14, 12}, {12, 12}, {269, 12}, {255, 12}, {15, 12},
    {270, 12},
    /* Book 12 */
    {60, 1}, {59, 3}, {61, 4}, {58, 4}, {62, 4}, {57, 5}, {63, 5}, {56, 6},
    {64, 6}, {55, 6}, {65, 6}, {66, 7}, {54, 7}, {67, 7}, {53, 8}, {68, 8},
    {52, 8}, {69, 8}, {51, 8}, {70, 9}, {50, 9}, {49, 9}, {71, 9}, {72, 10},
    {48, 10}, {73, 10}, {47, 10}, {74, 10}, {46, 10}, {76, 11}, {75, 11}, {77, 11},
    {78, 11}, {45, 11}, {43, 11}, {44, 12}, {79, 12}, {42, 12}, {41, 12}, {80, 12},
    {40, 12}, {81, 13}, {39, 13}, {82, 13}, {38, 13}, {83, 13}, {37, 14}, {35, 14},
    {85, 14}, {33, 14}, {36, 14}, {34, 14}, {84, 14}, {32, 14}, {87, 15}, {89, 15},
    {30, 15}, {31, 15}, {86, 16}, {29, 16}, {26, 16}, {27, 16}, {28, 16}, {24, 16},
    {88, 16}, {25, 17}, {22, 17}, {23, 17}, {90, 18}, {21, 18}, {19, 18}, {3, 18},
    {1, 18}, {2, 18}, {0, 18}, {98, 19}, {99, 19}, {100, 19}, {101, 19}, {102, 19},
    {117, 19}, {97, 19}, {91, 19}, {92, 19}, {93, 19}, {94, 19}, {95, 19}, {96, 19},
    {104, 19}, {111, 19}, {112, 19}, {113, 19}, {114, 19}, {115, 19}, {116, 19}, {110, 19},
    {105, 19}, {106, 19}, {107, 19}, {108, 19}, {109, 19}, {118, 19}, {6, 19}, {8, 19},
    {9, 19}, {10, 19}, {5, 19}, {103, 19}, {120, 19}, {119, 19}, {4, 19}, {7, 19},
    {15, 19}, {16, 19}, {18, 19}, {20, 19}, {17, 19}, {11, 19}, {12, 19}, {14, 19},
    {13, 19},
};
static const uint16_t huffbook_sizes[13] = { 0, 81, 81, 81, 81, 81, 81, 64, 64, 169, 169, 289, 121 };
/* pair books: index = x * base + y */
static const uint8_t book_base[12] = { 0, 0, 0, 0, 0, 9, 9, 8, 8, 13, 13, 17 };


/* Decoding is a lookup on the next 8 bits, which resolves the short codes
 * that carry most of the symbols directly; a longer code's 8-bit prefix
 * leads to a second table covering the rest of its subtree, so every code
 * takes at most two lookups. A lookup yields the decoded tuple, not a
 * symbol index: four 2-bit magnitudes for a quad book, two 6-bit values
 * for a pair book (the escape magnitude 16 included), the index itself
 * for the scalefactor book. Rows 0..10 are the spectral books 1..11,
 * row 11 the scalefactor book. */
#define HUFF_LUT_BITS 8
#define HUFF_MAX_LEN  19
#define HUFF_SUBTREES 200  /* 8-bit prefixes shared by longer codes, all books */
#define HUFF_SUB_ENTRIES 3206 /* their second-level entries */
typedef uint16_t HuffEntry; /* len (bits beyond the prefix at level two) | tuple << 4; level one: 0 | subtree << 4 */
static HuffEntry huff_lut[12][1 << HUFF_LUT_BITS];
static HuffEntry huff_sub[HUFF_SUB_ENTRIES];
static struct { uint16_t start; uint8_t depth; } huff_subtree[HUFF_SUBTREES];

static uint32_t huff_tuple(int book, int sym)
{
    if (book == 12) return (uint32_t)sym;
    if (book <= 4) { /* v w x y, base 3 */
        return (uint32_t)((sym / 27) | ((sym / 9 % 3) << 2) | ((sym / 3 % 3) << 4) | ((sym % 3) << 6));
    }
    int base = book_base[book];
    return (uint32_t)((sym / base) | ((sym % base) << 6));
}

void init_huffman_luts(void)
{
    int n_sub = 0, n_entries = 0;
    const HuffDesc *tab = huff_desc;
    for (int book = 1; book <= 12; book++) {
        int n = huffbook_sizes[book];
        uint32_t code = 0;
        int prev_len = 0;
        HuffEntry *lut = huff_lut[book - 1];
        memset(lut, 0, sizeof(huff_lut[0]));

        /* short codes fill their share of the first level; each longer
         * code's prefix gets a subtree as deep as its longest code */
        for (int i = 0; i < n; i++) {
            int len = (int)tab[i].len;
            code = (code + (i != 0)) << (len - prev_len);
            prev_len = len;
            if (len == 0) continue;
            if (len <= HUFF_LUT_BITS) {
                uint32_t start = code << (HUFF_LUT_BITS - len);
                for (uint32_t k = 0; k < (1U << (HUFF_LUT_BITS - len)); k++)
                    lut[start + k] = (HuffEntry)(len | (huff_tuple(book, tab[i].sym) << 4));
            } else {
                uint32_t prefix = code >> (len - HUFF_LUT_BITS);
                if (lut[prefix] == 0) {
                    lut[prefix] = (HuffEntry)(n_sub << 4);
                    huff_subtree[n_sub].depth = 0;
                    n_sub++;
                }
                int t = lut[prefix] >> 4;
                if (len - HUFF_LUT_BITS > huff_subtree[t].depth) huff_subtree[t].depth = (uint8_t)(len - HUFF_LUT_BITS);
            }
        }
        code = 0;
        prev_len = 0;
        for (int i = 0; i < n; i++) {
            int len = (int)tab[i].len;
            code = (code + (i != 0)) << (len - prev_len);
            prev_len = len;
            if (len <= HUFF_LUT_BITS) continue;
            uint32_t prefix = code >> (len - HUFF_LUT_BITS);
            int t = lut[prefix] >> 4;
            if (!(huff_subtree[t].depth & 0x80)) {
                /* first code of this subtree: allocate it */
                huff_subtree[t].start = (uint16_t)n_entries;
                n_entries += 1 << huff_subtree[t].depth;
                memset(huff_sub + huff_subtree[t].start, 0, sizeof(HuffEntry) << huff_subtree[t].depth);
                huff_subtree[t].depth |= 0x80;
            }
            int depth = huff_subtree[t].depth & 0x7F;
            int rest = len - HUFF_LUT_BITS;
            uint32_t tail = code & ((1U << rest) - 1);
            uint32_t start = huff_subtree[t].start + (tail << (depth - rest));
            for (uint32_t k = 0; k < (1U << (depth - rest)); k++)
                huff_sub[start + k] = (HuffEntry)(rest | (huff_tuple(book, tab[i].sym) << 4));
        }
        tab += n;
    }
    for (int t = 0; t < n_sub; t++) huff_subtree[t].depth &= 0x7F;
}


#define IS_POS_RANGE 128
static float is_scale_lut[2 * IS_POS_RANGE + 1];

void init_is_tables(void)
{
    for (int p = -IS_POS_RANGE; p <= IS_POS_RANGE; p++) {
        is_scale_lut[p + IS_POS_RANGE] = powf(0.5f, 0.25f * (float)p);
    }
}


/* FFT initializer: Copyright (C) 2002 Krzysztof Nikiel (LGPL-2.1-or-later). */

/* Double-precision pi, for one-time twiddle-table generation where the extra
 * precision is free -- this runs once, never in the per-sample hot path. */
#ifndef M_PI_DOUBLE
#define M_PI_DOUBLE 3.14159265358979323846
#endif

/* Radix-4 twiddles laid out in the order the butterflies consume them: stage
 * by stage, six floats per butterfly (W^j, W^2j, W^3j as cos, -sin). One
 * unit-stride stream instead of three gathers keeps the kernel's inner loop
 * inside the register file. Built once per process and read-only afterwards,
 * so every handle shares them. */

/* Butterflies per transform: n/4 + n/16 + ... over the radix-4 stages. */
#ifndef FAAD_DISABLE_DAB
#define TW_5     (8 + 2)
#else
#define TW_5     0
#endif
#define TW_SHORT (16 + 4 + 1)
#define TW_LONG  (128 + 32 + 8 + 2)

#ifndef FAAD_DISABLE_DAB
#define TW_OFFSET(logm) (6 * ((logm) == FFT_LOGM_5 ? 0 : ((logm) == FFT_LOGM_SHORT ? TW_5 : (TW_5 + TW_SHORT))))
#else
#define TW_OFFSET(logm) (6 * ((logm) == FFT_LOGM_SHORT ? 0 : TW_SHORT))
#endif

static fftfloat twiddles[6 * (TW_5 + TW_SHORT + TW_LONG)];

void fft_init(void)
{
#ifndef FAAD_DISABLE_DAB
    static const unsigned char logms[3] = { FFT_LOGM_5, FFT_LOGM_SHORT, FFT_LOGM_LONG };
    int num_logms = 3;
#else
    static const unsigned char logms[2] = { FFT_LOGM_SHORT, FFT_LOGM_LONG };
    int num_logms = 2;
#endif
    int t;

    for (t = 0; t < num_logms; t++)
    {
        int logm = logms[t];
        int size = 1 << logm;
        fftfloat *tw = twiddles + TW_OFFSET(logm);
        int n2, i;

        for (n2 = size >> 2; n2 >= 1; n2 >>= 2)
        {
            /* stage twiddle W_N^(j*size/(4*n2)) = exp(-2*pi*i*j/(4*n2)) */
            for (i = 0; i < n2; i++)
            {
                int m;
                for (m = 1; m <= 3; m++)
                {
                    double theta = 2.0 * M_PI_DOUBLE * (double)(m * i) / (double)(4 * n2);
                    *tw++ = (fftfloat)cos(theta);
                    *tw++ = (fftfloat)-sin(theta);
                }
            }
        }
    }
}



#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float kbd_window_2048[1024];
static float sine_window_2048[1024];
static float kbd_window_256[128];
static float sine_window_256[128];

#ifndef FAAD_DISABLE_DAB
static float kbd_window_1920[960];
static float sine_window_1920[960];
static float kbd_window_240[120];
static float sine_window_240[120];
#endif

/* DCT-IV twiddles exp(-j*pi*(n + 1/8)/M) */
static float dct4_cos_1024[512];
static float dct4_sin_1024[512];
static float dct4_cos_128[64];
static float dct4_sin_128[64];

#ifndef FAAD_DISABLE_DAB
static float dct4_cos_960[480];
static float dct4_sin_960[480];
static float dct4_cos_120[60];
static float dct4_sin_120[60];
#endif


static double bessel_i0(double x)
{
    double sum = 1.0, term = 1.0, q = x * x / 4.0;
    for (int k = 1; k < 60; k++) {
        term *= q / ((double)k * k);
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}

/* Kaiser-Bessel-derived window, first half (ISO/IEC 14496-3 §4.6.11.3.2):
 * the cumulative Kaiser kernel, normalized, under a square root. */
static void kbd_window(float *w, int n, double alpha)
{
    double sum = 0.0, run = 0.0;
    for (int i = 0; i <= n; i++) {
        double v = (2.0 * i / n) - 1.0;
        sum += bessel_i0(M_PI * alpha * sqrt(1.0 - v * v));
    }
    for (int i = 0; i < n; i++) {
        double v = (2.0 * i / n) - 1.0;
        run += bessel_i0(M_PI * alpha * sqrt(1.0 - v * v));
        w[i] = (float)sqrt(run / sum);
    }
}

void init_windows(void)
{
    fft_init();

    for (int i = 0; i < 1024; i++) {
        sine_window_2048[i] = sinf((float)M_PI * (i + 0.5f) / 2048.0f);
    }
    for (int i = 0; i < 128; i++) {
        sine_window_256[i] = sinf((float)M_PI * (i + 0.5f) / 256.0f);
    }
#ifndef FAAD_DISABLE_DAB
    for (int i = 0; i < 960; i++) {
        sine_window_1920[i] = sinf((float)M_PI * (i + 0.5f) / 1920.0f);
    }
    for (int i = 0; i < 120; i++) {
        sine_window_240[i] = sinf((float)M_PI * (i + 0.5f) / 240.0f);
    }
#endif

    kbd_window(kbd_window_2048, 1024, 4.0);
    kbd_window(kbd_window_256, 128, 6.0);
#ifndef FAAD_DISABLE_DAB
    kbd_window(kbd_window_1920, 960, 4.0);
    kbd_window(kbd_window_240, 120, 6.0);
#endif

    for (int k = 0; k < 512; k++) {
        double ang = -M_PI * (k + 0.125) / 1024.0;
        dct4_cos_1024[k] = (float)cos(ang);
        dct4_sin_1024[k] = (float)sin(ang);
    }
    for (int k = 0; k < 64; k++) {
        double ang = -M_PI * (k + 0.125) / 128.0;
        dct4_cos_128[k] = (float)cos(ang);
        dct4_sin_128[k] = (float)sin(ang);
    }
#ifndef FAAD_DISABLE_DAB
    for (int k = 0; k < 480; k++) {
        double ang = -M_PI * (k + 0.125) / 960.0;
        dct4_cos_960[k] = (float)cos(ang);
        dct4_sin_960[k] = (float)sin(ang);
    }
    for (int k = 0; k < 60; k++) {
        double ang = -M_PI * (k + 0.125) / 120.0;
        dct4_cos_120[k] = (float)cos(ang);
        dct4_sin_120[k] = (float)sin(ang);
    }
#endif
}



#include "sbr_tables.h"
/* Twiddles for the FFT-based QMF banks */

static float ana_pre_c[64], ana_pre_s[64];   /* exp(+j*pi*n/64) */
static float ana_post_c[32], ana_post_s[32]; /* exp(-j*pi*(k+1/2)/128) */
static float syn_rot_c[32], syn_rot_s[32];   /* exp(-j*pi*(n+1/8)/64) */
static float syn_a_c[32], syn_a_s[32];       /* the same, over 128 */
static float syn_b_c[32], syn_b_s[32];       /* the same times exp(+j*2*pi*k/64), over 128 */

/* The shared table holds the first 384 prototype taps; the rest mirror them,
 * with a sign flip at the taps 384 and 512. */
static float qmf_win[640];
void init_qmf_twiddles(void)
{
    fft_init();
    for (int n = 0; n < 640; n++)
        qmf_win[n] = n < 384 ? qmf_c[n] : (n == 384 || n == 512 ? -qmf_c[640 - n] : qmf_c[640 - n]);
    for (int n = 0; n < 64; n++) {
        ana_pre_c[n] = (float)cos(M_PI * n / 64.0);
        ana_pre_s[n] = (float)sin(M_PI * n / 64.0);
    }
    for (int k = 0; k < 32; k++) {
        ana_post_c[k] = (float)cos(-0.5 * M_PI * (k + 0.5) / 64.0);
        ana_post_s[k] = (float)sin(-0.5 * M_PI * (k + 0.5) / 64.0);
    }
    for (int n = 0; n < 32; n++) {
        double a = -M_PI * (n + 0.125) / 64.0, b = a + 2.0 * M_PI * n / 64.0;
        syn_rot_c[n] = (float)cos(a);
        syn_rot_s[n] = (float)sin(a);
        syn_a_c[n] = (float)(cos(a) / 128.0);
        syn_a_s[n] = (float)(sin(a) / 128.0);
        syn_b_c[n] = (float)(cos(b) / 128.0);
        syn_b_s[n] = (float)(sin(b) / 128.0);
    }
}


/* Band layout for the 20- and 34-parameter configurations. */
static const int ps_nr_par_bands[2]    = { 20, 34 };
static const int ps_nr_ipdopd_bands[2] = { 11, 17 };
static const int ps_nr_bands[2]        = { 71, 91 };
static const int ps_decay_cutoff[2]    = { 10, 32 };
static const int ps_nr_allpass[2]      = { 30, 50 };
static const int ps_short_delay_band[2] = { 42, 62 };
#define PS_DECAY_SLOPE 0.05f

static const uint8_t ps_nr_iidicc_par[6] = { 10, 20, 34, 10, 20, 34 };
static const uint8_t ps_nr_ipdopd_par[6] = { 5, 11, 17, 5, 11, 17 };
static const uint8_t ps_num_env_tab[2][4] = { { 0, 1, 2, 4 }, { 1, 2, 3, 4 } };

/* Table 8.48 / 8.49: parameter band b(k) of each hybrid sub-band k. */
static const int8_t ps_k_to_b_20[71] = {
     1,  0,  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14, 14, 15,
    15, 15, 16, 16, 16, 16, 17, 17, 17, 17, 17, 18, 18, 18, 18, 18, 18, 18, 18,
    18, 18, 18, 18, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
    19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19
};
static const int8_t ps_k_to_b_34[91] = {
     0,  1,  2,  3,  4,  5,  6,  6,  7,  2,  1,  0, 10, 10,  4,  5,  6,  7,  8,
     9, 10, 11, 12,  9, 14, 11, 12, 13, 14, 15, 16, 13, 16, 17, 18, 19, 20, 21,
    22, 22, 23, 23, 24, 24, 25, 25, 26, 26, 27, 27, 27, 28, 28, 28, 29, 29, 29,
    30, 30, 30, 31, 31, 31, 31, 32, 32, 32, 32, 33, 33, 33, 33, 33, 33, 33, 33,
    33, 33, 33, 33, 33, 33, 33, 33, 33, 33, 33, 33, 33, 33, 33
};

typedef struct { uint8_t first, count; } PSBandMap;
/* Hybrid filter prototypes (§8.6.4.3), first 7 of 13 symmetric taps. */
static const float ps_g0_q8[7]  = { 0.00746082949812f, 0.02270420949825f, 0.04546865930473f, 0.07266113929591f, 0.09885108575264f, 0.11793710567217f, 0.125f };
static const float ps_g0_q12[7] = { 0.04081179924692f, 0.03812810994926f, 0.05144908135699f, 0.06399831151592f, 0.07428313801106f, 0.08100347892914f, 0.08333333333333f };
static const float ps_g1_q8[7]  = { 0.01565675600122f, 0.03752716391991f, 0.05417891378782f, 0.08417044116767f, 0.10307344158036f, 0.12222452249753f, 0.125f };
static const float ps_g2_q4[7]  = { -0.05908211155639f, -0.04871498374946f, 0.0f, 0.07778723915851f, 0.16486303567403f, 0.23279856662996f, 0.25f };
static const float ps_g1_q2[7]  = { 0.0f, 0.01899487526049f, 0.0f, -0.07293139167538f, 0.0f, 0.30596630545168f, 0.5f };

/* IID quantization levels in dB (Tables 8.24 / 8.25) and ICC values (Table 8.26). */
static const int8_t ps_iid_db_default[15] = { -25, -18, -14, -10, -7, -4, -2, 0, 2, 4, 7, 10, 14, 18, 25 };
static const int8_t ps_iid_db_fine[31] = { -50, -45, -40, -35, -30, -25, -22, -19, -16, -13, -10, -8, -6, -4, -2, 0,
                                           2, 4, 6, 8, 10, 13, 16, 19, 22, 25, 30, 35, 40, 45, 50 };
static const float ps_icc_invq[8] = { 1.0f, 0.937f, 0.84118f, 0.60092f, 0.36764f, 0.0f, -0.589f, -1.0f };

/* Sub-band center frequencies in QMF-band units, hybrid bands only. */
static const int8_t ps_f_center_20[10] = { -3, -1, 1, 3, 5, 7, 10, 14, 18, 22 };            /* /8  */
static const int8_t ps_f_center_34[32] = { 2, 6, 10, 14, 18, 22, 26, 30, 34, -10, -6, -2, 51, 57, 15, 21,
                                           27, 33, 39, 45, 54, 66, 78, 42, 102, 66, 78, 90, 102, 114, 126, 90 }; /* /24 */

/* The complex hybrid filters G_q(n) = g(n) exp(-j 2pi/Q (q + 1/2)(n - 6))
 * for each prototype and split factor Q, taps 0..6 (the rest by symmetry).
 * The 20-band layout splits QMF band 0 eight ways (prototype g0); the
 * 34-band layout splits band 0 twelve ways (g0), band 1 eight ways (g1) and
 * bands 2..4 four ways (g2). */
static float ps_split8_g0[8][7][2], ps_split12_g0[12][7][2], ps_split8_g1[8][7][2], ps_split4_g2[4][7][2];
static float ps_phi_fract[2][50][2];
static float ps_q_fract[2][50][3][2];
static float ps_HA[46][8][4], ps_HB[46][8][4];
static void ps_init_band_maps(void);

static void ps_init_split_filters(void)
{
    static const struct { float (*coef)[7][2]; const float *proto; uint8_t Q; } split[4] = {
        { ps_split8_g0, ps_g0_q8, 8 }, { ps_split12_g0, ps_g0_q12, 12 },
        { ps_split8_g1, ps_g1_q8, 8 }, { ps_split4_g2, ps_g2_q4, 4 },
    };
    for (int i = 0; i < 4; i++) {
        for (int q = 0; q < split[i].Q; q++) {
            for (int n = 0; n < 7; n++) {
                double phase = -2.0 * M_PI * (q + 0.5) * (n - 6) / split[i].Q;
                split[i].coef[q][n][0] = (float)(split[i].proto[n] * cos(phase));
                split[i].coef[q][n][1] = (float)(split[i].proto[n] * sin(phase));
            }
        }
    }
}

void init_ps_tables(void)
{
    static const double links[3] = { 0.43, 0.75, 0.347 };
    const double gain = 0.39;

    ps_init_split_filters();

    for (int is34 = 0; is34 < 2; is34++) {
        for (int k = 0; k < ps_nr_allpass[is34]; k++) {
            double fc;
            if (!is34) fc = (k < 10) ? ps_f_center_20[k] / 8.0 : k - 6.5;
            else       fc = (k < 32) ? ps_f_center_34[k] / 24.0 : k - 26.5;
            for (int m = 0; m < 3; m++) {
                double th = -M_PI * links[m] * fc;
                ps_q_fract[is34][k][m][0] = (float)cos(th);
                ps_q_fract[is34][k][m][1] = (float)sin(th);
            }
            double th = -M_PI * gain * fc;
            ps_phi_fract[is34][k][0] = (float)cos(th);
            ps_phi_fract[is34][k][1] = (float)sin(th);
        }
    }

    /* Mixing matrices (§8.6.4.6.2 type A, §8.6.4.6.3 type B) for every IID/ICC index. */
    for (int i = 0; i < 46; i++) {
        double db = (i < 15) ? ps_iid_db_default[i] : ps_iid_db_fine[i - 15];
        double c = pow(10.0, db / 20.0);
        double c1 = sqrt(2.0) / sqrt(1.0 + c * c);
        double c2 = c * c1;
        for (int icc = 0; icc < 8; icc++) {
            double alpha = 0.5 * acos(ps_icc_invq[icc]);
            double beta = alpha * (c1 - c2) / sqrt(2.0);
            ps_HA[i][icc][0] = (float)(c2 * cos(beta + alpha));
            ps_HA[i][icc][1] = (float)(c1 * cos(beta - alpha));
            ps_HA[i][icc][2] = (float)(c2 * sin(beta + alpha));
            ps_HA[i][icc][3] = (float)(c1 * sin(beta - alpha));

            double rho = ps_icc_invq[icc] > 0.05 ? ps_icc_invq[icc] : 0.05;
            double a = 0.5 * atan2(2.0 * c * rho, c * c - 1.0);
            double mu = c + 1.0 / c;
            mu = sqrt(1.0 + (4.0 * rho * rho - 4.0) / (mu * mu));
            double gamma = atan(sqrt((1.0 - mu) / (1.0 + mu)));
            if (a < 0) a += M_PI / 2;
            ps_HB[i][icc][0] = (float)( sqrt(2.0) * cos(a) * cos(gamma));
            ps_HB[i][icc][1] = (float)( sqrt(2.0) * sin(a) * cos(gamma));
            ps_HB[i][icc][2] = (float)(-sqrt(2.0) * sin(a) * sin(gamma));
            ps_HB[i][icc][3] = (float)( sqrt(2.0) * cos(a) * sin(gamma));
        }
    }
    ps_init_band_maps();
}

static PSBandMap ps_map_34_20[20], ps_map_20_34[34];

static void ps_layout_centers(bool is34, float *center)
{
    const int8_t *k_to_b = is34 ? ps_k_to_b_34 : ps_k_to_b_20;
    int count[PS_NR_PAR] = { 0 };
    for (int b = 0; b < ps_nr_par_bands[is34]; b++) center[b] = 0.0f;
    for (int k = 0; k < ps_nr_bands[is34]; k++) {
        float f = !is34 ? ((k < 10) ? ps_f_center_20[k] / 8.0f : k - 6.5f)
                        : ((k < 32) ? ps_f_center_34[k] / 24.0f : k - 26.5f);
        center[k_to_b[k]] += fabsf(f);
        count[k_to_b[k]]++;
    }
    for (int b = 0; b < ps_nr_par_bands[is34]; b++) center[b] /= (float)count[b];
}

static void ps_build_band_map(PSBandMap *map, const float *src, int n_src, const float *dst, int n_dst)
{
    for (int j = 0; j < n_dst; j++) {
        float lo = j ? 0.5f * (dst[j - 1] + dst[j]) : 0.0f;
        float hi = (j + 1 < n_dst) ? 0.5f * (dst[j] + dst[j + 1]) : 1e9f;
        int first = -1, count = 0;
        for (int i = 0; i < n_src; i++) {
            if (src[i] < lo || src[i] >= hi) continue;
            if (first < 0) first = i;
            count++;
        }
        if (count == 0) {
            first = 0;
            for (int i = 1; i < n_src; i++)
                if (fabsf(src[i] - dst[j]) < fabsf(src[first] - dst[j])) first = i;
            count = 1;
        }
        map[j].first = (uint8_t)first;
        map[j].count = (uint8_t)count;
    }
}

static void ps_init_band_maps(void)
{
    float c20[PS_NR_PAR], c34[PS_NR_PAR];
    ps_layout_centers(false, c20);
    ps_layout_centers(true, c34);
    ps_build_band_map(ps_map_34_20, c34, 34, c20, 20);
    ps_build_band_map(ps_map_20_34, c20, 20, c34, 34);
}

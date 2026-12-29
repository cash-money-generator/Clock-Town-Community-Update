// Made by tools/make_folk_textures.pl

static FolkMaterial sMaterials_cne[] = {
    { 0x1358, 0x33C, 0xFC, FOLK_HAIR, 2, 1, 8, 8, 0, 0, 14, 14 },
    { 0x1420, 0x37C, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 13 },
    { 0x14B8, 0x3BC, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 14 },
    { 0x1578, 0x3FC, 0xFC, FOLK_FACE, 2, 1, 8, 16, 2, 2, 15, 14 },
    { 0x2878, 0x23D0, 0xFFFF, FOLK_FACE, 0, 2, 8, 16, 2, 2, 14, 14 },
    { 0x2940, 0x24D0, 0xFFFF, FOLK_SKIN, 0, 2, 8, 8, 2, 2, 14, 14 },
    { 0x1660, 0x37C, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 15 },
    { 0x1770, 0x2FC, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 12, 14 },
    { 0x1838, 0x47C, 0xFFFF, FOLK_CLOTH, 4, 1, 8, 8, 0, 2, 15, 13 },
    { 0x1920, 0x37C, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 15 },
    { 0x1A30, 0x2FC, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 12, 14 },
    { 0x1AF8, 0x47C, 0xFFFF, FOLK_CLOTH, 4, 1, 8, 8, 0, 2, 15, 13 },
    { 0x1BE8, 0x47C, 0xFFFF, FOLK_CLOTH, 4, 1, 8, 8, 0, 2, 15, 13 },
    { 0x1CA8, 0x2FC, 0xFC, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 14 },
    { 0x1D38, 0x4BC, 0xFC, FOLK_LACE, 2, 1, 8, 8, 0, 2, 14, 14 },
    { 0x1DC0, 0x47C, 0xFFFF, FOLK_CLOTH, 4, 1, 8, 8, 0, 2, 14, 12 },
    { 0x2330, 0x47C, 0xFFFF, FOLK_CLOTH, 4, 1, 8, 8, 0, 2, 14, 12 },
};

static u16 sLists_cne[] = { 0x1300, 0x2860, 0x1608, 0x16E8, 0x1808, 0x18C8, 0x19A8, 0x1AC8, 0x1B88, 0x2300 };

static FolkMaterial sMaterials_bob[] = {
    { 0x3C00, 0x308, 0x108, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 13 },
    { 0x3CF8, 0x348, 0x108, FOLK_FRIZZ, 2, 1, 8, 8, 0, 0, 14, 13 },
    { 0x3E10, 0x388, 0x108, FOLK_FACE, 2, 1, 32, 32, 2, 2, 0, 0 },
    { 0x3EA8, 0x788, 0x108, FOLK_SKIN, 2, 1, 8, 8, 1, 2, 0, 0 },
    { 0x3F00, 0x0, 0xFFFF, FOLK_FACE, 0, 2, 32, 32, 2, 2, 0, 0 },
    { 0x3FF0, 0x1FC8, 0x108, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 15, 15 },
    { 0x4138, 0x1FC8, 0x108, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 15, 15 },
    { 0x4268, 0x1FC8, 0x108, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 15, 15 },
    { 0x4398, 0x1FC8, 0x108, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 15, 15 },
    { 0x44E0, 0x1FC8, 0x108, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 15, 15 },
    { 0x4610, 0x1FC8, 0x108, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 15, 15 },
    { 0x4740, 0x20C8, 0x108, FOLK_CLOTH, 2, 1, 16, 16, 2, 2, 14, 13 },
    { 0x4820, 0x21C8, 0x108, FOLK_CLOTH, 2, 1, 8, 8, 0, 2, 15, 14 },
    { 0x48A8, 0x20C8, 0x108, FOLK_CLOTH, 2, 1, 16, 16, 2, 2, 13, 13 },
    { 0x4970, 0x21C8, 0x108, FOLK_CLOTH, 2, 1, 8, 8, 0, 2, 15, 15 },
    { 0x49F8, 0x308, 0x108, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 15, 14 },
    { 0x4E88, 0x2208, 0x108, FOLK_CLOTH, 2, 1, 16, 16, 0, 2, 14, 13 },
};

static u16 sLists_bob[] = { 0x3B78, 0x3F68, 0x40B0, 0x41E0, 0x4310, 0x4458, 0x4588, 0x46B8, 0x4E28 };

static FolkMaterial sMaterials_ahg[] = {
    { 0x3048, 0x200, 0x0, FOLK_HAIR_ACROSS, 2, 1, 16, 16, 0, 2, 0, 0 },
    { 0x3138, 0x300, 0x0, FOLK_HAIR, 2, 1, 16, 16, 0, 0, 0, 15 },
    { 0x3248, 0x400, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 15, 15 },
    { 0x32D8, 0x440, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 14 },
    { 0x3398, 0x0, 0x0, FOLK_FACE, 2, 1, 16, 16, 2, 2, 0, 0 },
    { 0x5420, 0x4848, 0x46C8, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 15 },
    { 0x5540, 0x4888, 0x46C8, FOLK_FACE, 2, 1, 32, 16, 2, 2, 0, 1 },
    { 0x55A0, 0x4A88, 0x46C8, FOLK_FACE, 2, 1, 16, 16, 2, 2, 14, 14 },
    { 0x5640, 0x4848, 0x46C8, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 15, 15 },
    { 0x5750, 0x4888, 0x46C8, FOLK_FACE, 2, 1, 32, 16, 2, 2, 1, 1 },
    { 0x57A8, 0x4A88, 0x46C8, FOLK_FACE, 2, 1, 16, 16, 2, 2, 2, 1 },
    { 0x5800, 0x4B88, 0x46C8, FOLK_HAIR, 2, 1, 8, 16, 0, 0, 15, 15 },
    { 0x3488, 0x780, 0x0, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 0, 15 },
    { 0x35F8, 0x440, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 12 },
    { 0x3728, 0x440, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 13 },
    { 0x3860, 0x780, 0x0, FOLK_SKIN, 2, 1, 16, 16, 2, 2, 0, 15 },
    { 0x39D0, 0x440, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 12 },
    { 0x3B00, 0x440, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 13 },
    { 0x3C10, 0x880, 0xFFFF, FOLK_CLOTH, 4, 1, 8, 8, 0, 0, 14, 12 },
    { 0x3D60, 0x440, 0x0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 13 },
    { 0x3E38, 0x8C0, 0xFFFF, FOLK_LEATHER, 4, 1, 8, 8, 0, 0, 15, 14 },
    { 0x3FA0, 0x900, 0x0, FOLK_TWILL, 2, 1, 32, 16, 1, 2, 15, 0 },
    { 0x40D0, 0x900, 0x0, FOLK_TWILL, 2, 1, 32, 16, 1, 2, 15, 0 },
    { 0x41E0, 0x8C0, 0xFFFF, FOLK_LEATHER, 4, 1, 8, 8, 0, 0, 15, 14 },
    { 0x4348, 0x900, 0x0, FOLK_TWILL, 2, 1, 32, 16, 1, 2, 15, 0 },
    { 0x4478, 0x900, 0x0, FOLK_TWILL, 2, 1, 32, 16, 1, 2, 15, 0 },
    { 0x4580, 0x900, 0x0, FOLK_TWILL, 2, 1, 32, 16, 1, 2, 0, 0 },
    { 0x4660, 0xB00, 0x0, FOLK_LEATHER, 2, 1, 16, 16, 0, 2, 0, 1 },
};

static u16 sLists_ahg[] = { 0x2FF0, 0x5408, 0x5628, 0x3400, 0x3570, 0x36A0, 0x37D8, 0x3948, 0x3A78, 0x3BB0, 0x3DD8, 0x3F18, 0x4048, 0x4180, 0x42C0, 0x43F0, 0x4528 };

static FolkMaterial sMaterials_boj[] = {
    { 0xB400, 0x9A40, 0x9848, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 15, 15 },
    { 0xB4A8, 0x9C80, 0x9848, FOLK_HAIR, 2, 1, 8, 16, 0, 2, 15, 14 },
    { 0xB550, 0x9E00, 0x9848, FOLK_FACE, 2, 1, 16, 16, 2, 2, 0, 1 },
    { 0xB5E8, 0x9F00, 0x9848, FOLK_FACE, 2, 1, 16, 16, 2, 2, 0, 0 },
    { 0xB678, 0x9A40, 0x9848, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 0, 0 },
    { 0xB720, 0x9C80, 0x9848, FOLK_HAIR, 2, 1, 8, 16, 0, 2, 14, 14 },
    { 0xB7D0, 0x9F00, 0x9848, FOLK_FACE, 2, 1, 16, 16, 2, 2, 1, 0 },
    { 0x8800, 0x65B0, 0x5DB0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 14 },
    { 0x8920, 0x65F0, 0xFFFF, FOLK_CLOTH, 4, 1, 16, 16, 0, 0, 15, 15 },
    { 0x8A28, 0x65F0, 0xFFFF, FOLK_CLOTH, 4, 1, 16, 16, 0, 0, 15, 15 },
    { 0x8B58, 0x65B0, 0x5DB0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 14, 14 },
    { 0x8C78, 0x65F0, 0xFFFF, FOLK_CLOTH, 4, 1, 16, 16, 0, 0, 15, 15 },
    { 0x8D80, 0x65F0, 0xFFFF, FOLK_CLOTH, 4, 1, 16, 16, 0, 0, 15, 15 },
    { 0x8E88, 0x65F0, 0xFFFF, FOLK_CLOTH, 4, 1, 16, 16, 0, 0, 15, 15 },
    { 0x8F90, 0x6030, 0x5DB0, FOLK_SKIN, 2, 1, 8, 8, 2, 2, 13, 14 },
    { 0x9088, 0x66F0, 0x5DB0, FOLK_LEATHER, 2, 1, 8, 8, 2, 2, 13, 14 },
    { 0x9178, 0x6730, 0xFFFF, FOLK_TWILL, 4, 1, 8, 8, 2, 2, 13, 14 },
    { 0x9288, 0x6730, 0xFFFF, FOLK_TWILL, 4, 1, 8, 8, 2, 2, 13, 14 },
    { 0x93B8, 0x66F0, 0x5DB0, FOLK_LEATHER, 2, 1, 8, 8, 2, 2, 13, 14 },
    { 0x94A8, 0x6730, 0xFFFF, FOLK_TWILL, 4, 1, 8, 8, 2, 2, 13, 14 },
    { 0x95B8, 0x6730, 0xFFFF, FOLK_TWILL, 4, 1, 8, 8, 2, 2, 13, 14 },
    { 0x9690, 0x65F0, 0xFFFF, FOLK_CLOTH, 4, 1, 16, 16, 0, 0, 15, 15 },
    { 0x9728, 0x6730, 0xFFFF, FOLK_TWILL, 4, 1, 8, 8, 2, 2, 14, 14 },
    { 0x97D8, 0x66F0, 0x5DB0, FOLK_LEATHER, 2, 1, 8, 8, 2, 2, 0, 0 },
};

static u16 sLists_boj[] = { 0xB3E8, 0xB660, 0x8778, 0x88C0, 0x89C8, 0x8AD0, 0x8C18, 0x8D20, 0x8E28, 0x9000, 0x9118, 0x9228, 0x9330, 0x9448, 0x9558, 0x9660 };


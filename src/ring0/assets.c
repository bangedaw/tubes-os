#include "game.h"

struct Assets assets;
const fx *sine_table;

#define PACK_VERSION 1
#define ENTRY_SIZE   20
#define NAME_SIZE    12

static const char *const sprite_names[SPR_COUNT] = {
    "S_ORPH0", "S_ORPH1", "S_ORPH2", "S_ORPH3", "S_ORPH4", "S_ORPH5",
    "S_FORK0", "S_FORK1", "S_FORK2", "S_FORK3", "S_FORK4", "S_FORK5",
    "S_PNTR0", "S_PNTR1", "S_PNTR2", "S_PNTR3", "S_PNTR4", "S_PNTR5",
    "S_BLOT0", "S_BLOT1", "S_BLOT2", "S_BLOT3", "S_BLOT4", "S_BLOT5",
    "S_RAMS", "S_RAML", "S_CACHE", "S_CYCLE", "S_BURSTI", "S_KEYR", "S_KEYW", "S_KEYX",
    "S_LAMP", "S_CAPA0", "S_CAPA1",
    "S_BOLT0", "S_BOLT1", "S_SPAM0", "S_SPAM1", "S_SPARK0", "S_SPARK1", "S_SPARK2",
    "S_BLAST0", "S_BLAST1", "S_BLAST2", "S_BLAST3",
    "S_POKE0", "S_POKE1", "S_POKE2", "S_INTR0", "S_INTR1", "S_INTR2", "S_BRST0", "S_BRST1", "S_BRST2",
};

static uint32_t read_u32(const uint8_t *p) {
    return p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24;
}

/** Find a lump. @return NULL if missing, out of the pack, or smaller than min_size */
static const uint8_t *find(const uint8_t *pack, uint32_t size, const char *name,
                           uint32_t min_size, uint32_t *lump_size) {
    uint32_t count = read_u32(pack + 8);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *entry = pack + 12 + i * ENTRY_SIZE;
        int k = 0;
        while (k < NAME_SIZE && entry[k] == (uint8_t) name[k] && name[k] != '\0') k++;
        if (k == NAME_SIZE || entry[k] != 0 || name[k] != '\0') continue;

        uint32_t offset = read_u32(entry + 12), length = read_u32(entry + 16);
        if (offset > size || length > size - offset || length < min_size || (offset & 3) != 0) return NULL;
        if (lump_size != NULL) *lump_size = length;
        return pack + offset;
    }
    return NULL;
}

const char *assets_open(const uint8_t *pack, uint32_t size) {
    if (size < 12 || pack[0] != 'R' || pack[1] != 'N' || pack[2] != 'G' || pack[3] != '0') return "not an asset pack";
    if (read_u32(pack + 4) != PACK_VERSION) return "wrong asset pack version";
    if (read_u32(pack + 8) > (size - 12) / ENTRY_SIZE) return "asset pack is truncated";

    assets.palette = find(pack, size, "PALETTE", 768, NULL);
    assets.colormap = find(pack, size, "COLORMAP", 32 * 256, NULL);
    assets.font = find(pack, size, "FONT", 96 * 7, NULL);
    assets.textures = find(pack, size, "TEXTURES", TEX_COUNT * 64 * 64, NULL);
    sine_table = (const fx*) (const void*) find(pack, size, "SINE", 5120 * 4, NULL);
    if (!assets.palette || !assets.colormap || !assets.font || !assets.textures || !sine_table) {
        return "asset pack is damaged";
    }

    for (int i = 0; i < SPR_COUNT; i++) {
        uint32_t length = 0;
        const uint8_t *lump = find(pack, size, sprite_names[i], 4, &length);
        if (lump == NULL) return "a sprite is missing";
        struct Sprite *sprite = &assets.sprites[i];
        sprite->w = lump[0] | lump[1] << 8;
        sprite->h = lump[2] | lump[3] << 8;
        sprite->pixels = lump + 4;
        if (sprite->w == 0 || sprite->h == 0 || sprite->w > 256 || sprite->h > 256 ||
            length < 4u + sprite->w * sprite->h) return "a sprite is damaged";
    }
    char name[] = "MAP1";
    for (int i = 0; i < LEVEL_COUNT; i++) {
        name[3] = '1' + i;
        assets.maps[i] = find(pack, size, name, 28, &assets.map_sizes[i]);
        if (assets.maps[i] == NULL) return "a level is missing";
    }
    return NULL;
}

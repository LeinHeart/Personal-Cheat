#include <modtopia/modtopia.h>
#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
typedef LONG AtomicInt;
static LONG atomic_get(volatile AtomicInt *value) { return InterlockedCompareExchange(value, 0, 0); }
static void atomic_set(volatile AtomicInt *value, LONG desired) { InterlockedExchange(value, desired); }
static int atomic_mark(volatile AtomicInt *value) { return InterlockedCompareExchange(value, 1, 0) == 0; }
#else
#include <stdatomic.h>
typedef atomic_int AtomicInt;
static int atomic_get(AtomicInt *value) { return atomic_load(value); }
static void atomic_set(AtomicInt *value, int desired) { atomic_store(value, desired); }
static int atomic_mark(AtomicInt *value) { int expected = 0; return atomic_compare_exchange_strong(value, &expected, 1); }
#endif

MT_DECLARE_MOD()

/* Pokopia 3.0.0 (main build 24b7f279...), guest addresses from the
   published Modtopia mappings and matching 3.0.0 memory layouts. */
enum {
    WORLD_PERMISSIONS = 0xac,           /* GameMgr.permissions, 0 until the world is up */
    ONLINE_FLAG = 0xb0,                 /* GameMgr.online, bit 0 = Link Play */
    COINS_OFFSET = 0x75f794,            /* Money::SetCoins writes the single coin word here */
    BAG_OFFSET = 0x1401df0 + 0x830,     /* save bag holder +0x830 = the offline bag */
    BAG_SLOTS = 120,                    /* the largest bag the upgrade abilities unlock */
    SLOT_SIZE = 16,
    SLOT_VTABLE_OFFSET = 0x33961f8,     /* BagSlotVtable: written to +0 of every slot */
    WATER_CELLS_MAX = 52,               /* room for 52 six-byte cells below the count byte */
    /* PP refill is disabled for now; these stay here for when it is picked up again.
    PP_RECORD = 0x25d150,                  save + this + slot*0x3e0 = the slot's gauge record
    PP_RECORD_STRIDE = 0x3e0,
    PP_CURRENT = 8,                        u16 offline copy at +8, the session copy at +0xa
    PP_ABILITY_BITS = 0x4aebac,            ability bitset: bit id&7 of the byte at +id/8
    PP_ABILITY_BASE = 12,                  abilities 0x66..0x69 live in the two bytes at +12
    PP_MAX_TABLE_PTR = 0x35fa578,          *(*(*slot)) + PP_MAX_OFFSETS[tier] = the cap
    PP_MAX_LIMIT = 10000                   reject an unloaded or unexpected layout
    */
};

/* The five gauge caps, one per upgrade tier: main+0x329040 reads them exactly
   like this while picking the tier with Ability::CheckAbility(0x66..0x69).
   Disabled with the PP refill; kept for when it is fixed.
static const uint32_t PP_MAX_OFFSETS[5] = { 0x264, 0x284, 0x288, 0x28c, 0x290 };
*/

static const MtHost *H;
static uint64_t g_save_ptr, g_game_mgr_ptr, g_slot_vtable;
/* static uint64_t g_pp_max_ptr; */
static int g_f5_was_down;
static AtomicInt g_offline;
static AtomicInt g_water_seen;
/* static AtomicInt g_pp_seen; */
static int8_t g_water_offsets[100][2];

static void build_water_offsets(void) {
    unsigned n = 0;
    for (int z = -4; z <= 5; ++z)
        for (int x = -4; x <= 5; ++x) {
            g_water_offsets[n][0] = (int8_t)x;
            g_water_offsets[n++][1] = (int8_t)z;
        }
    for (unsigned i = 1; i < 100; ++i) {
        int8_t x = g_water_offsets[i][0], z = g_water_offsets[i][1];
        int rx = x < 0 ? -x : x, rz = z < 0 ? -z : z;
        int ring = rx > rz ? rx : rz, distance = x * x + z * z;
        unsigned j = i;
        while (j > 0) {
            int px = g_water_offsets[j - 1][0], pz = g_water_offsets[j - 1][1];
            int prx = px < 0 ? -px : px, prz = pz < 0 ? -pz : pz;
            int pring = prx > prz ? prx : prz;
            if (pring < ring || (pring == ring && px * px + pz * pz <= distance)) break;
            g_water_offsets[j][0] = (int8_t)px;
            g_water_offsets[j][1] = (int8_t)pz;
            --j;
        }
        g_water_offsets[j][0] = x;
        g_water_offsets[j][1] = z;
    }
}

static int water_count(MtMod *mod) {
    const char *choice = H->config_string(mod, "water_area");
    if (!choice) return 0;
    int count = 0;
    if (strncmp(choice, "25", 2) == 0) count = 25;
    else if (strncmp(choice, "52", 2) == 0) count = 52;
    if (count > WATER_CELLS_MAX) count = WATER_CELLS_MAX;
    return count;
}

/* Disabled for now: the refill does not take effect on 3.0.0 and is still being
   worked on. Keep the body for the next attempt.
   Ditto's PP gauge (the bar in the bottom-right corner) is one u16 per save slot.
   The cap is not stored with it: it comes from a five-entry table picked by the
   upgrade abilities 0x66..0x69, the same way the game's own refill (main+0x329040)
   and shop handler (main+0x11a268) read it. */
#if 0
static void refill_pp(MtMod *mod, uint64_t save) {
    uint16_t bits = 0;
    if (H->mem_read(save + PP_ABILITY_BITS + PP_ABILITY_BASE, &bits, sizeof bits) != MT_OK)
        return;
    unsigned tier = (bits & 0x200u) ? 4u : (bits & 0x100u) ? 3u
                  : (bits & 0x080u) ? 2u : (bits & 0x040u) ? 1u : 0u;

    uint64_t a = 0, b = 0, table = 0;
    uint32_t cap = 0;
    if (H->mem_read(g_pp_max_ptr, &a, sizeof a) != MT_OK || !a ||
        H->mem_read(a, &b, sizeof b) != MT_OK || !b ||
        H->mem_read(b, &table, sizeof table) != MT_OK || !table ||
        H->mem_read(table + PP_MAX_OFFSETS[tier], &cap, sizeof cap) != MT_OK ||
        !cap || cap > PP_MAX_LIMIT)
        return;

    const uint16_t full = (uint16_t)cap;
    for (unsigned slot = 0; slot < 2; ++slot) {
        const uint64_t base = save + PP_RECORD + (uint64_t)slot * PP_RECORD_STRIDE + PP_CURRENT;
        uint16_t current[2];
        if (H->mem_read(base, current, sizeof current) != MT_OK) continue;
        /* Both copies are plain PP counters; anything else means the record moved. */
        if (current[0] > PP_MAX_LIMIT || current[1] > PP_MAX_LIMIT) continue;
        if (current[0] == full && current[1] == full) continue;
        H->mem_write(base, &full, sizeof full);
        H->mem_write(base + 2, &full, sizeof full);
        if (slot == 0 && atomic_mark(&g_pp_seen))
            mt_logf(H, mod, MT_LOG_INFO, "PP refilled to %u (tier %u)", cap, tier);
    }
}
#endif

static int on_frame(MtMod *mod, const MtEvent *event, void *user) {
    (void)event;
    (void)user;
    const int f5_down = H->key_down(mod, "F5") != 0;
    const int add_coins = f5_down && !g_f5_was_down;
    g_f5_was_down = f5_down;
    atomic_set(&g_offline, 0);
    uint64_t save = 0, mgr = 0;
    uint8_t session = 0;
    uint32_t permissions = 0;
    if (H->mem_read(g_game_mgr_ptr, &mgr, sizeof mgr) != MT_OK || !mgr ||
        H->mem_read(mgr + WORLD_PERMISSIONS, &permissions, sizeof permissions) != MT_OK || !permissions ||
        H->mem_read(mgr + ONLINE_FLAG, &session, sizeof session) != MT_OK || (session & 1))
        return MT_EVENT_CONTINUE;
    atomic_set(&g_offline, 1);
    if (H->mem_read(g_save_ptr, &save, sizeof save) != MT_OK || !save)
        return MT_EVENT_CONTINUE;

    if (add_coins && H->config_bool(mod, "coins")) {
        int32_t coins = 0;
        if (H->mem_read(save + COINS_OFFSET, &coins, sizeof coins) == MT_OK &&
            coins >= 0 && coins <= INT32_MAX - 1000) {
            const int32_t added = coins + 1000;
            if (H->mem_write(save + COINS_OFFSET, &added, sizeof added) == MT_OK &&
                MT_HOST_HAS(H, notify) && H->notify)
                H->notify(mod, "Life Coins +1,000", 2.0);
        }
    }
    if (H->config_bool(mod, "items")) {
        uint8_t bag[BAG_SLOTS * SLOT_SIZE];
        const uint64_t base = save + BAG_OFFSET;
        if (H->mem_read(base, bag, sizeof bag) == MT_OK) {
            /* Reject an unloaded bag or a changed layout before writing any slot. */
            for (unsigned i = 0; i < BAG_SLOTS; ++i) {
                uint64_t vtable;
                memcpy(&vtable, bag + i * SLOT_SIZE, sizeof vtable);
                if (vtable != g_slot_vtable) return MT_EVENT_CONTINUE;
            }
            int target = (int)H->config_number(mod, "item_count");
            if (target < 1) target = 1;
            if (target > 99) target = 99;
            for (unsigned i = 0; i < BAG_SLOTS; ++i) {
                const uint8_t *slot = bag + i * SLOT_SIZE;
                uint32_t packed;
                memcpy(&packed, slot + 8, sizeof packed);
                const uint8_t count = slot[12];
                if ((packed & 0x1fff) && count && count < target) {
                    const uint8_t desired = (uint8_t)target;
                    H->mem_write(base + i * SLOT_SIZE + 12, &desired, 1);
                }
            }
        }
    }
    /* PP refill is disabled until it works on 3.0.0; the "pp" setting is commented out too. */
    /* if (H->config_bool(mod, "pp")) */
    /*     refill_pp(mod, save); */
    return MT_EVENT_CONTINUE;
}

/* Water Gun cell builder (Target::WaterGunExecute -> main+0x608880): the frame
   keeps 52 six-byte XYZ cells at sp+0x4a and their count byte at sp+0x182, the
   same layout 2.0.1 used. */
static int water_area_count(MtHookCtx *ctx, void *user) {
    MtMod *mod = (MtMod *)user;
    int desired = water_count(mod);
    if (!atomic_get(&g_offline) || !desired) return MT_CONTINUE;
    const uint64_t sp = H->reg_get(ctx, MT_REG_SP);
    uint8_t count = 0;
    if (!sp || H->mem_read(sp + 0x182, &count, 1) != MT_OK || !count) return MT_CONTINUE;
    count = (uint8_t)desired;
    H->mem_write(sp + 0x182, &count, 1);
    return MT_CONTINUE;
}

static int water_cell(MtHookCtx *ctx, void *user) {
    MtMod *mod = (MtMod *)user;
    int desired = water_count(mod);
    if (!atomic_get(&g_offline) || !desired) return MT_CONTINUE;
    const uint64_t sp = H->reg_get(ctx, MT_REG_SP);
    const uint64_t target = H->reg_get(ctx, MT_REG_X0 + 24);
    const uint64_t index = H->reg_get(ctx, MT_REG_X0 + 22);
    if (!sp || !target || index >= (uint64_t)desired) return MT_CONTINUE;
    int16_t coords[3];
    if (H->mem_read(target, &coords[0], 2) != MT_OK ||
        H->mem_read(target + 4, &coords[2], 2) != MT_OK ||
        H->mem_read(sp + 0x4c, &coords[1], 2) != MT_OK) return MT_CONTINUE;
    coords[0] = (int16_t)(coords[0] + g_water_offsets[index][0]);
    coords[2] = (int16_t)(coords[2] + g_water_offsets[index][1]);
    if (H->mem_write(sp + 0x4a, coords, sizeof coords) == MT_OK) {
        H->reg_set(ctx, MT_REG_X0 + 25, sp + 0x4a);
        if (atomic_mark(&g_water_seen))
            mt_logf(H, mod, MT_LOG_INFO, "water gun area set to %d cells", desired);
    }
    return MT_CONTINUE;
}

MT_EXPORT int mod_init(const MtHost *host, MtMod *mod) {
    H = host;
    if (!host->game_build_id || strncmp(host->game_build_id, "24b7f2793553d9d274609fdd0db4b90f", 32) != 0)
        return MT_ERR;
    g_save_ptr = host->resolve(mod, "SaveRoot");
    g_game_mgr_ptr = host->resolve(mod, "GameMgr");
    uint64_t main_base = host->module_base("main");
    if (!g_save_ptr || !g_game_mgr_ptr || !main_base) return MT_ERR;
    if (!MT_HOST_HAS(host, key_down) || !host->key_down) return MT_ERR;
    g_slot_vtable = host->resolve(mod, "BagSlotVtable");
    if (!g_slot_vtable) g_slot_vtable = main_base + SLOT_VTABLE_OFFSET;
    /* g_pp_max_ptr = main_base + PP_MAX_TABLE_PTR; */
    build_water_offsets();
    if (host->hook(mod, "water_area_count", water_area_count, mod) != MT_OK ||
        host->hook(mod, "water_cell", water_cell, mod) != MT_OK ||
        host->subscribe(mod, "FrameStart", MT_PRIORITY_NORMAL, on_frame, NULL) != MT_OK)
        return MT_ERR;
    mt_logf(host, mod, MT_LOG_INFO, "personal cheats loaded for Pokopia 3.0.0");
    return MT_OK;
}

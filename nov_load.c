#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"

// W^X
#define NOV_PERM_R   (1U << 0)
#define NOV_PERM_W   (1U << 1)
#define NOV_PERM_X   (1U << 2)

#define NOV_MAX_DEVS_PER_CAT 16
#define NOV_INITIAL_STACK_SIZE (64 * 1024)

// プリミティブ
extern void  plat_map_pages(uintptr_t addr, size_t size, uint32_t perm_flags);
extern bool  plat_verify_signature(const void *file_buf, size_t file_size, nov_tier_t *out_tier);
extern void  plat_memcpy(void *dst, const void *src, size_t n);
extern void  plat_memset(void *dst, int val, size_t n);
extern uintptr_t plat_assign_mmio(uint64_t device_uid, size_t *out_mmio_size);

// nov_trampoline
extern _Noreturn void nov_trampoline(
    uintptr_t nov_mem_end,
    const nov_table_t *table,
    uintptr_t payload_entry,
    uintptr_t payload_stack
);

// ページ境界切り上げ
static inline uintptr_t align_up(uintptr_t val, uintptr_t align) {
    return (val + align - 1) & ~(align - 1);
}

// bump allocator
typedef struct {
    uintptr_t cursor;
    uintptr_t limit;
} bump_alloc_t;

static uintptr_t alloc_pages(bump_alloc_t *alloc, size_t bytes, uint32_t perm) {
    if (perm == (NOV_PERM_R | NOV_PERM_W | NOV_PERM_X) ||
        (perm & (NOV_PERM_W | NOV_PERM_X)) == (NOV_PERM_W | NOV_PERM_X)) {
        // W^X 違反は即座に拒否
        return 0;
    }

    uintptr_t start = align_up(alloc->cursor, NOV_PAGE_SIZE);
    size_t mapped_size = (size_t)align_up(bytes, NOV_PAGE_SIZE);
    if (start + mapped_size > alloc->limit) {
        return 0; // OOM
    }

    // 一旦書き込み可能でクリアしてから、最終的なページ権限(R or RX)を確定
    plat_map_pages(start, mapped_size, NOV_PERM_R | NOV_PERM_W);
    plat_memset((void *)start, 0, mapped_size);

    alloc->cursor = start + mapped_size;
    return start;
}

// ストレージから読み込んだドライババイナリ1個を検証し、DRAM(RX)へ配置
static bool load_single_driver(
    bump_alloc_t *alloc,
    const void *file_buf,
    size_t file_size,
    nov_raw_dev_t *out_dev,
    nov_category_t *out_cat
) {
    if (file_size < sizeof(nov_drv_header_t)) {
        return false;
    }

    const nov_drv_header_t *hdr = (const nov_drv_header_t *)file_buf;

    // 1. verify header (basic)
    if (hdr->magic != NOV_DRV_MAGIC || hdr->abi_version != NOV_ABI_VERSION) {
        return false;
    }
    if (hdr->category == 0 || hdr->category >= NOV_CAT_MAX) {
        return false;
    }
    if (hdr->code_size == 0 || hdr->rx_offset >= hdr->code_size) {
        return false;
    }
    if (sizeof(nov_drv_header_t) + (size_t)hdr->code_size > file_size) {
        return false;
    }
    // 識別名がNUL終端されているか確認
    if (hdr->name[sizeof(hdr->name) - 1] != '\0') {
        return false;
    }

    // 2. 暗号学的署名検証（検証結果に応じて Tier を確定）
    nov_tier_t verified_tier = NOV_TIER_NTESTED;
    if (!plat_verify_signature(file_buf, file_size, &verified_tier)) {
        // ポリシーによっては未署名ドライバをここで弾くことも可能
        verified_tier = NOV_TIER_NTESTED;
    }

    // 3. コード領域を確保し、PICバイナリをコピーしたあと W^X(RX)でロック
    uintptr_t code_base = alloc_pages(alloc, hdr->code_size, NOV_PERM_R | NOV_PERM_X);
    if (code_base == 0) {
        return false;
    }

    const uint8_t *code_src = (const uint8_t *)file_buf + sizeof(nov_drv_header_t);
    plat_memcpy((void *)code_base, code_src, hdr->code_size);

    // 書き込み権限を完全に剥奪し、RXに固定
    plat_map_pages(code_base, align_up(hdr->code_size, NOV_PAGE_SIZE), NOV_PERM_R | NOV_PERM_X);

    // 4. nov_raw_dev_t の構築(後でまとめてRページに配置される)
    size_t mmio_size = 0;
    uintptr_t mmio_base = plat_assign_mmio(hdr->device_uid, &mmio_size);

    out_dev->meta.tier       = (uint32_t)verified_tier;
    out_dev->meta._pad       = 0;
    out_dev->meta.device_uid = hdr->device_uid;
    out_dev->meta.name       = hdr->name; //※実運用ではR領域へ文字列コピー
    out_dev->rx              = (const void *)(code_base + hdr->rx_offset);
    out_dev->mmio_base       = mmio_base;
    out_dev->mmio_size       = mmio_size;
    out_dev->ctx_size        = hdr->ctx_size;

    *out_cat = (nov_category_t)hdr->category;
    return true;
}

// Mainboot: Load all driver
typedef struct {
    const void *buf;
    size_t      size;
} nov_file_blob_t;

_Noreturn void nov_boot_and_jump(
    uintptr_t dram_base,
    uintptr_t dram_limit,
    const nov_file_blob_t *driver_files,
    size_t driver_count,
    uintptr_t payload_entry
) {
    bump_alloc_t alloc = {
        .cursor = align_up(dram_base, NOV_PAGE_SIZE),
        .limit  = dram_limit
    };

    // 1. Rに配置するメタデータ・テーブル一式の領域を先に確保
    //    [nov_table_t] + [全カテゴリの配列] + [nov_raw_dev_t配列] + [ドライバ名文字列プール]
    size_t ro_total_bytes =
        sizeof(nov_table_t) +
        (NOV_CAT_MAX * NOV_MAX_DEVS_PER_CAT * sizeof(void *)) +
        (driver_count * sizeof(nov_raw_dev_t)) +
        (driver_count * 24);

    uintptr_t ro_base = alloc_pages(&alloc, ro_total_bytes, NOV_PERM_R);
    if (ro_base == 0) {
        for (;;) { __asm__ volatile("hlt"); }
    }

    uintptr_t ro_ptr = ro_base;
    nov_table_t *table = (nov_table_t *)ro_ptr;
    ro_ptr += sizeof(nov_table_t);

    table->magic   = NOV_TABLE_MAGIC;
    table->version = NOV_ABI_VERSION;
    table->_pad    = 0;

    // 各カテゴリのポインタ配列（末尾番兵用の +1 スロットを含む）を割り当て
    const nov_raw_dev_t **cat_arrays[NOV_CAT_MAX];
    size_t cat_counts[NOV_CAT_MAX] = {0};

    for (size_t c = 1; c < NOV_CAT_MAX; c++) {
        cat_arrays[c] = (const nov_raw_dev_t **)ro_ptr;
        ro_ptr += NOV_MAX_DEVS_PER_CAT * sizeof(const nov_raw_dev_t *);
    }

    // ルートテーブルの各フィールドへ配列先頭アドレスをバインド
    table->graphic       = (const nov_graphic_t *)cat_arrays[NOV_CAT_GRAPHIC];
    table->ende          = (const nov_ende_t *)cat_arrays[NOV_CAT_ENDE];
    table->neural        = (const nov_neural_t *)cat_arrays[NOV_CAT_NEURAL];
    table->fpga          = (const nov_fpga_t *)cat_arrays[NOV_CAT_FPGA];
    table->simd          = (const nov_simd_t *)cat_arrays[NOV_CAT_SIMD];
    table->other_accel   = (const nov_other_accel_t *)cat_arrays[NOV_CAT_OTHER_ACCEL];

    table->nvme_ssd      = (const nov_nvme_ssd_t *)cat_arrays[NOV_CAT_NVME_SSD];
    table->sata_ssd      = (const nov_sata_ssd_t *)cat_arrays[NOV_CAT_SATA_SSD];
    table->hdd           = (const nov_hdd_t *)cat_arrays[NOV_CAT_HDD];
    table->other_storage = (const nov_other_storage_t *)cat_arrays[NOV_CAT_OTHER_STORAGE];

    table->ethernet      = (const nov_ethernet_t *)cat_arrays[NOV_CAT_ETHERNET];
    table->wifi          = (const nov_wifi_t *)cat_arrays[NOV_CAT_WIFI];
    table->bluetooth     = (const nov_bluetooth_t *)cat_arrays[NOV_CAT_BLUETOOTH];
    table->other_network = (const nov_other_network_t *)cat_arrays[NOV_CAT_OTHER_NETWORK];

    table->keyboard      = (const nov_keyboard_t *)cat_arrays[NOV_CAT_KEYBOARD];
    table->mouse         = (const nov_mouse_t *)cat_arrays[NOV_CAT_MOUSE];
    table->touch         = (const nov_touch_t *)cat_arrays[NOV_CAT_TOUCH];
    table->midi          = (const nov_midi_t *)cat_arrays[NOV_CAT_MIDI];
    table->record        = (const nov_record_t *)cat_arrays[NOV_CAT_RECORD];
    table->other_input   = (const nov_other_input_t *)cat_arrays[NOV_CAT_OTHER_INPUT];

    table->display       = (const nov_display_t *)cat_arrays[NOV_CAT_DISPLAY];
    table->audio         = (const nov_audio_t *)cat_arrays[NOV_CAT_AUDIO];
    table->printer       = (const nov_printer_t *)cat_arrays[NOV_CAT_PRINTER];
    table->printer_3d    = (const nov_printer_3d_t *)cat_arrays[NOV_CAT_PRINTER_3D];
    table->other_output  = (const nov_other_output_t *)cat_arrays[NOV_CAT_OTHER_OUTPUT];

    table->irq           = (const nov_irq_t *)cat_arrays[NOV_CAT_IRQ];
    table->power         = (const nov_power_t *)cat_arrays[NOV_CAT_POWER];
    table->laptop        = (const nov_laptop_t *)cat_arrays[NOV_CAT_LAPTOP];
    table->debug         = (const nov_debug_t *)cat_arrays[NOV_CAT_DEBUG];
    table->connect       = (const nov_connect_t *)cat_arrays[NOV_CAT_CONNECT];

    table->user          = (const nov_user_t *)cat_arrays[NOV_CAT_USER];

    nov_raw_dev_t *dev_pool = (nov_raw_dev_t *)ro_ptr;
    ro_ptr += driver_count * sizeof(nov_raw_dev_t);
    char *str_pool = (char *)ro_ptr;

    // 2. ストレージから渡された全ドライババイナリをループで R-X 展開＆登録
    size_t loaded_devs = 0;
    for (size_t i = 0; i < driver_count; i++) {
        nov_category_t cat = 0;
        nov_raw_dev_t *dev = &dev_pool[loaded_devs];

        if (!load_single_driver(&alloc, driver_files[i].buf, driver_files[i].size, dev, &cat)) {
            continue; // 検証NGのドライバはスキップ（システム全体は止めない）
        }

        if (cat_counts[cat] >= NOV_MAX_DEVS_PER_CAT - 1) {
            continue; // スロット上限（最後の1枠は必ず NULL 番兵用に残す）
        }

        // ドライバ名をstring pool(R)へコピー（元のファイルバッファを破棄しても安全にする）
        char *dst_name = str_pool + (loaded_devs * 24);
        plat_memcpy(dst_name, dev->meta.name, 24);
        dev->meta.name = dst_name;

        // カテゴリ配列へ登録し、次の要素を NULLにしておく
        size_t idx = cat_counts[cat]++;
        cat_arrays[cat][idx]     = dev;
        cat_arrays[cat][idx + 1] = NULL;

        loaded_devs++;
    }

    // 3. テーブル・メタデータ領域をRにロック
    plat_map_pages(ro_base, align_up(ro_total_bytes, NOV_PAGE_SIZE), NOV_PERM_R);

    // 4. ペイロード用の初期スタック領域を RW(NX) で確保
    //    スタックは高位から低位へ伸びるため、確保領域の末尾が stack_top になる
    uintptr_t stack_base = alloc_pages(&alloc, NOV_INITIAL_STACK_SIZE, NOV_PERM_R | NOV_PERM_W);
    if (stack_base == 0) {
        for (;;) { __asm__ volatile("hlt"); }
    }
    plat_map_pages(stack_base, NOV_INITIAL_STACK_SIZE, NOV_PERM_R | NOV_PERM_W);
    uintptr_t stack_top = stack_base + NOV_INITIAL_STACK_SIZE;

    // 5. Nov 領域の終端アドレスを確定
    // ペイロードはこのアドレスから先を自由に使用可能
    uintptr_t nov_mem_end = align_up(alloc.cursor, NOV_PAGE_SIZE);

    // 6. jmp
    nov_trampoline(
        nov_mem_end,
        (const nov_table_t *)ro_base,
        payload_entry,
        stack_top
    );
}

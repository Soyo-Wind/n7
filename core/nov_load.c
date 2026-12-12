#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "plat.h"
#include "cpu.h"
#include "JII.h"

#define NOV_PERM_R (1U << 0)
#define NOV_PERM_W (1U << 1)
#define NOV_PERM_X (1U << 2)
#define NOV_MAX_DEVS_PER_CAT 16
#define NOV_INITIAL_STACK_SIZE (64 * 1024)

extern _Noreturn void arch_trampoline_jump(uintptr_t nov_mem_end, const nov_table_t *table, uintptr_t payload_entry, uintptr_t payload_stack);

static void serial_puts(const char *s) {
    if (!s) return;
    while (*s) {
        if (*s == '\n') plat_serial_putc('\r');
        plat_serial_putc(*s++);
    }
}

static void serial_put_hex(uint64_t val) {
    static const char hex_chars[] = "0123456789ABCDEF";
    serial_puts("0x");
    bool started = false;
    for (int i = 60; i >= 0; i -= 4) {
        uint8_t nibble = (val >> i) & 0xF;
        if (nibble != 0 || started || i == 0) {
            plat_serial_putc(hex_chars[nibble]);
            started = true;
        }
    }
}

static void serial_put_dec(uint64_t val) {
    char buf[21];
    int idx = 0;
    if (val == 0) { plat_serial_putc('0'); return; }
    while (val > 0) { buf[idx++] = '0' + (val % 10); val /= 10; }
    while (idx > 0) plat_serial_putc(buf[--idx]);
}

#define LOG_INFO(msg) do { serial_puts("[NOV:INFO]  " msg "\n"); } while (0)
#define LOG_WARN(msg) do { serial_puts("[NOV:WARN]  " msg "\n"); } while (0)
#define LOG_ERR(msg) do { serial_puts("[NOV:ERR]   " msg "\n"); } while (0)

static inline uintptr_t align_up(uintptr_t val, uintptr_t align) {
    return (val + align - 1) & ~(align - 1);
}

typedef struct { uintptr_t cursor; uintptr_t limit; } bump_alloc_t;

static uintptr_t alloc_pages(bump_alloc_t *alloc, size_t bytes, uint32_t final_perm) {
    if ((final_perm & (NOV_PERM_W | NOV_PERM_X)) == (NOV_PERM_W | NOV_PERM_X)) {
        LOG_ERR("alloc_pages: W^X violation rejected");
        return 0;
    }
    uintptr_t start = align_up(alloc->cursor, NOV_PAGE_SIZE);
    size_t mapped_size = (size_t)align_up(bytes, NOV_PAGE_SIZE);
    if (start + mapped_size > alloc->limit) {
        serial_puts("[NOV:ERR] alloc_pages: Out of memory (req="); serial_put_hex(mapped_size);
        serial_puts(", limit="); serial_put_hex(alloc->limit); serial_puts(")\n");
        return 0;
    }
    if (!plat_map_pages(start, mapped_size, NOV_PERM_R | NOV_PERM_W)) {
        LOG_ERR("alloc_pages: Failed to map initial RW pages");
        return 0;
    }
    plat_memset((void *)start, 0, mapped_size);
    alloc->cursor = start + mapped_size;
    return start;
}

typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
} nov_cpuid_t;

static uint32_t nov_cpu_caps(void) {
    int level = get_x86_64_level();
    uint32_t caps = 0;

    if (level >= X86_64_VER_V2) caps |= NOV_CAP_X86_64_V2;
    if (level >= X86_64_VER_V3) caps |= NOV_CAP_X86_64_V3;
    if (level >= X86_64_VER_V4) caps |= NOV_CAP_X86_64_V4;

    return caps;
}

static bool nov_patch_code_capacity(const uint8_t *table_start, size_t remaining_file,
                                    size_t base_code_size, size_t *out_capacity,
                                    const char *driver_name) {
    if (remaining_file < sizeof(nov_patch_table_t)) {
        serial_puts("[NOV:WARN]  Driver '"); serial_puts(driver_name);
        serial_puts("': Missing patch table\n");
        return false;
    }

    const nov_patch_table_t *table = (const nov_patch_table_t *)table_start;
    if (table->magic != NOV_PATCH_MAGIC) {
        serial_puts("[NOV:WARN]  Driver '"); serial_puts(driver_name);
        serial_puts("': Invalid patch table magic\n");
        return false;
    }

    if (table->format == 0 || table->format == NOV_PATCH_FORMAT_SHARED_CODE) {
        *out_capacity = base_code_size;
        return true;
    }
    if (table->format != NOV_PATCH_FORMAT_VARIANT_IMAGES &&
        table->format != NOV_PATCH_FORMAT_COMPACT_VARIANT_IMAGES &&
        table->format != NOV_PATCH_FORMAT_FUNCTION_BLOCKS) {
        serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
        serial_puts("': Unsupported patch table format\n");
        return false;
    }

    size_t entries_available = remaining_file - sizeof(nov_patch_table_t);
    size_t entry_size = table->format != NOV_PATCH_FORMAT_VARIANT_IMAGES
        ? sizeof(nov_patch_compact_image_entry_t)
        : sizeof(nov_patch_image_entry_t);
    size_t map_width;
    if (table->format == NOV_PATCH_FORMAT_FUNCTION_BLOCKS) {
        map_width = sizeof(nov_patch_function_block_ref_t);
    } else if (table->format == NOV_PATCH_FORMAT_COMPACT_VARIANT_IMAGES) {
        map_width = sizeof(uint16_t);
    } else {
        map_width = sizeof(uint32_t);
    }
    if (table->count == 0 ||
        (size_t)table->count > entries_available / entry_size) {
        serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
        serial_puts("': Invalid variant image count\n");
        return false;
    }

    const uint8_t *entries_start = table_start + sizeof(nov_patch_table_t);
    size_t entries_size = (size_t)table->count * entry_size;
    size_t maps_available = entries_available - entries_size;
    size_t total_chunks = 0;
    size_t capacity = base_code_size;

    for (uint32_t i = 0; i < table->count; i++) {
        uint32_t code_size;
        uint32_t rx_offset;
        uint32_t chunk_count;
        if (table->format != NOV_PATCH_FORMAT_VARIANT_IMAGES) {
            const nov_patch_compact_image_entry_t *entry =
                (const nov_patch_compact_image_entry_t *)(entries_start +
                                                           (size_t)i * entry_size);
            code_size = entry->code_size;
            rx_offset = entry->rx_offset;
            chunk_count = entry->chunk_count;
        } else {
            const nov_patch_image_entry_t *entry =
                (const nov_patch_image_entry_t *)(entries_start +
                                                   (size_t)i * entry_size);
            code_size = entry->code_size;
            rx_offset = entry->rx_offset;
            chunk_count = entry->chunk_count;
        }
        bool invalid_count;
        if (table->format == NOV_PATCH_FORMAT_FUNCTION_BLOCKS) {
            invalid_count = chunk_count == 0;
        } else {
            size_t expected_chunks =
                ((size_t)code_size + NOV_PATCH_IMAGE_CHUNK_SIZE - 1) /
                NOV_PATCH_IMAGE_CHUNK_SIZE;
            invalid_count = chunk_count != expected_chunks;
        }
        if (code_size == 0 || rx_offset >= code_size || invalid_count ||
            total_chunks > maps_available / map_width ||
            (size_t)chunk_count > maps_available / map_width - total_chunks) {
            serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
            serial_puts("': Invalid variant image metadata\n");
            return false;
        }
        total_chunks += chunk_count;
        if (code_size > capacity) capacity = code_size;
    }

    size_t maps_size = total_chunks * map_width;
    size_t shared_code_size = maps_available - maps_size;
    const uint8_t *maps_start = entries_start + entries_size;

    for (uint32_t i = 0; i < table->count; i++) {
        uint32_t code_size;
        uint32_t chunk_count;
        uint32_t chunk_map_offset;
        if (table->format != NOV_PATCH_FORMAT_VARIANT_IMAGES) {
            const nov_patch_compact_image_entry_t *entry =
                (const nov_patch_compact_image_entry_t *)(entries_start +
                                                           (size_t)i * entry_size);
            code_size = entry->code_size;
            chunk_count = entry->chunk_count;
            chunk_map_offset = (uint32_t)entry->chunk_map_offset * map_width;
        } else {
            const nov_patch_image_entry_t *entry =
                (const nov_patch_image_entry_t *)(entries_start +
                                                   (size_t)i * entry_size);
            code_size = entry->code_size;
            chunk_count = entry->chunk_count;
            chunk_map_offset = entry->chunk_map_offset;
        }
        size_t map_size = (size_t)chunk_count * map_width;
        if (chunk_map_offset > maps_size ||
            map_size > maps_size - chunk_map_offset) {
            serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
            serial_puts("': Variant chunk map outside metadata\n");
            return false;
        }

        const uint8_t *chunk_map = maps_start + chunk_map_offset;
        if (table->format == NOV_PATCH_FORMAT_FUNCTION_BLOCKS) {
            size_t image_size = 0;
            for (uint32_t n = 0; n < chunk_count; n++) {
                nov_patch_function_block_ref_t ref;
                plat_memcpy(&ref, chunk_map + (size_t)n * map_width,
                            sizeof(ref));
                if (ref.size == 0 ||
                    image_size > code_size ||
                    ref.size > code_size - image_size ||
                    (size_t)ref.code_offset > shared_code_size ||
                    (size_t)ref.size > shared_code_size - ref.code_offset) {
                    serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                    serial_puts("': Invalid function block reference\n");
                    return false;
                }
                image_size += ref.size;
            }
            if (image_size != code_size) {
                serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                serial_puts("': Function blocks do not cover variant image\n");
                return false;
            }
            continue;
        }

        for (uint32_t n = 0; n < chunk_count; n++) {
            uint32_t chunk_offset = 0;
            plat_memcpy(&chunk_offset, chunk_map + (size_t)n * map_width,
                        map_width);
            size_t code_offset = chunk_offset;
            size_t image_offset = (size_t)n * NOV_PATCH_IMAGE_CHUNK_SIZE;
            size_t chunk_size = (size_t)code_size - image_offset;
            if (chunk_size > NOV_PATCH_IMAGE_CHUNK_SIZE) {
                chunk_size = NOV_PATCH_IMAGE_CHUNK_SIZE;
            }
            if (code_offset > shared_code_size ||
                chunk_size > shared_code_size - code_offset) {
                serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                serial_puts("': Variant chunk reference outside shared data\n");
                return false;
            }
        }
    }

    *out_capacity = capacity;
    return true;
}

static bool nov_apply_patches(uint8_t *code, size_t code_capacity,
                              size_t *active_code_size, uint32_t *active_rx_offset,
                              const uint8_t *file_end, const uint8_t *table_start,
                              size_t remaining_file, size_t index, const char *driver_name) {
    size_t checked_capacity = 0;
    if (!nov_patch_code_capacity(table_start, remaining_file, *active_code_size,
                                 &checked_capacity, driver_name)) return false;
    if (checked_capacity > code_capacity) {
        serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
        serial_puts("': Variant image exceeds allocated code memory\n");
        return false;
    }

    const nov_patch_table_t *table = (const nov_patch_table_t *)table_start;
    const uint8_t *cursor = table_start + sizeof(nov_patch_table_t);
    const uint8_t *end = file_end;
    uint32_t cpu_caps = nov_cpu_caps();

    if (table->format == NOV_PATCH_FORMAT_FUNCTION_BLOCKS) {
        size_t entries_size =
            (size_t)table->count * sizeof(nov_patch_compact_image_entry_t);
        const uint8_t *entries_start = cursor;
        const uint8_t *maps_start = entries_start + entries_size;
        size_t total_blocks = 0;

        for (uint32_t i = 0; i < table->count; i++) {
            const nov_patch_compact_image_entry_t *entry =
                (const nov_patch_compact_image_entry_t *)(entries_start +
                                                           (size_t)i * sizeof(*entry));
            total_blocks += entry->chunk_count;
        }

        const uint8_t *shared_code =
            maps_start + total_blocks * sizeof(nov_patch_function_block_ref_t);
        const nov_patch_compact_image_entry_t *selected = NULL;
        unsigned selected_caps = 0;
        for (uint32_t i = 0; i < table->count; i++) {
            const nov_patch_compact_image_entry_t *entry =
                (const nov_patch_compact_image_entry_t *)(entries_start +
                                                           (size_t)i * sizeof(*entry));
            if ((cpu_caps & entry->required_caps) != entry->required_caps) continue;

            unsigned caps_count = 0;
            for (uint32_t caps = entry->required_caps; caps != 0; caps >>= 1) {
                caps_count += caps & 1U;
            }
            if (!selected || caps_count > selected_caps) {
                selected = entry;
                selected_caps = caps_count;
            }
        }

        if (selected) {
            const uint8_t *block_map =
                maps_start + (size_t)selected->chunk_map_offset *
                                 sizeof(nov_patch_function_block_ref_t);
            size_t image_offset = 0;
            for (uint32_t i = 0; i < selected->chunk_count; i++) {
                nov_patch_function_block_ref_t ref;
                plat_memcpy(&ref,
                            block_map + (size_t)i * sizeof(ref),
                            sizeof(ref));
                plat_memcpy(code + image_offset,
                            shared_code + ref.code_offset,
                            ref.size);
                image_offset += ref.size;
            }
            *active_code_size = selected->code_size;
            *active_rx_offset = selected->rx_offset;
            serial_puts("[JII:INFO]  Optimize '");
            serial_puts(driver_name); serial_puts("'\n");
        } else {
            serial_puts("[NOV:WARN]  No matching variant for '");
            serial_puts(driver_name); serial_puts("'\n");
        }
    } else if (table->format == NOV_PATCH_FORMAT_COMPACT_VARIANT_IMAGES) {
        size_t entries_size =
            (size_t)table->count * sizeof(nov_patch_compact_image_entry_t);
        const uint8_t *entries_start = cursor;
        const uint8_t *maps_start = entries_start + entries_size;
        size_t total_chunks = 0;

        for (uint32_t i = 0; i < table->count; i++) {
            const nov_patch_compact_image_entry_t *entry =
                (const nov_patch_compact_image_entry_t *)(entries_start +
                                                           (size_t)i * sizeof(*entry));
            total_chunks += entry->chunk_count;
        }

        const uint8_t *shared_code = maps_start + total_chunks * sizeof(uint16_t);
        const nov_patch_compact_image_entry_t *selected = NULL;
        unsigned selected_caps = 0;
        for (uint32_t i = 0; i < table->count; i++) {
            const nov_patch_compact_image_entry_t *entry =
                (const nov_patch_compact_image_entry_t *)(entries_start +
                                                           (size_t)i * sizeof(*entry));
            if ((cpu_caps & entry->required_caps) != entry->required_caps) continue;

            unsigned caps_count = 0;
            for (uint32_t caps = entry->required_caps; caps != 0; caps >>= 1) {
                caps_count += caps & 1U;
            }
            if (!selected || caps_count > selected_caps) {
                selected = entry;
                selected_caps = caps_count;
            }
        }

        if (selected) {
            const uint8_t *chunk_map =
                maps_start + (size_t)selected->chunk_map_offset * sizeof(uint16_t);
            size_t image_offset = 0;
            for (uint32_t i = 0; i < selected->chunk_count; i++) {
                uint16_t chunk_offset;
                plat_memcpy(&chunk_offset,
                            chunk_map + (size_t)i * sizeof(chunk_offset),
                            sizeof(chunk_offset));
                size_t chunk_size = (size_t)selected->code_size - image_offset;
                if (chunk_size > NOV_PATCH_IMAGE_CHUNK_SIZE) {
                    chunk_size = NOV_PATCH_IMAGE_CHUNK_SIZE;
                }
                plat_memcpy(code + image_offset,
                            shared_code + chunk_offset,
                            chunk_size);
                image_offset += chunk_size;
            }
            *active_code_size = selected->code_size;
            *active_rx_offset = selected->rx_offset;
        } else {
            serial_puts("[NOV:WARN]  No matching variant for '");
            serial_puts(driver_name); serial_puts("'\n");
        }
    } else if (table->format == NOV_PATCH_FORMAT_VARIANT_IMAGES) {
        size_t entries_size = (size_t)table->count * sizeof(nov_patch_image_entry_t);
        const uint8_t *entries_start = cursor;
        const uint8_t *maps_start = entries_start + entries_size;
        size_t total_chunks = 0;

        for (uint32_t i = 0; i < table->count; i++) {
            const nov_patch_image_entry_t *entry =
                (const nov_patch_image_entry_t *)(entries_start +
                                                   (size_t)i * sizeof(*entry));
            total_chunks += entry->chunk_count;
        }

        const uint8_t *shared_code = maps_start + total_chunks * sizeof(uint32_t);
        const nov_patch_image_entry_t *selected = NULL;
        unsigned selected_caps = 0;
        for (uint32_t i = 0; i < table->count; i++) {
            const nov_patch_image_entry_t *entry =
                (const nov_patch_image_entry_t *)(entries_start +
                                                   (size_t)i * sizeof(*entry));
            if ((cpu_caps & entry->required_caps) != entry->required_caps) continue;

            unsigned caps_count = 0;
            for (uint32_t caps = entry->required_caps; caps != 0; caps >>= 1) {
                caps_count += caps & 1U;
            }
            if (!selected || caps_count > selected_caps) {
                selected = entry;
                selected_caps = caps_count;
            }
        }

        if (selected) {
            const uint8_t *chunk_map = maps_start + selected->chunk_map_offset;
            size_t image_offset = 0;
            for (uint32_t i = 0; i < selected->chunk_count; i++) {
                uint32_t chunk_offset;
                plat_memcpy(&chunk_offset,
                            chunk_map + (size_t)i * sizeof(chunk_offset),
                            sizeof(chunk_offset));
                size_t chunk_size = (size_t)selected->code_size - image_offset;
                if (chunk_size > NOV_PATCH_IMAGE_CHUNK_SIZE) {
                    chunk_size = NOV_PATCH_IMAGE_CHUNK_SIZE;
                }
                plat_memcpy(code + image_offset, shared_code + chunk_offset, chunk_size);
                image_offset += chunk_size;
            }
            *active_code_size = selected->code_size;
            *active_rx_offset = selected->rx_offset;
            serial_puts("[JII:INFO]  Optimize '");
            serial_puts(driver_name); serial_puts("'\n");
        }
    } else {
        bool shared_code_format = table->format == NOV_PATCH_FORMAT_SHARED_CODE;
        size_t entry_size = shared_code_format
            ? sizeof(nov_patch_shared_entry_t)
            : sizeof(nov_patch_entry_t);
        if ((size_t)table->count >
            (remaining_file - sizeof(nov_patch_table_t)) / entry_size) {
            serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
            serial_puts("': Patch count exceeds file size\n");
            return false;
        }

        const uint8_t *shared_code = NULL;
        size_t shared_code_size = 0;
        if (shared_code_format) {
            size_t entries_size = (size_t)table->count * entry_size;
            shared_code = cursor + entries_size;
            shared_code_size = (size_t)(end - shared_code);
        }

        for (uint32_t i = 0; i < table->count; i++) {
            uint32_t target_offset;
            uint32_t slot_size;
            uint32_t patch_size;
            uint32_t required_caps;
            const uint8_t *patch_code;

            if (shared_code_format) {
                const nov_patch_shared_entry_t *entry =
                    (const nov_patch_shared_entry_t *)(cursor + (size_t)i * entry_size);
                target_offset = entry->target_offset;
                slot_size = entry->slot_size;
                patch_size = entry->patch_size;
                required_caps = entry->required_caps;

                if ((size_t)entry->code_offset > shared_code_size ||
                    (size_t)patch_size > shared_code_size - entry->code_offset) {
                    serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                    serial_puts("': Patch code reference outside shared data\n");
                    return false;
                }
                patch_code = shared_code + entry->code_offset;
            } else {
                const nov_patch_entry_t *entry = (const nov_patch_entry_t *)cursor;
                cursor += sizeof(nov_patch_entry_t);
                target_offset = entry->target_offset;
                slot_size = entry->slot_size;
                patch_size = entry->patch_size;
                required_caps = entry->required_caps;

                if ((size_t)patch_size > (size_t)(end - cursor)) {
                    serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                    serial_puts("': Truncated patch code\n");
                    return false;
                }
                patch_code = cursor;
                cursor += patch_size;
            }

            if (slot_size == 0 || slot_size > NOV_PATCH_SLOT_SIZE ||
                patch_size > slot_size) {
                serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                serial_puts("': Invalid patch slot\n");
                return false;
            }
            if (target_offset > *active_code_size ||
                slot_size > *active_code_size - target_offset) {
                serial_puts("[NOV:ERR]   Driver '"); serial_puts(driver_name);
                serial_puts("': Patch outside driver code\n");
                return false;
            }

            if ((cpu_caps & required_caps) == required_caps) {
                plat_memcpy(code + target_offset, patch_code, patch_size);
                for (uint32_t n = patch_size; n < slot_size; n++) {
                    code[target_offset + n] = NOV_PATCH_NOP;
                }
            }
        }
    }

    (void)index;
    return true;
}

static bool load_single_driver(bump_alloc_t *alloc, size_t index, const void *file_buf,
                               size_t file_size, nov_raw_dev_t *out_dev, nov_category_t *out_cat) {
    if (file_size < sizeof(nov_drv_header_t)) {
        serial_puts("[NOV:WARN]  Driver #"); serial_put_dec(index);
        serial_puts(": File too small\n");
        return false;
    }

    const nov_drv_header_t *hdr = (const nov_drv_header_t *)file_buf;
    if (hdr->magic != NOV_DRV_MAGIC || hdr->abi_version != NOV_ABI_VERSION) {
        serial_puts("[NOV:WARN]  Driver #"); serial_put_dec(index);
        serial_puts(": Invalid magic or ABI version\n");
        return false;
    }
    if (hdr->category == 0 || hdr->category >= NOV_CAT_MAX) {
        serial_puts("[NOV:WARN]  Driver #"); serial_put_dec(index);
        serial_puts(": Invalid category\n");
        return false;
    }
    if (hdr->code_size == 0 || hdr->rx_offset >= hdr->code_size) {
        serial_puts("[NOV:WARN]  Driver #"); serial_put_dec(index);
        serial_puts(": Invalid code_size or rx_offset\n");
        return false;
    }
    if (sizeof(nov_drv_header_t) + (size_t)hdr->code_size > file_size) {
        serial_puts("[NOV:WARN]  Driver #"); serial_put_dec(index);
        serial_puts(": Truncated code payload\n");
        return false;
    }
    if (hdr->name[sizeof(hdr->name) - 1] != '\0') {
        serial_puts("[NOV:WARN]  Driver #"); serial_put_dec(index);
        serial_puts(": Driver name not null-terminated\n");
        return false;
    }

    nov_tier_t verified_tier = NOV_TIER_NTESTED;
    if (!plat_verify_signature(file_buf, file_size, &verified_tier)) {
        serial_puts("[NOV:WARN]  Driver '"); serial_puts(hdr->name);
        serial_puts("': Signature unverified, fallback to NTESTED\n");
        verified_tier = NOV_TIER_NTESTED;
    }

    const uint8_t *code_src = (const uint8_t *)file_buf + sizeof(nov_drv_header_t);
    const uint8_t *file_end = (const uint8_t *)file_buf + file_size;
    const uint8_t *table_start = code_src + hdr->code_size;
    size_t patch_bytes = file_size - sizeof(nov_drv_header_t) - hdr->code_size;
    size_t code_capacity;
    if (!nov_patch_code_capacity(table_start, patch_bytes, hdr->code_size,
                                 &code_capacity, hdr->name)) return false;

    uintptr_t code_base = alloc_pages(alloc, code_capacity, NOV_PERM_R | NOV_PERM_X);
    if (code_base == 0) {
        serial_puts("[NOV:ERR] Driver '"); serial_puts(hdr->name);
        serial_puts("': Failed to allocate code pages\n");
        return false;
    }

    uint8_t *code_dst = (uint8_t *)code_base;
    plat_memcpy(code_dst, code_src, hdr->code_size);

    size_t active_code_size = hdr->code_size;
    uint32_t active_rx_offset = hdr->rx_offset;
    if (!nov_apply_patches(code_dst, code_capacity, &active_code_size,
                           &active_rx_offset, file_end, table_start,
                           patch_bytes, index, hdr->name)) return false;

    size_t code_mapped_size = (size_t)align_up(code_capacity, NOV_PAGE_SIZE);
    if (!plat_map_pages(code_base, code_mapped_size, NOV_PERM_R | NOV_PERM_X)) {
        serial_puts("[NOV:ERR] Driver '"); serial_puts(hdr->name);
        serial_puts("': Failed to seal RX code pages\n");
        return false;
    }

    size_t mmio_size = 0;
    uintptr_t mmio_base = plat_assign_mmio(hdr->device_uid, &mmio_size);
    out_dev->meta.tier = (uint32_t)verified_tier;
    out_dev->meta._pad = 0;
    out_dev->meta.device_uid = hdr->device_uid;
    out_dev->meta.name = hdr->name;
    out_dev->rx = (const void *)(code_base + active_rx_offset);
    out_dev->mmio_base = mmio_base;
    out_dev->mmio_size = mmio_size;
    out_dev->ctx_size = hdr->ctx_size;
    *out_cat = (nov_category_t)hdr->category;

    serial_puts("[NOV:INFO]  Loaded driver '"); serial_puts(hdr->name);
    serial_puts("' [cat="); serial_put_dec(hdr->category);
    serial_puts(", tier="); serial_put_dec(verified_tier);
    serial_puts(", code="); serial_put_hex(code_base);
    serial_puts(", mmio="); serial_put_hex(mmio_base);
    serial_puts("]\n");
    return true;
}

typedef struct { const void *buf; size_t size; } nov_file_blob_t;

_Noreturn void nov_boot_and_jump(uintptr_t dram_base, uintptr_t dram_limit,
                                 const nov_file_blob_t *driver_files, size_t driver_count,
                                 uintptr_t payload_entry) {
    serial_puts("\n=== NOV Bootloader Initializing ===\n");
    serial_puts("[NOV:INFO]  DRAM range: "); serial_put_hex(dram_base);
    serial_puts(" - "); serial_put_hex(dram_limit);
    serial_puts(" (drivers="); serial_put_dec(driver_count); serial_puts(")\n");

    serial_puts("[JII:INFO]  SSE: ");
    switch (get_sse_version()) {
        case SSE_VER_NONE: serial_puts("disable\n"); break;
        case SSE_VER_1: serial_puts("SSE\n"); break;
        case SSE_VER_2: serial_puts("SSE2\n"); break;
        case SSE_VER_3: serial_puts("SSE3\n"); break;
        case SSE_VER_SSSE3: serial_puts("SSSE3\n"); break;
        case SSE_VER_4_1: serial_puts("SSE4.1\n"); break;
        case SSE_VER_4_2: serial_puts("SSE4.2\n"); break;
        default: serial_puts("Unknown\n[JII:EXC] Failure to check SSE version\n"); arch_halt_forever();
    }

    serial_puts("[JII:INFO]  AVX: ");
    switch (get_avx_version()) {
        case AVX_VER_NONE: serial_puts("disable\n"); break;
        case AVX_VER_1: serial_puts("AVX\n"); break;
        case AVX_VER_2: serial_puts("AVX2\n"); break;
        case AVX_VER_512: serial_puts("AVX-512\n"); break;
        default: serial_puts("Unknown\n[JII:EXC] Failure to check AVX version\n"); arch_halt_forever();
    }

    serial_puts("[JII:INFO]  x86-64 level: ");
    switch (get_x86_64_level()) {
        case X86_64_VER_V1: serial_puts("v1\n"); break;
        case X86_64_VER_V2: serial_puts("v2\n"); break;
        case X86_64_VER_V3: serial_puts("v3\n"); break;
        case X86_64_VER_V4: serial_puts("v4\n"); break;
        default: serial_puts("Unknown\n[JII:EXC] Failure to check x86-64 level\n"); arch_halt_forever();
    }

    bump_alloc_t alloc = { .cursor = align_up(dram_base, NOV_PAGE_SIZE), .limit = dram_limit };
    size_t ro_total_bytes = sizeof(nov_table_t) +
        (NOV_CAT_MAX * NOV_MAX_DEVS_PER_CAT * sizeof(void *)) +
        (driver_count * sizeof(nov_raw_dev_t)) + (driver_count * 24);

    uintptr_t ro_base = alloc_pages(&alloc, ro_total_bytes, NOV_PERM_R);
    if (ro_base == 0) {
        LOG_ERR("Failed to allocate RO table memory. Halting.");
        arch_halt_forever();
    }

    uintptr_t ro_ptr = ro_base;
    nov_table_t *table = (nov_table_t *)ro_ptr;
    ro_ptr += sizeof(nov_table_t);
    table->magic = NOV_TABLE_MAGIC;
    table->version = NOV_ABI_VERSION;
    table->_pad = 0;

    const nov_raw_dev_t **cat_arrays[NOV_CAT_MAX];
    size_t cat_counts[NOV_CAT_MAX] = {0};
    for (size_t c = 1; c < NOV_CAT_MAX; c++) {
        cat_arrays[c] = (const nov_raw_dev_t **)ro_ptr;
        ro_ptr += NOV_MAX_DEVS_PER_CAT * sizeof(const nov_raw_dev_t *);
    }

    table->graphic=(const nov_graphic_t *)cat_arrays[NOV_CAT_GRAPHIC];
    table->ende=(const nov_ende_t *)cat_arrays[NOV_CAT_ENDE];
    table->neural=(const nov_neural_t *)cat_arrays[NOV_CAT_NEURAL];
    table->fpga=(const nov_fpga_t *)cat_arrays[NOV_CAT_FPGA];
    table->simd=(const nov_simd_t *)cat_arrays[NOV_CAT_SIMD];
    table->other_accel=(const  nov_other_accel_t *)cat_arrays[NOV_CAT_OTHER_ACCEL];
    table->nvme_ssd=(const nov_nvme_ssd_t *)cat_arrays[NOV_CAT_NVME_SSD];
    table->sata_ssd=(const nov_sata_ssd_t *)cat_arrays[NOV_CAT_SATA_SSD];
    table->hdd=(const nov_hdd_t *)cat_arrays[NOV_CAT_HDD];
    table->other_storage=(const nov_other_storage_t *)cat_arrays[NOV_CAT_OTHER_STORAGE];
    table->ethernet=(const nov_ethernet_t *)cat_arrays[NOV_CAT_ETHERNET];
    table->wifi=(const nov_wifi_t *)cat_arrays[NOV_CAT_WIFI];
    table->bluetooth=(const nov_bluetooth_t *)cat_arrays[NOV_CAT_BLUETOOTH];
    table->other_network=(const nov_other_network_t *)cat_arrays[NOV_CAT_OTHER_NETWORK];
    table->keyboard=(const nov_keyboard_t *)cat_arrays[NOV_CAT_KEYBOARD];
    table->mouse=(const nov_mouse_t *)cat_arrays[NOV_CAT_MOUSE];
    table->touch=(const nov_touch_t *)cat_arrays[NOV_CAT_TOUCH];
    table->midi=(const nov_midi_t *)cat_arrays[NOV_CAT_MIDI];
    table->record=(const nov_record_t *)cat_arrays[NOV_CAT_RECORD];
    table->other_input=(const nov_other_input_t *)cat_arrays[NOV_CAT_OTHER_INPUT];
    table->display=(const nov_display_t *)cat_arrays[NOV_CAT_DISPLAY];
    table->audio=(const nov_audio_t *)cat_arrays[NOV_CAT_AUDIO];
    table->printer=(const nov_printer_t *)cat_arrays[NOV_CAT_PRINTER];
    table->printer_3d=(const nov_printer_3d_t *)cat_arrays[NOV_CAT_PRINTER_3D];
    table->other_output=(const nov_other_output_t *)cat_arrays[NOV_CAT_OTHER_OUTPUT];
    table->irq=(const nov_irq_t *)cat_arrays[NOV_CAT_IRQ];
    table->power=(const nov_power_t *)cat_arrays[NOV_CAT_POWER];
    table->laptop=(const nov_laptop_t *)cat_arrays[NOV_CAT_LAPTOP];
    table->debug=(const nov_debug_t *)cat_arrays[NOV_CAT_DEBUG];
    table->connect=(const nov_connect_t *)cat_arrays[NOV_CAT_CONNECT];
    table->user=(const nov_user_t *)cat_arrays[NOV_CAT_USER];

    nov_raw_dev_t *dev_pool = (nov_raw_dev_t *)ro_ptr;
    ro_ptr += driver_count * sizeof(nov_raw_dev_t);
    char *str_pool = (char *)ro_ptr;

    size_t loaded_devs = 0;
    for (size_t i = 0; i < driver_count; i++) {
        nov_category_t cat = 0;
        nov_raw_dev_t *dev = &dev_pool[loaded_devs];
        if (!load_single_driver(&alloc, i, driver_files[i].buf, driver_files[i].size, dev, &cat)) continue;
        if (cat_counts[cat] >= NOV_MAX_DEVS_PER_CAT - 1) {
            serial_puts("[NOV:WARN]  Category full, skipping driver '");
            serial_puts(dev->meta.name); serial_puts("'\n");
            continue;
        }
        char *dst_name = str_pool + (loaded_devs * 24);
        plat_memcpy(dst_name, dev->meta.name, 24);
        dev->meta.name = dst_name;
        size_t idx = cat_counts[cat]++;
        cat_arrays[cat][idx] = dev;
        cat_arrays[cat][idx + 1] = NULL;
        loaded_devs++;
    }

    plat_map_pages(ro_base, align_up(ro_total_bytes, NOV_PAGE_SIZE), NOV_PERM_R);

    uintptr_t stack_base = alloc_pages(&alloc, NOV_INITIAL_STACK_SIZE, NOV_PERM_R | NOV_PERM_W);
    if (stack_base == 0) {
        LOG_ERR("Failed to allocate initial stack. Halting.");
        arch_halt_forever();
    }
    plat_map_pages(stack_base, NOV_INITIAL_STACK_SIZE, NOV_PERM_R | NOV_PERM_W);
    uintptr_t stack_top = stack_base + NOV_INITIAL_STACK_SIZE;
    uintptr_t nov_mem_end = align_up(alloc.cursor, NOV_PAGE_SIZE);

    serial_puts("[NOV:INFO]  Boot summary: loaded="); serial_put_dec(loaded_devs);
    serial_puts("/"); serial_put_dec(driver_count);
    serial_puts(", table="); serial_put_hex(ro_base);
    serial_puts(", stack_top="); serial_put_hex(stack_top);
    serial_puts(", mem_end="); serial_put_hex(nov_mem_end); serial_puts("\n");

    serial_puts("[NOV:INFO]  Jumping to payload entry at "); serial_put_hex(payload_entry);
    serial_puts("...\n\n");

    arch_trampoline_jump(nov_mem_end, (const nov_table_t *)ro_base, payload_entry, stack_top);
}

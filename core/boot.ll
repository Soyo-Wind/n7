; typedef struct {
;     const void *buf;
;     size_t size;
; } nov_file_blob_t;
%struct.nov_file_blob_t = type { ptr, i64 }

; extern const nov_file_blob_t embedded_drivers_start[];
; extern const nov_file_blob_t embedded_drivers_end[];
@embedded_drivers_start = external dso_local constant [0 x %struct.nov_file_blob_t]
@embedded_drivers_end   = external dso_local constant [0 x %struct.nov_file_blob_t]

declare dso_local void @plat_init_mmu()
declare dso_local void @nov_boot_and_jump(i64, i64, ptr, i64, i64)
declare dso_local void @kernel_main(i64, ptr)

; KERNEL_PHYS_BASE = 0x100000ULL   = 1048576
; KERNEL_VIRT_BASE = 0x40000000ULL = 1073741824
define dso_local void @amd64_boot_start() {
entry:
  call void @plat_init_mmu()

  %start.addr = ptrtoint ptr @embedded_drivers_start to i64
  %end.addr   = ptrtoint ptr @embedded_drivers_end to i64
  %diff.bytes = sub i64 %end.addr, %start.addr
  %driver.count = udiv i64 %diff.bytes, 16 ; sizeof(%struct.nov_file_blob_t) == 16 bytes

  %kernel.main.addr = ptrtoint ptr @kernel_main to i64

  call void @nov_boot_and_jump(
    i64 1048576,
    i64 1073741824,
    ptr @embedded_drivers_start,
    i64 %driver.count,
    i64 %kernel.main.addr
  )
  ret void
}

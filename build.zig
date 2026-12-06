const std = @import("std");

// ドライバ定義用構造体（TSCなどを追加するときはここに足すだけ）
const DriverDef = struct {
    name: []const u8,
    src: []const u8,
    entry_symbol: []const u8,
};

const drivers = [_]DriverDef{
    .{
        .name = "serial_debug",
        .src = "driver/debug/serial_debug.c",
        .entry_symbol = "nov_serial_write",
    },
    .{
        .name = "power",
        .src = "driver/power/amd64_power.c",
        .entry_symbol = "nov_power_control",
    },
};

pub fn build(b: *std.Build) void {
    // ターゲット: x86_64 freestanding (RED_ZONEやSIMD命令の意図しない使用を防止)
    const disabled_features = std.Target.x86.featureSet(&.{
        .mmx,
        .sse,
        .sse2,
        .avx,
        .avx2,
    });

    const target = b.resolveTargetQuery(.{
        .cpu_arch = .x86_64,
        .os_tag = .freestanding,
        .abi = .none,
        .cpu_features_sub = disabled_features,
    });

    const optimize = b.standardOptimizeOption(.{
        .preferred_optimize_mode = .ReleaseFast,
    });

    const common_flags = [_][]const u8{
        "-std=c99",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-stack-protector",
        "-mno-red-zone",
        "-fno-asynchronous-unwind-tables",
        "-Wall",
        "-Wextra",
    };

    const drv_flags = common_flags ++ [_][]const u8{
        "-fPIC",
        "-fno-plt",
    };

    const boot_flags = common_flags ++ [_][]const u8{
        "-mcmodel=small",
        "-fno-pic",
    };

    // ---------------------------------------------------------
    // 0. [ADJUST] NBSP (\xC2\xA0) 除去ステップ
    // ---------------------------------------------------------
    const adjust_step = b.step("adjust", "Remove non-breaking spaces from .c and .h files");
    const adjust_cmd = b.addSystemCommand(&.{
        "python3", "-c",
        \\import glob
        \\for filepath in glob.glob("**/*.h", recursive=True) + glob.glob("**/*.c", recursive=True):
        \\    with open(filepath, "rb") as f:
        \\        content = f.read()
        \\    new_content = content.replace(b"\xC2\xA0", b" ")
        \\    if content != new_content:
        \\        with open(filepath, "wb") as f:
        \\            f.write(new_content)
        \\        print(f"  Fixed: {filepath}")
    });
    adjust_step.dependOn(&adjust_cmd.step);

    // ---------------------------------------------------------
    // 1. [1/3] ドライバ群のビルド (.c -> .elf -> .raw -> .nov)
    // ---------------------------------------------------------
    const drivers_step = b.step("drivers", "Build all .nov driver packages");

    for (drivers) |drv| {
        const drv_mod = b.createModule(.{
            .target = target,
            .optimize = optimize,
        });
        drv_mod.addIncludePath(b.path("header"));
        drv_mod.addIncludePath(b.path("amd64"));
        drv_mod.addCSourceFile(.{
            .file = b.path(drv.src),
            .flags = &drv_flags,
        });

        const drv_elf = b.addExecutable(.{
            .name = b.fmt("{s}.elf", .{drv.name}),
            .root_module = drv_mod,
        });
        drv_elf.bundle_compiler_rt = false;
        drv_elf.setLinkerScript(b.path("amd64/nov_driver.ld"));
        drv_elf.pie = true;

        // objcopy -O binary で .raw 生成
        const drv_raw = drv_elf.addObjCopy(.{
            .format = .binary,
        });

        // python3 script/pack_nov.py <elf> <raw> <out.nov> <symbol>
        const pack_cmd = b.addSystemCommand(&.{ "python3", "script/pack_nov.py" });
        pack_cmd.addArtifactArg(drv_elf);
        pack_cmd.addFileArg(drv_raw.getOutput());
        const nov_out = pack_cmd.addOutputFileArg(b.fmt("{s}.nov", .{drv.name}));
        pack_cmd.addArg(drv.entry_symbol);

        // zig-out/nov/<name>.nov に出力
        const install_nov = b.addInstallFile(nov_out, b.fmt("nov/{s}.nov", .{drv.name}));
        drivers_step.dependOn(&install_nov.step);
    }

    // ---------------------------------------------------------
    // 2. [2/3 & 3/3] ブートローダ・コア・ペイロードのビルド＆リンク
    // ---------------------------------------------------------
    const boot_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
    });
    boot_mod.addIncludePath(b.path("header"));
    boot_mod.addIncludePath(b.path("amd64"));

    // アセンブリファイル
    boot_mod.addAssemblyFile(b.path("amd64/boot_entry.s"));
    boot_mod.addAssemblyFile(b.path("amd64/nov_trampoline.s"));

    // Cソースファイル
    boot_mod.addCSourceFiles(.{
        .files = &.{
            "amd64/mmu.c",
            "amd64/console.c",
            "core/nov_load.c",
            "amd64/boot.c",
            "payload/main.c",
        },
        .flags = &boot_flags,
    });

    const boot_elf = b.addExecutable(.{
        .name = "nov_boot.elf",
        .root_module = boot_mod,
    });
    boot_elf.bundle_compiler_rt = false;
    boot_elf.setLinkerScript(b.path("amd64/linker.ld"));
    boot_elf.step.dependOn(drivers_step);

    const install_boot = b.addInstallArtifact(boot_elf, .{});
    b.getInstallStep().dependOn(&install_boot.step);

    // ---------------------------------------------------------
    // 3. [RUN] elf32-i386 変換 & QEMU 実行 (`zig build run`)
    // ---------------------------------------------------------
    const objcopy_32 = b.addSystemCommand(&.{ "objcopy", "-O", "elf32-i386" });
    objcopy_32.addArtifactArg(boot_elf);
    const boot32_out = objcopy_32.addOutputFileArg("nov_boot32.elf");

    const run_qemu = b.addSystemCommand(&.{
        "python3", "-c",
        \\import subprocess, sys
        \\kernel = sys.argv[1]
        \\cmd = [
        \\    "qemu-system-x86_64",
        \\    "-kernel", kernel,
        \\    "-serial", "stdio",
        \\    "-display", "none",
        \\    "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
        \\    "-no-reboot"
        \\]
        \\try:
        \\    res = subprocess.run(cmd, timeout=10)
        \\    if res.returncode in (0, 33):
        \\        print(f"[OK] Guest powered off (QEMU exit status {res.returncode})")
        \\        sys.exit(0)
        \\    print(f"[ERROR] QEMU exited with status {res.returncode}", file=sys.stderr)
        \\    sys.exit(res.returncode)
        \\except subprocess.TimeoutExpired:
        \\    print("[ERROR] QEMU timed out", file=sys.stderr)
        \\    sys.exit(124)
    });
    run_qemu.addFileArg(boot32_out);

    const run_step = b.step("run", "Build and run Nov in QEMU");
    run_step.dependOn(&run_qemu.step);
}

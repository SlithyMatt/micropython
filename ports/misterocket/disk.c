/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2026 SlithyMatt
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


// The filesystem: FAT on the data disk, the file chosen with Mount Data.

#include <string.h>

#include <misterocket/sdk.h>

#include "py/mperrno.h"
#include "py/mphal.h"
#include "py/runtime.h"
#include "lib/oofatfs/ff.h"
#include "lib/oofatfs/diskio.h"
#include "extmod/vfs_fat.h"

#define SECTOR_SIZE (512)
#define BUFFER_SECTORS (32)

// The size of the disk when the filesystem was last mounted.
static uint32_t mounted_size;

// The size in sectors, or 0 if there is no disk.
static uint32_t disk_size(void) {
    if (!(*(volatile uint8_t *)DISK_STATUS & DISK_MOUNTED)) {
        return 0;
    }
    return *(volatile uint32_t *)DISK_SIZE;
}

static bool disk_readonly(void) {
    return *(volatile uint8_t *)DISK_STATUS & DISK_READONLY;
}

/******************************************************************************/
// What FatFs needs, instead of extmod/vfs_fat_diskio.c.  That calls block devices with
// block numbers that are only 16 bits here.  The data disk is the only block device.

static bool is_data_disk(void *drv) {
    return ((fs_user_mount_t *)drv)->blockdev.flags & MP_BLOCKDEV_FLAG_NATIVE;
}

static void buffer_copy(uint8_t *mem, uint8_t sectors, bool to_mem) {
    misterocket_copy(mem, PAGE_DISK, 0, (uint16_t)sectors * SECTOR_SIZE, to_mem);
}

DRESULT disk_read(void *drv, BYTE *buf, DWORD sector, UINT count) {
    if (!is_data_disk(drv)) {
        return RES_PARERR;
    }
    while (count) {
        uint8_t n = MIN(count, BUFFER_SECTORS);
        if (!disk_read_ok(n, sector, 0)) {
            return RES_ERROR;
        }
        buffer_copy(buf, n, true);
        buf += (uint16_t)n * SECTOR_SIZE;
        sector += n;
        count -= n;
    }
    return RES_OK;
}

DRESULT disk_write(void *drv, const BYTE *buf, DWORD sector, UINT count) {
    if (!is_data_disk(drv)) {
        return RES_PARERR;
    }
    if (disk_readonly()) {
        return RES_WRPRT;
    }
    while (count) {
        uint8_t n = MIN(count, BUFFER_SECTORS);
        buffer_copy((uint8_t *)buf, n, false);
        if (!disk_write_ok(n, sector, 0)) {
            return RES_ERROR;
        }
        buf += (uint16_t)n * SECTOR_SIZE;
        sector += n;
        count -= n;
    }
    return RES_OK;
}

DRESULT disk_ioctl(void *drv, BYTE cmd, void *buf) {
    if (!is_data_disk(drv)) {
        return RES_PARERR;
    }
    switch (cmd) {
        case CTRL_SYNC:
            break;
        case GET_SECTOR_COUNT:
            *(DWORD *)buf = disk_size();
            break;
        case GET_SECTOR_SIZE:
            *(WORD *)buf = SECTOR_SIZE;
            break;
        case GET_BLOCK_SIZE:
            *(DWORD *)buf = 1;
            break;
        case IOCTL_INIT:
            mounted_size = disk_size();
        // fallthrough
        case IOCTL_STATUS: {
            // If another file was chosen, FatFs must read its filesystem instead of going on
            // with the old one.  The size is the only sign of that.
            uint32_t size = disk_size();
            if (size == 0 || size != mounted_size) {
                *(DSTATUS *)buf = STA_NOINIT;
            } else {
                *(DSTATUS *)buf = disk_readonly() ? STA_PROTECT : 0;
            }
            break;
        }
        default:
            return RES_PARERR;
    }
    return RES_OK;
}

/******************************************************************************/
// Formatting.  FatFs's f_mkfs is bigger than a code bank, so this is used instead: it
// makes a filesystem over the whole disk, with no partition table.

#define ROOT_SECTORS (32) // FAT12 and FAT16
#define ROOT_ENTRIES (ROOT_SECTORS * (SECTOR_SIZE / 32))
#define FAT32_RESERVED (32)
#define FAT32_MIN_SECTORS (0x400000) // 2 GB
#define MIN_SECTORS (128)

// The boot sector.  There is no padding, as every type has an alignment of 1.
typedef struct _boot_t {
    uint8_t jump[3];
    char oem[8];
    uint16_t sector_size;
    uint8_t cluster_sectors;
    uint16_t reserved;
    uint8_t fats;
    uint16_t root_entries;
    uint16_t sectors_16;
    uint8_t media;
    uint16_t fat_sectors_16;
    uint16_t track_sectors;
    uint16_t heads;
    uint32_t hidden;
    uint32_t sectors_32;
} boot_t;

typedef struct _boot_fat32_t {
    uint32_t fat_sectors;
    uint16_t flags;
    uint16_t version;
    uint32_t root_cluster;
    uint16_t info_sector;
    uint16_t backup_sector;
    uint8_t zero[12];
} boot_fat32_t;

typedef struct _boot_end_t {
    uint8_t drive;
    uint8_t zero;
    uint8_t signature;
    uint32_t id;
    char label[11];
    char type[8];
} boot_end_t;

MP_STATIC_ASSERT(sizeof(boot_t) == 36);
MP_STATIC_ASSERT(sizeof(boot_fat32_t) == 28);
MP_STATIC_ASSERT(sizeof(boot_end_t) == 26);

static bool write_zeros(uint32_t sector, uint32_t count) {
    phys_fill(PAGE_DISK, 0, 0, BUFFER_SECTORS * SECTOR_SIZE);
    dma_wait();
    while (count) {
        uint8_t n = MIN(count, BUFFER_SECTORS);
        if (!disk_write_ok(n, sector, 0)) {
            return false;
        }
        sector += n;
        count -= n;
    }
    return true;
}

static bool write_sector(uint32_t sector, uint8_t *buf) {
    buffer_copy(buf, 1, false);
    return disk_write_ok(1, sector, 0);
}

// This replaces f_mkfs, so it has its arguments.
FRESULT misterocket_mkfs(FATFS *fs, BYTE opt, DWORD cluster_size, void *work, UINT len) {
    uint8_t *buf = work;
    uint32_t sectors = disk_size();
    if (!is_data_disk(fs->drv) || sectors == 0) {
        return FR_NOT_READY;
    }
    if (disk_readonly()) {
        return FR_WRITE_PROTECTED;
    }
    if (sectors < MIN_SECTORS) {
        return FR_MKFS_ABORTED;
    }

    // Choose the kind of FAT and the cluster size.
    uint8_t bits;
    uint8_t cluster;
    uint32_t fat_sectors;
    if (sectors >= FAT32_MIN_SECTORS) {
        bits = 32;
        cluster = 8;
        while (cluster < 64 && (sectors / cluster) > 0x200000) {
            cluster *= 2;
        }
        fat_sectors = (sectors / cluster + 2 + 127) / 128;
    } else {
        cluster = 1;
        while (sectors / cluster > 0xf000) {
            cluster *= 2;
        }
        for (;; cluster *= 2) {
            // The number of clusters must be in the range that means this kind of FAT.
            uint16_t most = sectors / cluster + 2;
            bits = 16;
            fat_sectors = (most + 255) / 256;
            uint16_t clusters = (sectors - 1 - ROOT_SECTORS - fat_sectors) / cluster;
            if (clusters > 4085) {
                break;
            }
            bits = 12;
            fat_sectors = ((uint32_t)most * 3 / 2 + SECTOR_SIZE) / SECTOR_SIZE;
            clusters = (sectors - 1 - ROOT_SECTORS - fat_sectors) / cluster;
            if (clusters < 4084) {
                break;
            }
        }
    }
    uint8_t reserved = bits == 32 ? FAT32_RESERVED : 1;

    // Make the boot sector invalid until everything else is written.
    if (!write_zeros(0, reserved + fat_sectors + (bits == 32 ? cluster : ROOT_SECTORS))) {
        return FR_DISK_ERR;
    }

    // The FAT's first entries: two that aren't clusters, and FAT32's root directory.
    memset(buf, 0, SECTOR_SIZE);
    if (bits == 32) {
        ((uint32_t *)buf)[0] = 0x0ffffff8;
        ((uint32_t *)buf)[1] = 0x0fffffff;
        ((uint32_t *)buf)[2] = 0x0fffffff;
    } else {
        ((uint32_t *)buf)[0] = bits == 16 ? 0xfffffff8 : 0x00fffff8;
    }
    if (!write_sector(reserved, buf)) {
        return FR_DISK_ERR;
    }

    if (bits == 32) {
        // FSINFO, with the free space unknown.
        memset(buf, 0, SECTOR_SIZE);
        *(uint32_t *)&buf[0] = 0x41615252;
        *(uint32_t *)&buf[484] = 0x61417272;
        *(uint32_t *)&buf[488] = 0xffffffff;
        *(uint32_t *)&buf[492] = 0xffffffff;
        *(uint16_t *)&buf[510] = 0xaa55;
        if (!write_sector(1, buf) || !write_sector(7, buf)) {
            return FR_DISK_ERR;
        }
    }

    memset(buf, 0, SECTOR_SIZE);
    boot_t *boot = (boot_t *)buf;
    memcpy(boot->jump, "\xeb\xfe\x90" "MSDOS5.0", 11);
    boot->sector_size = SECTOR_SIZE;
    boot->cluster_sectors = cluster;
    boot->reserved = reserved;
    boot->fats = 1;
    boot->media = 0xf8;
    boot->track_sectors = 63;
    boot->heads = 255;
    if (sectors < 0x10000) {
        boot->sectors_16 = sectors;
    } else {
        boot->sectors_32 = sectors;
    }
    boot_end_t *end = (boot_end_t *)(boot + 1);
    if (bits == 32) {
        boot_fat32_t *fat32 = (boot_fat32_t *)(boot + 1);
        fat32->fat_sectors = fat_sectors;
        fat32->root_cluster = 2;
        fat32->info_sector = 1;
        fat32->backup_sector = 6;
        end = (boot_end_t *)(fat32 + 1);
    } else {
        boot->root_entries = ROOT_ENTRIES;
        boot->fat_sectors_16 = fat_sectors;
    }
    end->drive = 0x80;
    end->signature = 0x29;
    for (uint8_t i = 0; i < 4; ++i) {
        ((uint8_t *)&end->id)[i] = *(volatile uint8_t *)RANDOM;
    }
    memcpy(end->label, "NO NAME    FAT     ", 19);
    end->type[3] = '0' + bits / 10;
    end->type[4] = '0' + bits % 10;
    *(uint16_t *)&buf[510] = 0xaa55;
    if (bits == 32 && !write_sector(6, buf)) {
        return FR_DISK_ERR;
    }
    return write_sector(0, buf) ? FR_OK : FR_DISK_ERR;
}

/******************************************************************************/
// Mounting

static fs_user_mount_t *disk_new(void) {
    fs_user_mount_t *vfs = mp_obj_malloc(fs_user_mount_t, &mp_fat_vfs_type);
    memset(&vfs->blockdev, 0, sizeof(vfs->blockdev));
    vfs->blockdev.flags = MP_BLOCKDEV_FLAG_NATIVE;
    vfs->blockdev.block_size = SECTOR_SIZE;
    vfs->fatfs.drv = vfs;
    vfs->fatfs.fs_type = 0;
    return vfs;
}

static FRESULT disk_mount(fs_user_mount_t *vfs) {
    FRESULT res = f_mount(&vfs->fatfs);
    if (res == FR_OK) {
        mp_vfs_mount_t *mount = m_new_obj(mp_vfs_mount_t);
        mount->str = "/";
        mount->len = 1;
        mount->obj = MP_OBJ_FROM_PTR(vfs);
        mount->next = NULL;
        MP_STATE_VM(vfs_mount_table) = mount;
        MP_STATE_VM(vfs_cur) = mount;
    }
    return res;
}

bool misterocket_disk_mount(void) {
    if (disk_size() == 0) {
        return false;
    }
    FRESULT res = disk_mount(disk_new());
    if (res == FR_OK) {
        return true;
    }
    if (res == FR_NO_FILESYSTEM) {
        // Don't format it without being asked: it could be another program's data.
        mp_hal_stdout_tx_str("The data disk has no FAT filesystem.\r\n"
            "To erase it and make one:\r\n"
            "  import misterocket\r\n"
            "  misterocket.format_disk()\r\n");
    } else {
        mp_printf(&mp_plat_print, "Can't read the data disk: error %d\n", fresult_to_errno_table[res]);
    }
    return false;
}

static mp_obj_t misterocket_format_disk(void) {
    if (disk_size() == 0) {
        mp_raise_OSError(MP_ENODEV);
    }
    if (disk_readonly()) {
        mp_raise_OSError(MP_EROFS);
    }
    MP_STATE_VM(vfs_mount_table) = NULL;
    MP_STATE_VM(vfs_cur) = MP_VFS_ROOT;
    fs_user_mount_t *vfs = disk_new();
    uint8_t buf[SECTOR_SIZE];
    FRESULT res = misterocket_mkfs(&vfs->fatfs, FM_ANY, 0, buf, sizeof(buf));
    if (res == FR_OK) {
        res = disk_mount(vfs);
    }
    if (res != FR_OK) {
        mp_raise_OSError(fresult_to_errno_table[res]);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(misterocket_format_disk_obj, misterocket_format_disk);

/******************************************************************************/
// The misterocket module

static const mp_rom_map_elem_t misterocket_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_misterocket) },
    { MP_ROM_QSTR(MP_QSTR_format_disk), MP_ROM_PTR(&misterocket_format_disk_obj) },
};
static MP_DEFINE_CONST_DICT(misterocket_module_globals, misterocket_module_globals_table);

const mp_obj_module_t misterocket_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&misterocket_module_globals,
};

MP_REGISTER_MODULE(MP_QSTR_misterocket, misterocket_module);

#define _GNU_SOURCE
#include "rapoo_hid.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    uint16_t pid;
    const char *model_name;
    bool is_wireless;
} RapooPidEntry;

static const RapooPidEntry RAPOO_PIDS[] = {
    { 0x1871, "Rapoo MT760 Mini (2.4G)", true  },
    { 0x4503, "Rapoo MT760 Mini (USB)",  false },
    { 0x1870, "Rapoo MT760 (2.4G)",      true  },
    { 0x4500, "Rapoo MT760 (USB)",       false },
    { 0x1872, "Rapoo MT560 (2.4G)",      true  },
    { 0x4504, "Rapoo MT560 (USB)",       false },
    { 0x1874, "Rapoo MT550 (2.4G)",      true  },
    { 0x4506, "Rapoo MT550 (USB)",       false },
    { 0x1875, "Rapoo MT650 (2.4G)",      true  },
    { 0x4508, "Rapoo MT650 (USB)",       false },
    { 0x1876, "Rapoo MT750 (2.4G)",      true  },
    { 0x4507, "Rapoo MT750 (USB)",       false },
    { 0x186A, "Rapoo MT760NL (2.4G)",    true  },
    { 0x4510, "Rapoo MT760NL (USB)",     false },
};

/* Flash slot order matches FDeviceMT760 setKey: 0x0600 + slot * 4 */
static const RapooButtonDef RAPOO_BUTTON_DEFS[RAPOO_NUM_BUTTONS] = {
    {  0,   0, "Left",           9   },
    {  1,   2, "Middle",         10  },
    {  2,   1, "Right",          11  },
    {  3,  13, "DIY",            189 },
    {  4,   5, "DPI cycle+",     36  },
    {  5,   7, "Forward",        12  },
    {  6,   8, "Back",           13  },
    {  7, 142, "Roller left",    183 },
    {  8, 143, "Roller right",   184 },
    {  9,  11, "Roller forward", 37  },
    { 10,  12, "Roller back",    38  },
};

typedef struct {
    uint16_t func_index;
    uint8_t raw[4];
} RapooFuncCode;

static const RapooFuncCode RAPOO_FUNC_CODES[] = {
    {   0, { 0x00, 0x00, 0x00, 0x00 } }, /* Disable key */
    {   9, { 0x03, 0x00, 0x01, 0x00 } }, /* Left */
    {  11, { 0x03, 0x00, 0x02, 0x00 } }, /* Right */
    {  10, { 0x03, 0x00, 0x04, 0x00 } }, /* Middle */
    {  12, { 0x03, 0x00, 0x10, 0x00 } }, /* Forward */
    {  13, { 0x03, 0x00, 0x08, 0x00 } }, /* Back */
    {  37, { 0x0B, 0x00, 0x01, 0x00 } }, /* Roller forward */
    {  38, { 0x0B, 0x00, 0x02, 0x00 } }, /* Roller back */
    { 183, { 0x0C, 0x00, 0x01, 0x00 } }, /* Roller left */
    { 184, { 0x0C, 0x00, 0x02, 0x00 } }, /* Roller right */
    {  36, { 0x08, 0x00, 0x03, 0x00 } }, /* DPI cycle+ */
    { 189, { 0x08, 0x00, 0x04, 0x00 } }, /* DPI cycle- */
    {  39, { 0x08, 0x00, 0x05, 0x00 } }, /* DPI+ */
    {  40, { 0x08, 0x00, 0x06, 0x00 } }, /* DPI- */
    {  26, { 0x09, 0x00, 0x01, 0x00 } }, /* Sniper button */
    {  27, { 0x03, 0x00, 0x01, 0x01 } }, /* Fire / Double click */
    { 186, { 0x0A, 0x00, 0x00, 0x00 } }, /* Config cycle */
    {   1, { 0x02, 0x00, 0x04, 0x3D } }, /* Close window (Alt+F4) */
    {   2, { 0x02, 0x00, 0x08, 0x0F } }, /* Lock computer (Super+L) */
    {   3, { 0x02, 0x00, 0x08, 0x15 } }, /* Run (Super+R) */
    {   4, { 0x02, 0x00, 0x08, 0x07 } }, /* Show desktop (Super+D) */
    {   6, { 0x02, 0x00, 0x04, 0x2B } }, /* Switch window (Alt+Tab) */
    {   7, { 0x02, 0x00, 0x08, 0x57 } }, /* Zoom in */
    {   8, { 0x02, 0x00, 0x08, 0x56 } }, /* Zoom out */
    {  18, { 0x04, 0x00, 0x01, 0x83 } }, /* Player */
    {  19, { 0x04, 0x00, 0x00, 0xCD } }, /* Play/Pause */
    {  20, { 0x04, 0x00, 0x00, 0xB7 } }, /* Stop */
    {  21, { 0x04, 0x00, 0x00, 0xB6 } }, /* Previous song */
    {  22, { 0x04, 0x00, 0x00, 0xB5 } }, /* Next song */
    {  23, { 0x04, 0x00, 0x00, 0xEA } }, /* Volume down */
    {  24, { 0x04, 0x00, 0x00, 0xE9 } }, /* Volume up */
    {  25, { 0x04, 0x00, 0x00, 0xE2 } }, /* Mute */
    {  28, { 0x04, 0x00, 0x00, 0x21 } }, /* Search */
    { 190, { 0x04, 0x00, 0x01, 0x8A } }, /* Mail */
    { 191, { 0x04, 0x00, 0x01, 0x92 } }, /* Calculator */
    { 192, { 0x04, 0x00, 0x01, 0x94 } }, /* My computer */
    { 193, { 0x04, 0x00, 0x02, 0x21 } }, /* Browser Search */
    { 194, { 0x04, 0x00, 0x02, 0x23 } }, /* Browser Home */
    { 195, { 0x04, 0x00, 0x02, 0x24 } }, /* Browser Back */
    { 196, { 0x04, 0x00, 0x02, 0x25 } }, /* Browser Forward */
    { 197, { 0x04, 0x00, 0x02, 0x26 } }, /* Browser Stop */
    { 198, { 0x04, 0x00, 0x02, 0x27 } }, /* Browser Refresh */
    { 199, { 0x04, 0x00, 0x02, 0x2A } }, /* Favorites */
};

static const RapooFuncDef RAPOO_FUNC_DEFS[] = {
    /* Basic */
    {   9, "Left",           RAPOO_CAT_BASIC },
    {  11, "Right",          RAPOO_CAT_BASIC },
    {  10, "Middle",         RAPOO_CAT_BASIC },
    {  37, "Roller forward", RAPOO_CAT_BASIC },
    {  38, "Roller back",    RAPOO_CAT_BASIC },
    {  12, "Forward",        RAPOO_CAT_BASIC },
    {  13, "Back",           RAPOO_CAT_BASIC },
    { 183, "Roller left",    RAPOO_CAT_BASIC },
    { 184, "Roller right",   RAPOO_CAT_BASIC },
    {  39, "DPI+",           RAPOO_CAT_BASIC },
    {  40, "DPI-",           RAPOO_CAT_BASIC },
    {  27, "Fire button",    RAPOO_CAT_BASIC },
    {  26, "Sniper button",  RAPOO_CAT_BASIC },
    {  36, "DPI cycle+",     RAPOO_CAT_BASIC },
    { 189, "DPI cycle-",     RAPOO_CAT_BASIC },
    { 186, "Config cycle",   RAPOO_CAT_BASIC },
    {   0, "Disable key",    RAPOO_CAT_BASIC },

    /* Extended (Media & System) */
    {  19, "Play/Pause",      RAPOO_CAT_EXTENDED },
    {  20, "Stop",            RAPOO_CAT_EXTENDED },
    {  21, "Previous song",   RAPOO_CAT_EXTENDED },
    {  22, "Next song",       RAPOO_CAT_EXTENDED },
    {  24, "Volume up",       RAPOO_CAT_EXTENDED },
    {  23, "Volume down",     RAPOO_CAT_EXTENDED },
    {  25, "Mute",            RAPOO_CAT_EXTENDED },
    {  18, "Player",          RAPOO_CAT_EXTENDED },
    { 191, "Calculator",      RAPOO_CAT_EXTENDED },
    { 190, "Mail",            RAPOO_CAT_EXTENDED },
    { 192, "My computer",     RAPOO_CAT_EXTENDED },
    {   4, "Show desktop",    RAPOO_CAT_EXTENDED },
    {   2, "Lock computer",   RAPOO_CAT_EXTENDED },
    {   6, "Switch window",   RAPOO_CAT_EXTENDED },
    {   1, "Close window",    RAPOO_CAT_EXTENDED },
    {   3, "Run",             RAPOO_CAT_EXTENDED },
    {   7, "Zoom in",         RAPOO_CAT_EXTENDED },
    {   8, "Zoom out",        RAPOO_CAT_EXTENDED },
    { 194, "Browser Home",    RAPOO_CAT_EXTENDED },
    { 198, "Browser Refresh", RAPOO_CAT_EXTENDED },
};

static const RapooKeyDef RAPOO_KEY_DEFS[] = {
    { 0x04, "A" }, { 0x05, "B" }, { 0x06, "C" }, { 0x07, "D" },
    { 0x08, "E" }, { 0x09, "F" }, { 0x0A, "G" }, { 0x0B, "H" },
    { 0x0C, "I" }, { 0x0D, "J" }, { 0x0E, "K" }, { 0x0F, "L" },
    { 0x10, "M" }, { 0x11, "N" }, { 0x12, "O" }, { 0x13, "P" },
    { 0x14, "Q" }, { 0x15, "R" }, { 0x16, "S" }, { 0x17, "T" },
    { 0x18, "U" }, { 0x19, "V" }, { 0x1A, "W" }, { 0x1B, "X" },
    { 0x1C, "Y" }, { 0x1D, "Z" },
    { 0x1E, "1" }, { 0x1F, "2" }, { 0x20, "3" }, { 0x21, "4" },
    { 0x22, "5" }, { 0x23, "6" }, { 0x24, "7" }, { 0x25, "8" },
    { 0x26, "9" }, { 0x27, "0" },
    { 0x28, "Enter" }, { 0x29, "Esc" }, { 0x2A, "Backspace" }, { 0x2B, "Tab" },
    { 0x2C, "Space" }, { 0x4C, "Delete" },
    { 0x3A, "F1" }, { 0x3B, "F2" }, { 0x3C, "F3" }, { 0x3D, "F4" },
    { 0x3E, "F5" }, { 0x3F, "F6" }, { 0x40, "F7" }, { 0x41, "F8" },
    { 0x42, "F9" }, { 0x43, "F10" }, { 0x44, "F11" }, { 0x45, "F12" },
    { 0x4F, "Right" }, { 0x50, "Left" }, { 0x51, "Down" }, { 0x52, "Up" },
    { 0x4B, "PageUp" }, { 0x4E, "PageDown" }, { 0x4A, "Home" }, { 0x4D, "End" },
};

const RapooButtonDef *rapoo_get_button_defs(int *count) {
    if (count) *count = RAPOO_NUM_BUTTONS;
    return RAPOO_BUTTON_DEFS;
}

const RapooFuncDef *rapoo_get_func_defs(int *count) {
    if (count) *count = (int)(sizeof(RAPOO_FUNC_DEFS) / sizeof(RAPOO_FUNC_DEFS[0]));
    return RAPOO_FUNC_DEFS;
}

const RapooKeyDef *rapoo_get_key_defs(int *count) {
    if (count) *count = (int)(sizeof(RAPOO_KEY_DEFS) / sizeof(RAPOO_KEY_DEFS[0]));
    return RAPOO_KEY_DEFS;
}

static const char *key_name_from_hid(uint8_t code) {
    for (size_t i = 0; i < sizeof(RAPOO_KEY_DEFS) / sizeof(RAPOO_KEY_DEFS[0]); i++) {
        if (RAPOO_KEY_DEFS[i].hid_code == code) return RAPOO_KEY_DEFS[i].label;
    }
    return NULL;
}

const char *rapoo_func_label(const RapooButtonMapping *m, char *buf, size_t buf_sz) {
    if (!m) return "?";
    if (m->func_index == 42) {
        snprintf(buf, buf_sz, "Macro #%d", m->macro_idx + 1);
        return buf;
    }
    if (m->func_index == 29) {
        const char *kname = key_name_from_hid(m->hid_key);
        char ktmp[16];
        if (!kname) {
            snprintf(ktmp, sizeof(ktmp), "0x%02X", m->hid_key);
            kname = ktmp;
        }
        buf[0] = '\0';
        if (m->mod_mask & 0x01) strncat(buf, "Ctrl+", buf_sz - strlen(buf) - 1);
        if (m->mod_mask & 0x02) strncat(buf, "Shift+", buf_sz - strlen(buf) - 1);
        if (m->mod_mask & 0x04) strncat(buf, "Alt+", buf_sz - strlen(buf) - 1);
        if (m->mod_mask & 0x08) strncat(buf, "Super+", buf_sz - strlen(buf) - 1);
        strncat(buf, kname, buf_sz - strlen(buf) - 1);
        return buf;
    }
    for (size_t i = 0; i < sizeof(RAPOO_FUNC_DEFS) / sizeof(RAPOO_FUNC_DEFS[0]); i++) {
        if (RAPOO_FUNC_DEFS[i].func_index == m->func_index) {
            snprintf(buf, buf_sz, "%s", RAPOO_FUNC_DEFS[i].label);
            return buf;
        }
    }
    snprintf(buf, buf_sz, "Func %u", m->func_index);
    return buf;
}

void rapoo_encode_mapping(RapooButtonMapping *m) {
    if (!m) return;
    if (m->func_index == 42) {
        m->raw[0] = 0x01;
        m->raw[1] = 0x00;
        m->raw[2] = m->macro_idx;
        m->raw[3] = 0x00;
        return;
    }
    if (m->func_index == 29) {
        if (m->mod_mask != 0) {
            /* Combination key: [0x02, 0x00, mod_mask, hid_key] */
            m->raw[0] = 0x02;
            m->raw[1] = 0x00;
            m->raw[2] = m->mod_mask;
            m->raw[3] = m->hid_key;
        } else {
            /* Single keyboard key: [0x02, 0x00, 0x00, hid_key] */
            m->raw[0] = 0x02;
            m->raw[1] = 0x00;
            m->raw[2] = 0x00;
            m->raw[3] = m->hid_key;
        }
        return;
    }
    for (size_t i = 0; i < sizeof(RAPOO_FUNC_CODES) / sizeof(RAPOO_FUNC_CODES[0]); i++) {
        if (RAPOO_FUNC_CODES[i].func_index == m->func_index) {
            memcpy(m->raw, RAPOO_FUNC_CODES[i].raw, 4);
            return;
        }
    }
    m->raw[0] = 0x00;
    m->raw[1] = 0x00;
    m->raw[2] = 0x00;
    m->raw[3] = 0x00;
}

void rapoo_decode_mapping(const uint8_t raw[4], RapooButtonMapping *m) {
    memcpy(m->raw, raw, 4);
    m->mod_mask = 0;
    m->hid_key = 0;
    m->macro_idx = 0;

    if (raw[0] == 0x01) {
        m->func_index = 42;
        m->macro_idx = raw[2];
        return;
    }
    for (size_t i = 0; i < sizeof(RAPOO_FUNC_CODES) / sizeof(RAPOO_FUNC_CODES[0]); i++) {
        if (memcmp(raw, RAPOO_FUNC_CODES[i].raw, 4) == 0) {
            m->func_index = RAPOO_FUNC_CODES[i].func_index;
            return;
        }
    }
    if (raw[0] == 0x02 || raw[0] == 0x05) {
        m->func_index = 29;
        if (raw[0] == 0x02) {
            m->mod_mask = raw[2];
            m->hid_key = raw[3];
        } else {
            m->hid_key = raw[2];
            m->mod_mask = raw[3];
        }
        return;
    }
    m->func_index = 0;
}

void rapoo_config_defaults(RapooConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    static const uint16_t def_dpi[RAPOO_MAX_DPI_STAGES] = {
        800, 1000, 1200, 1600, 2400, 3200, 4000
    };
    for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
        cfg->dpi[i] = def_dpi[i];
        cfg->dpi_enabled[i] = true;
    }
    cfg->current_dpi_index = 3; /* 1600 DPI */
    cfg->polling_rate_hz = 1000;
    for (int i = 0; i < RAPOO_NUM_BUTTONS; i++) {
        cfg->buttons[i].func_index = RAPOO_BUTTON_DEFS[i].default_func;
        rapoo_encode_mapping(&cfg->buttons[i]);
    }
}

static bool read_sysfs_str(const char *path, char *out, size_t sz) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    if (!fgets(out, (int)sz, f)) {
        fclose(f);
        return false;
    }
    fclose(f);
    size_t len = strlen(out);
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r')) {
        out[--len] = '\0';
    }
    return true;
}

static const RapooPidEntry *lookup_rapoo_pid(uint16_t pid) {
    for (size_t i = 0; i < sizeof(RAPOO_PIDS) / sizeof(RAPOO_PIDS[0]); i++) {
        if (RAPOO_PIDS[i].pid == pid) return &RAPOO_PIDS[i];
    }
    return NULL;
}

/* Vendor control interface has Usage Page 0xFF00 (06 00 ff) and Usage 0x0E (09 0e) */
static bool is_rapoo_vendor_interface(const char *hidraw_name) {
    char desc_path[512];
    snprintf(desc_path, sizeof(desc_path), "/sys/class/hidraw/%s/device/report_descriptor", hidraw_name);
    int fd = open(desc_path, O_RDONLY);
    if (fd < 0) return false;

    uint8_t buf[2048];
    ssize_t n = read(fd, buf, sizeof(buf));
    close(fd);
    if (n < 5) return false;

    bool has_ff00 = false;
    bool has_0e = false;
    for (ssize_t i = 0; i + 2 < n; i++) {
        if (buf[i] == 0x06 && buf[i + 1] == 0x00 && buf[i + 2] == 0xFF) {
            has_ff00 = true;
        }
        if (buf[i] == 0x09 && buf[i + 1] == 0x0E) {
            has_0e = true;
        }
    }
    return has_ff00 && has_0e;
}

bool rapoo_find_device(RapooDevice *dev) {
    memset(dev, 0, sizeof(*dev));
    dev->fd = -1;

    DIR *d = opendir("/sys/class/hidraw");
    if (!d) {
        snprintf(dev->last_error, sizeof(dev->last_error), "Falha ao abrir /sys/class/hidraw");
        return false;
    }

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "hidraw", 6) != 0) continue;

        char uevent_path[512];
        snprintf(uevent_path, sizeof(uevent_path), "/sys/class/hidraw/%s/device/uevent", ent->d_name);
        FILE *f = fopen(uevent_path, "r");
        if (!f) continue;

        uint16_t vid = 0, pid = 0;
        char name[128] = "Rapoo Device";
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "HID_ID=", 7) == 0) {
                unsigned bus, v, p;
                if (sscanf(line + 7, "%x:%x:%x", &bus, &v, &p) == 3) {
                    vid = (uint16_t)v;
                    pid = (uint16_t)p;
                }
            } else if (strncmp(line, "HID_NAME=", 9) == 0) {
                snprintf(name, sizeof(name), "%.120s", line + 9);
                size_t l = strlen(name);
                while (l > 0 && (name[l - 1] == '\n' || name[l - 1] == '\r')) name[--l] = '\0';
            }
        }
        fclose(f);

        if (vid != RAPOO_VID) continue;
        const RapooPidEntry *pe = lookup_rapoo_pid(pid);
        if (!pe) continue;
        if (!is_rapoo_vendor_interface(ent->d_name)) continue;

        snprintf(dev->hidraw_path, sizeof(dev->hidraw_path), "/dev/%.240s", ent->d_name);
        snprintf(dev->product_name, sizeof(dev->product_name), "%s", name);
        snprintf(dev->model_name, sizeof(dev->model_name), "%s", pe->model_name);
        dev->vid = vid;
        dev->pid = pid;
        dev->is_wireless = pe->is_wireless;
        closedir(d);
        return true;
    }

    closedir(d);
    (void)read_sysfs_str;
    snprintf(dev->last_error, sizeof(dev->last_error), "Dispositivo Rapoo MT760 não encontrado");
    return false;
}

bool rapoo_open(RapooDevice *dev) {
    if (dev->hidraw_path[0] == '\0') {
        if (!rapoo_find_device(dev)) return false;
    }
    if (dev->fd >= 0) return true;

    dev->permission_denied = false;
    dev->fd = open(dev->hidraw_path, O_RDWR | O_NONBLOCK);
    if (dev->fd < 0) {
        if (errno == EACCES || errno == EPERM) {
            dev->permission_denied = true;
            snprintf(dev->last_error, sizeof(dev->last_error),
                     "Sem permissão em %.160s (configure a regra udev)", dev->hidraw_path);
        } else {
            snprintf(dev->last_error, sizeof(dev->last_error),
                     "Erro ao abrir %.120s: %.96s", dev->hidraw_path, strerror(errno));
        }
        return false;
    }
    return true;
}

void rapoo_close(RapooDevice *dev) {
    if (dev && dev->fd >= 0) {
        close(dev->fd);
        dev->fd = -1;
    }
}

/* Flush stale input reports on fd */
static void rapoo_drain_input(int fd) {
    uint8_t tmp[64];
    for (int i = 0; i < 16; i++) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n <= 0) break;
    }
}

/*
 * Sends a 32-byte Report ID 0xBA packet (0xBA + 31-byte payload) via HIDIOCSOUTPUT
 * and reads the 32-byte input report via HIDIOCGINPUT (where resp[0] == 0x01 is ACK).
 */
static bool rapoo_send_raw(RapooDevice *dev, const uint8_t pkt32[32], uint8_t payload_out[32]) {
    if (dev->fd < 0 && !rapoo_open(dev)) return false;

    uint8_t tx[32];
    tx[0] = 0xBA;
    memcpy(tx + 1, pkt32, 31);

    rapoo_drain_input(dev->fd);

    if (ioctl(dev->fd, HIDIOCSOUTPUT(sizeof(tx)), tx) < 0) {
        ssize_t w = write(dev->fd, tx, sizeof(tx));
        if (w < 0) {
            snprintf(dev->last_error, sizeof(dev->last_error), "HID output falhou: %.160s", strerror(errno));
            return false;
        }
    }

    for (int tries = 0; tries < 6; tries++) {
        usleep(40000);
        uint8_t rx[32];
        memset(rx, 0, sizeof(rx));
        rx[0] = 0xBA;

        if (ioctl(dev->fd, HIDIOCGINPUT(sizeof(rx)), rx) < 0) {
            continue;
        }

        if (rx[0] == 0x01) {
            if (payload_out) {
                memset(payload_out, 0, 32);
                memcpy(payload_out, rx, sizeof(rx));
            }
            return true;
        }
    }

    snprintf(dev->last_error, sizeof(dev->last_error), "Timeout aguardando resposta HID (0xBA)");
    return false;
}

static bool rapoo_send_cmd(RapooDevice *dev, uint8_t cmd1, uint8_t cmd2, uint32_t addr_or_val,
                           const uint8_t *write_data, size_t write_len, uint8_t payload_out[32]) {
    uint8_t pkt[32];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = dev->is_wireless ? 0xA5 : 0xFF;
    pkt[1] = cmd1;
    pkt[2] = cmd2;
    pkt[3] = (uint8_t)(addr_or_val & 0xFF);
    pkt[4] = (uint8_t)((addr_or_val >> 8) & 0xFF);
    pkt[5] = (uint8_t)((addr_or_val >> 16) & 0xFF);
    pkt[6] = (uint8_t)((addr_or_val >> 24) & 0xFF);
    if (write_data && write_len > 0) {
        if (write_len > 24) write_len = 24;
        memcpy(pkt + 7, write_data, write_len);
    }
    return rapoo_send_raw(dev, pkt, payload_out);
}

static bool rapoo_read_flash(RapooDevice *dev, uint32_t addr, uint8_t len, uint8_t *out) {
    uint8_t resp[32];
    if (!rapoo_send_cmd(dev, 0xA4, len, addr, NULL, 0, resp)) return false;
    if (len > 28) len = 28;
    memcpy(out, resp + 4, len);
    return true;
}

static bool rapoo_write_flash(RapooDevice *dev, uint32_t addr, uint8_t len, const uint8_t *data) {
    uint8_t resp[32];
    if (len > 24) len = 24;
    if (!rapoo_send_cmd(dev, 0xA5, len, addr, data, len, resp)) return false;
    return true;
}

bool rapoo_read_status(RapooDevice *dev, RapooStatus *status) {
    memset(status, 0, sizeof(*status));
    status->vid = dev->vid;
    status->pid = dev->pid;
    status->is_wireless = dev->is_wireless;
    snprintf(status->mouse_fw, sizeof(status->mouse_fw), "--");
    snprintf(status->dongle_fw, sizeof(status->dongle_fw), "--");

    uint8_t resp[32];
    /* Mouse FW version: cmd1=0xA3 -> resp[0]=0x01, resp[1..3]=patch,minor,major */
    if (rapoo_send_cmd(dev, 0xA3, 0x00, 0, NULL, 0, resp)) {
        snprintf(status->mouse_fw, sizeof(status->mouse_fw), "v%u.%02u.%02u",
                 resp[3], resp[2], resp[1]);
    }

    if (dev->is_wireless) {
        /* Dongle FW version: pkt[0]=0xB0 -> resp[0]=0x01, resp[1..4]=version */
        uint8_t dpkt[32];
        memset(dpkt, 0, sizeof(dpkt));
        dpkt[0] = 0xB0;
        if (rapoo_send_raw(dev, dpkt, resp)) {
            if (resp[3] != 0 || resp[4] != 0) {
                snprintf(status->dongle_fw, sizeof(status->dongle_fw), "v%u.%02u", resp[4], resp[3]);
            } else {
                snprintf(status->dongle_fw, sizeof(status->dongle_fw), "v%u.%02u", resp[2], resp[1]);
            }
        }

        /* Battery: cmd1=0xAA -> resp[0]=0x01, resp[1]=charge_status (1=discharging, 2=charging), resp[2]=pct */
        if (rapoo_send_cmd(dev, 0xAA, 0x00, 0, NULL, 0, resp)) {
            uint8_t chg = resp[1];
            uint8_t pct = resp[2];
            if (pct > 100) pct = 100;
            status->charge_status = chg;
            status->battery_level = pct;
        } else {
            return false;
        }
    } else {
        status->battery_level = 100;
        status->charge_status = 2;
    }

    return true;
}

bool rapoo_read_config(RapooDevice *dev, RapooConfig *cfg) {
    uint8_t buf[32];

    /* 1. Polling rate at 0x0630 */
    if (!rapoo_read_flash(dev, 0x0630, 0x08, buf)) return false;
    switch (buf[0]) {
        case 0x08: cfg->polling_rate_hz = 125;  break;
        case 0x04: cfg->polling_rate_hz = 250;  break;
        case 0x02: cfg->polling_rate_hz = 500;  break;
        case 0x01: cfg->polling_rate_hz = 1000; break;
        default:   cfg->polling_rate_hz = 1000; break;
    }
    cfg->rate_reserved[0] = buf[1];
    cfg->rate_reserved[1] = buf[2];
    cfg->rate_reserved[2] = buf[3];

    /* 2. Active DPI stage index at 0x0648 */
    if (!rapoo_read_flash(dev, 0x0648, 0x08, buf)) return false;
    cfg->current_dpi_index = (buf[0] < RAPOO_MAX_DPI_STAGES) ? buf[0] : 3;
    cfg->dpi_idx_reserved[0] = buf[1];
    cfg->dpi_idx_reserved[1] = buf[2];
    cfg->dpi_idx_reserved[2] = buf[3];

    /* 3. Enabled DPI stage count at 0x0646 */
    int enabled_count = RAPOO_MAX_DPI_STAGES;
    if (rapoo_read_flash(dev, 0x0646, 0x08, buf)) {
        int cnt = (int)buf[0] + 1;
        if (cnt >= 1 && cnt <= RAPOO_MAX_DPI_STAGES) enabled_count = cnt;
    }

    /* 4. DPI stage values at 0x0638 (7 x uint16_le * 50) */
    if (!rapoo_read_flash(dev, 0x0638, 0x18, buf)) return false;
    for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
        uint16_t raw = (uint16_t)buf[i * 2] | ((uint16_t)buf[i * 2 + 1] << 8);
        uint16_t dpi_val = (uint16_t)(raw * RAPOO_DPI_STEP);
        if (dpi_val >= RAPOO_DPI_MIN && dpi_val <= RAPOO_DPI_MAX) {
            cfg->dpi[i] = dpi_val;
        }
        cfg->dpi_enabled[i] = (i < enabled_count);
    }

    /* 5. All 11 buttons at 0x0600..0x062B (read in two 24-byte chunks) */
    uint8_t kbuf[48];
    memset(kbuf, 0, sizeof(kbuf));
    if (rapoo_read_flash(dev, 0x0600, 0x18, kbuf) &&
        rapoo_read_flash(dev, 0x0618, 0x18, kbuf + 24)) {
        for (int s = 0; s < RAPOO_NUM_BUTTONS; s++) {
            rapoo_decode_mapping(kbuf + s * 4, &cfg->buttons[s]);
        }
    }

    return true;
}

bool rapoo_set_dpi(RapooDevice *dev, const RapooConfig *cfg) {
    /* Pack active DPI stages first, then disabled stages, plus stage count - 1 at byte 14 */
    uint8_t data[16];
    memset(data, 0, sizeof(data));

    int pos = 0;
    int enabled_cnt = 0;
    uint8_t packed_idx = 0;
    bool found_active = false;
    for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
        if (cfg->dpi_enabled[i]) {
            if (i == cfg->current_dpi_index) {
                packed_idx = (uint8_t)enabled_cnt;
                found_active = true;
            }
            uint16_t v = cfg->dpi[i];
            if (v < RAPOO_DPI_MIN) v = RAPOO_DPI_MIN;
            if (v > RAPOO_DPI_MAX) v = RAPOO_DPI_MAX;
            uint16_t units = (uint16_t)(v / RAPOO_DPI_STEP);
            data[pos++] = (uint8_t)(units & 0xFF);
            data[pos++] = (uint8_t)((units >> 8) & 0xFF);
            enabled_cnt++;
        }
    }
    if (enabled_cnt == 0) enabled_cnt = 1;
    if (!found_active) packed_idx = 0;
    for (int i = 0; i < RAPOO_MAX_DPI_STAGES && pos < 14; i++) {
        if (!cfg->dpi_enabled[i]) {
            uint16_t v = cfg->dpi[i];
            if (v < RAPOO_DPI_MIN) v = RAPOO_DPI_MIN;
            if (v > RAPOO_DPI_MAX) v = RAPOO_DPI_MAX;
            uint16_t units = (uint16_t)(v / RAPOO_DPI_STEP);
            data[pos++] = (uint8_t)(units & 0xFF);
            data[pos++] = (uint8_t)((units >> 8) & 0xFF);
        }
    }
    data[14] = (uint8_t)(enabled_cnt - 1);
    data[15] = 0x00;

    if (!rapoo_write_flash(dev, 0x0638, 0x10, data)) return false;

    uint8_t idx_blk[4];
    idx_blk[0] = packed_idx;
    idx_blk[1] = cfg->dpi_idx_reserved[0];
    idx_blk[2] = cfg->dpi_idx_reserved[1];
    idx_blk[3] = cfg->dpi_idx_reserved[2];
    return rapoo_write_flash(dev, 0x0648, 0x04, idx_blk);
}

bool rapoo_set_polling_rate(RapooDevice *dev, RapooConfig *cfg, uint16_t hz) {
    uint8_t interval = 0x01;
    switch (hz) {
        case 125:  interval = 0x08; break;
        case 250:  interval = 0x04; break;
        case 500:  interval = 0x02; break;
        case 1000: interval = 0x01; break;
        default:   hz = 1000; interval = 0x01; break;
    }
    uint8_t blk[4] = {
        interval,
        cfg->rate_reserved[0],
        cfg->rate_reserved[1],
        cfg->rate_reserved[2]
    };
    if (!rapoo_write_flash(dev, 0x0630, 0x04, blk)) return false;
    cfg->polling_rate_hz = hz;
    return true;
}

bool rapoo_set_button(RapooDevice *dev, int slot, const RapooButtonMapping *m) {
    if (slot < 0 || slot >= RAPOO_NUM_BUTTONS || !m) return false;
    RapooButtonMapping enc = *m;
    rapoo_encode_mapping(&enc);
    uint32_t addr = 0x0600u + (uint32_t)slot * 4u;
    return rapoo_write_flash(dev, addr, 0x04, enc.raw);
}

bool rapoo_upload_macro(RapooDevice *dev, int macro_idx, const RapooMacro *macro) {
    if (macro_idx < 0 || macro_idx >= RAPOO_MAX_MACROS || !macro) return false;

    /* Encode macro payload compatible with Rapoo MT760 flash region 0x1000 + idx*0x1000 */
    uint8_t buf[512];
    memset(buf, 0, sizeof(buf));

    size_t pos = 0;
    for (int i = 0; i < macro->num_steps && pos + 6 < sizeof(buf) - 8; i++) {
        const RapooMacroStep *st = &macro->steps[i];
        uint16_t d = st->delay_ms > 4095 ? 4095 : st->delay_ms;
        if (d < 5) d = 5;
        buf[pos++] = st->is_press ? 0x01 : 0x00;
        buf[pos++] = st->is_mouse ? st->hid_code : 0x00;
        buf[pos++] = st->is_mouse ? 0x00 : st->hid_code;
        buf[pos++] = (uint8_t)((d >> 8) & 0x0F);
        buf[pos++] = (uint8_t)(d & 0xFF);
        buf[pos++] = 0x00;
    }

    uint16_t rep = macro->repeat_mode == 2 ? (macro->repeat_count ? macro->repeat_count : 1) :
                   (macro->repeat_mode == 3 ? 0xFFFFu : 1);
    buf[pos++] = (uint8_t)(rep & 0xFF);
    buf[pos++] = (uint8_t)((rep >> 8) & 0xFF);
    buf[pos++] = 0x00;

    uint32_t base_addr = 0x1000u + (uint32_t)macro_idx * 0x1000u;
    for (size_t off = 0; off < pos; off += 24) {
        size_t chunk = pos - off;
        if (chunk > 24) chunk = 24;
        if (!rapoo_write_flash(dev, base_addr + (uint32_t)off, (uint8_t)chunk, buf + off)) {
            return false;
        }
    }
    return true;
}

bool rapoo_factory_reset(RapooDevice *dev, RapooConfig *cfg) {
    rapoo_config_defaults(cfg);
    if (!rapoo_set_polling_rate(dev, cfg, cfg->polling_rate_hz)) return false;
    if (!rapoo_set_dpi(dev, cfg)) return false;
    for (int s = 0; s < RAPOO_NUM_BUTTONS; s++) {
        if (!rapoo_set_button(dev, s, &cfg->buttons[s])) return false;
    }
    return true;
}

bool rapoo_read_cross_info(RapooDevice *dev, RapooCrossInfo *info) {
    if (!dev || !info) return false;
    memset(info, 0, sizeof(*info));
    info->current_slot = -1;

    uint8_t resp[32];
    if (dev->is_wireless) {
        uint8_t dpkt[32];
        memset(dpkt, 0, sizeof(dpkt));
        dpkt[0] = 0xA3;
        dpkt[1] = 0xA4;
        dpkt[2] = 0x18;
        dpkt[3] = 0x20;
        if (rapoo_send_raw(dev, dpkt, resp)) {
            info->current_rf = (uint32_t)resp[4] |
                               ((uint32_t)resp[5] << 8) |
                               ((uint32_t)resp[6] << 16) |
                               ((uint32_t)resp[7] << 24);
        }
    }

    uint8_t rf_buf[24];
    memset(rf_buf, 0xFF, sizeof(rf_buf));
    if (!rapoo_read_flash(dev, 0x0034, 24, rf_buf)) return false;

    for (int i = 0; i < RAPOO_MAX_COMPUTERS; i++) {
        uint32_t rf = (uint32_t)rf_buf[i * 4] |
                      ((uint32_t)rf_buf[i * 4 + 1] << 8) |
                      ((uint32_t)rf_buf[i * 4 + 2] << 16) |
                      ((uint32_t)rf_buf[i * 4 + 3] << 24);
        info->rf_list[i] = rf;
        info->slot_valid[i] = (rf != 0xFFFFFFFFu && rf != 0x00000000u);
        if (info->slot_valid[i] && info->current_rf != 0 && rf == info->current_rf) {
            info->current_slot = i;
        }
    }

    uint8_t ord_buf[8];
    memset(ord_buf, 0xFF, sizeof(ord_buf));
    bool seen[RAPOO_MAX_COMPUTERS] = {false};
    if (rapoo_read_flash(dev, 0x004C, 8, ord_buf)) {
        for (int i = 0; i < RAPOO_MAX_COMPUTERS - 1; i++) {
            uint8_t b = ord_buf[i];
            if (b == 0x00 || b == 0xFF || !(b & 0x80)) break;
            int left = b & 0x07;
            int right = (b >> 3) & 0x07;
            if (left < RAPOO_MAX_COMPUTERS && info->slot_valid[left] && !seen[left]) {
                info->order[info->order_count++] = left;
                seen[left] = true;
            }
            if (right < RAPOO_MAX_COMPUTERS && info->slot_valid[right] && !seen[right]) {
                info->order[info->order_count++] = right;
                seen[right] = true;
            }
        }
    }

    for (int i = 0; i < RAPOO_MAX_COMPUTERS; i++) {
        if (info->slot_valid[i] && !seen[i] && info->order_count < RAPOO_MAX_COMPUTERS) {
            info->order[info->order_count++] = i;
            seen[i] = true;
        }
    }
    if (info->current_slot < 0 && info->order_count > 0) {
        info->current_slot = info->order[0];
    }
    return true;
}

bool rapoo_switch_computer(RapooDevice *dev, int target_slot, uint16_t screen_w, uint16_t screen_h) {
    if (!dev || target_slot < 0 || target_slot >= RAPOO_MAX_COMPUTERS) return false;
    uint8_t pkt[32];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = dev->is_wireless ? 0xA5 : 0xFF;
    pkt[1] = 0xAE;
    pkt[2] = (uint8_t)(screen_w & 0xFF);
    pkt[3] = (uint8_t)((screen_w >> 8) & 0xFF);
    pkt[4] = (uint8_t)(screen_h & 0xFF);
    pkt[5] = (uint8_t)((screen_h >> 8) & 0xFF);
    pkt[6] = (uint8_t)target_slot;
    return rapoo_send_raw(dev, pkt, NULL);
}

bool rapoo_write_computer_order(RapooDevice *dev, const int *order, int count) {
    if (!dev || !order || count < 1 || count > RAPOO_MAX_COMPUTERS) return false;
    uint8_t pkt[32];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = dev->is_wireless ? 0xA5 : 0xFF;
    pkt[1] = 0xAF;
    for (int i = 0; i < count - 1; i++) {
        if (order[i] == order[i + 1]) {
            pkt[2 + i] = 0x00;
        } else {
            pkt[2 + i] = (uint8_t)(0x80 | ((order[i + 1] & 0x07) << 3) | (order[i] & 0x07));
        }
    }
    return rapoo_send_raw(dev, pkt, NULL);
}

bool rapoo_delete_computer_slot(RapooDevice *dev, int slot) {
    if (!dev || slot < 0 || slot >= RAPOO_MAX_COMPUTERS) return false;
    uint8_t pkt[32];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = dev->is_wireless ? 0xA5 : 0xFF;
    pkt[1] = 0xB1;
    pkt[2] = (uint8_t)(1u << slot);
    return rapoo_send_raw(dev, pkt, NULL);
}

static void get_rapoo_config_path(char *out, size_t sz) {
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    char dir[400];
    snprintf(dir, sizeof(dir), "%.370s/.config/mchose-a7", home);
    mkdir(dir, 0755);
    snprintf(out, sz, "%.400s/rapoo_config.ini", dir);
}

bool rapoo_save_local_config(const RapooConfig *cfg) {
    char path[512];
    get_rapoo_config_path(path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (!f) return false;

    fprintf(f, "[general]\n");
    fprintf(f, "current_dpi_index=%u\n", cfg->current_dpi_index);
    fprintf(f, "polling_rate_hz=%u\n", cfg->polling_rate_hz);

    for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
        fprintf(f, "dpi_%d=%u\n", i, cfg->dpi[i]);
        fprintf(f, "dpi_en_%d=%d\n", i, cfg->dpi_enabled[i] ? 1 : 0);
    }
    for (int s = 0; s < RAPOO_NUM_BUTTONS; s++) {
        fprintf(f, "btn_%d=%u,%u,%u,%u\n", s,
                cfg->buttons[s].func_index,
                cfg->buttons[s].mod_mask,
                cfg->buttons[s].hid_key,
                cfg->buttons[s].macro_idx);
    }
    fprintf(f, "num_macros=%d\n", cfg->num_macros);
    for (int m = 0; m < cfg->num_macros && m < RAPOO_MAX_MACROS; m++) {
        const RapooMacro *mc = &cfg->macros[m];
        fprintf(f, "macro_%d_name=%s\n", m, mc->name);
        fprintf(f, "macro_%d_rep=%u,%u,%d\n", m, mc->repeat_mode, mc->repeat_count, mc->num_steps);
        for (int k = 0; k < mc->num_steps && k < RAPOO_MAX_MACRO_STEPS; k++) {
            const RapooMacroStep *st = &mc->steps[k];
            fprintf(f, "macro_%d_step_%d=%u,%u,%u,%u\n", m, k,
                    st->is_press, st->is_mouse, st->hid_code, st->delay_ms);
        }
    }

    fclose(f);
    return true;
}

bool rapoo_load_local_config(RapooConfig *cfg) {
    rapoo_config_defaults(cfg);
    char path[512];
    get_rapoo_config_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) return false;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        if (line[0] == '\0' || line[0] == '[' || line[0] == '#') continue;

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line;
        const char *v = eq + 1;

        if (strcmp(k, "current_dpi_index") == 0) {
            int idx = atoi(v);
            if (idx >= 0 && idx < RAPOO_MAX_DPI_STAGES) cfg->current_dpi_index = (uint8_t)idx;
        } else if (strcmp(k, "polling_rate_hz") == 0) {
            int hz = atoi(v);
            if (hz == 125 || hz == 250 || hz == 500 || hz == 1000) cfg->polling_rate_hz = (uint16_t)hz;
        } else if (strncmp(k, "dpi_en_", 7) == 0) {
            int i = atoi(k + 7);
            if (i >= 0 && i < RAPOO_MAX_DPI_STAGES) cfg->dpi_enabled[i] = atoi(v) != 0;
        } else if (strncmp(k, "dpi_", 4) == 0) {
            int i = atoi(k + 4);
            int val = atoi(v);
            if (i >= 0 && i < RAPOO_MAX_DPI_STAGES && val >= RAPOO_DPI_MIN && val <= RAPOO_DPI_MAX) {
                cfg->dpi[i] = (uint16_t)val;
            }
        } else if (strncmp(k, "btn_", 4) == 0) {
            int s = atoi(k + 4);
            if (s >= 0 && s < RAPOO_NUM_BUTTONS) {
                unsigned fi, mod, hk, mi;
                if (sscanf(v, "%u,%u,%u,%u", &fi, &mod, &hk, &mi) == 4) {
                    cfg->buttons[s].func_index = (uint16_t)fi;
                    cfg->buttons[s].mod_mask = (uint8_t)mod;
                    cfg->buttons[s].hid_key = (uint8_t)hk;
                    cfg->buttons[s].macro_idx = (uint8_t)mi;
                    rapoo_encode_mapping(&cfg->buttons[s]);
                }
            }
        } else if (strcmp(k, "num_macros") == 0) {
            int nm = atoi(v);
            if (nm >= 0 && nm <= RAPOO_MAX_MACROS) cfg->num_macros = nm;
        } else if (strncmp(k, "macro_", 6) == 0) {
            int m = atoi(k + 6);
            const char *sub = strchr(k + 6, '_');
            if (m >= 0 && m < RAPOO_MAX_MACROS && sub) {
                sub++;
                if (strcmp(sub, "name") == 0) {
                    snprintf(cfg->macros[m].name, sizeof(cfg->macros[m].name), "%s", v);
                } else if (strcmp(sub, "rep") == 0) {
                    unsigned rm, rc;
                    int ns;
                    if (sscanf(v, "%u,%u,%d", &rm, &rc, &ns) == 3) {
                        cfg->macros[m].repeat_mode = (uint8_t)rm;
                        cfg->macros[m].repeat_count = (uint16_t)rc;
                        cfg->macros[m].num_steps = (ns >= 0 && ns <= RAPOO_MAX_MACRO_STEPS) ? ns : 0;
                    }
                } else if (strncmp(sub, "step_", 5) == 0) {
                    int st_idx = atoi(sub + 5);
                    if (st_idx >= 0 && st_idx < RAPOO_MAX_MACRO_STEPS) {
                        unsigned ip, im, hc, dl;
                        if (sscanf(v, "%u,%u,%u,%u", &ip, &im, &hc, &dl) == 4) {
                            cfg->macros[m].steps[st_idx].is_press = (uint8_t)ip;
                            cfg->macros[m].steps[st_idx].is_mouse = (uint8_t)im;
                            cfg->macros[m].steps[st_idx].hid_code = (uint8_t)hc;
                            cfg->macros[m].steps[st_idx].delay_ms = (uint16_t)dl;
                        }
                    }
                }
            }
        }
    }

    fclose(f);
    return true;
}

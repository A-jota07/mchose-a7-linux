#include "mchose_hid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/hidraw.h>
#include <time.h>

#define HIDIOCSFEATURE_LEN(len) _IOC(_IOC_WRITE|_IOC_READ, 'H', 0x06, len)
#define HIDIOCGFEATURE_LEN(len) _IOC(_IOC_WRITE|_IOC_READ, 'H', 0x07, len)

static void sleep_ms(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static bool has_vendor_report_11_12(const char *hidraw_name) {
    char desc_path[512];
    snprintf(desc_path, sizeof(desc_path), "/sys/class/hidraw/%s/device/report_descriptor", hidraw_name);
    FILE *f = fopen(desc_path, "rb");
    if (!f) return false;
    uint8_t buf[1024];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);

    /* Look for Usage Page 0xFF01 (06 01 ff) and Report ID 0x11 (85 11) */
    bool has_ff01 = false;
    bool has_id11 = false;
    for (size_t i = 0; i + 2 < n; i++) {
        if (buf[i] == 0x06 && buf[i+1] == 0x01 && buf[i+2] == 0xFF) has_ff01 = true;
        if (buf[i] == 0x85 && buf[i+1] == 0x11) has_id11 = true;
    }
    return has_ff01 && has_id11;
}

bool mchose_find_device(MchoseDevice *dev) {
    memset(dev, 0, sizeof(*dev));
    dev->fd = -1;

    DIR *d = opendir("/sys/class/hidraw");
    if (!d) {
        snprintf(dev->last_error, sizeof(dev->last_error), "Falha ao abrir /sys/class/hidraw");
        return false;
    }

    struct dirent *ent;
    bool found_any_mchose = false;
    char candidate_dev[256] = {0};
    char candidate_name[128] = {0};
    uint16_t cand_vid = 0, cand_pid = 0;

    while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "hidraw", 6) != 0) continue;

        char uevent_path[512];
        snprintf(uevent_path, sizeof(uevent_path), "/sys/class/hidraw/%s/device/uevent", ent->d_name);
        FILE *uf = fopen(uevent_path, "r");
        if (!uf) continue;

        char line[256];
        uint16_t vid = 0, pid = 0;
        char hid_name[128] = {0};
        while (fgets(line, sizeof(line), uf)) {
            if (strncmp(line, "HID_ID=", 7) == 0) {
                unsigned int bus, v, p;
                if (sscanf(line + 7, "%x:%x:%x", &bus, &v, &p) == 3) {
                    vid = (uint16_t)v;
                    pid = (uint16_t)p;
                }
            } else if (strncmp(line, "HID_NAME=", 9) == 0) {
                snprintf(hid_name, sizeof(hid_name), "%.120s", line + 9);
                char *nl = strchr(hid_name, '\n');
                if (nl) *nl = '\0';
            }
        }
        fclose(uf);

        if (vid == MCHOSE_VID) {
            found_any_mchose = true;
            if (has_vendor_report_11_12(ent->d_name)) {
                snprintf(candidate_dev, sizeof(candidate_dev), "/dev/%.240s", ent->d_name);
                snprintf(candidate_name, sizeof(candidate_name), "%s", hid_name[0] ? hid_name : "MCHOSE A7 V2 Ultra");
                cand_vid = vid;
                cand_pid = pid;
                break;
            }
        }
    }
    closedir(d);

    if (!candidate_dev[0]) {
        if (found_any_mchose) {
            snprintf(dev->last_error, sizeof(dev->last_error), "Mouse encontrado, mas interface de controle HID (0xFF01) ausente");
        } else {
            snprintf(dev->last_error, sizeof(dev->last_error), "Mouse MCHOSE A7 V2 Ultra (VID 3837) nao conectado");
        }
        return false;
    }

    snprintf(dev->hidraw_path, sizeof(dev->hidraw_path), "%s", candidate_dev);
    snprintf(dev->product_name, sizeof(dev->product_name), "%s", candidate_name);
    dev->vid = cand_vid;
    dev->pid = cand_pid;
    return true;
}

bool mchose_open(MchoseDevice *dev) {
    if (dev->fd >= 0) close(dev->fd);
    dev->fd = open(dev->hidraw_path, O_RDWR | O_NONBLOCK);
    if (dev->fd < 0) {
        dev->permission_denied = (errno == EACCES || errno == EPERM);
        snprintf(dev->last_error, sizeof(dev->last_error), "Erro ao abrir %.120s: %.100s", dev->hidraw_path, strerror(errno));
        return false;
    }
    dev->permission_denied = false;
    return true;
}

void mchose_close(MchoseDevice *dev) {
    if (dev && dev->fd >= 0) {
        close(dev->fd);
        dev->fd = -1;
    }
}

/* Drain any pending input reports before issuing a command */
static void drain_input(int fd) {
    uint8_t tmp[128];
    while (read(fd, tmp, sizeof(tmp)) > 0) {}
}

/* Wait for an input report notification or timeout (in ms) */
static void wait_for_e5_or_delay(int fd, uint8_t expected_cmd, int timeout_ms) {
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;

    int elapsed = 0;
    while (elapsed < timeout_ms) {
        int ret = poll(&pfd, 1, 25);
        elapsed += 25;
        if (ret > 0 && (pfd.revents & POLLIN)) {
            uint8_t buf[128];
            ssize_t r = read(fd, buf, sizeof(buf));
            if (r >= 3) {
                /* In hidraw read(), buf[0] is reportId (e.g. 0x11 or 0x13), followed by payload */
                uint8_t b0 = buf[1] ^ 0xFF;
                uint8_t b1 = buf[2] ^ 0xFF;
                if (b0 == 0xE5 && b1 == expected_cmd) {
                    return;
                }
            }
        }
    }
}

/* Send feature report with XOR 0xFF encoding */
static bool send_cmd(MchoseDevice *dev, uint8_t report_id, const uint8_t *raw_payload, size_t payload_len) {
    if (dev->fd < 0 && !mchose_open(dev)) return false;

    size_t report_len = (report_id == 0x11) ? 20 : 64;
    uint8_t buf[65];
    memset(buf, 0xFF, sizeof(buf)); /* 0x00 ^ 0xFF == 0xFF padding */
    buf[0] = report_id;             /* Report ID is NOT XORed */

    for (size_t i = 0; i < payload_len && i < report_len; i++) {
        buf[1 + i] = raw_payload[i] ^ 0xFF;
    }

    drain_input(dev->fd);

    int retries = 5;
    for (int attempt = 0; attempt < retries; attempt++) {
        int res = ioctl(dev->fd, HIDIOCSFEATURE_LEN(report_len + 1), buf);
        if (res >= 0) {
            return true;
        }
        sleep_ms(30 * (attempt + 1));
    }

    snprintf(dev->last_error, sizeof(dev->last_error), "Falha em HIDIOCSFEATURE (0x%02x): %s", report_id, strerror(errno));
    return false;
}

/* Send feature report and read back feature report response (decoded with ^ 0xFF) */
static bool query_cmd(MchoseDevice *dev, uint8_t report_id, const uint8_t *cmd_payload, size_t cmd_len, uint8_t *out_decoded, size_t out_max_len) {
    uint8_t expected_cmd = cmd_payload[0];
    size_t report_len = (report_id == 0x11) ? 20 : 64;

    for (int outer = 0; outer < 3; outer++) {
        if (!send_cmd(dev, report_id, cmd_payload, cmd_len)) return false;

        wait_for_e5_or_delay(dev->fd, expected_cmd, 400);

        for (int attempt = 0; attempt < 6; attempt++) {
            uint8_t rbuf[65];
            memset(rbuf, 0, sizeof(rbuf));
            rbuf[0] = report_id;

            int res = ioctl(dev->fd, HIDIOCGFEATURE_LEN(report_len + 1), rbuf);
            if (res >= 0) {
                uint8_t cmd_echo = rbuf[1] ^ 0xFF;
                if (cmd_echo == expected_cmd || expected_cmd == 0x68) {
                    /* Verify the response is not an uninitialized/empty buffer for 0x06 or 0x67 */
                    bool all_zero = true;
                    for (size_t k = 0; k < 16 && (2 + k) <= report_len; k++) {
                        if ((rbuf[2 + k] ^ 0xFF) != 0) {
                            all_zero = false;
                            break;
                        }
                    }
                    if (!all_zero || (expected_cmd != 0x06 && expected_cmd != 0x67)) {
                        size_t copy_len = report_len - 1;
                        if (copy_len > out_max_len) copy_len = out_max_len;
                        for (size_t i = 0; i < copy_len; i++) {
                            out_decoded[i] = rbuf[2 + i] ^ 0xFF;
                        }
                        return true;
                    }
                }
            }
            sleep_ms(35);
        }
    }

    snprintf(dev->last_error, sizeof(dev->last_error), "Timeout aguardando resposta do comando 0x%02x", expected_cmd);
    return false;
}

bool mchose_read_status(MchoseDevice *dev, MchoseStatus *status) {
    memset(status, 0, sizeof(*status));

    /* 1. Read 0x11 0x06 (battery, chargeStatus, connectMode) */
    uint8_t cmd06[1] = { 0x06 };
    uint8_t resp[64] = {0};
    if (!query_cmd(dev, 0x11, cmd06, 1, resp, sizeof(resp))) {
        return false;
    }

    status->vid = (uint16_t)(resp[0] | (resp[1] << 8));
    status->pid = (uint16_t)(resp[2] | (resp[3] << 8));
    /* In binary-parser endianness("little"):
     * byte 8: bit3("connectMode") [bits 0..2], bit1("connectStatus") [bit 3], bit4("inReserved") [bits 4..7]
     */
    uint8_t mode_byte = resp[8];
    status->connect_mode = mode_byte & 0x07;
    if (dev->pid == 0x100A || dev->pid == 0x100B || dev->pid == 0x1020) {
        status->connect_mode = 1; /* 2.4G receiver PIDs (4106, 4107, 4128) */
    } else if (dev->pid == 0x4019) {
        status->connect_mode = 0; /* Wired PID (16409) */
    }
    status->battery_level = resp[9];
    if (status->battery_level > 100) status->battery_level = 100;
    status->charge_status = resp[10];

    /* 2. Read 0x11 0x04 (mouse firmware version) */
    uint8_t cmd04_mouse[1] = { 0x04 };
    memset(resp, 0, sizeof(resp));
    if (query_cmd(dev, 0x11, cmd04_mouse, 1, resp, sizeof(resp))) {
        uint8_t vlen = resp[0];
        if (vlen > 0 && vlen < 30) {
            memcpy(status->mouse_fw, &resp[1], vlen);
            status->mouse_fw[vlen] = '\0';
        }
    }

    /* 3. Read 0x11 0x04 0xAA (receiver firmware version) */
    uint8_t cmd04_recv[2] = { 0x04, 0xAA };
    memset(resp, 0, sizeof(resp));
    if (query_cmd(dev, 0x11, cmd04_recv, 2, resp, sizeof(resp))) {
        uint8_t vlen = resp[0];
        if (vlen > 0 && vlen < 30) {
            memcpy(status->receiver_fw, &resp[1], vlen);
            status->receiver_fw[vlen] = '\0';
        }
    }

    return true;
}

bool mchose_read_config(MchoseDevice *dev, MchoseConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));

    uint8_t cmd67[1] = { 0x67 };
    uint8_t r[64] = {0};
    if (!query_cmd(dev, 0x12, cmd67, 1, r, sizeof(r))) {
        return false;
    }

    /* Parse ost structure from purify.js (binary-parser endianness("little"), LSB-first bitfields):
     * 0: uint8 profileIndex
     * 1: bit4 gDpiIndex (low nibble, bits 0..3), bit4 gRateIndex (high nibble, bits 4..7)
     * 2: bit4 usbDpiIndex (low nibble, bits 0..3), bit4 usbRateIndex (high nibble, bits 4..7)
     * 3: uint8 reserved
     * 4..15: uint16le dpi0..dpi5
     * 16: uint8 dpiSum
     * 17: uint8 sensor
     * 18: uint8 keyDebounce
     * 19: uint8 sleep
     * 20..43: 6 buttons x 4 bytes (byte0: low nibble=buttonType, high nibble=buttonIndex; bytes 1..3: 24-bit big-endian value)
     * 44..48: reserved1..5
     * 49: uint8 rotateVal
     * 50: uint8 val (0 = independent X/Y active, 255 = same X/Y)
     * 51..62: uint16le dpiVal0..dpiVal5
     */
    cfg->profile_index  = r[0];
    cfg->g_dpi_index    = r[1] & 0x0F;
    cfg->g_rate_index   = (r[1] >> 4) & 0x0F;
    cfg->usb_dpi_index  = r[2] & 0x0F;
    cfg->usb_rate_index = (r[2] >> 4) & 0x0F;

    for (int i = 0; i < 6; i++) {
        cfg->dpi[i] = (uint16_t)(r[4 + i * 2] | (r[4 + i * 2 + 1] << 8));
        if (cfg->dpi[i] < 50 || cfg->dpi[i] > 42000) {
            const uint16_t defaults[6] = { 400, 800, 1600, 3200, 6400, 12800 };
            cfg->dpi[i] = defaults[i];
        }
    }

    cfg->dpi_sum = r[16];
    if (cfg->dpi_sum < 1 || cfg->dpi_sum > 6) cfg->dpi_sum = 6;

    cfg->sensor_raw = r[17];
    /* Sensor bits:
     * bit1..0 (re = bit0 + bit1):
     *   "00" (0) -> 0.7mm (lod = 0)
     *   "10" (1) -> 1mm   (lod = 1)
     *   "01" (2) -> 2mm   (lod = 2)
     * bit2: ripple
     * bit3: line (angle snap)
     * bit4: motionSync
     * bit6..7: gameMode (0 = Normal, bit7=1 & bit6=0 => 1 (Esports), bit7=1 & bit6=1 => 2 (20K FPS))
     */
    uint8_t b0 = (cfg->sensor_raw >> 0) & 1;
    uint8_t b1 = (cfg->sensor_raw >> 1) & 1;
    if (b0 == 0 && b1 == 0) cfg->lod = 0;      /* 0.7 mm */
    else if (b0 == 1 && b1 == 0) cfg->lod = 1; /* 1.0 mm */
    else cfg->lod = 2;                         /* 2.0 mm */

    cfg->ripple      = ((cfg->sensor_raw >> 2) & 1) != 0;
    cfg->angle_snap  = ((cfg->sensor_raw >> 3) & 1) != 0;
    cfg->motion_sync = ((cfg->sensor_raw >> 4) & 1) != 0;

    uint8_t b6 = (cfg->sensor_raw >> 6) & 1;
    uint8_t b7 = (cfg->sensor_raw >> 7) & 1;
    if (!b7) cfg->game_mode = 0;
    else if (!b6) cfg->game_mode = 1;
    else cfg->game_mode = 2;

    cfg->key_debounce = r[18];
    cfg->sleep_time   = r[19];

    for (int i = 0; i < 6; i++) {
        int off = 20 + i * 4;
        cfg->button_type[i]  = r[off] & 0x0F;
        cfg->button_index[i] = (r[off] >> 4) & 0x0F;
        cfg->button_value[i] = ((uint32_t)r[off + 1] << 16) | ((uint32_t)r[off + 2] << 8) | r[off + 3];
    }

    cfg->rotate_val = (int8_t)r[49];
    cfg->independent_xy = false;

    for (int i = 0; i < 6; i++) {
        int off = 51 + i * 2;
        cfg->dpi_y[i] = (uint16_t)(r[off] | (r[off + 1] << 8));
        if (cfg->dpi_y[i] < 50 || cfg->dpi_y[i] > 42000) {
            cfg->dpi_y[i] = cfg->dpi[i];
        }
        if (cfg->dpi_y[i] != cfg->dpi[i]) {
            cfg->independent_xy = true;
        }
    }

    /* Send 0x11 0x02 (game: 0) as the official web app does after reading config */
    uint8_t cmd02[2] = { 0x02, 0x00 };
    send_cmd(dev, 0x11, cmd02, 2);
    wait_for_e5_or_delay(dev->fd, 0x02, 120);

    return true;
}

bool mchose_set_dpi(MchoseDevice *dev, const MchoseConfig *cfg) {
    /* 0x12 0x40 (Zst):
     * 0: command (0x40 = 64)
     * 1: usbDpiIndex
     * 2: gDpiIndex
     * 3: reserved (0)
     * 4..15: dpi0..dpi5 (uint16le)
     * 16: sum (dpi_sum)
     * 17: diff (255)
     * 18..29: dpiVal0..dpiVal5 (uint16le)
     */
    uint8_t p[30];
    memset(p, 0, sizeof(p));
    p[0] = 0x40;
    p[1] = cfg->usb_dpi_index;
    p[2] = cfg->g_dpi_index;
    p[3] = 0x00;
    for (int i = 0; i < 6; i++) {
        p[4 + i * 2]     = cfg->dpi[i] & 0xFF;
        p[4 + i * 2 + 1] = (cfg->dpi[i] >> 8) & 0xFF;
    }
    p[16] = cfg->dpi_sum;
    p[17] = 0xFF;
    for (int i = 0; i < 6; i++) {
        uint16_t vy = cfg->independent_xy ? cfg->dpi_y[i] : cfg->dpi[i];
        p[18 + i * 2]     = vy & 0xFF;
        p[18 + i * 2 + 1] = (vy >> 8) & 0xFF;
    }

    if (!send_cmd(dev, 0x12, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x40, 120);
    return true;
}

bool mchose_set_polling_rate(MchoseDevice *dev, uint8_t usb_rate_idx, uint8_t g_rate_idx, bool is_wireless) {
    /* 0x11 0x41 (Mst):
     * 0: command (0x41 = 65)
     * 1: usbRate
     * 2: freeRate
     */
    uint8_t p[3];
    p[0] = 0x41;
    p[1] = is_wireless ? 0 : usb_rate_idx;
    p[2] = is_wireless ? g_rate_idx : 0;

    if (!send_cmd(dev, 0x11, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x41, 120);
    return true;
}

bool mchose_set_sensor(MchoseDevice *dev, const MchoseConfig *cfg, bool update_angle) {
    /* 0x11 0x42 (Sst):
     * 0: command (0x42 = 66)
     * 1: lod (0 = 0.7mm, 1 = 1mm, 2 = 2mm)
     * 2: ripple (1 = ON, 2 = OFF, 0 = unchanged)
     * 3: line (1 = ON, 2 = OFF, 0 = unchanged)
     * 4: motionSync (1 = ON, 2 = OFF, 0 = unchanged)
     * 5: reserved (0)
     * 6: reserved2 (0)
     * 7: gameMode (1 = Mode 1 Normal, 2 = Mode 2 Esports, 3 = Mode 3 20K FPS)
     * 8: rotateOpen (1 if updating angle, 0 otherwise)
     * 9: rotateVal (uint8 two's complement of angle/4)
     */
    uint8_t p[10];
    memset(p, 0, sizeof(p));
    p[0] = 0x42;
    p[1] = cfg->lod;
    p[2] = cfg->ripple ? 1 : 2;
    p[3] = cfg->angle_snap ? 1 : 2;
    p[4] = cfg->motion_sync ? 1 : 2;
    p[5] = 0;
    p[6] = 0;
    p[7] = cfg->game_mode + 1;
    p[8] = update_angle ? 1 : 0;
    p[9] = (uint8_t)cfg->rotate_val;

    if (!send_cmd(dev, 0x11, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x42, 120);
    return true;
}

bool mchose_set_debounce(MchoseDevice *dev, uint8_t debounce_ms) {
    /* 0x11 0x43 (Nst):
     * 0: command (0x43 = 67)
     * 1: time (ms)
     */
    uint8_t p[2] = { 0x43, debounce_ms };
    if (!send_cmd(dev, 0x11, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x43, 120);
    return true;
}

bool mchose_set_sleep(MchoseDevice *dev, uint8_t sleep_code) {
    /* 0x11 0x0A (Vst):
     * 0: command (0x0A = 10)
     * 1: sleepStatus (sleep_code ? 1 : 0)
     * 2: sleep (sleep_code)
     */
    uint8_t p[3] = { 0x0A, (uint8_t)(sleep_code ? 1 : 0), sleep_code };
    if (!send_cmd(dev, 0x11, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x0A, 120);
    return true;
}

bool mchose_set_button(MchoseDevice *dev, uint8_t btn_idx, uint8_t btn_type, uint32_t btn_value) {
    /* 0x12 0x52 (xst):
     * 0: command (0x52 = 82)
     * 1: buttonIndex (0..4)
     * 2: reserved (0)
     * 3: buttonType
     * 4..6: buttonValue (uint24 big-endian)
     */
    uint8_t p[7];
    p[0] = 0x52;
    p[1] = btn_idx;
    p[2] = 0x00;
    p[3] = btn_type;
    p[4] = (btn_value >> 16) & 0xFF;
    p[5] = (btn_value >> 8) & 0xFF;
    p[6] = btn_value & 0xFF;

    if (!send_cmd(dev, 0x12, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x52, 120);
    return true;
}

bool mchose_set_profile(MchoseDevice *dev, uint8_t profile_idx) {
    /* 0x11 0x58 (kst):
     * 0: command (0x58 = 88)
     * 1: profileIndex (0..2)
     */
    uint8_t p[2] = { 0x58, profile_idx };
    if (!send_cmd(dev, 0x11, p, sizeof(p))) return false;
    wait_for_e5_or_delay(dev->fd, 0x58, 150);
    return true;
}

bool mchose_factory_reset(MchoseDevice *dev) {
    /* 0x11 0x0B (Wst):
     * 0: command (0x0B = 11)
     * 1..2: data = 43520 (0xAA00 big-endian -> [0xAA, 0x00])
     */
    uint8_t p[3] = { 0x0B, 0xAA, 0x00 };
    if (!send_cmd(dev, 0x11, p, sizeof(p))) return false;
    sleep_ms(300);
    return true;
}

static bool get_local_config_path(char *out_path, size_t max_len) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) home = "/home/junior";
    char dir1[384], dir2[420];
    snprintf(dir1, sizeof(dir1), "%.300s/.config", home);
    mkdir(dir1, 0755);
    snprintf(dir2, sizeof(dir2), "%.300s/.config/mchose-a7", home);
    mkdir(dir2, 0755);
    snprintf(out_path, max_len, "%.420s/config.ini", dir2);
    return true;
}

bool mchose_save_local_config(const MchoseConfig *cfg) {
    char path[512];
    if (!get_local_config_path(path, sizeof(path))) return false;
    FILE *f = fopen(path, "w");
    if (!f) return false;

    fprintf(f, "profile_index=%u\n", cfg->profile_index);
    fprintf(f, "usb_dpi_index=%u\n", cfg->usb_dpi_index);
    fprintf(f, "g_dpi_index=%u\n", cfg->g_dpi_index);
    fprintf(f, "usb_rate_index=%u\n", cfg->usb_rate_index);
    fprintf(f, "g_rate_index=%u\n", cfg->g_rate_index);
    fprintf(f, "dpi_sum=%u\n", cfg->dpi_sum);
    fprintf(f, "independent_xy=%d\n", cfg->independent_xy ? 1 : 0);
    for (int i = 0; i < 6; i++) {
        fprintf(f, "dpi_%d=%u\n", i, cfg->dpi[i]);
        fprintf(f, "dpi_y_%d=%u\n", i, cfg->dpi_y[i]);
    }
    fprintf(f, "lod=%u\n", cfg->lod);
    fprintf(f, "ripple=%d\n", cfg->ripple ? 1 : 0);
    fprintf(f, "angle_snap=%d\n", cfg->angle_snap ? 1 : 0);
    fprintf(f, "motion_sync=%d\n", cfg->motion_sync ? 1 : 0);
    fprintf(f, "game_mode=%u\n", cfg->game_mode);
    fprintf(f, "key_debounce=%u\n", cfg->key_debounce);
    fprintf(f, "sleep_time=%u\n", cfg->sleep_time);
    fprintf(f, "rotate_val=%d\n", (int)cfg->rotate_val);

    fclose(f);
    return true;
}

bool mchose_load_local_config(MchoseConfig *cfg) {
    char path[512];
    if (!get_local_config_path(path, sizeof(path))) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char key[64];
        int val = 0;
        if (sscanf(line, "%63[^=]=%d", key, &val) == 2) {
            if (strcmp(key, "profile_index") == 0) cfg->profile_index = (uint8_t)val;
            else if (strcmp(key, "usb_dpi_index") == 0) cfg->usb_dpi_index = (uint8_t)val;
            else if (strcmp(key, "g_dpi_index") == 0) cfg->g_dpi_index = (uint8_t)val;
            else if (strcmp(key, "usb_rate_index") == 0) cfg->usb_rate_index = (uint8_t)val;
            else if (strcmp(key, "g_rate_index") == 0) cfg->g_rate_index = (uint8_t)val;
            else if (strcmp(key, "dpi_sum") == 0) cfg->dpi_sum = (uint8_t)val;
            else if (strcmp(key, "independent_xy") == 0) cfg->independent_xy = (val != 0);
            else if (strncmp(key, "dpi_y_", 6) == 0) {
                int idx = atoi(key + 6);
                if (idx >= 0 && idx < 6) cfg->dpi_y[idx] = (uint16_t)val;
            } else if (strncmp(key, "dpi_", 4) == 0) {
                int idx = atoi(key + 4);
                if (idx >= 0 && idx < 6) cfg->dpi[idx] = (uint16_t)val;
            } else if (strcmp(key, "lod") == 0) cfg->lod = (uint8_t)val;
            else if (strcmp(key, "ripple") == 0) cfg->ripple = (val != 0);
            else if (strcmp(key, "angle_snap") == 0) cfg->angle_snap = (val != 0);
            else if (strcmp(key, "motion_sync") == 0) cfg->motion_sync = (val != 0);
            else if (strcmp(key, "game_mode") == 0) cfg->game_mode = (uint8_t)val;
            else if (strcmp(key, "key_debounce") == 0) cfg->key_debounce = (uint8_t)val;
            else if (strcmp(key, "sleep_time") == 0) cfg->sleep_time = (uint8_t)val;
            else if (strcmp(key, "rotate_val") == 0) cfg->rotate_val = (int8_t)val;
        }
    }

    fclose(f);
    return true;
}

bool mchose_apply_full_config(MchoseDevice *dev, const MchoseConfig *cfg, bool is_wireless) {
    if (cfg->profile_index <= 2) {
        mchose_set_profile(dev, cfg->profile_index);
    }
    bool ok1 = mchose_set_polling_rate(dev, cfg->usb_rate_index, cfg->g_rate_index, is_wireless);
    bool ok2 = mchose_set_dpi(dev, cfg);
    bool ok3 = mchose_set_sensor(dev, cfg, true);
    bool ok4 = mchose_set_debounce(dev, cfg->key_debounce);
    bool ok5 = mchose_set_sleep(dev, cfg->sleep_time);
    return ok1 && ok2 && ok3 && ok4 && ok5;
}

#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mchose_hid.h"
#include "rapoo_hid.h"
#include "rapoo_ui.h"

typedef struct {
    const char *label;
    uint8_t type;
    uint32_t value;
} ButtonPreset;

static const ButtonPreset BUTTON_PRESETS[] = {
    { "Clique Esquerdo (Padrão)",           1,  0x010000 },
    { "Clique Direito",                     1,  0x020000 },
    { "Clique do Meio (Scroll)",            1,  0x040000 },
    { "Avançar (Forward)",                  1,  0x100000 },
    { "Voltar (Back)",                      1,  0x080000 },
    { "Scroll para Cima",                   1,  0x000200 },
    { "Scroll para Baixo",                  1,  0x00FE00 },
    { "Alternar Ciclo de DPI",              5,  0x010000 },
    { "DPI +",                              5,  0x020000 },
    { "DPI -",                              5,  0x030000 },
    { "Mídia: Volume +",                    3,  0xE90000 },
    { "Mídia: Volume -",                    3,  0xEA0000 },
    { "Mídia: Mudo (Mute)",                 3,  0xE20000 },
    { "Mídia: Play / Pause",                3,  0xCD0000 },
    { "Mídia: Próxima Faixa",               3,  0xB50000 },
    { "Mídia: Faixa Anterior",              3,  0xB60000 },
    { "Atalho: Copiar (Ctrl+C)",            8,  0x070106 },
    { "Atalho: Colar (Ctrl+V)",             8,  0x070119 },
    { "Atalho: Recortar (Ctrl+X)",          8,  0x07011B },
    { "Atalho: Desfazer (Ctrl+Z)",          2,  0x011D00 },
    { "Atalho: Selecionar Tudo (Ctrl+A)",   2,  0x010400 },
    { "Atalho: Alt + Tab",                  2,  0x042B00 },
    { "Atalho: Mostrar Desktop (Super+D)",  2,  0x080700 },
    { "Tecla: Enter",                       2,  0x002800 },
    { "Tecla: Espaço",                      2,  0x002C00 },
    { "Tecla: Esc",                         2,  0x002900 },
    { "Tecla: Backspace",                   2,  0x002A00 },
    { "Tecla: Delete",                      2,  0x004C00 },
    { "Alternar Perfil Onboard",            10, 0x040000 },
    { "Desativar Botão (Disable)",          9,  0xFFFFFF }
};
#define NUM_BUTTON_PRESETS (sizeof(BUTTON_PRESETS) / sizeof(BUTTON_PRESETS[0]))

static const char *STAGE_COLORS[6] = {
    "#7C5DFA", /* Estágio 1: Violeta */
    "#A78BFA", /* Estágio 2: Lavanda */
    "#6366F1", /* Estágio 3: Índigo Suave */
    "#7B9CE8", /* Estágio 4: Azul Gelo */
    "#C084FC", /* Estágio 5: Lilás */
    "#D47A9E"  /* Estágio 6: Rosa Malva */
};

static const int POLLING_RATES[6] = { 125, 500, 1000, 2000, 4000, 8000 };

typedef struct {
    MchoseDevice dev;
    MchoseStatus status;
    MchoseConfig cfg;
    bool connected;
    bool updating_ui;
    guint dpi_save_timer;
    guint perf_save_timer;

    GtkWidget *window;
    GtkWidget *main_stack;
    GtkWidget *home_perm_banner;
    GtkWidget *home_mchose_conn;
    GtkWidget *home_mchose_bat;
    GtkWidget *home_mchose_sub;
    GtkWidget *home_rapoo_conn;
    GtkWidget *home_rapoo_bat;
    GtkWidget *home_rapoo_sub;

    GtkWidget *perm_banner;
    GtkWidget *lbl_device_name;
    GtkWidget *lbl_conn_mode;
    GtkWidget *lbl_battery;
    GtkWidget *lbl_fw;
    GtkWidget *lbl_status_msg;
    GtkWidget *stack;
    GtkWidget *nav_btn[4];

    /* Profile buttons */
    GtkWidget *btn_profile[3];

    /* DPI widgets */
    GtkWidget *btn_dpi_count[6];
    GtkWidget *sw_indep_xy;
    GtkWidget *btn_dpi_select[6];
    GtkWidget *scale_dpi_x[6];
    GtkWidget *spin_dpi_x[6];
    GtkWidget *scale_dpi_y[6];
    GtkWidget *spin_dpi_y[6];
    GtkWidget *box_dpi_row[6];
    GtkWidget *box_dpi_y[6];

    /* Performance & Sensor widgets */
    GtkWidget *btn_rate[6];
    GtkWidget *btn_lod[3];
    GtkWidget *btn_gamemode[3];
    GtkWidget *sw_motion_sync;
    GtkWidget *sw_angle_snap;
    GtkWidget *sw_ripple;
    GtkWidget *scale_debounce;
    GtkWidget *scale_angle;
    GtkWidget *lbl_angle_val;
    GtkWidget *cmb_sleep;

    /* Battery notification monitor */
    guint battery_timer;
    gint64 last_mchose_notify_us;
    gint64 last_rapoo_notify_us;

    /* Button mapping widgets */
    GtkWidget *cmb_btn_map[5];

    /* Polling Rate (Hz) tester widgets & state */
    GtkWidget *lbl_hz_current;
    GtkWidget *lbl_hz_peak;
    GtkWidget *lbl_hz_avg;
    GtkWidget *lbl_hz_interval;
    GtkWidget *hz_drawing_area;
    gint64 hz_timestamps[16384];
    int hz_ts_head;
    int hz_ts_count;
    int hz_current;
    int hz_peak;
    double hz_sum;
    int hz_samples;
    int hz_history[80];
    int hz_hist_idx;
    double hz_trail_x[24];
    double hz_trail_y[24];
    int hz_trail_count;
    guint hz_timer;
} AppState;

static AppState g_app;

static const char *MINIMAL_CSS =
    "window { background-color: #f6f5fb; color: #231c35; font-family: 'Inter', 'Ubuntu', 'Cantarell', system-ui, sans-serif; }\n"
    ".top-bar { background-color: #ffffff; border-bottom: 1px solid #e7e2f4; padding: 14px 24px; }\n"
    ".app-title { font-size: 16px; font-weight: 800; color: #231c35; letter-spacing: 0.2px; }\n"
    ".app-subtitle { font-size: 11px; color: #766d8f; }\n"
    ".nav-bar { background-color: #ffffff; border-bottom: 1px solid #e7e2f4; padding: 0 24px; }\n"
    ".nav-tab { background: transparent; color: #766d8f; border: none; border-bottom: 2px solid transparent; border-radius: 0; padding: 12px 18px; font-size: 13px; font-weight: 600; box-shadow: none; }\n"
    ".nav-tab:hover { color: #3d2e68; background-color: #f6f3fd; }\n"
    ".nav-tab-active { background: transparent; color: #6d4ce8; border: none; border-bottom: 2px solid #7c5dfa; border-radius: 0; padding: 12px 18px; font-size: 13px; font-weight: 700; box-shadow: none; }\n"
    ".badge-conn { background-color: #f4f1fc; color: #5b43b6; border: 1px solid #e0d8f8; border-radius: 999px; padding: 4px 12px; font-size: 11px; font-weight: 600; }\n"
    ".badge-bat { background-color: #ede8fc; color: #6344d4; border: 1px solid #d7cdf6; border-radius: 999px; padding: 4px 12px; font-size: 11px; font-weight: 700; }\n"
    ".banner-warn { background-color: #fef9ef; color: #8c5a18; border: 1px solid #f2deb3; border-radius: 12px; padding: 12px 16px; }\n"
    ".card { background-color: #ffffff; border: 1px solid #e8e3f5; border-radius: 14px; padding: 18px 20px; box-shadow: 0 2px 8px rgba(92, 68, 173, 0.04); }\n"
    ".card-active { background-color: #f3effd; border: 1px solid #a78bfa; border-radius: 12px; padding: 14px 18px; }\n"
    ".card-row { background-color: #fbfafe; border: 1px solid #ece7f7; border-radius: 10px; padding: 12px 16px; }\n"
    ".section-title { font-size: 14px; font-weight: 700; color: #231c35; }\n"
    ".section-desc { font-size: 12px; color: #766d8f; }\n"
    ".btn-ghost { background-color: #f5f2fc; color: #4c416b; border: 1px solid #e3dcf5; border-radius: 9px; padding: 6px 12px; font-size: 12px; font-weight: 600; box-shadow: none; }\n"
    ".btn-ghost:hover { background-color: #ebe4fa; color: #2b2048; border-color: #d3c6f2; }\n"
    ".btn-pill-active { background: #7c5dfa; color: #ffffff; border: 1px solid #6d4ce8; border-radius: 9px; padding: 6px 12px; font-size: 12px; font-weight: 700; box-shadow: 0 2px 6px rgba(124, 93, 250, 0.25); }\n"
    ".btn-primary { background: #7c5dfa; color: #ffffff; border: 1px solid #6d4ce8; border-radius: 9px; padding: 7px 14px; font-size: 12px; font-weight: 700; box-shadow: 0 2px 6px rgba(124, 93, 250, 0.22); }\n"
    ".btn-primary:hover { background: #6b4ae8; }\n"
    ".btn-danger { background-color: #fdf2f5; color: #b83b5e; border: 1px solid #f3cad6; border-radius: 9px; padding: 7px 14px; font-size: 12px; font-weight: 600; box-shadow: none; }\n"
    ".btn-danger:hover { background-color: #fae3e9; color: #962848; border-color: #eab2c3; }\n"
    "scale trough { background-color: #e6e0f5; border-radius: 999px; min-height: 6px; border: none; }\n"
    "scale highlight { background-color: #7c5dfa; border-radius: 999px; border: none; }\n"
    "scale slider { background-color: #ffffff; border: 2px solid #7c5dfa; min-width: 15px; min-height: 15px; border-radius: 999px; box-shadow: 0 1px 4px rgba(92, 68, 173, 0.22); }\n"
    "scale value { color: #5b43b6; font-weight: 600; font-size: 12px; }\n"
    "switch { background-color: #e2dcf2; border: 1px solid #d3c9eb; border-radius: 999px; color: transparent; }\n"
    "switch:checked { background-color: #7c5dfa; border: 1px solid #6d4ce8; }\n"
    "switch slider { background-color: #ffffff; border-radius: 999px; box-shadow: 0 1px 3px rgba(35, 28, 53, 0.18); }\n"
    "spinbutton, combobox button, entry { background-color: #ffffff; color: #231c35; border: 1px solid #dcd4f0; border-radius: 8px; padding: 4px 8px; font-size: 12px; box-shadow: none; }\n"
    "spinbutton:focus, entry:focus { border-color: #7c5dfa; }\n"
    "combobox button:hover { background-color: #f8f6fd; border-color: #c8bce9; }\n"
    ".hz-value { font-size: 26px; font-weight: 800; color: #6d4ce8; }\n"
    ".hz-value-sub { font-size: 20px; font-weight: 700; color: #231c35; }\n"
    ".hz-label { font-size: 11px; font-weight: 600; color: #766d8f; }\n"
    ".footer-bar { background-color: #ffffff; border-top: 1px solid #e7e2f4; padding: 8px 24px; font-size: 11px; color: #766d8f; }\n"
    ".device-card { background-color: #ffffff; border: 1px solid #e3ddf4; border-radius: 18px; padding: 22px; box-shadow: 0 4px 14px rgba(35, 28, 53, 0.05); }\n"
    ".device-card-title { font-size: 17px; font-weight: 800; color: #1b2238; }\n"
    ".rapoo-nav-active { background: transparent; color: #1e66f5; border: none; border-bottom: 2px solid #1e66f5; border-radius: 0; padding: 12px 18px; font-size: 13px; font-weight: 700; box-shadow: none; }\n"
    ".rapoo-pill-active { background: #1e66f5; color: #ffffff; border: 1px solid #1554d6; border-radius: 9px; padding: 6px 14px; font-size: 12px; font-weight: 700; box-shadow: 0 2px 8px rgba(30, 102, 245, 0.25); }\n"
    ".rapoo-pill-active:hover { background: #1657da; }\n"
    ".rapoo-badge { background-color: #e8f0fe; color: #1554d6; border: 1px solid #c9ddfc; border-radius: 999px; padding: 4px 12px; font-size: 11px; font-weight: 700; }\n"
    ".rapoo-slot { background-color: #f3f5f9; color: #1f2937; border: 1px solid #e2e8f0; border-radius: 10px; padding: 8px 12px; box-shadow: none; }\n"
    ".rapoo-slot:hover { background-color: #e8eefb; border-color: #bfd3f9; }\n"
    ".rapoo-slot-selected { background-color: #1e66f5; color: #ffffff; border: 1px solid #1554d6; border-radius: 10px; padding: 8px 12px; box-shadow: 0 2px 8px rgba(30, 102, 245, 0.28); }\n"
    ".rapoo-slot-title { font-size: 12px; font-weight: 700; }\n"
    ".rapoo-slot-sub { font-size: 10px; opacity: 0.85; }\n"
    ".rapoo-chip { background-color: #f4f7fc; color: #273244; border: 1px solid #e2e8f2; border-radius: 8px; padding: 6px 11px; font-size: 12px; font-weight: 600; box-shadow: none; }\n"
    ".rapoo-chip:hover { background-color: #e3ecfd; border-color: #93b8fa; color: #1554d6; }\n"
    ".rapoo-subtab { background: transparent; color: #64748b; border: none; border-bottom: 2px solid transparent; border-radius: 0; padding: 4px 10px; font-size: 12px; font-weight: 600; box-shadow: none; }\n"
    ".rapoo-subtab-active { background: transparent; color: #1e66f5; border: none; border-bottom: 2px solid #1e66f5; border-radius: 0; padding: 4px 10px; font-size: 12px; font-weight: 700; box-shadow: none; }\n";

static void set_status_msg(const char *msg) {
    if (g_app.lbl_status_msg) {
        gtk_label_set_text(GTK_LABEL(g_app.lbl_status_msg), msg);
    }
}

static void update_homepage_cards(void) {
    if (!g_app.home_mchose_conn) return;

    if (!g_app.connected) {
        gtk_label_set_text(GTK_LABEL(g_app.home_mchose_conn),
                           g_app.dev.permission_denied ? "Sem permissão USB" : "Desconectado");
        gtk_label_set_text(GTK_LABEL(g_app.home_mchose_bat), "--%");
        gtk_label_set_text(GTK_LABEL(g_app.home_mchose_sub), "Sensor PAW3950 • Até 42000 DPI • 8K Hz");
    } else {
        bool is_wireless = (g_app.status.connect_mode != 0);
        gtk_label_set_text(GTK_LABEL(g_app.home_mchose_conn), is_wireless ? "2.4G Wireless" : "USB Com Fio");
        char bbuf[48];
        snprintf(bbuf, sizeof(bbuf), "%s%u%%",
                 g_app.status.charge_status ? "⚡ " : "🔋 ",
                 g_app.status.battery_level);
        gtk_label_set_text(GTK_LABEL(g_app.home_mchose_bat), bbuf);
        uint8_t stage = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
        uint8_t ridx = is_wireless ? g_app.cfg.g_rate_index : g_app.cfg.usb_rate_index;
        char sbuf[128];
        snprintf(sbuf, sizeof(sbuf), "%u DPI  •  %d Hz  •  FW v%s",
                 g_app.cfg.dpi[stage <= 5 ? stage : 0],
                 POLLING_RATES[ridx <= 5 ? ridx : 2],
                 g_app.status.mouse_fw[0] ? g_app.status.mouse_fw : "--");
        gtk_label_set_text(GTK_LABEL(g_app.home_mchose_sub), sbuf);
    }

    char rconn[64], rbat[48], rsub[128];
    rapoo_ui_get_summary(rconn, sizeof(rconn), rbat, sizeof(rbat), rsub, sizeof(rsub));
    gtk_label_set_text(GTK_LABEL(g_app.home_rapoo_conn), rconn);
    gtk_label_set_text(GTK_LABEL(g_app.home_rapoo_bat), rbat);
    gtk_label_set_text(GTK_LABEL(g_app.home_rapoo_sub), rsub);

    if (g_app.home_perm_banner) {
        gtk_widget_set_visible(g_app.home_perm_banner,
                               g_app.dev.permission_denied || rapoo_ui_has_permission_denied());
    }
}

static void populate_ui_from_state(void);

static void send_low_battery_notify(const char *device_name, uint8_t pct) {
    char title[128], body[192];
    snprintf(title, sizeof(title), "Bateria Baixa — %s", device_name);
    snprintf(body, sizeof(body), "A bateria está em %u%%. Conecte o mouse para carregar.", pct);
    const char *argv[8] = {
        "notify-send", "-u", "critical", "-i", "battery-low", title, body, NULL
    };
    g_spawn_async(NULL, (gchar **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void check_low_battery_notifications(void) {
    const gint64 cooldown_us = (gint64)15 * 60 * 1000000; /* 15 minutos */
    gint64 now = g_get_monotonic_time();

    if (g_app.connected) {
        bool charging = (g_app.status.charge_status != 0);
        uint8_t lvl = g_app.status.battery_level;
        if (charging || lvl > 25) {
            g_app.last_mchose_notify_us = 0;
        } else if (lvl > 0 && lvl <= 20) {
            if (g_app.last_mchose_notify_us == 0 || (now - g_app.last_mchose_notify_us) >= cooldown_us) {
                send_low_battery_notify("MCHOSE A7 V2 Ultra", lvl);
                g_app.last_mchose_notify_us = now;
            }
        }
    }

    uint8_t r_lvl = 0;
    bool r_chg = false;
    if (rapoo_ui_get_battery(&r_lvl, &r_chg)) {
        if (r_chg || r_lvl > 25) {
            g_app.last_rapoo_notify_us = 0;
        } else if (r_lvl > 0 && r_lvl <= 20) {
            if (g_app.last_rapoo_notify_us == 0 || (now - g_app.last_rapoo_notify_us) >= cooldown_us) {
                send_low_battery_notify("Rapoo MT760 Mini", r_lvl);
                g_app.last_rapoo_notify_us = now;
            }
        }
    }
}

static gboolean on_battery_poll_tick(gpointer user_data) {
    (void)user_data;
    if (g_app.connected) {
        if (mchose_read_status(&g_app.dev, &g_app.status)) {
            populate_ui_from_state();
        }
    }
    rapoo_ui_refresh();
    update_homepage_cards();
    check_low_battery_notifications();
    return G_SOURCE_CONTINUE;
}

static void on_rapoo_state_changed_cb(gpointer data) {
    (void)data;
    update_homepage_cards();
    check_low_battery_notifications();
}

static void set_pill_active(GtkWidget *btn, bool active) {
    GtkStyleContext *ctx = gtk_widget_get_style_context(btn);
    if (active) {
        gtk_style_context_remove_class(ctx, "btn-ghost");
        gtk_style_context_add_class(ctx, "btn-pill-active");
    } else {
        gtk_style_context_remove_class(ctx, "btn-pill-active");
        gtk_style_context_add_class(ctx, "btn-ghost");
    }
}

static void set_row_active(GtkWidget *row, bool active) {
    GtkStyleContext *ctx = gtk_widget_get_style_context(row);
    if (active) {
        gtk_style_context_remove_class(ctx, "card-row");
        gtk_style_context_add_class(ctx, "card-active");
    } else {
        gtk_style_context_remove_class(ctx, "card-active");
        gtk_style_context_add_class(ctx, "card-row");
    }
}

static gboolean commit_dpi_debounced(gpointer user_data) {
    (void)user_data;
    g_app.dpi_save_timer = 0;
    if (!g_app.connected) return G_SOURCE_REMOVE;
    if (mchose_set_dpi(&g_app.dev, &g_app.cfg)) {
        mchose_save_local_config(&g_app.cfg);
        set_status_msg("✓ DPI salvo automaticamente no mouse e no sistema.");
    } else {
        set_status_msg(g_app.dev.last_error);
    }
    return G_SOURCE_REMOVE;
}

static void schedule_dpi_save(void) {
    if (g_app.dpi_save_timer) {
        g_source_remove(g_app.dpi_save_timer);
    }
    g_app.dpi_save_timer = g_timeout_add(300, commit_dpi_debounced, NULL);
}

static gboolean commit_perf_debounced(gpointer user_data) {
    (void)user_data;
    g_app.perf_save_timer = 0;
    if (!g_app.connected) return G_SOURCE_REMOVE;

    uint8_t deb = (uint8_t)gtk_range_get_value(GTK_RANGE(g_app.scale_debounce));
    int deg = (int)gtk_range_get_value(GTK_RANGE(g_app.scale_angle));
    int sleep_idx = gtk_combo_box_get_active(GTK_COMBO_BOX(g_app.cmb_sleep));
    if (sleep_idx < 0) sleep_idx = 3;

    g_app.cfg.key_debounce = deb;
    g_app.cfg.rotate_val   = (int8_t)(deg / 4);
    g_app.cfg.sleep_time   = (uint8_t)sleep_idx;

    bool ok1 = mchose_set_debounce(&g_app.dev, deb);
    bool ok2 = mchose_set_sleep(&g_app.dev, (uint8_t)sleep_idx);
    bool ok3 = mchose_set_sensor(&g_app.dev, &g_app.cfg, true);

    if (ok1 && ok2 && ok3) {
        mchose_save_local_config(&g_app.cfg);
        set_status_msg("✓ Configurações avançadas aplicadas automaticamente.");
    } else {
        set_status_msg(g_app.dev.last_error);
    }
    return G_SOURCE_REMOVE;
}

static void schedule_perf_save(void) {
    if (g_app.perf_save_timer) {
        g_source_remove(g_app.perf_save_timer);
    }
    g_app.perf_save_timer = g_timeout_add(350, commit_perf_debounced, NULL);
}

static void populate_ui_from_state(void) {
    g_app.updating_ui = true;

    if (!g_app.connected) {
        gtk_label_set_text(GTK_LABEL(g_app.lbl_device_name), "MCHOSE A7 V2 Ultra");
        gtk_label_set_text(GTK_LABEL(g_app.lbl_conn_mode), "Desconectado");
        gtk_label_set_text(GTK_LABEL(g_app.lbl_battery), "--%");
        gtk_label_set_text(GTK_LABEL(g_app.lbl_fw), "Verifique o receptor USB ou as permissões udev");
        gtk_widget_set_visible(g_app.perm_banner, g_app.dev.permission_denied);
        g_app.updating_ui = false;
        return;
    }

    gtk_widget_set_visible(g_app.perm_banner, false);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_device_name), "MCHOSE A7 V2 Ultra");

    bool is_wireless = (g_app.status.connect_mode != 0);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_conn_mode), is_wireless ? "2.4G Wireless" : "USB Com Fio");

    char bat_buf[64];
    snprintf(bat_buf, sizeof(bat_buf), "%s%u%%",
             g_app.status.charge_status ? "⚡ " : "🔋 ",
             g_app.status.battery_level);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_battery), bat_buf);

    char fw_buf[512];
    snprintf(fw_buf, sizeof(fw_buf), "Firmware Mouse v%s  •  Receptor v%s  •  %s",
             g_app.status.mouse_fw[0] ? g_app.status.mouse_fw : "5.44.2.4",
             g_app.status.receiver_fw[0] ? g_app.status.receiver_fw : "N/A",
             g_app.dev.hidraw_path);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_fw), fw_buf);

    /* Profiles */
    for (int i = 0; i < 3; i++) {
        set_pill_active(g_app.btn_profile[i], g_app.cfg.profile_index == i);
    }

    /* DPI Count pills */
    int sum = g_app.cfg.dpi_sum;
    if (sum < 1 || sum > 6) sum = 6;
    for (int i = 0; i < 6; i++) {
        set_pill_active(g_app.btn_dpi_count[i], (i + 1) == sum);
    }

    gtk_switch_set_active(GTK_SWITCH(g_app.sw_indep_xy), g_app.cfg.independent_xy);

    uint8_t active_stage = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
    if (active_stage >= sum) active_stage = 0;

    for (int i = 0; i < 6; i++) {
        bool is_active = (i == active_stage);
        set_row_active(g_app.box_dpi_row[i], is_active);
        set_pill_active(g_app.btn_dpi_select[i], is_active);
        gtk_button_set_label(GTK_BUTTON(g_app.btn_dpi_select[i]), is_active ? "Ativo" : "Usar");

        gtk_range_set_value(GTK_RANGE(g_app.scale_dpi_x[i]), g_app.cfg.dpi[i]);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_app.spin_dpi_x[i]), g_app.cfg.dpi[i]);
        gtk_range_set_value(GTK_RANGE(g_app.scale_dpi_y[i]), g_app.cfg.dpi_y[i]);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_app.spin_dpi_y[i]), g_app.cfg.dpi_y[i]);

        gtk_widget_set_visible(g_app.box_dpi_row[i], i < sum);
        gtk_widget_set_visible(g_app.box_dpi_y[i], g_app.cfg.independent_xy);
    }

    /* Polling Rate */
    uint8_t rate_idx = is_wireless ? g_app.cfg.g_rate_index : g_app.cfg.usb_rate_index;
    if (rate_idx > 5) rate_idx = 2;
    for (int i = 0; i < 6; i++) {
        set_pill_active(g_app.btn_rate[i], i == rate_idx);
    }

    /* LOD */
    for (int i = 0; i < 3; i++) {
        set_pill_active(g_app.btn_lod[i], i == g_app.cfg.lod);
    }

    /* Game Mode */
    for (int i = 0; i < 3; i++) {
        set_pill_active(g_app.btn_gamemode[i], i == g_app.cfg.game_mode);
    }

    /* Sensor Switches */
    gtk_switch_set_active(GTK_SWITCH(g_app.sw_motion_sync), g_app.cfg.motion_sync);
    gtk_switch_set_active(GTK_SWITCH(g_app.sw_angle_snap), g_app.cfg.angle_snap);
    gtk_switch_set_active(GTK_SWITCH(g_app.sw_ripple), g_app.cfg.ripple);

    /* Debounce, Angle, Sleep */
    gtk_range_set_value(GTK_RANGE(g_app.scale_debounce), g_app.cfg.key_debounce);
    int deg = g_app.cfg.rotate_val * 4;
    gtk_range_set_value(GTK_RANGE(g_app.scale_angle), deg);
    if (g_app.lbl_angle_val) {
        char abuf[24];
        snprintf(abuf, sizeof(abuf), "%d°", deg);
        gtk_label_set_text(GTK_LABEL(g_app.lbl_angle_val), abuf);
    }

    int sleep_idx = g_app.cfg.sleep_time;
    if (sleep_idx < 0 || sleep_idx > 6) sleep_idx = 3;
    gtk_combo_box_set_active(GTK_COMBO_BOX(g_app.cmb_sleep), sleep_idx);

    /* Buttons */
    const uint32_t default_vals[5] = { 0x010000, 0x040000, 0x020000, 0x100000, 0x080000 };
    for (int b = 0; b < 5; b++) {
        uint8_t t = g_app.cfg.button_type[b];
        uint32_t v = g_app.cfg.button_value[b];
        if (t == 0 && v == 0) {
            t = 1;
            v = default_vals[b];
        }
        int matched = 0;
        for (size_t p = 0; p < NUM_BUTTON_PRESETS; p++) {
            if (BUTTON_PRESETS[p].type == t && BUTTON_PRESETS[p].value == v) {
                matched = (int)p;
                break;
            }
        }
        gtk_combo_box_set_active(GTK_COMBO_BOX(g_app.cmb_btn_map[b]), matched);
    }

    g_app.updating_ui = false;
}

static void refresh_device_state(void) {
    mchose_close(&g_app.dev);
    if (!mchose_find_device(&g_app.dev)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
        update_homepage_cards();
        return;
    }

    if (!mchose_open(&g_app.dev)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
        update_homepage_cards();
        return;
    }

    if (!mchose_read_status(&g_app.dev, &g_app.status)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
        update_homepage_cards();
        return;
    }

    if (!mchose_read_config(&g_app.dev, &g_app.cfg)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
        update_homepage_cards();
        return;
    }

    /* Sincroniza automaticamente a configuração salva localmente caso tenha divergido */
    MchoseConfig saved = g_app.cfg;
    if (mchose_load_local_config(&saved)) {
        bool is_wireless = (g_app.status.connect_mode != 0);
        uint8_t cur_rate = is_wireless ? g_app.cfg.g_rate_index : g_app.cfg.usb_rate_index;
        uint8_t sav_rate = is_wireless ? saved.g_rate_index : saved.usb_rate_index;
        uint8_t cur_dpi_idx = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
        uint8_t sav_dpi_idx = is_wireless ? saved.g_dpi_index : saved.usb_dpi_index;

        if (cur_rate != sav_rate || cur_dpi_idx != sav_dpi_idx || g_app.cfg.dpi_sum != saved.dpi_sum) {
            mchose_apply_full_config(&g_app.dev, &saved, is_wireless);
            g_app.cfg = saved;
        }
    } else {
        mchose_save_local_config(&g_app.cfg);
    }

    g_app.connected = true;
    bool is_wireless = (g_app.status.connect_mode != 0);
    uint8_t active_stage = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
    uint8_t rate_idx = is_wireless ? g_app.cfg.g_rate_index : g_app.cfg.usb_rate_index;
    char msg[160];
    snprintf(msg, sizeof(msg), "✓ Sincronizado: %u DPI (Nível %u/%u)  •  %d Hz  •  Debounce %u ms",
             g_app.cfg.dpi[active_stage <= 5 ? active_stage : 0],
             active_stage + 1,
             g_app.cfg.dpi_sum,
             POLLING_RATES[rate_idx <= 5 ? rate_idx : 2],
             g_app.cfg.key_debounce);
    set_status_msg(msg);
    populate_ui_from_state();
    update_homepage_cards();
    check_low_battery_notifications();
}

static void on_nav_tab_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    int idx = GPOINTER_TO_INT(user_data);
    const char *pages[4] = { "dpi", "perf", "buttons", "hz" };
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.stack), pages[idx]);
    for (int i = 0; i < 4; i++) {
        GtkStyleContext *ctx = gtk_widget_get_style_context(g_app.nav_btn[i]);
        if (i == idx) {
            gtk_style_context_remove_class(ctx, "nav-tab");
            gtk_style_context_add_class(ctx, "nav-tab-active");
        } else {
            gtk_style_context_remove_class(ctx, "nav-tab-active");
            gtk_style_context_add_class(ctx, "nav-tab");
        }
    }
}

static void on_fix_permissions_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    set_status_msg("Solicitando permissão para instalar regra udev (/dev/hidraw)...");
    int rc = system("pkexec sh -c './install-udev.sh'");
    if (rc == 0) {
        refresh_device_state();
        rapoo_ui_refresh();
        update_homepage_cards();
    } else {
        set_status_msg("Permissão cancelada. Você também pode rodar: sudo ./install-udev.sh");
    }
}

static void on_fix_permissions_rapoo_cb(gpointer data) {
    (void)data;
    on_fix_permissions_clicked(NULL, NULL);
}

static void on_refresh_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    refresh_device_state();
}

static void on_profile_clicked(GtkButton *btn, gpointer user_data) {
    if (g_app.updating_ui || !g_app.connected) return;
    int idx = GPOINTER_TO_INT(user_data);
    (void)btn;
    if (mchose_set_profile(&g_app.dev, (uint8_t)idx)) {
        mchose_read_config(&g_app.dev, &g_app.cfg);
        mchose_save_local_config(&g_app.cfg);
        populate_ui_from_state();
        char msg[64];
        snprintf(msg, sizeof(msg), "✓ Perfil Onboard %d ativado.", idx + 1);
        set_status_msg(msg);
    } else {
        set_status_msg(g_app.dev.last_error);
    }
}

static void on_dpi_select_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    if (g_app.updating_ui || !g_app.connected) return;
    int stage = GPOINTER_TO_INT(user_data);
    g_app.cfg.usb_dpi_index = (uint8_t)stage;
    g_app.cfg.g_dpi_index   = (uint8_t)stage;

    for (int i = 0; i < 6; i++) {
        bool is_active = (i == stage);
        set_row_active(g_app.box_dpi_row[i], is_active);
        set_pill_active(g_app.btn_dpi_select[i], is_active);
        gtk_button_set_label(GTK_BUTTON(g_app.btn_dpi_select[i]), is_active ? "Ativo" : "Usar");
    }

    if (mchose_set_dpi(&g_app.dev, &g_app.cfg)) {
        mchose_save_local_config(&g_app.cfg);
        char msg[96];
        snprintf(msg, sizeof(msg), "✓ Nível %d ativado (%u DPI).", stage + 1, g_app.cfg.dpi[stage]);
        set_status_msg(msg);
    } else {
        set_status_msg(g_app.dev.last_error);
    }
}

static void on_dpi_count_pill_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    if (g_app.updating_ui) return;
    int count = GPOINTER_TO_INT(user_data);
    if (count < 1 || count > 6) count = 6;
    g_app.cfg.dpi_sum = (uint8_t)count;

    bool is_wireless = (g_app.status.connect_mode != 0);
    uint8_t active_stage = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
    if (active_stage >= count) {
        active_stage = (uint8_t)(count - 1);
        g_app.cfg.usb_dpi_index = active_stage;
        g_app.cfg.g_dpi_index   = active_stage;
    }

    populate_ui_from_state();
    if (g_app.connected && mchose_set_dpi(&g_app.dev, &g_app.cfg)) {
        mchose_save_local_config(&g_app.cfg);
        char msg[96];
        snprintf(msg, sizeof(msg), "✓ %d níveis de DPI ativos.", count);
        set_status_msg(msg);
    }
}

static void on_dpi_scale_x_changed(GtkRange *range, gpointer user_data) {
    if (g_app.updating_ui) return;
    int idx = GPOINTER_TO_INT(user_data);
    int val = ((int)gtk_range_get_value(range) + 25) / 50 * 50;
    if (val < 50) val = 50;
    if (val > 42000) val = 42000;
    g_app.updating_ui = true;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_app.spin_dpi_x[idx]), val);
    g_app.updating_ui = false;
    g_app.cfg.dpi[idx] = (uint16_t)val;
    if (!g_app.cfg.independent_xy) g_app.cfg.dpi_y[idx] = (uint16_t)val;
    schedule_dpi_save();
}

static void on_dpi_spin_x_changed(GtkSpinButton *spin, gpointer user_data) {
    if (g_app.updating_ui) return;
    int idx = GPOINTER_TO_INT(user_data);
    int val = gtk_spin_button_get_value_as_int(spin);
    val = ((val + 25) / 50) * 50;
    g_app.updating_ui = true;
    gtk_range_set_value(GTK_RANGE(g_app.scale_dpi_x[idx]), val);
    g_app.updating_ui = false;
    g_app.cfg.dpi[idx] = (uint16_t)val;
    if (!g_app.cfg.independent_xy) g_app.cfg.dpi_y[idx] = (uint16_t)val;
    schedule_dpi_save();
}

static void on_dpi_scale_y_changed(GtkRange *range, gpointer user_data) {
    if (g_app.updating_ui) return;
    int idx = GPOINTER_TO_INT(user_data);
    int val = ((int)gtk_range_get_value(range) + 25) / 50 * 50;
    g_app.updating_ui = true;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_app.spin_dpi_y[idx]), val);
    g_app.updating_ui = false;
    g_app.cfg.dpi_y[idx] = (uint16_t)val;
    schedule_dpi_save();
}

static void on_dpi_spin_y_changed(GtkSpinButton *spin, gpointer user_data) {
    if (g_app.updating_ui) return;
    int idx = GPOINTER_TO_INT(user_data);
    int val = gtk_spin_button_get_value_as_int(spin);
    val = ((val + 25) / 50) * 50;
    g_app.updating_ui = true;
    gtk_range_set_value(GTK_RANGE(g_app.scale_dpi_y[idx]), val);
    g_app.updating_ui = false;
    g_app.cfg.dpi_y[idx] = (uint16_t)val;
    schedule_dpi_save();
}

static gboolean on_indep_xy_state_set(GtkSwitch *sw, gboolean state, gpointer user_data) {
    (void)sw; (void)user_data;
    if (g_app.updating_ui) return FALSE;
    g_app.cfg.independent_xy = state;
    if (!state) {
        for (int i = 0; i < 6; i++) g_app.cfg.dpi_y[i] = g_app.cfg.dpi[i];
    }
    for (int i = 0; i < 6; i++) {
        gtk_widget_set_visible(g_app.box_dpi_y[i], state);
    }
    schedule_dpi_save();
    return FALSE;
}

static void on_rate_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    if (g_app.updating_ui || !g_app.connected) return;
    int idx = GPOINTER_TO_INT(user_data);
    bool is_wireless = (g_app.status.connect_mode != 0);
    g_app.cfg.usb_rate_index = (uint8_t)idx;
    g_app.cfg.g_rate_index   = (uint8_t)idx;
    if (mchose_set_polling_rate(&g_app.dev, (uint8_t)idx, (uint8_t)idx, is_wireless)) {
        mchose_save_local_config(&g_app.cfg);
        for (int i = 0; i < 6; i++) set_pill_active(g_app.btn_rate[i], i == idx);
        char msg[96];
        snprintf(msg, sizeof(msg), "✓ Taxa de atualização definida em %d Hz.", POLLING_RATES[idx]);
        set_status_msg(msg);
    } else {
        set_status_msg(g_app.dev.last_error);
    }
}

static void on_lod_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    if (g_app.updating_ui || !g_app.connected) return;
    int lod = GPOINTER_TO_INT(user_data);
    g_app.cfg.lod = (uint8_t)lod;
    if (mchose_set_sensor(&g_app.dev, &g_app.cfg, false)) {
        mchose_save_local_config(&g_app.cfg);
        for (int i = 0; i < 3; i++) set_pill_active(g_app.btn_lod[i], i == lod);
        const char *lod_names[3] = { "0.7 mm", "1.0 mm", "2.0 mm" };
        char msg[96];
        snprintf(msg, sizeof(msg), "✓ Altura de leitura (LOD) alterada para %s.", lod_names[lod]);
        set_status_msg(msg);
    } else {
        set_status_msg(g_app.dev.last_error);
    }
}

static void on_gamemode_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    if (g_app.updating_ui || !g_app.connected) return;
    int gm = GPOINTER_TO_INT(user_data);
    g_app.cfg.game_mode = (uint8_t)gm;
    if (mchose_set_sensor(&g_app.dev, &g_app.cfg, false)) {
        mchose_save_local_config(&g_app.cfg);
        for (int i = 0; i < 3; i++) set_pill_active(g_app.btn_gamemode[i], i == gm);
        const char *gm_names[3] = { "Normal", "E-Sports", "20.000 FPS Ultra" };
        char msg[128];
        snprintf(msg, sizeof(msg), "✓ Modo do sensor PAW3950: %s.", gm_names[gm]);
        set_status_msg(msg);
    } else {
        set_status_msg(g_app.dev.last_error);
    }
}

static gboolean on_sensor_switch_set(GtkSwitch *sw, gboolean state, gpointer user_data) {
    if (g_app.updating_ui || !g_app.connected) return FALSE;
    int which = GPOINTER_TO_INT(user_data);
    (void)sw;
    if (which == 0) g_app.cfg.motion_sync = state;
    else if (which == 1) g_app.cfg.angle_snap = state;
    else if (which == 2) g_app.cfg.ripple = state;

    if (mchose_set_sensor(&g_app.dev, &g_app.cfg, false)) {
        mchose_save_local_config(&g_app.cfg);
        set_status_msg("✓ Filtros do sensor PAW3950 atualizados.");
    } else {
        set_status_msg(g_app.dev.last_error);
    }
    return FALSE;
}

static void on_perf_extra_changed(GtkWidget *w, gpointer user_data) {
    (void)w; (void)user_data;
    if (g_app.lbl_angle_val && g_app.scale_angle) {
        int deg = (int)gtk_range_get_value(GTK_RANGE(g_app.scale_angle));
        char abuf[24];
        snprintf(abuf, sizeof(abuf), "%d°", deg);
        gtk_label_set_text(GTK_LABEL(g_app.lbl_angle_val), abuf);
    }
    if (g_app.updating_ui || !g_app.connected) return;
    schedule_perf_save();
}

static void on_angle_step_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    if (!g_app.scale_angle) return;
    int delta = GPOINTER_TO_INT(user_data);
    int cur = (int)gtk_range_get_value(GTK_RANGE(g_app.scale_angle)) + delta;
    if (cur < -28) cur = -28;
    if (cur > 28) cur = 28;
    gtk_range_set_value(GTK_RANGE(g_app.scale_angle), cur);
}

static void on_button_map_changed(GtkComboBox *cmb, gpointer user_data) {
    if (g_app.updating_ui || !g_app.connected) return;
    int btn_idx = GPOINTER_TO_INT(user_data);
    int preset_idx = gtk_combo_box_get_active(cmb);
    if (preset_idx < 0 || preset_idx >= (int)NUM_BUTTON_PRESETS) return;

    /* Impede remover o Clique Esquerdo caso nenhum outro botão esteja como Clique Esquerdo */
    if (btn_idx == 0 && !(BUTTON_PRESETS[preset_idx].type == 1 && BUTTON_PRESETS[preset_idx].value == 0x010000)) {
        bool other_has_left = false;
        for (int i = 1; i < 5; i++) {
            int p = gtk_combo_box_get_active(GTK_COMBO_BOX(g_app.cmb_btn_map[i]));
            if (p == 0) other_has_left = true;
        }
        if (!other_has_left) {
            set_status_msg("⚠️ Mantenha o Clique Esquerdo em outro botão antes de alterar o Botão 1.");
            g_app.updating_ui = true;
            gtk_combo_box_set_active(cmb, 0);
            g_app.updating_ui = false;
            return;
        }
    }

    uint8_t btype = BUTTON_PRESETS[preset_idx].type;
    uint32_t bval = BUTTON_PRESETS[preset_idx].value;

    if (mchose_set_button(&g_app.dev, (uint8_t)btn_idx, btype, bval)) {
        g_app.cfg.button_type[btn_idx] = btype;
        g_app.cfg.button_value[btn_idx] = bval;
        mchose_save_local_config(&g_app.cfg);
        char msg[128];
        snprintf(msg, sizeof(msg), "✓ Botão %d configurado como: %s", btn_idx + 1, BUTTON_PRESETS[preset_idx].label);
        set_status_msg(msg);
    } else {
        set_status_msg(g_app.dev.last_error);
    }
}

static void on_factory_reset_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    if (!g_app.connected) return;

    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(g_app.window),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_WARNING,
        GTK_BUTTONS_YES_NO,
        "Restaurar padrões de fábrica?");
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dialog),
        "Os estágios de DPI, taxa de atualização e botões voltarão à configuração original.");

    int resp = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    if (resp == GTK_RESPONSE_YES) {
        if (mchose_factory_reset(&g_app.dev)) {
            mchose_read_config(&g_app.dev, &g_app.cfg);
            mchose_save_local_config(&g_app.cfg);
            populate_ui_from_state();
            set_status_msg("✓ Padrões de fábrica restaurados.");
        } else {
            set_status_msg(g_app.dev.last_error);
        }
    }
}

static GtkWidget *wrap_scrolled(GtkWidget *child) {
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sc), child);
    return sc;
}

static GtkWidget *build_dpi_page(void) {
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 18);
    gtk_widget_set_margin_bottom(vbox, 18);

    /* Card de controle rápido de níveis */
    GtkWidget *top_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(top_card), "card");

    GtkWidget *title_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *lbl_t = gtk_label_new("Níveis de Sensibilidade (DPI)");
    gtk_widget_set_halign(lbl_t, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_t), "section-title");
    GtkWidget *lbl_d = gtk_label_new("Escolha quantos níveis deseja alternar no botão de DPI. Alterações são salvas automaticamente.");
    gtk_widget_set_halign(lbl_d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(title_box), lbl_t, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(title_box), lbl_d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top_card), title_box, TRUE, TRUE, 0);

    GtkWidget *xy_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(xy_box, GTK_ALIGN_CENTER);
    GtkWidget *lbl_xy = gtk_label_new("X/Y separados");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_xy), "section-desc");
    g_app.sw_indep_xy = gtk_switch_new();
    gtk_widget_set_valign(g_app.sw_indep_xy, GTK_ALIGN_CENTER);
    g_signal_connect(g_app.sw_indep_xy, "state-set", G_CALLBACK(on_indep_xy_state_set), NULL);
    gtk_box_pack_start(GTK_BOX(xy_box), lbl_xy, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(xy_box), g_app.sw_indep_xy, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top_card), xy_box, FALSE, FALSE, 8);

    GtkWidget *count_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_valign(count_box, GTK_ALIGN_CENTER);
    for (int i = 0; i < 6; i++) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", i + 1);
        g_app.btn_dpi_count[i] = gtk_button_new_with_label(buf);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_dpi_count[i]), "btn-ghost");
        g_signal_connect(g_app.btn_dpi_count[i], "clicked", G_CALLBACK(on_dpi_count_pill_clicked), GINT_TO_POINTER(i + 1));
        gtk_box_pack_start(GTK_BOX(count_box), g_app.btn_dpi_count[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_end(GTK_BOX(top_card), count_box, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox), top_card, FALSE, FALSE, 0);

    /* Linhas de cada estágio */
    for (int i = 0; i < 6; i++) {
        GtkWidget *row_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_style_context_add_class(gtk_widget_get_style_context(row_vbox), "card-row");
        g_app.box_dpi_row[i] = row_vbox;

        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);

        g_app.btn_dpi_select[i] = gtk_button_new_with_label("Usar");
        gtk_widget_set_size_request(g_app.btn_dpi_select[i], 68, -1);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_dpi_select[i]), "btn-ghost");
        g_signal_connect(g_app.btn_dpi_select[i], "clicked", G_CALLBACK(on_dpi_select_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_app.btn_dpi_select[i], FALSE, FALSE, 0);

        GtkWidget *stage_lbl = gtk_label_new(NULL);
        char markup[160];
        snprintf(markup, sizeof(markup), "<span foreground='%s'>●</span>  <b>Nível %d</b>", STAGE_COLORS[i], i + 1);
        gtk_label_set_markup(GTK_LABEL(stage_lbl), markup);
        gtk_widget_set_size_request(stage_lbl, 86, -1);
        gtk_widget_set_halign(stage_lbl, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(row), stage_lbl, FALSE, FALSE, 0);

        g_app.scale_dpi_x[i] = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 50, 42000, 50);
        gtk_scale_set_draw_value(GTK_SCALE(g_app.scale_dpi_x[i]), FALSE);
        g_signal_connect(g_app.scale_dpi_x[i], "value-changed", G_CALLBACK(on_dpi_scale_x_changed), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_app.scale_dpi_x[i], TRUE, TRUE, 0);

        g_app.spin_dpi_x[i] = gtk_spin_button_new_with_range(50, 42000, 50);
        gtk_widget_set_size_request(g_app.spin_dpi_x[i], 96, -1);
        g_signal_connect(g_app.spin_dpi_x[i], "value-changed", G_CALLBACK(on_dpi_spin_x_changed), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_app.spin_dpi_x[i], FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(row_vbox), row, FALSE, FALSE, 0);

        /* Eixo Y opcional */
        GtkWidget *row_y = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        g_app.box_dpi_y[i] = row_y;
        GtkWidget *lbl_y = gtk_label_new("Eixo Y (Vertical)");
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl_y), "section-desc");
        gtk_widget_set_size_request(lbl_y, 166, -1);
        gtk_widget_set_halign(lbl_y, GTK_ALIGN_END);
        gtk_box_pack_start(GTK_BOX(row_y), lbl_y, FALSE, FALSE, 0);

        g_app.scale_dpi_y[i] = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 50, 42000, 50);
        gtk_scale_set_draw_value(GTK_SCALE(g_app.scale_dpi_y[i]), FALSE);
        g_signal_connect(g_app.scale_dpi_y[i], "value-changed", G_CALLBACK(on_dpi_scale_y_changed), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row_y), g_app.scale_dpi_y[i], TRUE, TRUE, 0);

        g_app.spin_dpi_y[i] = gtk_spin_button_new_with_range(50, 42000, 50);
        gtk_widget_set_size_request(g_app.spin_dpi_y[i], 96, -1);
        g_signal_connect(g_app.spin_dpi_y[i], "value-changed", G_CALLBACK(on_dpi_spin_y_changed), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row_y), g_app.spin_dpi_y[i], FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(row_vbox), row_y, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(vbox), row_vbox, FALSE, FALSE, 0);
    }

    return wrap_scrolled(vbox);
}

static GtkWidget *build_perf_page(void) {
    GtkWidget *cols = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_margin_start(cols, 24);
    gtk_widget_set_margin_end(cols, 24);
    gtk_widget_set_margin_top(cols, 18);
    gtk_widget_set_margin_bottom(cols, 18);
    gtk_box_set_homogeneous(GTK_BOX(cols), TRUE);

    GtkWidget *left_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    GtkWidget *right_col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);

    /* ---- Left Column (inspired by MCHOSE Hub Image 2) ---- */

    /* 1. Mode selection */
    GtkWidget *gm_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(gm_card), "card");
    GtkWidget *lbl_gm = gtk_label_new("Seleção de Modo (PAW3950)");
    gtk_widget_set_halign(lbl_gm, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_gm), "section-title");
    GtkWidget *lbl_gm_d = gtk_label_new("Performance, Gaming ou Extreme Mode (>20K FPS) para maior responsividade.");
    gtk_widget_set_halign(lbl_gm_d, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(lbl_gm_d), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_gm_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(gm_card), lbl_gm, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gm_card), lbl_gm_d, FALSE, FALSE, 0);
    GtkWidget *gm_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    const char *gms[3] = { "Performance", "Gaming Mode", "Extreme 20K" };
    for (int i = 0; i < 3; i++) {
        g_app.btn_gamemode[i] = gtk_button_new_with_label(gms[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_gamemode[i]), "btn-ghost");
        g_signal_connect(g_app.btn_gamemode[i], "clicked", G_CALLBACK(on_gamemode_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(gm_btns), g_app.btn_gamemode[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(gm_card), gm_btns, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left_col), gm_card, FALSE, FALSE, 0);

    /* 2. Hibernate setting */
    GtkWidget *slp_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(slp_card), "card");
    GtkWidget *slp_hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *lbl_slp = gtk_label_new("Hibernação (Sleep)");
    gtk_widget_set_halign(lbl_slp, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_slp), "section-title");
    g_app.cmb_sleep = gtk_combo_box_text_new();
    const char *sleep_labels[7] = { "Desativado", "10 Segundos", "30 Segundos", "1 Minuto", "5 Minutos", "10 Minutos", "30 Minutos" };
    for (int i = 0; i < 7; i++) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_app.cmb_sleep), sleep_labels[i]);
    }
    g_signal_connect(g_app.cmb_sleep, "changed", G_CALLBACK(on_perf_extra_changed), NULL);
    gtk_box_pack_start(GTK_BOX(slp_hdr), lbl_slp, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(slp_hdr), g_app.cmb_sleep, FALSE, FALSE, 0);
    GtkWidget *lbl_slp_d = gtk_label_new("Tempo ocioso em 2.4G antes do mouse entrar em modo de suspensão.");
    gtk_widget_set_halign(lbl_slp_d, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(lbl_slp_d), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_slp_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(slp_card), slp_hdr, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(slp_card), lbl_slp_d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left_col), slp_card, FALSE, FALSE, 0);

    /* 3. Polling rate setting (Hz) */
    GtkWidget *rate_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(rate_card), "card");
    GtkWidget *lbl_rate = gtk_label_new("Polling Rate (Hz)");
    gtk_widget_set_halign(lbl_rate, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_rate), "section-title");
    GtkWidget *lbl_rate_d = gtk_label_new("Taxas maiores reduzem o input lag (1000 Hz a 8000 Hz).");
    gtk_widget_set_halign(lbl_rate_d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_rate_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(rate_card), lbl_rate, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rate_card), lbl_rate_d, FALSE, FALSE, 0);
    GtkWidget *rate_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    for (int i = 0; i < 6; i++) {
        char rbuf[24];
        snprintf(rbuf, sizeof(rbuf), "%d", POLLING_RATES[i]);
        g_app.btn_rate[i] = gtk_button_new_with_label(rbuf);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_rate[i]), "btn-ghost");
        g_signal_connect(g_app.btn_rate[i], "clicked", G_CALLBACK(on_rate_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(rate_hbox), g_app.btn_rate[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(rate_card), rate_hbox, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left_col), rate_card, FALSE, FALSE, 0);

    /* 4. LOD Silent Height */
    GtkWidget *lod_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(lod_card), "card");
    GtkWidget *lbl_lod = gtk_label_new("LOD Silent Height");
    gtk_widget_set_halign(lbl_lod, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_lod), "section-title");
    GtkWidget *lbl_lod_d = gtk_label_new("Distância em que o sensor para de rastrear ao levantar o mouse.");
    gtk_widget_set_halign(lbl_lod_d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_lod_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(lod_card), lbl_lod, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(lod_card), lbl_lod_d, FALSE, FALSE, 0);
    GtkWidget *lod_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    const char *lods[3] = { "0.7 mm", "1.0 mm", "2.0 mm" };
    for (int i = 0; i < 3; i++) {
        g_app.btn_lod[i] = gtk_button_new_with_label(lods[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_lod[i]), "btn-ghost");
        g_signal_connect(g_app.btn_lod[i], "clicked", G_CALLBACK(on_lod_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(lod_btns), g_app.btn_lod[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(lod_card), lod_btns, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left_col), lod_card, FALSE, FALSE, 0);

    /* 5. Key debounce time (ms) */
    GtkWidget *deb_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(deb_card), "card");
    GtkWidget *lbl_deb = gtk_label_new("Key Debounce Time (ms)");
    gtk_widget_set_halign(lbl_deb, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_deb), "section-title");
    GtkWidget *lbl_deb_d = gtk_label_new("Valores menores respondem mais rápido; maiores evitam duplo-clique.");
    gtk_widget_set_halign(lbl_deb_d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_deb_d), "section-desc");
    g_app.scale_debounce = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 30, 1);
    gtk_scale_set_value_pos(GTK_SCALE(g_app.scale_debounce), GTK_POS_RIGHT);
    g_signal_connect(g_app.scale_debounce, "value-changed", G_CALLBACK(on_perf_extra_changed), NULL);
    gtk_box_pack_start(GTK_BOX(deb_card), lbl_deb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(deb_card), lbl_deb_d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(deb_card), g_app.scale_debounce, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left_col), deb_card, FALSE, FALSE, 0);

    /* ---- Right Column (Rotate + Waveform + Line Correction + Motion Sync) ---- */

    /* 1. Rotate card */
    GtkWidget *rot_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(rot_card), "card");
    GtkWidget *lbl_ang = gtk_label_new("Rotate (Ângulo do Sensor)");
    gtk_widget_set_halign(lbl_ang, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_ang), "section-title");
    GtkWidget *lbl_ang_d = gtk_label_new("Ajusta a inclinação do sensor para combinar com a pegada (-28° a +28°).");
    gtk_widget_set_halign(lbl_ang_d, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(lbl_ang_d), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_ang_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(rot_card), lbl_ang, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rot_card), lbl_ang_d, FALSE, FALSE, 0);

    GtkWidget *rot_ctrl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(rot_ctrl, GTK_ALIGN_CENTER);
    GtkWidget *btn_minus = gtk_button_new_with_label("− 4°");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_minus), "btn-ghost");
    g_signal_connect(btn_minus, "clicked", G_CALLBACK(on_angle_step_clicked), GINT_TO_POINTER(-4));
    g_app.lbl_angle_val = gtk_label_new("0°");
    gtk_widget_set_size_request(g_app.lbl_angle_val, 64, -1);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.lbl_angle_val), "hz-value-sub");
    GtkWidget *btn_plus = gtk_button_new_with_label("+ 4°");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_plus), "btn-ghost");
    g_signal_connect(btn_plus, "clicked", G_CALLBACK(on_angle_step_clicked), GINT_TO_POINTER(4));
    gtk_box_pack_start(GTK_BOX(rot_ctrl), btn_minus, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rot_ctrl), g_app.lbl_angle_val, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rot_ctrl), btn_plus, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rot_card), rot_ctrl, FALSE, FALSE, 4);

    g_app.scale_angle = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, -28, 28, 4);
    gtk_scale_set_draw_value(GTK_SCALE(g_app.scale_angle), FALSE);
    g_signal_connect(g_app.scale_angle, "value-changed", G_CALLBACK(on_perf_extra_changed), NULL);
    gtk_box_pack_start(GTK_BOX(rot_card), g_app.scale_angle, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right_col), rot_card, FALSE, FALSE, 0);

    /* 2..4: Waveform control (Ripple), Line correction (Angle Snap), Motion Sync */
    const char *sw_titles[3] = {
        "Waveform control (Ripple)",
        "Line correction (Angle Snapping)",
        "Motion Sync"
    };
    const char *sw_descs[3] = {
        "Ajusta jitter ondulatório em velocidades altas.",
        "Corrige linhas horizontais e verticais durante o movimento.",
        "Sincroniza o ciclo de leitura do sensor com o polling USB."
    };
    int sw_ids[3] = { 2, 1, 0 }; /* matches on_sensor_switch_set: 0=motion, 1=angle, 2=ripple */
    GtkWidget **sw_ptrs[3] = { &g_app.sw_ripple, &g_app.sw_angle_snap, &g_app.sw_motion_sync };

    for (int i = 0; i < 3; i++) {
        GtkWidget *scard = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_style_context_add_class(gtk_widget_get_style_context(scard), "card");
        GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget *lt = gtk_label_new(sw_titles[i]);
        gtk_widget_set_halign(lt, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(lt), "section-title");
        GtkWidget *ld = gtk_label_new(sw_descs[i]);
        gtk_widget_set_halign(ld, GTK_ALIGN_START);
        gtk_label_set_line_wrap(GTK_LABEL(ld), TRUE);
        gtk_style_context_add_class(gtk_widget_get_style_context(ld), "section-desc");
        gtk_box_pack_start(GTK_BOX(tbox), lt, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(tbox), ld, FALSE, FALSE, 0);

        *sw_ptrs[i] = gtk_switch_new();
        gtk_widget_set_valign(*sw_ptrs[i], GTK_ALIGN_CENTER);
        g_signal_connect(*sw_ptrs[i], "state-set", G_CALLBACK(on_sensor_switch_set), GINT_TO_POINTER(sw_ids[i]));

        gtk_box_pack_start(GTK_BOX(scard), tbox, TRUE, TRUE, 0);
        gtk_box_pack_end(GTK_BOX(scard), *sw_ptrs[i], FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(right_col), scard, FALSE, FALSE, 0);
    }

    gtk_box_pack_start(GTK_BOX(cols), left_col, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(cols), right_col, TRUE, TRUE, 0);
    return wrap_scrolled(cols);
}

static GtkWidget *build_buttons_page(void) {
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 18);
    gtk_widget_set_margin_bottom(vbox, 18);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "card");

    GtkWidget *title = gtk_label_new("Atribuição dos Botões");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "section-title");
    GtkWidget *desc = gtk_label_new("Personalize a função de cada um dos 5 botões do mouse.");
    gtk_widget_set_halign(desc, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(desc), "section-desc");
    gtk_box_pack_start(GTK_BOX(card), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), desc, FALSE, FALSE, 4);

    const char *btn_names[5] = {
        "1. Clique Esquerdo (Principal)",
        "2. Clique do Meio (Roda do Scroll)",
        "3. Clique Direito (Secundário)",
        "4. Botão Lateral Avançar (Forward)",
        "5. Botão Lateral Voltar (Back)"
    };

    for (int b = 0; b < 5; b++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "card-row");

        GtkWidget *lbl = gtk_label_new(btn_names[b]);
        gtk_widget_set_halign(lbl, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(row), lbl, TRUE, TRUE, 0);

        g_app.cmb_btn_map[b] = gtk_combo_box_text_new();
        for (size_t p = 0; p < NUM_BUTTON_PRESETS; p++) {
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_app.cmb_btn_map[b]), BUTTON_PRESETS[p].label);
        }
        g_signal_connect(g_app.cmb_btn_map[b], "changed", G_CALLBACK(on_button_map_changed), GINT_TO_POINTER(b));
        gtk_box_pack_end(GTK_BOX(row), g_app.cmb_btn_map[b], FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(card), row, FALSE, FALSE, 0);
    }

    gtk_box_pack_start(GTK_BOX(vbox), card, FALSE, FALSE, 0);

    /* Factory reset card */
    GtkWidget *rst_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_style_context_add_class(gtk_widget_get_style_context(rst_card), "card");
    GtkWidget *rst_lbl = gtk_label_new("Deseja voltar o mouse para as configurações originais de fábrica?");
    gtk_style_context_add_class(gtk_widget_get_style_context(rst_lbl), "section-desc");
    gtk_widget_set_halign(rst_lbl, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(rst_card), rst_lbl, TRUE, TRUE, 0);

    GtkWidget *btn_rst = gtk_button_new_with_label("Restaurar Padrões de Fábrica");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_rst), "btn-danger");
    g_signal_connect(btn_rst, "clicked", G_CALLBACK(on_factory_reset_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(rst_card), btn_rst, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox), rst_card, FALSE, FALSE, 0);
    return wrap_scrolled(vbox);
}

static void hz_reset_stats(void) {
    g_app.hz_ts_head = 0;
    g_app.hz_ts_count = 0;
    g_app.hz_current = 0;
    g_app.hz_peak = 0;
    g_app.hz_sum = 0.0;
    g_app.hz_samples = 0;
    g_app.hz_hist_idx = 0;
    g_app.hz_trail_count = 0;
    memset(g_app.hz_history, 0, sizeof(g_app.hz_history));

    if (g_app.lbl_hz_current)  gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_current), "0 Hz");
    if (g_app.lbl_hz_peak)     gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_peak), "0 Hz");
    if (g_app.lbl_hz_avg)      gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_avg), "0 Hz");
    if (g_app.lbl_hz_interval) gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_interval), "-- ms");
    if (g_app.hz_drawing_area) gtk_widget_queue_draw(g_app.hz_drawing_area);
}

static void on_hz_reset_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    hz_reset_stats();
    set_status_msg("Medidor de Polling Rate reiniciado.");
}

static void on_hz_area_realize(GtkWidget *widget, gpointer user_data) {
    (void)user_data;
    GdkWindow *win = gtk_widget_get_window(widget);
    if (win) {
        /* Desativa compressão de eventos para receber todos os pacotes do mouse (1000–8000 Hz) */
        gdk_window_set_event_compression(win, FALSE);
    }
}

static gboolean on_hz_motion_notify(GtkWidget *widget, GdkEventMotion *event, gpointer user_data) {
    (void)widget; (void)user_data;
    gint64 now = g_get_monotonic_time();

    g_app.hz_timestamps[g_app.hz_ts_head] = now;
    g_app.hz_ts_head = (g_app.hz_ts_head + 1) % 16384;
    if (g_app.hz_ts_count < 16384) g_app.hz_ts_count++;

    /* Rastro visual suave do cursor */
    if (g_app.hz_trail_count < 24) {
        g_app.hz_trail_x[g_app.hz_trail_count] = event->x;
        g_app.hz_trail_y[g_app.hz_trail_count] = event->y;
        g_app.hz_trail_count++;
    } else {
        memmove(&g_app.hz_trail_x[0], &g_app.hz_trail_x[1], sizeof(double) * 23);
        memmove(&g_app.hz_trail_y[0], &g_app.hz_trail_y[1], sizeof(double) * 23);
        g_app.hz_trail_x[23] = event->x;
        g_app.hz_trail_y[23] = event->y;
    }

    return FALSE;
}

static gboolean on_hz_tick(gpointer user_data) {
    (void)user_data;
    if (g_app.main_stack && strcmp(gtk_stack_get_visible_child_name(GTK_STACK(g_app.main_stack)), "mchose") != 0) {
        return G_SOURCE_CONTINUE;
    }
    if (!g_app.stack || strcmp(gtk_stack_get_visible_child_name(GTK_STACK(g_app.stack)), "hz") != 0) {
        return G_SOURCE_CONTINUE;
    }

    gint64 now = g_get_monotonic_time();
    gint64 window_us = 500000; /* janela deslizante de 500 ms */
    int events_in_window = 0;

    for (int i = 0; i < g_app.hz_ts_count; i++) {
        int idx = (g_app.hz_ts_head - 1 - i + 16384) % 16384;
        if (now - g_app.hz_timestamps[idx] <= window_us) {
            events_in_window++;
        } else {
            break;
        }
    }

    int hz = events_in_window * 2; /* 500 ms * 2 = eventos por segundo */
    g_app.hz_current = hz;

    if (hz > 0) {
        if (hz > g_app.hz_peak) g_app.hz_peak = hz;
        g_app.hz_sum += (double)hz;
        g_app.hz_samples++;
    } else if (g_app.hz_trail_count > 0) {
        g_app.hz_trail_count--;
        if (g_app.hz_trail_count > 0) {
            memmove(&g_app.hz_trail_x[0], &g_app.hz_trail_x[1], sizeof(double) * g_app.hz_trail_count);
            memmove(&g_app.hz_trail_y[0], &g_app.hz_trail_y[1], sizeof(double) * g_app.hz_trail_count);
        }
    }

    g_app.hz_history[g_app.hz_hist_idx] = hz;
    g_app.hz_hist_idx = (g_app.hz_hist_idx + 1) % 80;

    char buf[64];
    snprintf(buf, sizeof(buf), "%d Hz", g_app.hz_current);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_current), buf);

    snprintf(buf, sizeof(buf), "%d Hz", g_app.hz_peak);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_peak), buf);

    int avg = g_app.hz_samples > 0 ? (int)(g_app.hz_sum / g_app.hz_samples) : 0;
    snprintf(buf, sizeof(buf), "%d Hz", avg);
    gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_avg), buf);

    if (hz > 0) {
        snprintf(buf, sizeof(buf), "%.2f ms", 1000.0 / (double)hz);
    } else {
        snprintf(buf, sizeof(buf), "-- ms");
    }
    gtk_label_set_text(GTK_LABEL(g_app.lbl_hz_interval), buf);

    if (g_app.hz_drawing_area) {
        gtk_widget_queue_draw(g_app.hz_drawing_area);
    }

    return G_SOURCE_CONTINUE;
}

static gboolean on_hz_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data) {
    (void)user_data;
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);

    /* Fundo branco gelo suave com borda lavanda arredondada */
    double r = 12.0;
    cairo_new_sub_path(cr);
    cairo_arc(cr, w - r - 1, r + 1, r, -G_PI / 2, 0);
    cairo_arc(cr, w - r - 1, h - r - 1, r, 0, G_PI / 2);
    cairo_arc(cr, r + 1, h - r - 1, r, G_PI / 2, G_PI);
    cairo_arc(cr, r + 1, r + 1, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);

    cairo_set_source_rgb(cr, 0.980, 0.976, 0.996); /* #faf9fe */
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.878, 0.847, 0.957); /* #e0d8f4 */
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);

    /* Grade horizontal bem sutil */
    cairo_set_source_rgba(cr, 0.486, 0.365, 0.980, 0.08);
    cairo_set_line_width(cr, 1.0);
    for (int g = 1; g <= 3; g++) {
        double gy = (h * g) / 4.0;
        cairo_move_to(cr, 12, gy);
        cairo_line_to(cr, w - 12, gy);
    }
    cairo_stroke(cr);

    /* Gráfico de histórico de Hz */
    int max_scale = 1200;
    if (g_app.hz_peak > 1100) max_scale = 2200;
    if (g_app.hz_peak > 2100) max_scale = 4400;
    if (g_app.hz_peak > 4200) max_scale = 8500;

    double pad_x = 14.0;
    double usable_w = w - pad_x * 2.0;
    double step_x = usable_w / 79.0;

    cairo_new_path(cr);
    for (int i = 0; i < 80; i++) {
        int val = g_app.hz_history[(g_app.hz_hist_idx + i) % 80];
        double ratio = (double)val / (double)max_scale;
        if (ratio > 1.0) ratio = 1.0;
        double px = pad_x + i * step_x;
        double py = (h - 14.0) - ratio * (h - 32.0);
        if (i == 0) cairo_move_to(cr, px, py);
        else        cairo_line_to(cr, px, py);
    }
    cairo_set_source_rgba(cr, 0.486, 0.365, 0.980, 0.75); /* #7c5dfa */
    cairo_set_line_width(cr, 2.2);
    cairo_stroke_preserve(cr);

    cairo_line_to(cr, pad_x + usable_w, h - 14.0);
    cairo_line_to(cr, pad_x, h - 14.0);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.486, 0.365, 0.980, 0.10);
    cairo_fill(cr);

    /* Rastro suave do mouse */
    if (g_app.hz_trail_count > 1) {
        for (int i = 1; i < g_app.hz_trail_count; i++) {
            double alpha = (double)i / (double)g_app.hz_trail_count;
            cairo_set_source_rgba(cr, 0.486, 0.365, 0.980, alpha * 0.45);
            cairo_set_line_width(cr, 1.5 + alpha * 2.5);
            cairo_move_to(cr, g_app.hz_trail_x[i - 1], g_app.hz_trail_y[i - 1]);
            cairo_line_to(cr, g_app.hz_trail_x[i], g_app.hz_trail_y[i]);
            cairo_stroke(cr);
        }
    }

    /* Texto de instrução quando parado */
    if (g_app.hz_current == 0) {
        cairo_select_font_face(cr, "Inter", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 13.0);
        const char *hint = "Mova o mouse rapidamente em círculos aqui dentro para medir o Polling Rate";
        cairo_text_extents_t ext;
        cairo_text_extents(cr, hint, &ext);
        cairo_set_source_rgb(cr, 0.463, 0.427, 0.561); /* #766d8f */
        cairo_move_to(cr, (w - ext.width) / 2.0, (h + ext.height) / 2.0);
        cairo_show_text(cr, hint);
    }

    return FALSE;
}

static GtkWidget *build_hz_page(void) {
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 18);
    gtk_widget_set_margin_bottom(vbox, 18);

    /* Cabeçalho da página */
    GtkWidget *top_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_style_context_add_class(gtk_widget_get_style_context(top_card), "card");

    GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *title = gtk_label_new("Medidor de Polling Rate (Hz)");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "section-title");
    GtkWidget *desc = gtk_label_new("Mova o mouse continuamente na área abaixo para aferir a taxa real de atualização.");
    gtk_widget_set_halign(desc, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(desc), "section-desc");
    gtk_box_pack_start(GTK_BOX(tbox), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tbox), desc, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top_card), tbox, TRUE, TRUE, 0);

    GtkWidget *btn_reset = gtk_button_new_with_label("Reiniciar Medição");
    gtk_widget_set_valign(btn_reset, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_reset), "btn-ghost");
    g_signal_connect(btn_reset, "clicked", G_CALLBACK(on_hz_reset_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(top_card), btn_reset, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), top_card, FALSE, FALSE, 0);

    /* 4 Cards de Métricas */
    GtkWidget *metrics_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    const char *m_titles[4] = { "ATUAL", "PICO", "MÉDIA", "INTERVALO" };
    const char *m_inits[4]  = { "0 Hz", "0 Hz", "0 Hz", "-- ms" };
    GtkWidget **m_ptrs[4]   = { &g_app.lbl_hz_current, &g_app.lbl_hz_peak, &g_app.lbl_hz_avg, &g_app.lbl_hz_interval };

    for (int i = 0; i < 4; i++) {
        GtkWidget *mcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_style_context_add_class(gtk_widget_get_style_context(mcard), i == 0 ? "card-active" : "card");

        GtkWidget *mlbl = gtk_label_new(m_titles[i]);
        gtk_widget_set_halign(mlbl, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(mlbl), "hz-label");

        *m_ptrs[i] = gtk_label_new(m_inits[i]);
        gtk_widget_set_halign(*m_ptrs[i], GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(*m_ptrs[i]), i == 0 ? "hz-value" : "hz-value-sub");

        gtk_box_pack_start(GTK_BOX(mcard), mlbl, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(mcard), *m_ptrs[i], FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(metrics_hbox), mcard, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(vbox), metrics_hbox, FALSE, FALSE, 0);

    /* Área de teste interativa com gráfico */
    g_app.hz_drawing_area = gtk_drawing_area_new();
    gtk_widget_set_size_request(g_app.hz_drawing_area, -1, 240);
    gtk_widget_add_events(g_app.hz_drawing_area, GDK_POINTER_MOTION_MASK);
    g_signal_connect(g_app.hz_drawing_area, "realize", G_CALLBACK(on_hz_area_realize), NULL);
    g_signal_connect(g_app.hz_drawing_area, "motion-notify-event", G_CALLBACK(on_hz_motion_notify), NULL);
    g_signal_connect(g_app.hz_drawing_area, "draw", G_CALLBACK(on_hz_draw), NULL);
    gtk_box_pack_start(GTK_BOX(vbox), g_app.hz_drawing_area, TRUE, TRUE, 0);

    g_app.hz_timer = g_timeout_add(100, on_hz_tick, NULL);

    return vbox;
}

static void on_go_home_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    update_homepage_cards();
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "home");
}

static void on_go_home_rapoo_cb(gpointer user_data) {
    (void)user_data;
    on_go_home_clicked(NULL, NULL);
}

static void on_go_mchose_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "mchose");
}

static void on_go_rapoo_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "rapoo");
}

static void on_home_refresh_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    refresh_device_state();
    rapoo_ui_refresh();
    update_homepage_cards();
}

static GtkWidget *build_home_page(void) {
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(header), "top-bar");

    GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *title = gtk_label_new("Mouse Control Center - Linux");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "app-title");
    GtkWidget *sub = gtk_label_new("Selecione o dispositivo para configurar DPI, Polling Rate, Botões e Macros");
    gtk_widget_set_halign(sub, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), "app-subtitle");
    gtk_box_pack_start(GTK_BOX(tbox), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tbox), sub, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), tbox, TRUE, TRUE, 0);

    GtkWidget *btn_ref = gtk_button_new_with_label("↻ Atualizar Dispositivos");
    gtk_widget_set_valign(btn_ref, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_ref), "btn-ghost");
    g_signal_connect(btn_ref, "clicked", G_CALLBACK(on_home_refresh_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(header), btn_ref, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), header, FALSE, FALSE, 0);

    /* Permission banner for either mouse */
    g_app.home_perm_banner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_perm_banner), "banner-warn");
    gtk_widget_set_margin_start(g_app.home_perm_banner, 24);
    gtk_widget_set_margin_end(g_app.home_perm_banner, 24);
    gtk_widget_set_margin_top(g_app.home_perm_banner, 14);
    GtkWidget *hplbl = gtk_label_new("Permissão USB (/dev/hidraw) necessária para acessar um ou mais mouses sem root.");
    gtk_widget_set_halign(hplbl, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(g_app.home_perm_banner), hplbl, TRUE, TRUE, 0);
    GtkWidget *hpbtn = gtk_button_new_with_label("Configurar Regra udev");
    gtk_style_context_add_class(gtk_widget_get_style_context(hpbtn), "btn-primary");
    g_signal_connect(hpbtn, "clicked", G_CALLBACK(on_fix_permissions_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(g_app.home_perm_banner), hpbtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), g_app.home_perm_banner, FALSE, FALSE, 0);

    /* Cards container */
    GtkWidget *cards_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 22);
    gtk_widget_set_margin_start(cards_hbox, 28);
    gtk_widget_set_margin_end(cards_hbox, 28);
    gtk_widget_set_margin_top(cards_hbox, 26);
    gtk_widget_set_margin_bottom(cards_hbox, 26);
    gtk_box_set_homogeneous(GTK_BOX(cards_hbox), TRUE);

    /* Card 1: MCHOSE A7 V2 Ultra */
    GtkWidget *mc_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(mc_card), "device-card");

    GtkWidget *mc_badges = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.home_mchose_conn = gtk_label_new("Verificando...");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_mchose_conn), "badge-conn");
    g_app.home_mchose_bat = gtk_label_new("--%");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_mchose_bat), "badge-bat");
    gtk_box_pack_start(GTK_BOX(mc_badges), g_app.home_mchose_conn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(mc_badges), g_app.home_mchose_bat, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mc_card), mc_badges, FALSE, FALSE, 0);

    GdkPixbuf *mc_pb = app_load_asset_pixbuf("mchose_a7.png", 170, 170);
    if (mc_pb) {
        GtkWidget *mc_img = gtk_image_new_from_pixbuf(mc_pb);
        gtk_widget_set_size_request(mc_img, -1, 170);
        gtk_box_pack_start(GTK_BOX(mc_card), mc_img, TRUE, TRUE, 0);
        g_object_unref(mc_pb);
    } else {
        GtkWidget *mc_emblem = gtk_label_new("🖱️");
        gtk_widget_set_size_request(mc_emblem, -1, 170);
        gtk_box_pack_start(GTK_BOX(mc_card), mc_emblem, TRUE, TRUE, 0);
    }

    GtkWidget *mc_title = gtk_label_new("MCHOSE A7 V2 Ultra");
    gtk_style_context_add_class(gtk_widget_get_style_context(mc_title), "device-card-title");
    gtk_box_pack_start(GTK_BOX(mc_card), mc_title, FALSE, FALSE, 0);

    g_app.home_mchose_sub = gtk_label_new("Sensor PAW3950 • Até 42000 DPI • 8K Hz");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_mchose_sub), "section-desc");
    gtk_box_pack_start(GTK_BOX(mc_card), g_app.home_mchose_sub, FALSE, FALSE, 0);

    GtkWidget *btn_mc = gtk_button_new_with_label("Configurar MCHOSE");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_mc), "btn-primary");
    g_signal_connect(btn_mc, "clicked", G_CALLBACK(on_go_mchose_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(mc_card), btn_mc, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(cards_hbox), mc_card, TRUE, TRUE, 0);

    /* Card 2: Rapoo MT760 Mini */
    GtkWidget *rp_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(rp_card), "device-card");

    GtkWidget *rp_badges = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_app.home_rapoo_conn = gtk_label_new("Verificando...");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_rapoo_conn), "badge-conn");
    g_app.home_rapoo_bat = gtk_label_new("--%");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_rapoo_bat), "rapoo-badge");
    gtk_box_pack_start(GTK_BOX(rp_badges), g_app.home_rapoo_conn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(rp_badges), g_app.home_rapoo_bat, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rp_card), rp_badges, FALSE, FALSE, 0);

    GdkPixbuf *rp_pb = app_load_asset_pixbuf("rapoo_mt760.png", 170, 170);
    if (rp_pb) {
        GtkWidget *rp_img = gtk_image_new_from_pixbuf(rp_pb);
        gtk_widget_set_size_request(rp_img, -1, 170);
        gtk_box_pack_start(GTK_BOX(rp_card), rp_img, TRUE, TRUE, 0);
        g_object_unref(rp_pb);
    } else {
        GtkWidget *rp_fb = gtk_label_new("🖱️");
        gtk_widget_set_size_request(rp_fb, -1, 170);
        gtk_box_pack_start(GTK_BOX(rp_card), rp_fb, TRUE, TRUE, 0);
    }

    GtkWidget *rp_title = gtk_label_new("Rapoo MT760 Mini");
    gtk_style_context_add_class(gtk_widget_get_style_context(rp_title), "device-card-title");
    gtk_box_pack_start(GTK_BOX(rp_card), rp_title, FALSE, FALSE, 0);

    g_app.home_rapoo_sub = gtk_label_new("7 Estágios DPI • 11 Botões • Macros • 1000 Hz");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.home_rapoo_sub), "section-desc");
    gtk_box_pack_start(GTK_BOX(rp_card), g_app.home_rapoo_sub, FALSE, FALSE, 0);

    GtkWidget *btn_rp = gtk_button_new_with_label("Configurar Rapoo MT760");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_rp), "rapoo-pill-active");
    g_signal_connect(btn_rp, "clicked", G_CALLBACK(on_go_rapoo_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(rp_card), btn_rp, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(cards_hbox), rp_card, TRUE, TRUE, 0);

    gtk_box_pack_start(GTK_BOX(root), cards_hbox, TRUE, TRUE, 0);
    return root;
}

int main(int argc, char **argv) {
    /* CLI mode: restaura configuração salva silenciosamente (usado no login/autostart) */
    if (argc > 1 && strcmp(argv[1], "--apply-saved") == 0) {
        bool any_ok = false;
        if (mchose_find_device(&g_app.dev) && mchose_open(&g_app.dev)) {
            if (mchose_read_status(&g_app.dev, &g_app.status) && mchose_read_config(&g_app.dev, &g_app.cfg)) {
                if (mchose_load_local_config(&g_app.cfg)) {
                    bool is_wireless = (g_app.status.connect_mode != 0);
                    mchose_apply_full_config(&g_app.dev, &g_app.cfg, is_wireless);
                } else {
                    mchose_save_local_config(&g_app.cfg);
                }
                any_ok = true;
            }
            mchose_close(&g_app.dev);
        }
        RapooDevice rdev;
        RapooStatus rst;
        RapooConfig rcfg;
        if (rapoo_find_device(&rdev) && rapoo_open(&rdev)) {
            if (rapoo_read_status(&rdev, &rst)) {
                rapoo_load_local_config(&rcfg);
                rapoo_set_polling_rate(&rdev, &rcfg, rcfg.polling_rate_hz);
                rapoo_set_dpi(&rdev, &rcfg);
                any_ok = true;
            }
            rapoo_close(&rdev);
        }
        return any_ok ? 0 : 1;
    }

    /* CLI mode: inspeção rápida no terminal */
    if (argc > 1 && strcmp(argv[1], "--status") == 0) {
        bool any_found = false;
        if (mchose_find_device(&g_app.dev)) {
            any_found = true;
            if (!mchose_open(&g_app.dev)) {
                fprintf(stderr, "MCHOSE Erro: %s\n", g_app.dev.last_error);
            } else if (mchose_read_status(&g_app.dev, &g_app.status) && mchose_read_config(&g_app.dev, &g_app.cfg)) {
                bool is_wireless = (g_app.status.connect_mode != 0);
                uint8_t stage = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
                uint8_t rate  = is_wireless ? g_app.cfg.g_rate_index : g_app.cfg.usb_rate_index;
                printf("=== MCHOSE ===\n");
                printf("Dispositivo : %s (%s)\n", g_app.dev.product_name, g_app.dev.hidraw_path);
                printf("Conexao     : %s\n", is_wireless ? "2.4G Wireless" : "USB Wired");
                printf("Bateria     : %u%% (%s)\n", g_app.status.battery_level, g_app.status.charge_status ? "Carregando" : "Em uso");
                printf("FW Mouse    : %s | FW Receptor: %s\n", g_app.status.mouse_fw, g_app.status.receiver_fw);
                printf("Perfil Ativo: %u\n", g_app.cfg.profile_index + 1);
                printf("DPI Ativo   : Nivel %u (%u DPI)\n", stage + 1, g_app.cfg.dpi[stage <= 5 ? stage : 0]);
                printf("Estagios DPI: %u, %u, %u, %u, %u, %u (Total ativos: %u)\n",
                       g_app.cfg.dpi[0], g_app.cfg.dpi[1], g_app.cfg.dpi[2],
                       g_app.cfg.dpi[3], g_app.cfg.dpi[4], g_app.cfg.dpi[5], g_app.cfg.dpi_sum);
                printf("Polling Rate: %d Hz\n", POLLING_RATES[rate <= 5 ? rate : 2]);
                printf("Debounce    : %u ms\n", g_app.cfg.key_debounce);
            }
            mchose_close(&g_app.dev);
        }

        RapooDevice rdev;
        RapooStatus rst;
        RapooConfig rcfg;
        rapoo_config_defaults(&rcfg);
        if (rapoo_find_device(&rdev)) {
            any_found = true;
            printf("=== RAPOO ===\n");
            printf("Dispositivo : %s (%s)\n", rdev.model_name, rdev.hidraw_path);
            if (!rapoo_open(&rdev)) {
                fprintf(stderr, "Rapoo Erro  : %s\n", rdev.last_error);
            } else {
                if (rapoo_read_status(&rdev, &rst)) {
                    printf("Conexao     : %s\n", rst.is_wireless ? "2.4G Wireless" : "USB Wired");
                    printf("Bateria     : %u%% (%s)\n", rst.battery_level, rst.charge_status == 2 ? "Carregando" : "Em uso");
                    printf("FW Mouse    : %s | FW Receptor: %s\n", rst.mouse_fw, rst.dongle_fw);
                }
                if (rapoo_read_config(&rdev, &rcfg)) {
                    printf("DPI Ativo   : Nivel %u (%u DPI)\n",
                           rcfg.current_dpi_index + 1, rcfg.dpi[rcfg.current_dpi_index]);
                    printf("Estagios DPI: %u, %u, %u, %u, %u, %u, %u\n",
                           rcfg.dpi[0], rcfg.dpi[1], rcfg.dpi[2], rcfg.dpi[3],
                           rcfg.dpi[4], rcfg.dpi[5], rcfg.dpi[6]);
                    printf("Polling Rate: %u Hz\n", rcfg.polling_rate_hz);
                }
                rapoo_close(&rdev);
            }
        }

        if (!any_found) {
            fprintf(stderr, "Nenhum dispositivo MCHOSE ou Rapoo encontrado.\n");
            return 1;
        }
        return 0;
    }

    gtk_init(&argc, &argv);

    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, MINIMAL_CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(g_app.window), "Mouse Control Center - Linux");
    gtk_window_set_default_size(GTK_WINDOW(g_app.window), 920, 680);
    gtk_widget_set_size_request(g_app.window, 720, 520);
    g_signal_connect(g_app.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    g_app.main_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_app.main_stack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_stack_set_transition_duration(GTK_STACK(g_app.main_stack), 180);
    gtk_container_add(GTK_CONTAINER(g_app.window), g_app.main_stack);

    gtk_stack_add_named(GTK_STACK(g_app.main_stack), build_home_page(), "home");

    GtkWidget *root_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    /* Barra Superior Minimalista (MCHOSE) */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(header), "top-bar");

    GtkWidget *btn_back_home = gtk_button_new_with_label("← Homepage");
    gtk_widget_set_valign(btn_back_home, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_back_home), "btn-ghost");
    g_signal_connect(btn_back_home, "clicked", G_CALLBACK(on_go_home_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(header), btn_back_home, FALSE, FALSE, 0);

    GtkWidget *title_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    g_app.lbl_device_name = gtk_label_new("MCHOSE A7 V2 Ultra");
    gtk_widget_set_halign(g_app.lbl_device_name, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.lbl_device_name), "app-title");
    gtk_box_pack_start(GTK_BOX(title_box), g_app.lbl_device_name, FALSE, FALSE, 0);

    g_app.lbl_fw = gtk_label_new("Conectando...");
    gtk_widget_set_halign(g_app.lbl_fw, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.lbl_fw), "app-subtitle");
    gtk_box_pack_start(GTK_BOX(title_box), g_app.lbl_fw, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), title_box, FALSE, FALSE, 0);

    /* Seletor de Perfil Onboard */
    GtkWidget *prof_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_valign(prof_box, GTK_ALIGN_CENTER);
    for (int i = 0; i < 3; i++) {
        char pbuf[24];
        snprintf(pbuf, sizeof(pbuf), "Perfil %d", i + 1);
        g_app.btn_profile[i] = gtk_button_new_with_label(pbuf);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_profile[i]), "btn-ghost");
        g_signal_connect(g_app.btn_profile[i], "clicked", G_CALLBACK(on_profile_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(prof_box), g_app.btn_profile[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(header), prof_box, TRUE, FALSE, 0);

    /* Badges de Status à Direita */
    GtkWidget *btn_refresh = gtk_button_new_with_label("↻ Sincronizar");
    gtk_widget_set_valign(btn_refresh, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_refresh), "btn-ghost");
    g_signal_connect(btn_refresh, "clicked", G_CALLBACK(on_refresh_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(header), btn_refresh, FALSE, FALSE, 0);

    g_app.lbl_battery = gtk_label_new("🔋 --%");
    gtk_widget_set_valign(g_app.lbl_battery, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.lbl_battery), "badge-bat");
    gtk_box_pack_end(GTK_BOX(header), g_app.lbl_battery, FALSE, FALSE, 0);

    g_app.lbl_conn_mode = gtk_label_new("2.4G Wireless");
    gtk_widget_set_valign(g_app.lbl_conn_mode, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.lbl_conn_mode), "badge-conn");
    gtk_box_pack_end(GTK_BOX(header), g_app.lbl_conn_mode, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(root_vbox), header, FALSE, FALSE, 0);

    /* Barra de Navegação Limpa */
    GtkWidget *nav_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(nav_bar), "nav-bar");
    const char *nav_labels[4] = { "Sensibilidade (DPI)", "Desempenho & Sensor", "Botões", "Medidor de Hz" };
    for (int i = 0; i < 4; i++) {
        g_app.nav_btn[i] = gtk_button_new_with_label(nav_labels[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.nav_btn[i]), i == 0 ? "nav-tab-active" : "nav-tab");
        g_signal_connect(g_app.nav_btn[i], "clicked", G_CALLBACK(on_nav_tab_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(nav_bar), g_app.nav_btn[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(root_vbox), nav_bar, FALSE, FALSE, 0);

    /* Banner de Permissão (oculto quando /dev/hidraw já está acessível) */
    g_app.perm_banner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_app.perm_banner), "banner-warn");
    gtk_widget_set_margin_start(g_app.perm_banner, 24);
    gtk_widget_set_margin_end(g_app.perm_banner, 24);
    gtk_widget_set_margin_top(g_app.perm_banner, 12);

    GtkWidget *perm_lbl = gtk_label_new("Permissão USB necessária para acessar o mouse sem root.");
    gtk_widget_set_halign(perm_lbl, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(g_app.perm_banner), perm_lbl, TRUE, TRUE, 0);

    GtkWidget *btn_perm = gtk_button_new_with_label("Configurar Regra udev");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_perm), "btn-primary");
    g_signal_connect(btn_perm, "clicked", G_CALLBACK(on_fix_permissions_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(g_app.perm_banner), btn_perm, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(root_vbox), g_app.perm_banner, FALSE, FALSE, 0);

    /* Stack Responsivo de Páginas */
    g_app.stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_app.stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(g_app.stack), 150);
    gtk_stack_add_named(GTK_STACK(g_app.stack), build_dpi_page(), "dpi");
    gtk_stack_add_named(GTK_STACK(g_app.stack), build_perf_page(), "perf");
    gtk_stack_add_named(GTK_STACK(g_app.stack), build_buttons_page(), "buttons");
    gtk_stack_add_named(GTK_STACK(g_app.stack), build_hz_page(), "hz");
    gtk_box_pack_start(GTK_BOX(root_vbox), g_app.stack, TRUE, TRUE, 0);

    /* Rodapé de Status */
    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(footer), "footer-bar");
    g_app.lbl_status_msg = gtk_label_new("Pronto.");
    gtk_widget_set_halign(g_app.lbl_status_msg, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(footer), g_app.lbl_status_msg, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(root_vbox), footer, FALSE, FALSE, 0);

    gtk_stack_add_named(GTK_STACK(g_app.main_stack), root_vbox, "mchose");
    gtk_stack_add_named(GTK_STACK(g_app.main_stack),
                        rapoo_ui_create_page(GTK_WINDOW(g_app.window),
                                             on_go_home_rapoo_cb,
                                             on_fix_permissions_rapoo_cb,
                                             on_rapoo_state_changed_cb,
                                             NULL),
                        "rapoo");

    gtk_widget_show_all(g_app.window);
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.main_stack), "home");

    refresh_device_state();
    rapoo_ui_refresh();
    update_homepage_cards();
    check_low_battery_notifications();
    g_app.battery_timer = g_timeout_add_seconds(60, on_battery_poll_tick, NULL);

    gtk_main();
    if (g_app.battery_timer) {
        g_source_remove(g_app.battery_timer);
        g_app.battery_timer = 0;
    }
    rapoo_ui_cleanup();
    mchose_close(&g_app.dev);
    return 0;
}

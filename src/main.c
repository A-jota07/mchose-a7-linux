#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mchose_hid.h"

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
    "#EF4444", /* Estágio 1: Vermelho */
    "#3B82F6", /* Estágio 2: Azul */
    "#10B981", /* Estágio 3: Verde */
    "#F59E0B", /* Estágio 4: Âmbar */
    "#06B6D4", /* Estágio 5: Ciano */
    "#A855F7"  /* Estágio 6: Roxo */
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
    GtkWidget *perm_banner;
    GtkWidget *lbl_device_name;
    GtkWidget *lbl_conn_mode;
    GtkWidget *lbl_battery;
    GtkWidget *lbl_fw;
    GtkWidget *lbl_status_msg;
    GtkWidget *stack;
    GtkWidget *nav_btn[3];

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
    GtkWidget *cmb_sleep;

    /* Button mapping widgets */
    GtkWidget *cmb_btn_map[5];
} AppState;

static AppState g_app;

static const char *MINIMAL_CSS =
    "window { background-color: #090a0f; color: #f4f4f5; font-family: 'Inter', 'Ubuntu', 'Cantarell', system-ui, sans-serif; }\n"
    ".top-bar { background-color: #0e1017; border-bottom: 1px solid #1f2430; padding: 14px 24px; }\n"
    ".app-title { font-size: 16px; font-weight: 800; color: #ffffff; letter-spacing: 0.3px; }\n"
    ".app-subtitle { font-size: 11px; color: #71717a; }\n"
    ".nav-bar { background-color: #0e1017; border-bottom: 1px solid #1f2430; padding: 0 24px; }\n"
    ".nav-tab { background: transparent; color: #a1a1aa; border: none; border-bottom: 2px solid transparent; border-radius: 0; padding: 12px 18px; font-size: 13px; font-weight: 600; }\n"
    ".nav-tab:hover { color: #f4f4f5; background-color: #141722; }\n"
    ".nav-tab-active { background: transparent; color: #38bdf8; border: none; border-bottom: 2px solid #38bdf8; border-radius: 0; padding: 12px 18px; font-size: 13px; font-weight: 700; }\n"
    ".badge-conn { background-color: #161923; color: #cbd5e1; border: 1px solid #272c3a; border-radius: 999px; padding: 4px 12px; font-size: 11px; font-weight: 600; }\n"
    ".badge-bat { background-color: #052e16; color: #4ade80; border: 1px solid #166534; border-radius: 999px; padding: 4px 12px; font-size: 11px; font-weight: 700; }\n"
    ".banner-warn { background-color: #2e1a05; color: #fbbf24; border: 1px solid #92400e; border-radius: 10px; padding: 12px 16px; }\n"
    ".card { background-color: #11131c; border: 1px solid #1e2230; border-radius: 12px; padding: 18px 20px; }\n"
    ".card-active { background-color: #131929; border: 1px solid #0284c7; border-radius: 12px; padding: 14px 18px; }\n"
    ".card-row { background-color: #11131c; border: 1px solid #1e2230; border-radius: 10px; padding: 12px 16px; }\n"
    ".section-title { font-size: 14px; font-weight: 700; color: #f4f4f5; }\n"
    ".section-desc { font-size: 12px; color: #71717a; }\n"
    ".btn-ghost { background-color: #161923; color: #a1a1aa; border: 1px solid #262b3c; border-radius: 8px; padding: 6px 12px; font-size: 12px; font-weight: 600; }\n"
    ".btn-ghost:hover { background-color: #1f2433; color: #ffffff; }\n"
    ".btn-pill-active { background: #0284c7; color: #ffffff; border: 1px solid #38bdf8; border-radius: 8px; padding: 6px 12px; font-size: 12px; font-weight: 700; }\n"
    ".btn-primary { background: #2563eb; color: #ffffff; border: 1px solid #3b82f6; border-radius: 8px; padding: 7px 14px; font-size: 12px; font-weight: 700; }\n"
    ".btn-primary:hover { background: #1d4ed8; }\n"
    ".btn-danger { background-color: #2a0a0a; color: #f87171; border: 1px solid #7f1d1d; border-radius: 8px; padding: 7px 14px; font-size: 12px; font-weight: 600; }\n"
    ".btn-danger:hover { background-color: #450a0a; color: #ffffff; }\n"
    "scale trough { background-color: #1e2230; border-radius: 999px; min-height: 6px; }\n"
    "scale highlight { background-color: #38bdf8; border-radius: 999px; }\n"
    "scale slider { min-width: 14px; min-height: 14px; border-radius: 999px; }\n"
    "spinbutton, combobox button, entry { background-color: #090a0f; color: #f4f4f5; border: 1px solid #272c3a; border-radius: 7px; padding: 4px 8px; font-size: 12px; }\n"
    ".footer-bar { background-color: #0e1017; border-top: 1px solid #1f2430; padding: 8px 24px; font-size: 11px; color: #71717a; }\n";

static void set_status_msg(const char *msg) {
    if (g_app.lbl_status_msg) {
        gtk_label_set_text(GTK_LABEL(g_app.lbl_status_msg), msg);
    }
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
    gtk_range_set_value(GTK_RANGE(g_app.scale_angle), g_app.cfg.rotate_val * 4);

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
        return;
    }

    if (!mchose_open(&g_app.dev)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
        return;
    }

    if (!mchose_read_status(&g_app.dev, &g_app.status)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
        return;
    }

    if (!mchose_read_config(&g_app.dev, &g_app.cfg)) {
        g_app.connected = false;
        set_status_msg(g_app.dev.last_error);
        populate_ui_from_state();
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
}

static void on_nav_tab_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    int idx = GPOINTER_TO_INT(user_data);
    const char *pages[3] = { "dpi", "perf", "buttons" };
    gtk_stack_set_visible_child_name(GTK_STACK(g_app.stack), pages[idx]);
    for (int i = 0; i < 3; i++) {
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
    } else {
        set_status_msg("Permissão cancelada. Você também pode rodar: sudo ./install-udev.sh");
    }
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
    if (g_app.updating_ui || !g_app.connected) return;
    schedule_perf_save();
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
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 18);
    gtk_widget_set_margin_bottom(vbox, 18);

    /* Polling Rate Card */
    GtkWidget *rate_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(rate_card), "card");

    GtkWidget *lbl_rate = gtk_label_new("Taxa de Atualização (Polling Rate)");
    gtk_widget_set_halign(lbl_rate, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_rate), "section-title");
    GtkWidget *lbl_rate_d = gtk_label_new("Frequência de comunicação entre o mouse e o computador (1000 Hz a 4000 Hz recomendado para jogos).");
    gtk_widget_set_halign(lbl_rate_d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_rate_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(rate_card), lbl_rate, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rate_card), lbl_rate_d, FALSE, FALSE, 0);

    GtkWidget *rate_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    for (int i = 0; i < 6; i++) {
        char rbuf[32];
        snprintf(rbuf, sizeof(rbuf), "%d Hz", POLLING_RATES[i]);
        g_app.btn_rate[i] = gtk_button_new_with_label(rbuf);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_rate[i]), "btn-ghost");
        g_signal_connect(g_app.btn_rate[i], "clicked", G_CALLBACK(on_rate_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(rate_hbox), g_app.btn_rate[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(rate_card), rate_hbox, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), rate_card, FALSE, FALSE, 0);

    /* LOD & Sensor Mode lado a lado */
    GtkWidget *mid_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);

    GtkWidget *lod_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(lod_card), "card");
    GtkWidget *lbl_lod = gtk_label_new("Altura de Descolagem (LOD)");
    gtk_widget_set_halign(lbl_lod, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_lod), "section-title");
    GtkWidget *lbl_lod_d = gtk_label_new("Distância em que o sensor para de rastrear ao levantar.");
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
    gtk_box_pack_start(GTK_BOX(mid_hbox), lod_card, TRUE, TRUE, 0);

    GtkWidget *gm_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(gm_card), "card");
    GtkWidget *lbl_gm = gtk_label_new("Modo de Energia PAW3950");
    gtk_widget_set_halign(lbl_gm, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_gm), "section-title");
    GtkWidget *lbl_gm_d = gtk_label_new("Equilíbrio entre bateria e velocidade de quadros.");
    gtk_widget_set_halign(lbl_gm_d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_gm_d), "section-desc");
    gtk_box_pack_start(GTK_BOX(gm_card), lbl_gm, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gm_card), lbl_gm_d, FALSE, FALSE, 0);

    GtkWidget *gm_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    const char *gms[3] = { "Normal", "E-Sports", "20K FPS" };
    for (int i = 0; i < 3; i++) {
        g_app.btn_gamemode[i] = gtk_button_new_with_label(gms[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_app.btn_gamemode[i]), "btn-ghost");
        g_signal_connect(g_app.btn_gamemode[i], "clicked", G_CALLBACK(on_gamemode_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(gm_btns), g_app.btn_gamemode[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(gm_card), gm_btns, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mid_hbox), gm_card, TRUE, TRUE, 0);

    gtk_box_pack_start(GTK_BOX(vbox), mid_hbox, FALSE, FALSE, 0);

    /* Filtros do Sensor */
    GtkWidget *sw_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 20);
    gtk_style_context_add_class(gtk_widget_get_style_context(sw_card), "card");

    const char *sw_titles[3] = { "Motion Sync", "Angle Snapping", "Ripple Control" };
    const char *sw_descs[3]  = { "Sincroniza leitura com o USB", "Retifica linhas horizontais/verticais", "Suaviza jitter em DPI muito alto" };
    GtkWidget **sw_ptrs[3]   = { &g_app.sw_motion_sync, &g_app.sw_angle_snap, &g_app.sw_ripple };

    for (int i = 0; i < 3; i++) {
        GtkWidget *item = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        GtkWidget *lt = gtk_label_new(sw_titles[i]);
        gtk_widget_set_halign(lt, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(lt), "section-title");
        GtkWidget *ld = gtk_label_new(sw_descs[i]);
        gtk_widget_set_halign(ld, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(ld), "section-desc");
        gtk_box_pack_start(GTK_BOX(tbox), lt, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(tbox), ld, FALSE, FALSE, 0);

        *sw_ptrs[i] = gtk_switch_new();
        gtk_widget_set_valign(*sw_ptrs[i], GTK_ALIGN_CENTER);
        g_signal_connect(*sw_ptrs[i], "state-set", G_CALLBACK(on_sensor_switch_set), GINT_TO_POINTER(i));

        gtk_box_pack_start(GTK_BOX(item), tbox, TRUE, TRUE, 0);
        gtk_box_pack_end(GTK_BOX(item), *sw_ptrs[i], FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(sw_card), item, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(vbox), sw_card, FALSE, FALSE, 0);

    /* Ajustes Finos: Debounce, Rotação e Hibernação */
    GtkWidget *tune_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(tune_card), "card");

    GtkWidget *deb_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *lbl_deb = gtk_label_new("Debounce dos Cliques (ms)");
    gtk_widget_set_size_request(lbl_deb, 220, -1);
    gtk_widget_set_halign(lbl_deb, GTK_ALIGN_START);
    g_app.scale_debounce = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 30, 1);
    gtk_scale_set_value_pos(GTK_SCALE(g_app.scale_debounce), GTK_POS_RIGHT);
    g_signal_connect(g_app.scale_debounce, "value-changed", G_CALLBACK(on_perf_extra_changed), NULL);
    gtk_box_pack_start(GTK_BOX(deb_row), lbl_deb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(deb_row), g_app.scale_debounce, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(tune_card), deb_row, FALSE, FALSE, 0);

    GtkWidget *ang_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *lbl_ang = gtk_label_new("Rotação do Sensor (-28° a +28°)");
    gtk_widget_set_size_request(lbl_ang, 220, -1);
    gtk_widget_set_halign(lbl_ang, GTK_ALIGN_START);
    g_app.scale_angle = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, -28, 28, 4);
    gtk_scale_set_value_pos(GTK_SCALE(g_app.scale_angle), GTK_POS_RIGHT);
    g_signal_connect(g_app.scale_angle, "value-changed", G_CALLBACK(on_perf_extra_changed), NULL);
    gtk_box_pack_start(GTK_BOX(ang_row), lbl_ang, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ang_row), g_app.scale_angle, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(tune_card), ang_row, FALSE, FALSE, 0);

    GtkWidget *slp_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *lbl_slp = gtk_label_new("Tempo para Hibernação");
    gtk_widget_set_size_request(lbl_slp, 220, -1);
    gtk_widget_set_halign(lbl_slp, GTK_ALIGN_START);
    g_app.cmb_sleep = gtk_combo_box_text_new();
    const char *sleep_labels[7] = { "Desativado", "10 Segundos", "30 Segundos", "1 Minuto", "5 Minutos", "10 Minutos", "30 Minutos" };
    for (int i = 0; i < 7; i++) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_app.cmb_sleep), sleep_labels[i]);
    }
    g_signal_connect(g_app.cmb_sleep, "changed", G_CALLBACK(on_perf_extra_changed), NULL);
    gtk_box_pack_start(GTK_BOX(slp_row), lbl_slp, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(slp_row), g_app.cmb_sleep, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tune_card), slp_row, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox), tune_card, FALSE, FALSE, 0);
    return wrap_scrolled(vbox);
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

int main(int argc, char **argv) {
    /* CLI mode: restaura configuração salva silenciosamente (usado no login/autostart) */
    if (argc > 1 && strcmp(argv[1], "--apply-saved") == 0) {
        if (!mchose_find_device(&g_app.dev) || !mchose_open(&g_app.dev)) {
            return 1;
        }
        if (!mchose_read_status(&g_app.dev, &g_app.status) || !mchose_read_config(&g_app.dev, &g_app.cfg)) {
            mchose_close(&g_app.dev);
            return 1;
        }
        if (mchose_load_local_config(&g_app.cfg)) {
            bool is_wireless = (g_app.status.connect_mode != 0);
            mchose_apply_full_config(&g_app.dev, &g_app.cfg, is_wireless);
        } else {
            mchose_save_local_config(&g_app.cfg);
        }
        mchose_close(&g_app.dev);
        return 0;
    }

    /* CLI mode: inspeção rápida no terminal */
    if (argc > 1 && strcmp(argv[1], "--status") == 0) {
        if (!mchose_find_device(&g_app.dev)) {
            fprintf(stderr, "Erro: %s\n", g_app.dev.last_error);
            return 1;
        }
        if (!mchose_open(&g_app.dev)) {
            fprintf(stderr, "Erro: %s\n", g_app.dev.last_error);
            return 1;
        }
        if (!mchose_read_status(&g_app.dev, &g_app.status) || !mchose_read_config(&g_app.dev, &g_app.cfg)) {
            fprintf(stderr, "Erro ao ler dados: %s\n", g_app.dev.last_error);
            mchose_close(&g_app.dev);
            return 1;
        }
        bool is_wireless = (g_app.status.connect_mode != 0);
        uint8_t stage = is_wireless ? g_app.cfg.g_dpi_index : g_app.cfg.usb_dpi_index;
        uint8_t rate  = is_wireless ? g_app.cfg.g_rate_index : g_app.cfg.usb_rate_index;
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
        mchose_close(&g_app.dev);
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
    gtk_window_set_title(GTK_WINDOW(g_app.window), "MCHOSE Control — A7 V2 Ultra");
    gtk_window_set_default_size(GTK_WINDOW(g_app.window), 820, 600);
    gtk_widget_set_size_request(g_app.window, 640, 460);
    g_signal_connect(g_app.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *root_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(g_app.window), root_vbox);

    /* Barra Superior Minimalista */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(header), "top-bar");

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
    const char *nav_labels[3] = { "Sensibilidade (DPI)", "Desempenho & Sensor", "Botões" };
    for (int i = 0; i < 3; i++) {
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
    gtk_box_pack_start(GTK_BOX(root_vbox), g_app.stack, TRUE, TRUE, 0);

    /* Rodapé de Status */
    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(footer), "footer-bar");
    g_app.lbl_status_msg = gtk_label_new("Pronto.");
    gtk_widget_set_halign(g_app.lbl_status_msg, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(footer), g_app.lbl_status_msg, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(root_vbox), footer, FALSE, FALSE, 0);

    gtk_widget_show_all(g_app.window);
    refresh_device_state();

    gtk_main();
    mchose_close(&g_app.dev);
    return 0;
}

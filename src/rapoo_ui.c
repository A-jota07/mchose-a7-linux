#include "rapoo_ui.h"
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ===================== Shared Asset Loader ===================== */

GdkPixbuf *app_load_asset_pixbuf(const char *filename, int max_w, int max_h) {
    const char *candidates[4] = { NULL, NULL, NULL, NULL };
    char p1[512], p2[512], p3[512], p4[512];

    snprintf(p1, sizeof(p1), "assets/%s", filename);
    candidates[0] = p1;

    char exe_buf[512];
    ssize_t elen = readlink("/proc/self/exe", exe_buf, sizeof(exe_buf) - 1);
    if (elen > 0) {
        exe_buf[elen] = '\0';
        char *dir = dirname(exe_buf);
        snprintf(p2, sizeof(p2), "%s/assets/%s", dir, filename);
        snprintf(p3, sizeof(p3), "%s/../share/mchose-a7-control/assets/%s", dir, filename);
        candidates[1] = p2;
        candidates[2] = p3;
    }

    snprintf(p4, sizeof(p4), "/usr/local/share/mchose-a7-control/assets/%s", filename);
    candidates[3] = p4;

    for (int i = 0; i < 4; i++) {
        if (!candidates[i]) continue;
        if (access(candidates[i], R_OK) == 0) {
            GError *err = NULL;
            GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(
                candidates[i], max_w, max_h, TRUE, &err);
            if (err) g_error_free(err);
            if (pb) return pb;
        }
    }
    return NULL;
}

/* ===================== Reusable Hz Meter Page ===================== */

typedef struct {
    HzActiveCheckFn is_active_fn;
    gpointer user_data;

    GtkWidget *lbl_current;
    GtkWidget *lbl_peak;
    GtkWidget *lbl_avg;
    GtkWidget *lbl_interval;
    GtkWidget *drawing_area;

    gint64 timestamps[16384];
    int ts_head;
    int ts_count;
    int current;
    int peak;
    double sum;
    int samples;
    int history[80];
    int hist_idx;
    double trail_x[24];
    double trail_y[24];
    int trail_count;
    guint timer_id;
} HzMeterState;

static void on_hz_meter_destroy(GtkWidget *w, gpointer data) {
    (void)w;
    HzMeterState *st = (HzMeterState *)data;
    if (st->timer_id) {
        g_source_remove(st->timer_id);
        st->timer_id = 0;
    }
    g_free(st);
}

static void on_hz_meter_reset(GtkButton *btn, gpointer data) {
    (void)btn;
    HzMeterState *st = (HzMeterState *)data;
    st->ts_head = 0;
    st->ts_count = 0;
    st->current = 0;
    st->peak = 0;
    st->sum = 0.0;
    st->samples = 0;
    memset(st->history, 0, sizeof(st->history));
    st->hist_idx = 0;
    st->trail_count = 0;
    gtk_label_set_text(GTK_LABEL(st->lbl_current), "0 Hz");
    gtk_label_set_text(GTK_LABEL(st->lbl_peak), "0 Hz");
    gtk_label_set_text(GTK_LABEL(st->lbl_avg), "0 Hz");
    gtk_label_set_text(GTK_LABEL(st->lbl_interval), "-- ms");
    gtk_widget_queue_draw(st->drawing_area);
}

static void on_hz_meter_realize(GtkWidget *w, gpointer data) {
    (void)data;
    GdkWindow *win = gtk_widget_get_window(w);
    if (win) {
        gdk_window_set_event_compression(win, FALSE);
    }
}

static gboolean on_hz_meter_motion(GtkWidget *w, GdkEventMotion *ev, gpointer data) {
    (void)w;
    HzMeterState *st = (HzMeterState *)data;
    gint64 now = g_get_monotonic_time();

    st->timestamps[st->ts_head] = now;
    st->ts_head = (st->ts_head + 1) % 16384;
    if (st->ts_count < 16384) st->ts_count++;

    if (st->trail_count < 24) {
        st->trail_x[st->trail_count] = ev->x;
        st->trail_y[st->trail_count] = ev->y;
        st->trail_count++;
    } else {
        memmove(&st->trail_x[0], &st->trail_x[1], sizeof(double) * 23);
        memmove(&st->trail_y[0], &st->trail_y[1], sizeof(double) * 23);
        st->trail_x[23] = ev->x;
        st->trail_y[23] = ev->y;
    }
    return FALSE;
}

static gboolean on_hz_meter_tick(gpointer data) {
    HzMeterState *st = (HzMeterState *)data;
    if (st->is_active_fn && !st->is_active_fn(st->user_data)) {
        return G_SOURCE_CONTINUE;
    }

    gint64 now = g_get_monotonic_time();
    gint64 window_us = 500000;
    int events_in_window = 0;

    for (int i = 0; i < st->ts_count; i++) {
        int idx = (st->ts_head - 1 - i + 16384) % 16384;
        if (now - st->timestamps[idx] <= window_us) {
            events_in_window++;
        } else {
            break;
        }
    }

    int hz = events_in_window * 2;
    st->current = hz;
    if (hz > 0) {
        if (hz > st->peak) st->peak = hz;
        st->sum += (double)hz;
        st->samples++;
    } else if (st->trail_count > 0) {
        st->trail_count--;
        if (st->trail_count > 0) {
            memmove(&st->trail_x[0], &st->trail_x[1], sizeof(double) * st->trail_count);
            memmove(&st->trail_y[0], &st->trail_y[1], sizeof(double) * st->trail_count);
        }
    }

    st->history[st->hist_idx] = hz;
    st->hist_idx = (st->hist_idx + 1) % 80;

    char buf[64];
    snprintf(buf, sizeof(buf), "%d Hz", st->current);
    gtk_label_set_text(GTK_LABEL(st->lbl_current), buf);

    snprintf(buf, sizeof(buf), "%d Hz", st->peak);
    gtk_label_set_text(GTK_LABEL(st->lbl_peak), buf);

    int avg = st->samples > 0 ? (int)(st->sum / st->samples) : 0;
    snprintf(buf, sizeof(buf), "%d Hz", avg);
    gtk_label_set_text(GTK_LABEL(st->lbl_avg), buf);

    if (hz > 0) snprintf(buf, sizeof(buf), "%.2f ms", 1000.0 / (double)hz);
    else snprintf(buf, sizeof(buf), "-- ms");
    gtk_label_set_text(GTK_LABEL(st->lbl_interval), buf);

    gtk_widget_queue_draw(st->drawing_area);
    return G_SOURCE_CONTINUE;
}

static gboolean on_hz_meter_draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    HzMeterState *st = (HzMeterState *)data;
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);

    double r = 12.0;
    cairo_new_sub_path(cr);
    cairo_arc(cr, w - r - 1, r + 1, r, -G_PI / 2, 0);
    cairo_arc(cr, w - r - 1, h - r - 1, r, 0, G_PI / 2);
    cairo_arc(cr, r + 1, h - r - 1, r, G_PI / 2, G_PI);
    cairo_arc(cr, r + 1, r + 1, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);

    cairo_set_source_rgb(cr, 0.980, 0.976, 0.996);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.878, 0.847, 0.957);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);

    cairo_set_source_rgba(cr, 0.486, 0.365, 0.980, 0.08);
    cairo_set_line_width(cr, 1.0);
    for (int g = 1; g <= 3; g++) {
        double gy = (h * g) / 4.0;
        cairo_move_to(cr, 12, gy);
        cairo_line_to(cr, w - 12, gy);
    }
    cairo_stroke(cr);

    int max_scale = 1200;
    if (st->peak > 1100) max_scale = 2200;
    if (st->peak > 2100) max_scale = 4400;
    if (st->peak > 4200) max_scale = 8500;

    double pad_x = 14.0;
    double usable_w = w - pad_x * 2.0;
    double step_x = usable_w / 79.0;

    cairo_new_path(cr);
    for (int i = 0; i < 80; i++) {
        int val = st->history[(st->hist_idx + i) % 80];
        double ratio = (double)val / (double)max_scale;
        if (ratio > 1.0) ratio = 1.0;
        double px = pad_x + i * step_x;
        double py = (h - 14.0) - ratio * (h - 32.0);
        if (i == 0) cairo_move_to(cr, px, py);
        else cairo_line_to(cr, px, py);
    }
    cairo_set_source_rgba(cr, 0.118, 0.400, 0.961, 0.78);
    cairo_set_line_width(cr, 2.2);
    cairo_stroke_preserve(cr);

    cairo_line_to(cr, pad_x + usable_w, h - 14.0);
    cairo_line_to(cr, pad_x, h - 14.0);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.118, 0.400, 0.961, 0.10);
    cairo_fill(cr);

    if (st->trail_count > 1) {
        for (int i = 1; i < st->trail_count; i++) {
            double alpha = (double)i / (double)st->trail_count;
            cairo_set_source_rgba(cr, 0.118, 0.400, 0.961, alpha * 0.45);
            cairo_set_line_width(cr, 1.5 + alpha * 2.5);
            cairo_move_to(cr, st->trail_x[i - 1], st->trail_y[i - 1]);
            cairo_line_to(cr, st->trail_x[i], st->trail_y[i]);
            cairo_stroke(cr);
        }
    }

    if (st->current == 0) {
        cairo_select_font_face(cr, "Inter", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 13.0);
        const char *hint = "Mova o mouse rapidamente em círculos aqui dentro para medir o Polling Rate";
        cairo_text_extents_t ext;
        cairo_text_extents(cr, hint, &ext);
        cairo_set_source_rgb(cr, 0.463, 0.427, 0.561);
        cairo_move_to(cr, (w - ext.width) / 2.0, (h + ext.height) / 2.0);
        cairo_show_text(cr, hint);
    }
    return FALSE;
}

GtkWidget *app_create_hz_meter_page(HzActiveCheckFn is_active_fn, gpointer user_data) {
    HzMeterState *st = g_new0(HzMeterState, 1);
    st->is_active_fn = is_active_fn;
    st->user_data = user_data;

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 18);
    gtk_widget_set_margin_bottom(vbox, 18);
    g_signal_connect(vbox, "destroy", G_CALLBACK(on_hz_meter_destroy), st);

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
    g_signal_connect(btn_reset, "clicked", G_CALLBACK(on_hz_meter_reset), st);
    gtk_box_pack_end(GTK_BOX(top_card), btn_reset, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), top_card, FALSE, FALSE, 0);

    GtkWidget *metrics_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    const char *m_titles[4] = { "ATUAL", "PICO", "MÉDIA", "INTERVALO" };
    const char *m_inits[4]  = { "0 Hz", "0 Hz", "0 Hz", "-- ms" };
    GtkWidget **m_ptrs[4]   = { &st->lbl_current, &st->lbl_peak, &st->lbl_avg, &st->lbl_interval };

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

    st->drawing_area = gtk_drawing_area_new();
    gtk_widget_set_size_request(st->drawing_area, -1, 240);
    gtk_widget_add_events(st->drawing_area, GDK_POINTER_MOTION_MASK);
    g_signal_connect(st->drawing_area, "realize", G_CALLBACK(on_hz_meter_realize), st);
    g_signal_connect(st->drawing_area, "motion-notify-event", G_CALLBACK(on_hz_meter_motion), st);
    g_signal_connect(st->drawing_area, "draw", G_CALLBACK(on_hz_meter_draw), st);
    gtk_box_pack_start(GTK_BOX(vbox), st->drawing_area, TRUE, TRUE, 0);

    st->timer_id = g_timeout_add(100, on_hz_meter_tick, st);
    return vbox;
}

/* ===================== Rapoo MT760 UI State ===================== */

static const int RAPOO_RATES[4] = { 125, 250, 500, 1000 };

static const char *RAPOO_DPI_COLORS[RAPOO_MAX_DPI_STAGES] = {
    "#2563EB", "#0EA5E9", "#10B981", "#8B5CF6", "#F59E0B", "#EF4444", "#EC4899"
};

/* Visual 2-column grid order matching Image 2 (slot indices in rapoo_hid.c) */
static const int RAPOO_GRID_SLOTS[11] = {
    0,  /* Left */
    1,  /* Middle */
    2,  /* Right */
    5,  /* Forward */
    6,  /* Back */
    4,  /* DPI cycle+ */
    3,  /* DIY */
    9,  /* Roller forward */
    10, /* Roller back */
    7,  /* Roller left */
    8   /* Roller right */
};

typedef struct {
    RapooDevice dev;
    RapooStatus status;
    RapooConfig cfg;
    bool connected;
    bool updating_ui;
    guint dpi_save_timer;

    GtkWindow *parent_window;
    RapooVoidCallback on_back_home;
    RapooVoidCallback on_fix_udev;
    RapooVoidCallback on_state_changed;
    gpointer cb_data;

    GtkWidget *perm_banner;
    GtkWidget *lbl_title;
    GtkWidget *lbl_subtitle;
    GtkWidget *lbl_conn;
    GtkWidget *lbl_battery;
    GtkWidget *lbl_status_msg;

    GtkWidget *sub_stack;
    GtkWidget *nav_btn[6];

    /* DPI widgets */
    GtkWidget *btn_dpi_select[RAPOO_MAX_DPI_STAGES];
    GtkWidget *sw_dpi_enable[RAPOO_MAX_DPI_STAGES];
    GtkWidget *scale_dpi[RAPOO_MAX_DPI_STAGES];
    GtkWidget *spin_dpi[RAPOO_MAX_DPI_STAGES];
    GtkWidget *box_dpi_row[RAPOO_MAX_DPI_STAGES];

    /* Remap widgets */
    int selected_slot;
    int active_mode_tab;   /* 0=Common, 1=Combination, 2=Macro */
    int active_common_tab; /* 0=Basic, 1=Extended, 2=Keyboard */
    GtkWidget *btn_slot[RAPOO_NUM_BUTTONS];
    GtkWidget *lbl_slot_func[RAPOO_NUM_BUTTONS];
    GtkWidget *lbl_selected_info;
    GtkWidget *mode_pill[3];
    GtkWidget *mode_stack;
    GtkWidget *common_subtab[3];
    GtkWidget *common_stack;
    GtkWidget *chk_mod[4]; /* Ctrl, Shift, Alt, Super */
    GtkWidget *cmb_combo_key;
    GtkWidget *macro_assign_list;

    /* Parameters (Hz) widgets */
    GtkWidget *btn_rate[4];
    GtkWidget *lbl_info_fw;
    GtkWidget *lbl_info_usb;

    /* Macro Editor widgets */
    int selected_macro;
    GtkWidget *macro_list_box;
    GtkWidget *entry_macro_name;
    GtkWidget *cmb_macro_repeat;
    GtkWidget *spin_macro_count;
    GtkWidget *macro_steps_box;
    GtkWidget *cmb_step_type;
    GtkWidget *cmb_step_key;
    GtkWidget *spin_step_delay;

    /* Cross-Computer (M+) widgets */
    RapooCrossInfo cross_info;
    bool cross_loaded;
    GtkWidget *cross_cards_box;
    GtkWidget *lbl_cross_summary;
    GtkWidget *sw_edge_switch;
    guint edge_timer;
    gint64 edge_cooldown_until_us;
} RapooUIState;

static RapooUIState g_rapoo;

static void rapoo_set_status(const char *msg) {
    if (g_rapoo.lbl_status_msg) {
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_status_msg), msg);
    }
}

static void rapoo_set_pill(GtkWidget *btn, bool active, const char *active_cls, const char *inactive_cls) {
    GtkStyleContext *ctx = gtk_widget_get_style_context(btn);
    if (active) {
        gtk_style_context_remove_class(ctx, inactive_cls);
        gtk_style_context_add_class(ctx, active_cls);
    } else {
        gtk_style_context_remove_class(ctx, active_cls);
        gtk_style_context_add_class(ctx, inactive_cls);
    }
}

static GtkWidget *rapoo_wrap_scrolled(GtkWidget *child) {
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sc), child);
    return sc;
}

static void rapoo_populate_macro_ui(void);
static void rapoo_populate_cross_ui(void);

static void rapoo_populate_ui(void) {
    g_rapoo.updating_ui = true;

    if (!g_rapoo.connected) {
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_title), "Rapoo MT760 Mini");
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_subtitle),
                           g_rapoo.dev.permission_denied
                               ? "Sem permissão USB — clique em Configurar Regra udev"
                               : "Conecte o receptor 2.4G ou cabo USB Rapoo");
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_conn), "Desconectado");
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_battery), "--%");
        gtk_widget_set_visible(g_rapoo.perm_banner, g_rapoo.dev.permission_denied);
    } else {
        gtk_widget_set_visible(g_rapoo.perm_banner, false);
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_title),
                           g_rapoo.dev.model_name[0] ? g_rapoo.dev.model_name : "Rapoo MT760 Mini");

        char sub[512];
        snprintf(sub, sizeof(sub), "FW Mouse %s  •  Receptor %s  •  %s",
                 g_rapoo.status.mouse_fw, g_rapoo.status.dongle_fw, g_rapoo.dev.hidraw_path);
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_subtitle), sub);
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_conn),
                           g_rapoo.status.is_wireless ? "2.4G Wireless" : "USB Com Fio");

        char bat[48];
        snprintf(bat, sizeof(bat), "%s%u%%",
                 g_rapoo.status.charge_status == 2 ? "⚡ " : "🔋 ",
                 g_rapoo.status.battery_level);
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_battery), bat);
    }

    /* DPI rows */
    for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
        bool is_active = (i == g_rapoo.cfg.current_dpi_index);
        rapoo_set_pill(g_rapoo.box_dpi_row[i], is_active, "card-active", "card-row");
        rapoo_set_pill(g_rapoo.btn_dpi_select[i], is_active, "rapoo-pill-active", "btn-ghost");
        gtk_button_set_label(GTK_BUTTON(g_rapoo.btn_dpi_select[i]), is_active ? "Ativo" : "Usar");
        gtk_switch_set_active(GTK_SWITCH(g_rapoo.sw_dpi_enable[i]), g_rapoo.cfg.dpi_enabled[i]);
        gtk_range_set_value(GTK_RANGE(g_rapoo.scale_dpi[i]), g_rapoo.cfg.dpi[i]);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_rapoo.spin_dpi[i]), g_rapoo.cfg.dpi[i]);
        gtk_widget_set_sensitive(g_rapoo.scale_dpi[i], g_rapoo.cfg.dpi_enabled[i]);
        gtk_widget_set_sensitive(g_rapoo.spin_dpi[i], g_rapoo.cfg.dpi_enabled[i]);
    }

    /* Button grid (11 buttons) */
    int def_cnt = 0;
    const RapooButtonDef *bdefs = rapoo_get_button_defs(&def_cnt);
    for (int s = 0; s < RAPOO_NUM_BUTTONS; s++) {
        bool sel = (s == g_rapoo.selected_slot);
        rapoo_set_pill(g_rapoo.btn_slot[s], sel, "rapoo-slot-selected", "rapoo-slot");

        char fbuf[64];
        rapoo_func_label(&g_rapoo.cfg.buttons[s], fbuf, sizeof(fbuf));
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_slot_func[s]), fbuf);
    }

    if (g_rapoo.lbl_selected_info && g_rapoo.selected_slot >= 0 && g_rapoo.selected_slot < def_cnt) {
        char fbuf[64], ibuf[160];
        rapoo_func_label(&g_rapoo.cfg.buttons[g_rapoo.selected_slot], fbuf, sizeof(fbuf));
        snprintf(ibuf, sizeof(ibuf), "Botão selecionado: <b>%s</b>  →  <span foreground='#1E66F5'>%s</span>",
                 bdefs[g_rapoo.selected_slot].label, fbuf);
        gtk_label_set_markup(GTK_LABEL(g_rapoo.lbl_selected_info), ibuf);
    }

    /* Polling Rate pills */
    for (int i = 0; i < 4; i++) {
        rapoo_set_pill(g_rapoo.btn_rate[i], g_rapoo.cfg.polling_rate_hz == RAPOO_RATES[i],
                       "rapoo-pill-active", "btn-ghost");
    }

    if (g_rapoo.lbl_info_fw) {
        char info[512];
        if (g_rapoo.connected) {
            snprintf(info, sizeof(info),
                     "Firmware Mouse: %s  |  Firmware Receptor: %s  |  VID:PID %04X:%04X  |  %s",
                     g_rapoo.status.mouse_fw, g_rapoo.status.dongle_fw,
                     g_rapoo.dev.vid, g_rapoo.dev.pid, g_rapoo.dev.hidraw_path);
        } else {
            snprintf(info, sizeof(info), "Dispositivo offline (exibindo perfil salvo localmente)");
        }
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_info_fw), info);
    }

    rapoo_populate_macro_ui();
    rapoo_populate_cross_ui();
    g_rapoo.updating_ui = false;
}

void rapoo_ui_refresh(void) {
    rapoo_close(&g_rapoo.dev);
    rapoo_load_local_config(&g_rapoo.cfg);

    if (!rapoo_find_device(&g_rapoo.dev) || !rapoo_open(&g_rapoo.dev)) {
        g_rapoo.connected = false;
        rapoo_set_status(g_rapoo.dev.last_error);
        rapoo_populate_ui();
        if (g_rapoo.on_state_changed) g_rapoo.on_state_changed(g_rapoo.cb_data);
        return;
    }

    if (!rapoo_read_status(&g_rapoo.dev, &g_rapoo.status)) {
        g_rapoo.connected = false;
        rapoo_set_status(g_rapoo.dev.last_error);
        rapoo_populate_ui();
        if (g_rapoo.on_state_changed) g_rapoo.on_state_changed(g_rapoo.cb_data);
        return;
    }

    RapooConfig hw_cfg = g_rapoo.cfg;
    if (rapoo_read_config(&g_rapoo.dev, &hw_cfg)) {
        /* Keep local macros while syncing hardware DPI, Hz, and button slots */
        for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
            g_rapoo.cfg.dpi[i] = hw_cfg.dpi[i];
            g_rapoo.cfg.dpi_enabled[i] = hw_cfg.dpi_enabled[i];
        }
        g_rapoo.cfg.current_dpi_index = hw_cfg.current_dpi_index;
        g_rapoo.cfg.polling_rate_hz = hw_cfg.polling_rate_hz;
        memcpy(g_rapoo.cfg.rate_reserved, hw_cfg.rate_reserved, 3);
        memcpy(g_rapoo.cfg.dpi_idx_reserved, hw_cfg.dpi_idx_reserved, 3);
        memcpy(g_rapoo.cfg.buttons, hw_cfg.buttons, sizeof(hw_cfg.buttons));
        rapoo_save_local_config(&g_rapoo.cfg);
    }
    g_rapoo.cross_loaded = rapoo_read_cross_info(&g_rapoo.dev, &g_rapoo.cross_info);

    g_rapoo.connected = true;
    char msg[160];
    snprintf(msg, sizeof(msg), "✓ Rapoo sincronizado: %u DPI (Nível %u/7)  •  %u Hz  •  Bateria %u%%",
             g_rapoo.cfg.dpi[g_rapoo.cfg.current_dpi_index],
             g_rapoo.cfg.current_dpi_index + 1,
             g_rapoo.cfg.polling_rate_hz,
             g_rapoo.status.battery_level);
    rapoo_set_status(msg);
    rapoo_populate_ui();
    if (g_rapoo.on_state_changed) g_rapoo.on_state_changed(g_rapoo.cb_data);
}

bool rapoo_ui_is_connected(void) { return g_rapoo.connected; }
bool rapoo_ui_has_permission_denied(void) { return g_rapoo.dev.permission_denied; }

bool rapoo_ui_get_battery(uint8_t *level, bool *charging) {
    if (!g_rapoo.connected) return false;
    if (level) *level = g_rapoo.status.battery_level;
    if (charging) *charging = (g_rapoo.status.charge_status == 2);
    return true;
}

void rapoo_ui_get_summary(char *conn_buf, size_t conn_sz,
                          char *bat_buf, size_t bat_sz,
                          char *sub_buf, size_t sub_sz) {
    if (!g_rapoo.connected) {
        snprintf(conn_buf, conn_sz, g_rapoo.dev.permission_denied ? "Sem permissão USB" : "Desconectado");
        snprintf(bat_buf, bat_sz, "--%%");
        snprintf(sub_buf, sub_sz, "%u DPI  •  %u Hz (salvo)",
                 g_rapoo.cfg.dpi[g_rapoo.cfg.current_dpi_index], g_rapoo.cfg.polling_rate_hz);
    } else {
        snprintf(conn_buf, conn_sz, "%s", g_rapoo.status.is_wireless ? "2.4G Wireless" : "USB Com Fio");
        snprintf(bat_buf, bat_sz, "%s%u%%",
                 g_rapoo.status.charge_status == 2 ? "⚡ " : "🔋 ", g_rapoo.status.battery_level);
        snprintf(sub_buf, sub_sz, "%u DPI  •  %u Hz  •  FW %s",
                 g_rapoo.cfg.dpi[g_rapoo.cfg.current_dpi_index],
                 g_rapoo.cfg.polling_rate_hz,
                 g_rapoo.status.mouse_fw);
    }
}

void rapoo_ui_cleanup(void) {
    if (g_rapoo.dpi_save_timer) {
        g_source_remove(g_rapoo.dpi_save_timer);
        g_rapoo.dpi_save_timer = 0;
    }
    if (g_rapoo.edge_timer) {
        g_source_remove(g_rapoo.edge_timer);
        g_rapoo.edge_timer = 0;
    }
    rapoo_close(&g_rapoo.dev);
}

/* ===================== Navigation & Header Callbacks ===================== */

static void on_rapoo_back_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_rapoo.on_back_home) g_rapoo.on_back_home(g_rapoo.cb_data);
}

static void on_rapoo_refresh_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    rapoo_ui_refresh();
}

static void on_rapoo_fix_perm_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_rapoo.on_fix_udev) g_rapoo.on_fix_udev(g_rapoo.cb_data);
}

static void on_rapoo_nav_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    int idx = GPOINTER_TO_INT(data);
    if (idx < 0 || idx >= 6) return;
    const char *pages[6] = { "dpi", "remap", "params", "macro", "cross", "hz" };
    gtk_stack_set_visible_child_name(GTK_STACK(g_rapoo.sub_stack), pages[idx]);
    for (int i = 0; i < 6; i++) {
        rapoo_set_pill(g_rapoo.nav_btn[i], i == idx, "rapoo-nav-active", "nav-tab");
    }
}

static bool rapoo_hz_is_active(gpointer data) {
    (void)data;
    if (!g_rapoo.sub_stack) return false;
    const char *cur = gtk_stack_get_visible_child_name(GTK_STACK(g_rapoo.sub_stack));
    return cur && strcmp(cur, "hz") == 0;
}

/* ===================== DPI Page Callbacks ===================== */

static gboolean commit_rapoo_dpi_debounced(gpointer data) {
    (void)data;
    g_rapoo.dpi_save_timer = 0;
    rapoo_save_local_config(&g_rapoo.cfg);
    if (!g_rapoo.connected) return G_SOURCE_REMOVE;

    if (rapoo_set_dpi(&g_rapoo.dev, &g_rapoo.cfg)) {
        char msg[128];
        snprintf(msg, sizeof(msg), "✓ DPI Rapoo atualizado (%u DPI ativo).",
                 g_rapoo.cfg.dpi[g_rapoo.cfg.current_dpi_index]);
        rapoo_set_status(msg);
        if (g_rapoo.on_state_changed) g_rapoo.on_state_changed(g_rapoo.cb_data);
    } else {
        rapoo_set_status(g_rapoo.dev.last_error);
    }
    return G_SOURCE_REMOVE;
}

static void schedule_rapoo_dpi_save(void) {
    if (g_rapoo.dpi_save_timer) g_source_remove(g_rapoo.dpi_save_timer);
    g_rapoo.dpi_save_timer = g_timeout_add(300, commit_rapoo_dpi_debounced, NULL);
}

static void on_rapoo_dpi_select_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    if (g_rapoo.updating_ui) return;
    int stage = GPOINTER_TO_INT(data);
    if (!g_rapoo.cfg.dpi_enabled[stage]) g_rapoo.cfg.dpi_enabled[stage] = true;
    g_rapoo.cfg.current_dpi_index = (uint8_t)stage;
    rapoo_populate_ui();
    schedule_rapoo_dpi_save();
}

static gboolean on_rapoo_dpi_enable_set(GtkSwitch *sw, gboolean state, gpointer data) {
    (void)sw;
    if (g_rapoo.updating_ui) return FALSE;
    int stage = GPOINTER_TO_INT(data);

    /* Ensure at least one stage stays enabled */
    if (!state) {
        int en_cnt = 0;
        for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
            if (g_rapoo.cfg.dpi_enabled[i]) en_cnt++;
        }
        if (en_cnt <= 1) {
            rapoo_set_status("Pelo menos 1 estágio DPI precisa permanecer ativo.");
            rapoo_populate_ui();
            return TRUE;
        }
    }

    g_rapoo.cfg.dpi_enabled[stage] = state;
    if (!state && g_rapoo.cfg.current_dpi_index == stage) {
        for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
            if (g_rapoo.cfg.dpi_enabled[i]) {
                g_rapoo.cfg.current_dpi_index = (uint8_t)i;
                break;
            }
        }
    }
    rapoo_populate_ui();
    schedule_rapoo_dpi_save();
    return FALSE;
}

static void on_rapoo_dpi_scale_changed(GtkRange *range, gpointer data) {
    if (g_rapoo.updating_ui) return;
    int stage = GPOINTER_TO_INT(data);
    uint16_t val = (uint16_t)(((int)(gtk_range_get_value(range) + 25) / 50) * 50);
    if (val < RAPOO_DPI_MIN) val = RAPOO_DPI_MIN;
    if (val > RAPOO_DPI_MAX) val = RAPOO_DPI_MAX;

    g_rapoo.updating_ui = true;
    g_rapoo.cfg.dpi[stage] = val;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_rapoo.spin_dpi[stage]), val);
    g_rapoo.updating_ui = false;
    schedule_rapoo_dpi_save();
}

static void on_rapoo_dpi_spin_changed(GtkSpinButton *spin, gpointer data) {
    if (g_rapoo.updating_ui) return;
    int stage = GPOINTER_TO_INT(data);
    uint16_t val = (uint16_t)(((gtk_spin_button_get_value_as_int(spin) + 25) / 50) * 50);
    if (val < RAPOO_DPI_MIN) val = RAPOO_DPI_MIN;
    if (val > RAPOO_DPI_MAX) val = RAPOO_DPI_MAX;

    g_rapoo.updating_ui = true;
    g_rapoo.cfg.dpi[stage] = val;
    gtk_range_set_value(GTK_RANGE(g_rapoo.scale_dpi[stage]), val);
    g_rapoo.updating_ui = false;
    schedule_rapoo_dpi_save();
}

/* ===================== Remap Page Callbacks ===================== */

static void apply_mapping_to_selected_slot(const RapooButtonMapping *m) {
    int slot = g_rapoo.selected_slot;
    if (slot < 0 || slot >= RAPOO_NUM_BUTTONS) return;

    g_rapoo.cfg.buttons[slot] = *m;
    rapoo_encode_mapping(&g_rapoo.cfg.buttons[slot]);
    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_ui();

    char fbuf[64], msg[160];
    rapoo_func_label(&g_rapoo.cfg.buttons[slot], fbuf, sizeof(fbuf));

    if (!g_rapoo.connected) {
        snprintf(msg, sizeof(msg), "✓ Botão salvo localmente como: %s", fbuf);
        rapoo_set_status(msg);
        return;
    }

    if (rapoo_set_button(&g_rapoo.dev, slot, &g_rapoo.cfg.buttons[slot])) {
        int def_cnt = 0;
        const RapooButtonDef *defs = rapoo_get_button_defs(&def_cnt);
        snprintf(msg, sizeof(msg), "✓ Botão '%s' gravado como: %s", defs[slot].label, fbuf);
        rapoo_set_status(msg);
    } else {
        rapoo_set_status(g_rapoo.dev.last_error);
    }
}

static void on_rapoo_slot_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    g_rapoo.selected_slot = GPOINTER_TO_INT(data);
    rapoo_populate_ui();
}

static void on_rapoo_mode_pill_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    int idx = GPOINTER_TO_INT(data);
    g_rapoo.active_mode_tab = idx;
    const char *names[3] = { "common", "combination", "macro" };
    gtk_stack_set_visible_child_name(GTK_STACK(g_rapoo.mode_stack), names[idx]);
    for (int i = 0; i < 3; i++) {
        rapoo_set_pill(g_rapoo.mode_pill[i], i == idx, "rapoo-pill-active", "btn-ghost");
    }
}

static void on_rapoo_common_subtab_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    int idx = GPOINTER_TO_INT(data);
    g_rapoo.active_common_tab = idx;
    const char *names[3] = { "basic", "extended", "keyboard" };
    gtk_stack_set_visible_child_name(GTK_STACK(g_rapoo.common_stack), names[idx]);
    for (int i = 0; i < 3; i++) {
        rapoo_set_pill(g_rapoo.common_subtab[i], i == idx, "rapoo-subtab-active", "rapoo-subtab");
    }
}

static void on_rapoo_func_chip_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    uint16_t func_idx = (uint16_t)GPOINTER_TO_INT(data);
    RapooButtonMapping m = { .func_index = func_idx, .mod_mask = 0, .hid_key = 0, .macro_idx = 0 };
    apply_mapping_to_selected_slot(&m);
}

static void on_rapoo_key_chip_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    uint8_t hid_code = (uint8_t)GPOINTER_TO_INT(data);
    RapooButtonMapping m = { .func_index = 29, .mod_mask = 0, .hid_key = hid_code, .macro_idx = 0 };
    apply_mapping_to_selected_slot(&m);
}

static void on_rapoo_apply_combo_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    uint8_t mask = 0;
    for (int i = 0; i < 4; i++) {
        if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(g_rapoo.chk_mod[i]))) {
            mask |= (uint8_t)(1u << i);
        }
    }
    int kidx = gtk_combo_box_get_active(GTK_COMBO_BOX(g_rapoo.cmb_combo_key));
    int kcnt = 0;
    const RapooKeyDef *kdefs = rapoo_get_key_defs(&kcnt);
    if (kidx < 0 || kidx >= kcnt) kidx = 0;

    RapooButtonMapping m = {
        .func_index = 29,
        .mod_mask = mask,
        .hid_key = kdefs[kidx].hid_code,
        .macro_idx = 0
    };
    apply_mapping_to_selected_slot(&m);
}

static void on_rapoo_assign_macro_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    int m_idx = GPOINTER_TO_INT(data);
    if (g_rapoo.connected) {
        rapoo_upload_macro(&g_rapoo.dev, m_idx, &g_rapoo.cfg.macros[m_idx]);
    }
    RapooButtonMapping m = {
        .func_index = 42,
        .mod_mask = 0,
        .hid_key = 0,
        .macro_idx = (uint8_t)m_idx
    };
    apply_mapping_to_selected_slot(&m);
}

static void on_rapoo_restore_btn_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    int slot = g_rapoo.selected_slot;
    int def_cnt = 0;
    const RapooButtonDef *defs = rapoo_get_button_defs(&def_cnt);
    if (slot < 0 || slot >= def_cnt) return;

    RapooButtonMapping m = { .func_index = defs[slot].default_func };
    apply_mapping_to_selected_slot(&m);
}

/* ===================== Parameters (Hz) Callbacks ===================== */

static void on_rapoo_rate_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    if (g_rapoo.updating_ui) return;
    int idx = GPOINTER_TO_INT(data);
    uint16_t hz = (uint16_t)RAPOO_RATES[idx];
    g_rapoo.cfg.polling_rate_hz = hz;
    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_ui();

    if (g_rapoo.connected) {
        if (rapoo_set_polling_rate(&g_rapoo.dev, &g_rapoo.cfg, hz)) {
            char msg[96];
            snprintf(msg, sizeof(msg), "✓ Polling Rate Rapoo alterado para %u Hz.", hz);
            rapoo_set_status(msg);
            if (g_rapoo.on_state_changed) g_rapoo.on_state_changed(g_rapoo.cb_data);
        } else {
            rapoo_set_status(g_rapoo.dev.last_error);
        }
    }
}

static void on_rapoo_factory_reset_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    GtkWidget *dialog = gtk_message_dialog_new(
        g_rapoo.parent_window,
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_WARNING,
        GTK_BUTTONS_YES_NO,
        "Restaurar padrões de fábrica do Rapoo?");
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dialog),
        "DPI (800..4000, ativo 1600), Polling Rate (1000 Hz) e todos os 11 botões voltarão ao padrão.");

    int resp = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    if (resp != GTK_RESPONSE_YES) return;

    if (g_rapoo.connected) {
        if (rapoo_factory_reset(&g_rapoo.dev, &g_rapoo.cfg)) {
            rapoo_save_local_config(&g_rapoo.cfg);
            rapoo_populate_ui();
            rapoo_set_status("✓ Padrões de fábrica do Rapoo restaurados.");
            if (g_rapoo.on_state_changed) g_rapoo.on_state_changed(g_rapoo.cb_data);
        } else {
            rapoo_set_status(g_rapoo.dev.last_error);
        }
    } else {
        rapoo_config_defaults(&g_rapoo.cfg);
        rapoo_save_local_config(&g_rapoo.cfg);
        rapoo_populate_ui();
        rapoo_set_status("✓ Padrões restaurados localmente.");
    }
}

/* ===================== Macro Editor Callbacks ===================== */

static void clear_container(GtkWidget *box) {
    GList *children = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList *it = children; it != NULL; it = it->next) {
        gtk_widget_destroy(GTK_WIDGET(it->data));
    }
    g_list_free(children);
}

static void on_rapoo_select_macro_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    g_rapoo.selected_macro = GPOINTER_TO_INT(data);
    rapoo_populate_macro_ui();
}

static void on_rapoo_new_macro_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_rapoo.cfg.num_macros >= RAPOO_MAX_MACROS) {
        rapoo_set_status("Limite máximo de 16 macros atingido.");
        return;
    }
    int idx = g_rapoo.cfg.num_macros++;
    RapooMacro *mc = &g_rapoo.cfg.macros[idx];
    memset(mc, 0, sizeof(*mc));
    snprintf(mc->name, sizeof(mc->name), "Macro %d", idx + 1);
    mc->repeat_mode = 1;
    mc->repeat_count = 1;
    g_rapoo.selected_macro = idx;
    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_macro_ui();
}

static void on_rapoo_del_macro_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    int idx = g_rapoo.selected_macro;
    if (idx < 0 || idx >= g_rapoo.cfg.num_macros) return;
    for (int i = idx; i < g_rapoo.cfg.num_macros - 1; i++) {
        g_rapoo.cfg.macros[i] = g_rapoo.cfg.macros[i + 1];
    }
    g_rapoo.cfg.num_macros--;
    if (g_rapoo.selected_macro >= g_rapoo.cfg.num_macros) {
        g_rapoo.selected_macro = g_rapoo.cfg.num_macros > 0 ? g_rapoo.cfg.num_macros - 1 : 0;
    }
    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_macro_ui();
}

static void on_rapoo_del_step_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    int sidx = GPOINTER_TO_INT(data);
    int midx = g_rapoo.selected_macro;
    if (midx < 0 || midx >= g_rapoo.cfg.num_macros) return;
    RapooMacro *mc = &g_rapoo.cfg.macros[midx];
    if (sidx < 0 || sidx >= mc->num_steps) return;
    for (int i = sidx; i < mc->num_steps - 1; i++) {
        mc->steps[i] = mc->steps[i + 1];
    }
    mc->num_steps--;
    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_macro_ui();
}

static void on_rapoo_add_step_pair_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_rapoo.cfg.num_macros == 0) {
        on_rapoo_new_macro_clicked(NULL, NULL);
    }
    int midx = g_rapoo.selected_macro;
    if (midx < 0 || midx >= g_rapoo.cfg.num_macros) return;
    RapooMacro *mc = &g_rapoo.cfg.macros[midx];
    if (mc->num_steps + 2 > RAPOO_MAX_MACRO_STEPS) {
        rapoo_set_status("Limite de 32 passos por macro atingido.");
        return;
    }

    int st_type = gtk_combo_box_get_active(GTK_COMBO_BOX(g_rapoo.cmb_step_type));
    int key_idx = gtk_combo_box_get_active(GTK_COMBO_BOX(g_rapoo.cmb_step_key));
    uint16_t delay = (uint16_t)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(g_rapoo.spin_step_delay));

    uint8_t is_mouse = (st_type == 1) ? 1 : 0;
    uint8_t code = 0x04;
    if (is_mouse) {
        static const uint8_t mcodes[3] = { 0xF0, 0xF1, 0xF2 };
        code = mcodes[(key_idx >= 0 && key_idx < 3) ? key_idx : 0];
    } else {
        int kcnt = 0;
        const RapooKeyDef *kdefs = rapoo_get_key_defs(&kcnt);
        if (key_idx >= 0 && key_idx < kcnt) code = kdefs[key_idx].hid_code;
    }

    mc->steps[mc->num_steps++] = (RapooMacroStep){ 1, is_mouse, code, delay };
    mc->steps[mc->num_steps++] = (RapooMacroStep){ 0, is_mouse, code, delay };
    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_macro_ui();
}

static void on_rapoo_save_macro_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    int midx = g_rapoo.selected_macro;
    if (midx < 0 || midx >= g_rapoo.cfg.num_macros) return;
    RapooMacro *mc = &g_rapoo.cfg.macros[midx];
    const char *nm = gtk_entry_get_text(GTK_ENTRY(g_rapoo.entry_macro_name));
    if (nm && nm[0]) snprintf(mc->name, sizeof(mc->name), "%s", nm);
    int rmode = gtk_combo_box_get_active(GTK_COMBO_BOX(g_rapoo.cmb_macro_repeat));
    mc->repeat_mode = (uint8_t)(rmode >= 0 ? rmode + 1 : 1);
    mc->repeat_count = (uint16_t)gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(g_rapoo.spin_macro_count));

    rapoo_save_local_config(&g_rapoo.cfg);
    rapoo_populate_macro_ui();

    if (g_rapoo.connected) {
        if (rapoo_upload_macro(&g_rapoo.dev, midx, mc)) {
            char msg[128];
            snprintf(msg, sizeof(msg), "✓ Macro '%s' gravada na memória do mouse!", mc->name);
            rapoo_set_status(msg);
        } else {
            rapoo_set_status(g_rapoo.dev.last_error);
        }
    } else {
        rapoo_set_status("✓ Macro salva localmente.");
    }
}

static void on_rapoo_step_type_changed(GtkComboBox *cmb, gpointer data) {
    (void)data;
    int t = gtk_combo_box_get_active(cmb);
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_key));
    if (t == 1) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_key), "Clique Esquerdo");
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_key), "Clique Direito");
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_key), "Clique do Meio");
    } else {
        int kcnt = 0;
        const RapooKeyDef *kdefs = rapoo_get_key_defs(&kcnt);
        for (int i = 0; i < kcnt; i++) {
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_key), kdefs[i].label);
        }
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(g_rapoo.cmb_step_key), 0);
}

static const char *step_code_label(uint8_t is_mouse, uint8_t code) {
    if (is_mouse) {
        if (code == 0xF0) return "Mouse Esquerdo";
        if (code == 0xF1) return "Mouse Direito";
        if (code == 0xF2) return "Mouse Meio";
        return "Mouse";
    }
    int kcnt = 0;
    const RapooKeyDef *kdefs = rapoo_get_key_defs(&kcnt);
    for (int i = 0; i < kcnt; i++) {
        if (kdefs[i].hid_code == code) return kdefs[i].label;
    }
    return "Tecla";
}

static void rapoo_populate_macro_ui(void) {
    if (!g_rapoo.macro_list_box || !g_rapoo.macro_steps_box) return;

    clear_container(g_rapoo.macro_list_box);
    if (g_rapoo.macro_assign_list) clear_container(g_rapoo.macro_assign_list);

    if (g_rapoo.cfg.num_macros == 0) {
        GtkWidget *empty = gtk_label_new("Nenhuma macro criada.");
        gtk_style_context_add_class(gtk_widget_get_style_context(empty), "section-desc");
        gtk_box_pack_start(GTK_BOX(g_rapoo.macro_list_box), empty, FALSE, FALSE, 4);

        if (g_rapoo.macro_assign_list) {
            GtkWidget *e2 = gtk_label_new("Crie uma macro na aba 'Macros' primeiro para vinculá-la a um botão.");
            gtk_style_context_add_class(gtk_widget_get_style_context(e2), "section-desc");
            gtk_box_pack_start(GTK_BOX(g_rapoo.macro_assign_list), e2, FALSE, FALSE, 4);
        }
    } else {
        if (g_rapoo.selected_macro < 0 || g_rapoo.selected_macro >= g_rapoo.cfg.num_macros) {
            g_rapoo.selected_macro = 0;
        }
        for (int i = 0; i < g_rapoo.cfg.num_macros; i++) {
            const RapooMacro *mc = &g_rapoo.cfg.macros[i];
            char lbl[96];
            snprintf(lbl, sizeof(lbl), "%s (%d passos)", mc->name, mc->num_steps);
            GtkWidget *b = gtk_button_new_with_label(lbl);
            gtk_style_context_add_class(gtk_widget_get_style_context(b),
                                        i == g_rapoo.selected_macro ? "rapoo-pill-active" : "btn-ghost");
            g_signal_connect(b, "clicked", G_CALLBACK(on_rapoo_select_macro_clicked), GINT_TO_POINTER(i));
            gtk_box_pack_start(GTK_BOX(g_rapoo.macro_list_box), b, FALSE, FALSE, 0);

            if (g_rapoo.macro_assign_list) {
                char abuf[96];
                snprintf(abuf, sizeof(abuf), "Atribuir: %s", mc->name);
                GtkWidget *ab = gtk_button_new_with_label(abuf);
                gtk_style_context_add_class(gtk_widget_get_style_context(ab), "rapoo-chip");
                g_signal_connect(ab, "clicked", G_CALLBACK(on_rapoo_assign_macro_clicked), GINT_TO_POINTER(i));
                gtk_box_pack_start(GTK_BOX(g_rapoo.macro_assign_list), ab, FALSE, FALSE, 0);
            }
        }
    }

    clear_container(g_rapoo.macro_steps_box);
    if (g_rapoo.selected_macro >= 0 && g_rapoo.selected_macro < g_rapoo.cfg.num_macros) {
        const RapooMacro *mc = &g_rapoo.cfg.macros[g_rapoo.selected_macro];
        gtk_entry_set_text(GTK_ENTRY(g_rapoo.entry_macro_name), mc->name);
        int rm = (mc->repeat_mode >= 1 && mc->repeat_mode <= 3) ? mc->repeat_mode - 1 : 0;
        gtk_combo_box_set_active(GTK_COMBO_BOX(g_rapoo.cmb_macro_repeat), rm);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_rapoo.spin_macro_count),
                                  mc->repeat_count > 0 ? mc->repeat_count : 1);

        for (int s = 0; s < mc->num_steps; s++) {
            const RapooMacroStep *st = &mc->steps[s];
            GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
            gtk_style_context_add_class(gtk_widget_get_style_context(row), "card-row");

            char sbuf[128];
            snprintf(sbuf, sizeof(sbuf), "%d.  %s  <b>%s</b>   (%u ms)",
                     s + 1,
                     st->is_press ? "⬇ Pressionar" : "⬆ Soltar",
                     step_code_label(st->is_mouse, st->hid_code),
                     st->delay_ms);
            GtkWidget *slbl = gtk_label_new(NULL);
            gtk_label_set_markup(GTK_LABEL(slbl), sbuf);
            gtk_widget_set_halign(slbl, GTK_ALIGN_START);
            gtk_box_pack_start(GTK_BOX(row), slbl, TRUE, TRUE, 0);

            GtkWidget *del = gtk_button_new_with_label("✕");
            gtk_style_context_add_class(gtk_widget_get_style_context(del), "btn-ghost");
            g_signal_connect(del, "clicked", G_CALLBACK(on_rapoo_del_step_clicked), GINT_TO_POINTER(s));
            gtk_box_pack_end(GTK_BOX(row), del, FALSE, FALSE, 0);

            gtk_box_pack_start(GTK_BOX(g_rapoo.macro_steps_box), row, FALSE, FALSE, 0);
        }
    }

    gtk_widget_show_all(g_rapoo.macro_list_box);
    gtk_widget_show_all(g_rapoo.macro_steps_box);
    if (g_rapoo.macro_assign_list) gtk_widget_show_all(g_rapoo.macro_assign_list);
}

/* ===================== Sub-Pages Builders ===================== */

static GtkWidget *build_rapoo_dpi_page(void) {
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);

    GtkWidget *top_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(top_card), "card");
    GtkWidget *t = gtk_label_new("Configuração de DPI (7 Níveis • 50 a 4000 DPI)");
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(t), "section-title");
    GtkWidget *d = gtk_label_new("Ative ou desative estágios, ajuste o valor em passos de 50 DPI e escolha o nível ativo.");
    gtk_widget_set_halign(d, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(d), "section-desc");
    gtk_box_pack_start(GTK_BOX(top_card), t, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top_card), d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), top_card, FALSE, FALSE, 0);

    for (int i = 0; i < RAPOO_MAX_DPI_STAGES; i++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_style_context_add_class(gtk_widget_get_style_context(row), "card-row");
        g_rapoo.box_dpi_row[i] = row;

        g_rapoo.btn_dpi_select[i] = gtk_button_new_with_label("Usar");
        gtk_widget_set_size_request(g_rapoo.btn_dpi_select[i], 68, -1);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.btn_dpi_select[i]), "btn-ghost");
        g_signal_connect(g_rapoo.btn_dpi_select[i], "clicked",
                         G_CALLBACK(on_rapoo_dpi_select_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_rapoo.btn_dpi_select[i], FALSE, FALSE, 0);

        GtkWidget *slbl = gtk_label_new(NULL);
        char mk[128];
        snprintf(mk, sizeof(mk), "<span foreground='%s'>●</span>  <b>DPI %d</b>", RAPOO_DPI_COLORS[i], i + 1);
        gtk_label_set_markup(GTK_LABEL(slbl), mk);
        gtk_widget_set_size_request(slbl, 76, -1);
        gtk_widget_set_halign(slbl, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(row), slbl, FALSE, FALSE, 0);

        g_rapoo.scale_dpi[i] = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,
                                                        RAPOO_DPI_MIN, RAPOO_DPI_MAX, RAPOO_DPI_STEP);
        gtk_scale_set_draw_value(GTK_SCALE(g_rapoo.scale_dpi[i]), FALSE);
        g_signal_connect(g_rapoo.scale_dpi[i], "value-changed",
                         G_CALLBACK(on_rapoo_dpi_scale_changed), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_rapoo.scale_dpi[i], TRUE, TRUE, 0);

        g_rapoo.spin_dpi[i] = gtk_spin_button_new_with_range(RAPOO_DPI_MIN, RAPOO_DPI_MAX, RAPOO_DPI_STEP);
        gtk_widget_set_size_request(g_rapoo.spin_dpi[i], 90, -1);
        g_signal_connect(g_rapoo.spin_dpi[i], "value-changed",
                         G_CALLBACK(on_rapoo_dpi_spin_changed), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_rapoo.spin_dpi[i], FALSE, FALSE, 0);

        g_rapoo.sw_dpi_enable[i] = gtk_switch_new();
        gtk_widget_set_valign(g_rapoo.sw_dpi_enable[i], GTK_ALIGN_CENTER);
        g_signal_connect(g_rapoo.sw_dpi_enable[i], "state-set",
                         G_CALLBACK(on_rapoo_dpi_enable_set), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(row), g_rapoo.sw_dpi_enable[i], FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(vbox), row, FALSE, FALSE, 0);
    }

    return rapoo_wrap_scrolled(vbox);
}

static GtkWidget *build_rapoo_remap_page(void) {
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(root, 20);
    gtk_widget_set_margin_end(root, 20);
    gtk_widget_set_margin_top(root, 14);
    gtk_widget_set_margin_bottom(root, 14);

    /* Top Area: Left 2-column grid of 11 buttons + Right mouse visuals (inspired by Image 2) */
    GtkWidget *top_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);

    /* Left: 2-column button grid card */
    GtkWidget *grid_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(grid_card), "card");
    gtk_widget_set_size_request(grid_card, 330, -1);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 7);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);

    int bcnt = 0;
    const RapooButtonDef *bdefs = rapoo_get_button_defs(&bcnt);
    for (int i = 0; i < RAPOO_NUM_BUTTONS; i++) {
        int slot = RAPOO_GRID_SLOTS[i];
        GtkWidget *btn = gtk_button_new();
        GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        GtkWidget *lbl_name = gtk_label_new(bdefs[slot].label);
        gtk_widget_set_halign(lbl_name, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl_name), "rapoo-slot-title");

        GtkWidget *lbl_sub = gtk_label_new("");
        gtk_widget_set_halign(lbl_sub, GTK_ALIGN_START);
        gtk_label_set_ellipsize(GTK_LABEL(lbl_sub), PANGO_ELLIPSIZE_END);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl_sub), "rapoo-slot-sub");

        gtk_box_pack_start(GTK_BOX(inner), lbl_name, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(inner), lbl_sub, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(btn), inner);

        gtk_style_context_add_class(gtk_widget_get_style_context(btn), "rapoo-slot");
        g_signal_connect(btn, "clicked", G_CALLBACK(on_rapoo_slot_clicked), GINT_TO_POINTER(slot));

        g_rapoo.btn_slot[slot] = btn;
        g_rapoo.lbl_slot_func[slot] = lbl_sub;

        int row = i / 2;
        int col = i % 2;
        gtk_grid_attach(GTK_GRID(grid), btn, col, row, 1, 1);
    }
    gtk_box_pack_start(GTK_BOX(grid_card), grid, TRUE, TRUE, 0);

    GtkWidget *btn_restore = gtk_button_new_with_label("↺ Restaurar Botão Selecionado");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_restore), "btn-ghost");
    g_signal_connect(btn_restore, "clicked", G_CALLBACK(on_rapoo_restore_btn_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(grid_card), btn_restore, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(top_hbox), grid_card, FALSE, FALSE, 0);

    /* Right: Top & Bottom visual mouse preview + active button label */
    GtkWidget *vis_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(vis_card), "card");

    g_rapoo.lbl_selected_info = gtk_label_new("Selecione um botão à esquerda");
    gtk_widget_set_halign(g_rapoo.lbl_selected_info, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(vis_card), g_rapoo.lbl_selected_info, FALSE, FALSE, 0);

    GtkWidget *img_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_halign(img_hbox, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(img_hbox, GTK_ALIGN_CENTER);

    GdkPixbuf *pb_top = app_load_asset_pixbuf("rapoo_ms_logo.png", 190, 210);
    if (!pb_top) pb_top = app_load_asset_pixbuf("rapoo_mt760.png", 190, 210);
    if (pb_top) {
        GtkWidget *im_top = gtk_image_new_from_pixbuf(pb_top);
        gtk_box_pack_start(GTK_BOX(img_hbox), im_top, FALSE, FALSE, 0);
        g_object_unref(pb_top);
    }
    GdkPixbuf *pb_bot = app_load_asset_pixbuf("rapoo_ms_logo_back.png", 160, 210);
    if (pb_bot) {
        GtkWidget *im_bot = gtk_image_new_from_pixbuf(pb_bot);
        gtk_box_pack_start(GTK_BOX(img_hbox), im_bot, FALSE, FALSE, 0);
        g_object_unref(pb_bot);
    }
    gtk_box_pack_start(GTK_BOX(vis_card), img_hbox, TRUE, TRUE, 0);

    /* Centered mode pills: Common | Combination | Macro */
    GtkWidget *mode_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(mode_bar, GTK_ALIGN_CENTER);
    const char *mode_labels[3] = { "Common", "Combination", "Macro" };
    for (int i = 0; i < 3; i++) {
        g_rapoo.mode_pill[i] = gtk_button_new_with_label(mode_labels[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.mode_pill[i]),
                                    i == 0 ? "rapoo-pill-active" : "btn-ghost");
        g_signal_connect(g_rapoo.mode_pill[i], "clicked",
                         G_CALLBACK(on_rapoo_mode_pill_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(mode_bar), g_rapoo.mode_pill[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_end(GTK_BOX(vis_card), mode_bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top_hbox), vis_card, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(root), top_hbox, FALSE, FALSE, 0);

    /* Bottom Panel: Function Selector (Common -> Basic / Extended / Keyboard, Combination, Macro) */
    GtkWidget *bot_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(bot_card), "card");

    g_rapoo.mode_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_rapoo.mode_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);

    /* 1) Common Mode */
    GtkWidget *common_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget *subtab_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    const char *sub_labels[3] = { "Basic", "Extended", "Keyboard" };
    for (int i = 0; i < 3; i++) {
        g_rapoo.common_subtab[i] = gtk_button_new_with_label(sub_labels[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.common_subtab[i]),
                                    i == 0 ? "rapoo-subtab-active" : "rapoo-subtab");
        g_signal_connect(g_rapoo.common_subtab[i], "clicked",
                         G_CALLBACK(on_rapoo_common_subtab_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(subtab_bar), g_rapoo.common_subtab[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(common_box), subtab_bar, FALSE, FALSE, 0);

    g_rapoo.common_stack = gtk_stack_new();

    GtkWidget *flow_basic = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow_basic), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow_basic), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow_basic), 6);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow_basic), 6);

    GtkWidget *flow_ext = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow_ext), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow_ext), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow_ext), 6);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow_ext), 6);

    int fcnt = 0;
    const RapooFuncDef *fdefs = rapoo_get_func_defs(&fcnt);
    for (int i = 0; i < fcnt; i++) {
        GtkWidget *chip = gtk_button_new_with_label(fdefs[i].label);
        gtk_style_context_add_class(gtk_widget_get_style_context(chip), "rapoo-chip");
        g_signal_connect(chip, "clicked", G_CALLBACK(on_rapoo_func_chip_clicked),
                         GINT_TO_POINTER((int)fdefs[i].func_index));
        if (fdefs[i].category == RAPOO_CAT_BASIC) {
            gtk_flow_box_insert(GTK_FLOW_BOX(flow_basic), chip, -1);
        } else {
            gtk_flow_box_insert(GTK_FLOW_BOX(flow_ext), chip, -1);
        }
    }

    GtkWidget *flow_kbd = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow_kbd), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow_kbd), 14);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow_kbd), 5);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow_kbd), 5);

    int kcnt = 0;
    const RapooKeyDef *kdefs = rapoo_get_key_defs(&kcnt);
    for (int i = 0; i < kcnt; i++) {
        GtkWidget *kbtn = gtk_button_new_with_label(kdefs[i].label);
        gtk_style_context_add_class(gtk_widget_get_style_context(kbtn), "rapoo-chip");
        g_signal_connect(kbtn, "clicked", G_CALLBACK(on_rapoo_key_chip_clicked),
                         GINT_TO_POINTER((int)kdefs[i].hid_code));
        gtk_flow_box_insert(GTK_FLOW_BOX(flow_kbd), kbtn, -1);
    }

    gtk_stack_add_named(GTK_STACK(g_rapoo.common_stack), flow_basic, "basic");
    gtk_stack_add_named(GTK_STACK(g_rapoo.common_stack), flow_ext, "extended");
    gtk_stack_add_named(GTK_STACK(g_rapoo.common_stack), flow_kbd, "keyboard");
    gtk_box_pack_start(GTK_BOX(common_box), g_rapoo.common_stack, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(g_rapoo.mode_stack), common_box, "common");

    /* 2) Combination Mode */
    GtkWidget *combo_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(combo_box, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(combo_box, GTK_ALIGN_CENTER);
    const char *mod_names[4] = { "Ctrl", "Shift", "Alt", "Super (Win)" };
    for (int i = 0; i < 4; i++) {
        g_rapoo.chk_mod[i] = gtk_check_button_new_with_label(mod_names[i]);
        gtk_box_pack_start(GTK_BOX(combo_box), g_rapoo.chk_mod[i], FALSE, FALSE, 0);
    }
    g_rapoo.cmb_combo_key = gtk_combo_box_text_new();
    for (int i = 0; i < kcnt; i++) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_combo_key), kdefs[i].label);
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(g_rapoo.cmb_combo_key), 2); /* 'C' */
    gtk_box_pack_start(GTK_BOX(combo_box), g_rapoo.cmb_combo_key, FALSE, FALSE, 0);

    GtkWidget *btn_apply_combo = gtk_button_new_with_label("Aplicar Combinação");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_apply_combo), "rapoo-pill-active");
    g_signal_connect(btn_apply_combo, "clicked", G_CALLBACK(on_rapoo_apply_combo_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(combo_box), btn_apply_combo, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(g_rapoo.mode_stack), combo_box, "combination");

    /* 3) Macro Mode */
    g_rapoo.macro_assign_list = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(g_rapoo.macro_assign_list, GTK_ALIGN_CENTER);
    gtk_stack_add_named(GTK_STACK(g_rapoo.mode_stack), g_rapoo.macro_assign_list, "macro");

    gtk_box_pack_start(GTK_BOX(bot_card), g_rapoo.mode_stack, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(root), bot_card, TRUE, TRUE, 0);

    return rapoo_wrap_scrolled(root);
}

static GtkWidget *build_rapoo_params_page(void) {
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(vbox, 24);
    gtk_widget_set_margin_end(vbox, 24);
    gtk_widget_set_margin_top(vbox, 18);
    gtk_widget_set_margin_bottom(vbox, 18);

    /* Polling rate */
    GtkWidget *rate_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(rate_card), "card");
    GtkWidget *lt = gtk_label_new("Taxa de Atualização (USB Polling Rate)");
    gtk_widget_set_halign(lt, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lt), "section-title");
    GtkWidget *ld = gtk_label_new("Escolha a frequência de resposta do receptor Rapoo MT760 (125 Hz a 1000 Hz).");
    gtk_widget_set_halign(ld, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(ld), "section-desc");
    gtk_box_pack_start(GTK_BOX(rate_card), lt, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rate_card), ld, FALSE, FALSE, 0);

    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    for (int i = 0; i < 4; i++) {
        char buf[24];
        snprintf(buf, sizeof(buf), "%d Hz", RAPOO_RATES[i]);
        g_rapoo.btn_rate[i] = gtk_button_new_with_label(buf);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.btn_rate[i]), "btn-ghost");
        g_signal_connect(g_rapoo.btn_rate[i], "clicked",
                         G_CALLBACK(on_rapoo_rate_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(hbox), g_rapoo.btn_rate[i], TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(rate_card), hbox, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), rate_card, FALSE, FALSE, 0);

    /* Hardware Info & Factory Reset */
    GtkWidget *info_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(info_card), "card");
    GtkWidget *li = gtk_label_new("Informações do Hardware & Firmware");
    gtk_widget_set_halign(li, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(li), "section-title");
    g_rapoo.lbl_info_fw = gtk_label_new("Conectando...");
    gtk_widget_set_halign(g_rapoo.lbl_info_fw, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.lbl_info_fw), "section-desc");
    gtk_box_pack_start(GTK_BOX(info_card), li, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(info_card), g_rapoo.lbl_info_fw, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), info_card, FALSE, FALSE, 0);

    GtkWidget *reset_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(reset_card), "card");
    GtkWidget *rbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *rt = gtk_label_new("Restaurar Padrões de Fábrica");
    gtk_widget_set_halign(rt, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(rt), "section-title");
    GtkWidget *rd = gtk_label_new("Redefine todos os 7 níveis de DPI, 1000 Hz e o mapeamento padrão dos 11 botões.");
    gtk_widget_set_halign(rd, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(rd), "section-desc");
    gtk_box_pack_start(GTK_BOX(rbox), rt, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rbox), rd, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(reset_card), rbox, TRUE, TRUE, 0);

    GtkWidget *btn_reset = gtk_button_new_with_label("Reset de Fábrica");
    gtk_widget_set_valign(btn_reset, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_reset), "btn-danger");
    g_signal_connect(btn_reset, "clicked", G_CALLBACK(on_rapoo_factory_reset_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(reset_card), btn_reset, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), reset_card, FALSE, FALSE, 0);

    return rapoo_wrap_scrolled(vbox);
}

static GtkWidget *build_rapoo_macro_page(void) {
    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_set_margin_start(hbox, 24);
    gtk_widget_set_margin_end(hbox, 24);
    gtk_widget_set_margin_top(hbox, 16);
    gtk_widget_set_margin_bottom(hbox, 16);

    /* Left: Macro list */
    GtkWidget *left_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(left_card), "card");
    gtk_widget_set_size_request(left_card, 230, -1);

    GtkWidget *lt = gtk_label_new("Macros Salvas");
    gtk_widget_set_halign(lt, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lt), "section-title");
    gtk_box_pack_start(GTK_BOX(left_card), lt, FALSE, FALSE, 0);

    GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *btn_new = gtk_button_new_with_label("+ Nova");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_new), "rapoo-pill-active");
    g_signal_connect(btn_new, "clicked", G_CALLBACK(on_rapoo_new_macro_clicked), NULL);
    GtkWidget *btn_del = gtk_button_new_with_label("Excluir");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_del), "btn-danger");
    g_signal_connect(btn_del, "clicked", G_CALLBACK(on_rapoo_del_macro_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(btn_row), btn_new, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(btn_row), btn_del, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(left_card), btn_row, FALSE, FALSE, 0);

    g_rapoo.macro_list_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_pack_start(GTK_BOX(left_card), rapoo_wrap_scrolled(g_rapoo.macro_list_box), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), left_card, FALSE, FALSE, 0);

    /* Right: Macro editor */
    GtkWidget *right_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(right_card), "card");

    GtkWidget *meta_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_rapoo.entry_macro_name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_rapoo.entry_macro_name), "Nome da Macro");
    gtk_box_pack_start(GTK_BOX(meta_row), g_rapoo.entry_macro_name, TRUE, TRUE, 0);

    g_rapoo.cmb_macro_repeat = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_macro_repeat), "Executar 1x");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_macro_repeat), "Repetir N vezes");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_macro_repeat), "Enquanto segurar");
    gtk_combo_box_set_active(GTK_COMBO_BOX(g_rapoo.cmb_macro_repeat), 0);
    gtk_box_pack_start(GTK_BOX(meta_row), g_rapoo.cmb_macro_repeat, FALSE, FALSE, 0);

    g_rapoo.spin_macro_count = gtk_spin_button_new_with_range(1, 255, 1);
    gtk_box_pack_start(GTK_BOX(meta_row), g_rapoo.spin_macro_count, FALSE, FALSE, 0);

    GtkWidget *btn_save = gtk_button_new_with_label("Salvar & Enviar");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_save), "rapoo-pill-active");
    g_signal_connect(btn_save, "clicked", G_CALLBACK(on_rapoo_save_macro_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(meta_row), btn_save, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right_card), meta_row, FALSE, FALSE, 0);

    /* Add step toolbar */
    GtkWidget *add_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_rapoo.cmb_step_type = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_type), "Teclado");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(g_rapoo.cmb_step_type), "Mouse");
    gtk_combo_box_set_active(GTK_COMBO_BOX(g_rapoo.cmb_step_type), 0);
    g_signal_connect(g_rapoo.cmb_step_type, "changed", G_CALLBACK(on_rapoo_step_type_changed), NULL);
    gtk_box_pack_start(GTK_BOX(add_row), g_rapoo.cmb_step_type, FALSE, FALSE, 0);

    g_rapoo.cmb_step_key = gtk_combo_box_text_new();
    on_rapoo_step_type_changed(GTK_COMBO_BOX(g_rapoo.cmb_step_type), NULL);
    gtk_box_pack_start(GTK_BOX(add_row), g_rapoo.cmb_step_key, TRUE, TRUE, 0);

    GtkWidget *dlbl = gtk_label_new("Delay (ms):");
    gtk_box_pack_start(GTK_BOX(add_row), dlbl, FALSE, FALSE, 0);
    g_rapoo.spin_step_delay = gtk_spin_button_new_with_range(5, 4000, 10);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(g_rapoo.spin_step_delay), 50);
    gtk_box_pack_start(GTK_BOX(add_row), g_rapoo.spin_step_delay, FALSE, FALSE, 0);

    GtkWidget *btn_add_step = gtk_button_new_with_label("+ Adicionar Ação");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_add_step), "btn-ghost");
    g_signal_connect(btn_add_step, "clicked", G_CALLBACK(on_rapoo_add_step_pair_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(add_row), btn_add_step, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(right_card), add_row, FALSE, FALSE, 0);

    g_rapoo.macro_steps_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_pack_start(GTK_BOX(right_card), rapoo_wrap_scrolled(g_rapoo.macro_steps_box), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), right_card, TRUE, TRUE, 0);

    return hbox;
}

/* ===================== Cross-Computer (M+) Page ===================== */

static void rapoo_get_screen_size(uint16_t *w, uint16_t *h) {
    *w = 1920;
    *h = 1080;
    GdkDisplay *disp = gdk_display_get_default();
    if (!disp) return;
    GdkMonitor *mon = gdk_display_get_primary_monitor(disp);
    if (!mon) mon = gdk_display_get_monitor(disp, 0);
    if (mon) {
        GdkRectangle geom;
        gdk_monitor_get_geometry(mon, &geom);
        if (geom.width > 0) *w = (uint16_t)geom.width;
        if (geom.height > 0) *h = (uint16_t)geom.height;
    }
}

static void on_cross_refresh_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (!g_rapoo.connected) {
        rapoo_set_status("Conecte o Rapoo MT760 para atualizar os computadores pareados.");
        return;
    }
    g_rapoo.cross_loaded = rapoo_read_cross_info(&g_rapoo.dev, &g_rapoo.cross_info);
    rapoo_populate_cross_ui();
    rapoo_set_status(g_rapoo.cross_loaded
                     ? "✓ Lista de computadores M+ atualizada."
                     : g_rapoo.dev.last_error);
}

static void on_cross_switch_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    if (!g_rapoo.connected) return;
    int target_slot = GPOINTER_TO_INT(data);
    if (target_slot < 0 || target_slot >= RAPOO_MAX_COMPUTERS) return;
    uint16_t sw = 1920, sh = 1080;
    rapoo_get_screen_size(&sw, &sh);
    if (rapoo_switch_computer(&g_rapoo.dev, target_slot, sw, sh)) {
        g_rapoo.cross_info.current_slot = target_slot;
        g_rapoo.cross_info.current_rf = g_rapoo.cross_info.rf_list[target_slot];
        rapoo_populate_cross_ui();
        char msg[128];
        snprintf(msg, sizeof(msg), "✓ Mouse alternado para PC %d.", target_slot + 1);
        rapoo_set_status(msg);
    } else {
        rapoo_set_status(g_rapoo.dev.last_error);
    }
}

static void on_cross_move_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    if (!g_rapoo.connected || !g_rapoo.cross_loaded) return;
    int packed = GPOINTER_TO_INT(data);
    int pos = packed >> 1;
    int dir = (packed & 1) ? 1 : -1;
    int new_pos = pos + dir;
    if (pos < 0 || pos >= g_rapoo.cross_info.order_count ||
        new_pos < 0 || new_pos >= g_rapoo.cross_info.order_count) {
        return;
    }
    int tmp = g_rapoo.cross_info.order[pos];
    g_rapoo.cross_info.order[pos] = g_rapoo.cross_info.order[new_pos];
    g_rapoo.cross_info.order[new_pos] = tmp;

    if (rapoo_write_computer_order(&g_rapoo.dev, g_rapoo.cross_info.order, g_rapoo.cross_info.order_count)) {
        rapoo_populate_cross_ui();
        rapoo_set_status("✓ Ordem dos computadores atualizada.");
    } else {
        rapoo_set_status(g_rapoo.dev.last_error);
    }
}

static void on_cross_delete_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    if (!g_rapoo.connected) return;
    int slot = GPOINTER_TO_INT(data);
    if (slot < 0 || slot >= RAPOO_MAX_COMPUTERS) return;

    GtkWidget *dlg = gtk_message_dialog_new(
        g_rapoo.parent_window,
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_QUESTION,
        GTK_BUTTONS_YES_NO,
        "Remover PC %d (RF 0x%08X) da lista de pareamento M+?",
        slot + 1, g_rapoo.cross_info.rf_list[slot]);
    gint res = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    if (res != GTK_RESPONSE_YES) return;

    if (rapoo_delete_computer_slot(&g_rapoo.dev, slot)) {
        g_rapoo.cross_loaded = rapoo_read_cross_info(&g_rapoo.dev, &g_rapoo.cross_info);
        rapoo_populate_cross_ui();
        rapoo_set_status("✓ Computador removido do pareamento M+.");
    } else {
        rapoo_set_status(g_rapoo.dev.last_error);
    }
}

static gboolean on_cross_edge_poll(gpointer data) {
    (void)data;
    if (!g_rapoo.connected || !g_rapoo.cross_loaded || g_rapoo.cross_info.order_count < 2) {
        return G_SOURCE_CONTINUE;
    }
    gint64 now = g_get_monotonic_time();
    if (now < g_rapoo.edge_cooldown_until_us) {
        return G_SOURCE_CONTINUE;
    }

    GdkDisplay *disp = gdk_display_get_default();
    if (!disp) return G_SOURCE_CONTINUE;
    GdkSeat *seat = gdk_display_get_default_seat(disp);
    if (!seat) return G_SOURCE_CONTINUE;
    GdkDevice *ptr = gdk_seat_get_pointer(seat);
    if (!ptr) return G_SOURCE_CONTINUE;

    int px = 0, py = 0;
    gdk_device_get_position(ptr, NULL, &px, &py);
    GdkMonitor *mon = gdk_display_get_monitor_at_point(disp, px, py);
    if (!mon) mon = gdk_display_get_primary_monitor(disp);
    if (!mon) return G_SOURCE_CONTINUE;

    GdkRectangle geom;
    gdk_monitor_get_geometry(mon, &geom);

    int cur_pos = -1;
    for (int i = 0; i < g_rapoo.cross_info.order_count; i++) {
        if (g_rapoo.cross_info.order[i] == g_rapoo.cross_info.current_slot) {
            cur_pos = i;
            break;
        }
    }
    if (cur_pos < 0) return G_SOURCE_CONTINUE;

    int target_slot = -1;
    if (px <= geom.x + 1 && cur_pos > 0) {
        target_slot = g_rapoo.cross_info.order[cur_pos - 1];
    } else if (px >= geom.x + geom.width - 2 && cur_pos < g_rapoo.cross_info.order_count - 1) {
        target_slot = g_rapoo.cross_info.order[cur_pos + 1];
    }

    if (target_slot >= 0) {
        g_rapoo.edge_cooldown_until_us = now + 1500000; /* 1.5s cooldown */
        if (rapoo_switch_computer(&g_rapoo.dev, target_slot,
                                  (uint16_t)geom.width, (uint16_t)geom.height)) {
            g_rapoo.cross_info.current_slot = target_slot;
            g_rapoo.cross_info.current_rf = g_rapoo.cross_info.rf_list[target_slot];
            rapoo_populate_cross_ui();
            char msg[128];
            snprintf(msg, sizeof(msg), "✓ Edge Switch: mouse enviado para PC %d.", target_slot + 1);
            rapoo_set_status(msg);
        }
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_cross_edge_switch_toggled(GtkSwitch *sw, gboolean state, gpointer data) {
    (void)sw; (void)data;
    if (state) {
        if (!g_rapoo.edge_timer) {
            g_rapoo.edge_timer = g_timeout_add(50, on_cross_edge_poll, NULL);
        }
        rapoo_set_status("Troca automática nas bordas da tela ativada.");
    } else {
        if (g_rapoo.edge_timer) {
            g_source_remove(g_rapoo.edge_timer);
            g_rapoo.edge_timer = 0;
        }
        rapoo_set_status("Troca automática nas bordas da tela desativada.");
    }
    return FALSE;
}

static void rapoo_populate_cross_ui(void) {
    if (!g_rapoo.cross_cards_box) return;

    GList *children = gtk_container_get_children(GTK_CONTAINER(g_rapoo.cross_cards_box));
    for (GList *l = children; l; l = l->next) {
        gtk_widget_destroy(GTK_WIDGET(l->data));
    }
    g_list_free(children);

    if (!g_rapoo.connected || !g_rapoo.cross_loaded) {
        gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_cross_summary),
                           "Conecte o Rapoo MT760 para visualizar os receptores pareados.");
        GtkWidget *empty = gtk_label_new("Nenhum receptor carregado.");
        gtk_style_context_add_class(gtk_widget_get_style_context(empty), "dim-label");
        gtk_box_pack_start(GTK_BOX(g_rapoo.cross_cards_box), empty, TRUE, TRUE, 12);
        gtk_widget_show_all(g_rapoo.cross_cards_box);
        return;
    }

    char sum[160];
    snprintf(sum, sizeof(sum),
             "Receptor atual: 0x%08X  •  %d computador(es) pareado(s)  •  Ativo: PC %d",
             g_rapoo.cross_info.current_rf,
             g_rapoo.cross_info.order_count,
             g_rapoo.cross_info.current_slot >= 0 ? g_rapoo.cross_info.current_slot + 1 : 1);
    gtk_label_set_text(GTK_LABEL(g_rapoo.lbl_cross_summary), sum);

    if (g_rapoo.cross_info.order_count == 0) {
        GtkWidget *empty = gtk_label_new("Nenhum computador pareado encontrado na memória do mouse.");
        gtk_style_context_add_class(gtk_widget_get_style_context(empty), "dim-label");
        gtk_box_pack_start(GTK_BOX(g_rapoo.cross_cards_box), empty, TRUE, TRUE, 12);
        gtk_widget_show_all(g_rapoo.cross_cards_box);
        return;
    }

    for (int pos = 0; pos < g_rapoo.cross_info.order_count; pos++) {
        int slot = g_rapoo.cross_info.order[pos];
        bool is_current = (slot == g_rapoo.cross_info.current_slot);

        GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_style_context_add_class(gtk_widget_get_style_context(card), "card");
        gtk_widget_set_size_request(card, 190, -1);

        char title[32];
        snprintf(title, sizeof(title), "PC %d", slot + 1);
        GtkWidget *lbl_pc = gtk_label_new(title);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl_pc), "section-title");
        gtk_box_pack_start(GTK_BOX(card), lbl_pc, FALSE, FALSE, 0);

        char rf_str[32];
        snprintf(rf_str, sizeof(rf_str), "RF: 0x%08X", g_rapoo.cross_info.rf_list[slot]);
        GtkWidget *lbl_rf = gtk_label_new(rf_str);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl_rf), "dim-label");
        gtk_box_pack_start(GTK_BOX(card), lbl_rf, FALSE, FALSE, 0);

        if (is_current) {
            GtkWidget *badge = gtk_label_new("Este PC (Ativo)");
            gtk_style_context_add_class(gtk_widget_get_style_context(badge), "badge-conn");
            gtk_box_pack_start(GTK_BOX(card), badge, FALSE, FALSE, 2);
        } else {
            GtkWidget *btn_jump = gtk_button_new_with_label("Pular para este PC");
            gtk_style_context_add_class(gtk_widget_get_style_context(btn_jump), "rapoo-pill-active");
            g_signal_connect(btn_jump, "clicked",
                             G_CALLBACK(on_cross_switch_clicked), GINT_TO_POINTER(slot));
            gtk_box_pack_start(GTK_BOX(card), btn_jump, FALSE, FALSE, 2);
        }

        GtkWidget *ord_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_set_halign(ord_row, GTK_ALIGN_CENTER);

        GtkWidget *btn_left = gtk_button_new_with_label("←");
        gtk_widget_set_sensitive(btn_left, pos > 0);
        g_signal_connect(btn_left, "clicked",
                         G_CALLBACK(on_cross_move_clicked), GINT_TO_POINTER((pos << 1) | 0));
        gtk_box_pack_start(GTK_BOX(ord_row), btn_left, FALSE, FALSE, 0);

        GtkWidget *btn_right = gtk_button_new_with_label("→");
        gtk_widget_set_sensitive(btn_right, pos < g_rapoo.cross_info.order_count - 1);
        g_signal_connect(btn_right, "clicked",
                         G_CALLBACK(on_cross_move_clicked), GINT_TO_POINTER((pos << 1) | 1));
        gtk_box_pack_start(GTK_BOX(ord_row), btn_right, FALSE, FALSE, 0);

        GtkWidget *btn_del = gtk_button_new_with_label("Remover");
        gtk_widget_set_sensitive(btn_del, !is_current);
        g_signal_connect(btn_del, "clicked",
                         G_CALLBACK(on_cross_delete_clicked), GINT_TO_POINTER(slot));
        gtk_box_pack_start(GTK_BOX(ord_row), btn_del, FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(card), ord_row, FALSE, FALSE, 2);
        gtk_box_pack_start(GTK_BOX(g_rapoo.cross_cards_box), card, FALSE, FALSE, 0);
    }
    gtk_widget_show_all(g_rapoo.cross_cards_box);
}

static GtkWidget *build_rapoo_cross_page(void) {
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_start(page, 24);
    gtk_widget_set_margin_end(page, 24);
    gtk_widget_set_margin_top(page, 18);
    gtk_widget_set_margin_bottom(page, 18);

    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "card");

    GtkWidget *top_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *lbl_t = gtk_label_new("M+ Cross-Computer (Modo Offline / Hardware)");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_t), "section-title");
    gtk_widget_set_halign(lbl_t, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(top_row), lbl_t, TRUE, TRUE, 0);

    GtkWidget *btn_ref = gtk_button_new_with_label("Atualizar lista");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_ref), "rapoo-pill");
    g_signal_connect(btn_ref, "clicked", G_CALLBACK(on_cross_refresh_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(top_row), btn_ref, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), top_row, FALSE, FALSE, 0);

    g_rapoo.lbl_cross_summary = gtk_label_new("Conecte o Rapoo MT760 para visualizar os receptores pareados.");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.lbl_cross_summary), "dim-label");
    gtk_widget_set_halign(g_rapoo.lbl_cross_summary, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(card), g_rapoo.lbl_cross_summary, FALSE, FALSE, 0);

    GtkWidget *hscroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(hscroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    g_rapoo.cross_cards_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_add(GTK_CONTAINER(hscroll), g_rapoo.cross_cards_box);
    gtk_box_pack_start(GTK_BOX(card), hscroll, FALSE, FALSE, 6);

    gtk_box_pack_start(GTK_BOX(page), card, FALSE, FALSE, 0);

    GtkWidget *edge_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(edge_card), "card");
    GtkWidget *edge_lbl = gtk_label_new("Troca automática nas bordas da tela (Edge Switch)");
    gtk_widget_set_halign(edge_lbl, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(edge_card), edge_lbl, TRUE, TRUE, 0);

    g_rapoo.sw_edge_switch = gtk_switch_new();
    g_signal_connect(g_rapoo.sw_edge_switch, "state-set",
                     G_CALLBACK(on_cross_edge_switch_toggled), NULL);
    gtk_box_pack_end(GTK_BOX(edge_card), g_rapoo.sw_edge_switch, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), edge_card, FALSE, FALSE, 0);

    gtk_container_add(GTK_CONTAINER(scroll), page);
    return scroll;
}

GtkWidget *rapoo_ui_create_page(GtkWindow *parent_window,
                                 RapooVoidCallback on_back_home,
                                 RapooVoidCallback on_fix_udev,
                                 RapooVoidCallback on_state_changed,
                                 gpointer cb_data) {
    memset(&g_rapoo, 0, sizeof(g_rapoo));
    g_rapoo.dev.fd = -1;
    g_rapoo.parent_window = parent_window;
    g_rapoo.on_back_home = on_back_home;
    g_rapoo.on_fix_udev = on_fix_udev;
    g_rapoo.on_state_changed = on_state_changed;
    g_rapoo.cb_data = cb_data;
    rapoo_load_local_config(&g_rapoo.cfg);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    /* Top Header */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(header), "top-bar");

    GtkWidget *btn_home = gtk_button_new_with_label("← Homepage");
    gtk_widget_set_valign(btn_home, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_home), "btn-ghost");
    g_signal_connect(btn_home, "clicked", G_CALLBACK(on_rapoo_back_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(header), btn_home, FALSE, FALSE, 0);

    GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    g_rapoo.lbl_title = gtk_label_new("Rapoo MT760 Mini");
    gtk_widget_set_halign(g_rapoo.lbl_title, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.lbl_title), "app-title");
    g_rapoo.lbl_subtitle = gtk_label_new("Conectando...");
    gtk_widget_set_halign(g_rapoo.lbl_subtitle, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.lbl_subtitle), "app-subtitle");
    gtk_box_pack_start(GTK_BOX(tbox), g_rapoo.lbl_title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tbox), g_rapoo.lbl_subtitle, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(header), tbox, TRUE, TRUE, 0);

    GtkWidget *btn_ref = gtk_button_new_with_label("↻ Sincronizar");
    gtk_widget_set_valign(btn_ref, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_ref), "btn-ghost");
    g_signal_connect(btn_ref, "clicked", G_CALLBACK(on_rapoo_refresh_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(header), btn_ref, FALSE, FALSE, 0);

    g_rapoo.lbl_battery = gtk_label_new("🔋 --%");
    gtk_widget_set_valign(g_rapoo.lbl_battery, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.lbl_battery), "rapoo-badge");
    gtk_box_pack_end(GTK_BOX(header), g_rapoo.lbl_battery, FALSE, FALSE, 0);

    g_rapoo.lbl_conn = gtk_label_new("2.4G Wireless");
    gtk_widget_set_valign(g_rapoo.lbl_conn, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.lbl_conn), "badge-conn");
    gtk_box_pack_end(GTK_BOX(header), g_rapoo.lbl_conn, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(root), header, FALSE, FALSE, 0);

    /* Nav Bar (DPI | Remapear Botões | Parâmetros (Hz) | Macros | Cross-Computer | Medidor de Hz) */
    GtkWidget *nav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(nav), "nav-bar");
    const char *nav_labels[6] = { "DPI", "Remapear Botões", "Parâmetros (Hz)", "Macros", "Cross-Computer", "Medidor de Hz" };
    for (int i = 0; i < 6; i++) {
        g_rapoo.nav_btn[i] = gtk_button_new_with_label(nav_labels[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.nav_btn[i]),
                                    i == 0 ? "rapoo-nav-active" : "nav-tab");
        g_signal_connect(g_rapoo.nav_btn[i], "clicked",
                         G_CALLBACK(on_rapoo_nav_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(nav), g_rapoo.nav_btn[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(root), nav, FALSE, FALSE, 0);

    /* Permission Banner */
    g_rapoo.perm_banner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(g_rapoo.perm_banner), "banner-warn");
    gtk_widget_set_margin_start(g_rapoo.perm_banner, 24);
    gtk_widget_set_margin_end(g_rapoo.perm_banner, 24);
    gtk_widget_set_margin_top(g_rapoo.perm_banner, 10);
    GtkWidget *plbl = gtk_label_new("Permissão USB necessária para acessar o Rapoo MT760 sem root.");
    gtk_widget_set_halign(plbl, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(g_rapoo.perm_banner), plbl, TRUE, TRUE, 0);
    GtkWidget *pbtn = gtk_button_new_with_label("Configurar Regra udev");
    gtk_style_context_add_class(gtk_widget_get_style_context(pbtn), "rapoo-pill-active");
    g_signal_connect(pbtn, "clicked", G_CALLBACK(on_rapoo_fix_perm_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(g_rapoo.perm_banner), pbtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), g_rapoo.perm_banner, FALSE, FALSE, 0);

    /* Sub Stack */
    g_rapoo.sub_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_rapoo.sub_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(g_rapoo.sub_stack), 140);
    gtk_stack_add_named(GTK_STACK(g_rapoo.sub_stack), build_rapoo_dpi_page(), "dpi");
    gtk_stack_add_named(GTK_STACK(g_rapoo.sub_stack), build_rapoo_remap_page(), "remap");
    gtk_stack_add_named(GTK_STACK(g_rapoo.sub_stack), build_rapoo_params_page(), "params");
    gtk_stack_add_named(GTK_STACK(g_rapoo.sub_stack), build_rapoo_macro_page(), "macro");
    gtk_stack_add_named(GTK_STACK(g_rapoo.sub_stack), build_rapoo_cross_page(), "cross");
    gtk_stack_add_named(GTK_STACK(g_rapoo.sub_stack),
                        app_create_hz_meter_page(rapoo_hz_is_active, NULL), "hz");
    gtk_box_pack_start(GTK_BOX(root), g_rapoo.sub_stack, TRUE, TRUE, 0);

    /* Footer */
    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(footer), "footer-bar");
    g_rapoo.lbl_status_msg = gtk_label_new("Pronto.");
    gtk_widget_set_halign(g_rapoo.lbl_status_msg, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(footer), g_rapoo.lbl_status_msg, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(root), footer, FALSE, FALSE, 0);

    return root;
}

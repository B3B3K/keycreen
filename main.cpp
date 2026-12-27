#include <gtk/gtk.h>
#include <fcntl.h>
#include <unistd.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <algorithm>

struct Key {
    std::string label;
    int code;
    bool is_modifier = false;
    bool active = false;
    GtkWidget *button = nullptr;
};

namespace {
int uinput_fd = -1;
GtkCssProvider *css_provider = nullptr;
std::vector<Key> keys;
int last_font_px = -1;

int label_to_keycode(const std::string& label) {
    static const std::unordered_map<std::string, int> map = {
        {"ESC", KEY_ESC},
        {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4},
        {"F5", KEY_F5}, {"F6", KEY_F6}, {"F7", KEY_F7}, {"F8", KEY_F8},
        {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
        {"`", KEY_GRAVE},
        {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3}, {"4", KEY_4}, {"5", KEY_5},
        {"6", KEY_6}, {"7", KEY_7}, {"8", KEY_8}, {"9", KEY_9}, {"0", KEY_0},
        {"-", KEY_MINUS}, {"=", KEY_EQUAL}, {"BACKSPACE", KEY_BACKSPACE},
        {"TAB", KEY_TAB},
        {"Q", KEY_Q}, {"W", KEY_W}, {"E", KEY_E}, {"R", KEY_R}, {"T", KEY_T},
        {"Y", KEY_Y}, {"U", KEY_U}, {"I", KEY_I}, {"O", KEY_O}, {"P", KEY_P},
        {"[", KEY_LEFTBRACE}, {"]", KEY_RIGHTBRACE}, {"\\", KEY_BACKSLASH},
        {"CAPS", KEY_CAPSLOCK},
        {"A", KEY_A}, {"S", KEY_S}, {"D", KEY_D}, {"F", KEY_F}, {"G", KEY_G},
        {"H", KEY_H}, {"J", KEY_J}, {"K", KEY_K}, {"L", KEY_L},
        {";", KEY_SEMICOLON}, {"'", KEY_APOSTROPHE}, {"ENTER", KEY_ENTER},
        {"SHIFT", KEY_LEFTSHIFT},
        {"Z", KEY_Z}, {"X", KEY_X}, {"C", KEY_C}, {"V", KEY_V}, {"B", KEY_B},
        {"N", KEY_N}, {"M", KEY_M},
        {",", KEY_COMMA}, {".", KEY_DOT}, {"/", KEY_SLASH},
        {"CTRL", KEY_LEFTCTRL}, {"WIN", KEY_LEFTMETA}, {"ALT", KEY_LEFTALT},
        {"SPACE", KEY_SPACE}, {"MENU", KEY_COMPOSE}
    };
    auto it = map.find(label);
    return (it != map.end()) ? it->second : -1;
}

bool is_modifier_label(const std::string& label) {
    return label == "SHIFT" || label == "CTRL" || label == "ALT" || label == "WIN" || label == "CAPS";
}

bool setup_uinput() {
    uinput_fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (uinput_fd < 0) {
        std::cerr << "Cannot open /dev/uinput: " << strerror(errno) << std::endl;
        return false;
    }

    if (ioctl(uinput_fd, UI_SET_EVBIT, EV_KEY) < 0) {
        std::cerr << "UI_SET_EVBIT (EV_KEY) failed: " << strerror(errno) << std::endl;
        close(uinput_fd);
        uinput_fd = -1;
        return false;
    }

    for (int i = 0; i < KEY_MAX; ++i) {
        ioctl(uinput_fd, UI_SET_KEYBIT, i);
    }

    struct uinput_setup usetup {};
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor = 0x1234;
    usetup.id.product = 0x5678;
    std::snprintf(usetup.name, sizeof(usetup.name), "Onscreen Virtual Keyboard");

    if (ioctl(uinput_fd, UI_DEV_SETUP, &usetup) < 0 ||
        ioctl(uinput_fd, UI_DEV_CREATE) < 0) {
        std::cerr << "Failed to create uinput device: " << strerror(errno) << std::endl;
        close(uinput_fd);
        uinput_fd = -1;
        return false;
    }
    return true;
}

void send_key(int code, int value) {
    if (uinput_fd < 0 || code < 0) return;

    struct input_event ev {};
    ev.type = EV_KEY;
    ev.code = static_cast<__u16>(code);
    ev.value = value;
    if (write(uinput_fd, &ev, sizeof(ev)) < 0) {
        std::cerr << "Failed to write EV_KEY: " << strerror(errno) << std::endl;
        return;
    }

    struct input_event syn {};
    syn.type = EV_SYN;
    syn.code = SYN_REPORT;
    syn.value = 0;
    if (write(uinput_fd, &syn, sizeof(syn)) < 0) {
        std::cerr << "Failed to write SYN_REPORT: " << strerror(errno) << std::endl;
    }
}

void set_button_active_css(GtkWidget *button, bool active) {
    GtkStyleContext *ctx = gtk_widget_get_style_context(button);
    if (active) {
        gtk_style_context_add_class(ctx, "latched");
    } else {
        gtk_style_context_remove_class(ctx, "latched");
    }
}

void release_latched_modifiers() {
    for (auto& k : keys) {
        if (k.is_modifier && k.label != "CAPS" && k.active) {
            send_key(k.code, 0);
            k.active = false;
            set_button_active_css(k.button, false);
        }
    }
}

void on_key_button_clicked(GtkButton*, gpointer user_data) {
    auto *key = static_cast<Key*>(user_data);
    if (!key || key->code < 0) return;

    if (key->label == "CAPS") {
        send_key(key->code, 1);
        send_key(key->code, 0);
        key->active = !key->active;
        set_button_active_css(key->button, key->active);
        return;
    }

    if (key->is_modifier) {
        key->active = !key->active;
        send_key(key->code, key->active ? 1 : 0);
        set_button_active_css(key->button, key->active);
        return;
    }

    send_key(key->code, 1);
    send_key(key->code, 0);
    release_latched_modifiers();
}

void apply_css_font_size(int px) {
    if (!css_provider || px == last_font_px) return;
    last_font_px = px;

    std::string css =
        "button { font-size: " + std::to_string(px) +
        "px; padding: 2px; margin: 1px; border: 1px solid #888; border-radius: 4px; }"
        "button.latched { background-color: #3584e4; color: #ffffff; border-color: #1c71d8; }";
    gtk_css_provider_load_from_data(css_provider, css.c_str(), -1, nullptr);
}

void on_window_size_allocate(GtkWidget*, GdkAllocation *allocation, gpointer) {
    if (!allocation) return;
    int px = std::clamp(allocation->height / 24, 9, 24);
    apply_css_font_size(px);
}

GtkWidget* create_key_button(const std::string& label) {
    GtkWidget *button = gtk_button_new_with_label(label.c_str());
    gtk_widget_set_hexpand(button, TRUE);
    gtk_widget_set_vexpand(button, TRUE);

    if (!css_provider) {
        css_provider = gtk_css_provider_new();
        apply_css_font_size(11);
    }

    gtk_style_context_add_provider(
        gtk_widget_get_style_context(button),
        GTK_STYLE_PROVIDER(css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_USER
    );
    return button;
}

void setup_keyboard(GtkWidget *grid) {
    const std::vector<std::vector<std::string>> layout = {
        {"ESC", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"},
        {"`", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", "BACKSPACE"},
        {"TAB", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "[", "]", "\\"},
        {"CAPS", "A", "S", "D", "F", "G", "H", "J", "K", "L", ";", "'", "ENTER"},
        {"SHIFT", "Z", "X", "C", "V", "B", "N", "M", ",", ".", "/", "SHIFT"},
        {"CTRL", "WIN", "ALT", "SPACE", "ALT", "WIN", "MENU", "CTRL"}
    };

    keys.clear();
    int row = 0;
    for (const auto& line : layout) {
        int col = 0;
        for (const auto& label : line) {
            int width = 1;
            if (label == "TAB" || label == "BACKSPACE" || label == "CAPS" ||
                label == "ENTER" || label == "SHIFT") {
                width = 2;
            } else if (label == "SPACE") {
                width = 6;
            }

            Key key;
            key.label = label;
            key.code = label_to_keycode(label);
            key.is_modifier = is_modifier_label(label);
            key.button = create_key_button(label);

            keys.push_back(key);
            Key *stored = &keys.back();

            g_signal_connect(stored->button, "clicked", G_CALLBACK(on_key_button_clicked), stored);
            gtk_grid_attach(GTK_GRID(grid), stored->button, col, row, width, 1);
            col += width;
        }
        ++row;
    }
}

void activate(GtkApplication *app, gpointer) {
    GtkWidget *window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window), "Onscreen Keyboard");
    gtk_window_set_default_size(GTK_WINDOW(window), 860, 300);
    gtk_window_set_resizable(GTK_WINDOW(window), TRUE);
    gtk_window_set_keep_above(GTK_WINDOW(window), TRUE);
    gtk_window_set_accept_focus(GTK_WINDOW(window), FALSE);
    gtk_window_set_focus_on_map(GTK_WINDOW(window), FALSE);

    GdkGeometry hints {};
    hints.min_width = 520;
    hints.min_height = 180;
    gtk_window_set_geometry_hints(GTK_WINDOW(window), nullptr, &hints, GDK_HINT_MIN_SIZE);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_homogeneous(GTK_GRID(grid), TRUE);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 2);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 2);
    gtk_container_set_border_width(GTK_CONTAINER(grid), 6);
    gtk_widget_set_hexpand(grid, TRUE);
    gtk_widget_set_vexpand(grid, TRUE);

    setup_keyboard(grid);
    gtk_container_add(GTK_CONTAINER(window), grid);
    g_signal_connect(window, "size-allocate", G_CALLBACK(on_window_size_allocate), nullptr);
    gtk_widget_show_all(window);

    if (!setup_uinput()) {
        std::cerr << "Warning: uinput unavailable; buttons will not emit system keys." << std::endl;
    }
}
} // namespace

int main(int argc, char **argv) {
    GtkApplication *app = gtk_application_new("com.example.onscreenkeyboard", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), nullptr);
    int status = g_application_run(G_APPLICATION(app), argc, argv);

    release_latched_modifiers();
    if (uinput_fd >= 0) {
        ioctl(uinput_fd, UI_DEV_DESTROY);
        close(uinput_fd);
        uinput_fd = -1;
    }
    if (css_provider) {
        g_object_unref(css_provider);
        css_provider = nullptr;
    }
    g_object_unref(app);
    return status;
}

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <string>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

#include <gtk/gtk.h>

#include "app.h"

namespace {

// The session variables pkexec drops and a graphical file manager needs.
std::vector<std::string> preservedEnvironment()
{
    static const char* names[] = {
        "HOME",       "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "DISPLAY",
        "XAUTHORITY", "LANG",            "LANGUAGE",        "LC_ALL",
        "LC_MESSAGES", "LC_CTYPE",       "DBUS_SESSION_BUS_ADDRESS",
        "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE", "XDG_DATA_DIRS", "XDG_CONFIG_DIRS",
    };

    std::vector<std::string> result;
    for (const char* name : names) {
        if (const char* value = std::getenv(name); value && *value)
            result.push_back(std::string(name) + '=' + value);
    }
    return result;
}

int relaunchAsAdministrator(int argc, char** argv)
{
    const char* pkexec = "/usr/bin/pkexec";
    if (access(pkexec, X_OK) != 0) {
        std::fprintf(stderr, "encrypt-ui: pkexec não encontrado; execute com sudo.\n");
        return 1;
    }

    char executable[4096];
    const ssize_t length = readlink("/proc/self/exe", executable, sizeof executable - 1);
    if (length <= 0) {
        std::perror("readlink");
        return 1;
    }
    executable[length] = '\0';

    std::vector<std::string> environment = preservedEnvironment();
    std::vector<char*> args;
    args.push_back(const_cast<char*>(pkexec));
    args.push_back(const_cast<char*>("env"));
    for (auto& entry : environment)
        args.push_back(entry.data());
    args.push_back(executable);
    for (int i = 1; i < argc; ++i)
        args.push_back(argv[i]);
    args.push_back(nullptr);

    std::fprintf(stderr, "encrypt-ui: a pedir privilégios de administrador...\n");
    execv(pkexec, args.data());
    std::perror("pkexec");
    return 127;
}

// The user asked for the macOS-like look: force the MacTahoe theme when it is
// installed, whatever the session's GTK settings say.
void applyTheme()
{
    GtkSettings* settings = gtk_settings_get_default();
    if (!settings)
        return;

    g_object_set(settings, "gtk-theme-name", "MacTahoe-Dark", "gtk-icon-theme-name", "MacTahoe",
                 "gtk-application-prefer-dark-theme", TRUE, "gtk-font-name",
                 "Ubuntu 10", nullptr);

    GtkCssProvider* provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, R"CSS(
.sidebar { background-color: shade(@theme_bg_color, 0.96); }
.sidebar row { border-radius: 8px; margin: 1px 6px; padding: 0 6px; min-height: 30px; }
.sidebar row:selected { background-color: alpha(@theme_selected_bg_color, 0.25); }
.filelist { border-radius: 10px; border: 1px solid alpha(@theme_fg_color, 0.10); }
.filelist treeview { padding: 4px; }
.filelist treeview:selected { border-radius: 6px; }
.statusbar { border-top: 1px solid alpha(@theme_fg_color, 0.08); }
.statusbar label { font-size: 90%; opacity: 0.7; }
.toolbar { padding: 2px 8px; border-bottom: 1px solid alpha(@theme_fg_color, 0.06); }
.toolbar button { border-radius: 6px; padding: 2px 4px; }
.pathbar button { border-radius: 6px; padding: 1px 6px; min-height: 24px; }
.pathbar label { opacity: 0.55; }
)CSS",
                                    -1, nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

} // namespace

int main(int argc, char** argv)
{
    bool smoke = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--smoke") == 0)
            smoke = true;
    }

    if (!smoke && geteuid() != 0)
        return relaunchAsAdministrator(argc, argv);

    // pkexec pode entregar HOME=/root; a app deve abrir a pasta do utilizador
    // que a invocou. Corre antes de a GLib guardar o home em cache.
    if (const char* uidText = g_getenv("PKEXEC_UID")) {
        if (struct passwd* user = getpwuid(uid_t(std::atoi(uidText))))
            setenv("HOME", user->pw_dir, 1);
    }

    gtk_init(&argc, &argv);
    applyTheme();

    g_set_application_name("Encrypt");
    g_set_prgname("encrypt-ui");

    if (smoke) {
        GError* resourceError = nullptr;
        GBytes* bytes = g_resources_lookup_data("/org/anymous/files/icons/folder.png",
                                                G_RESOURCE_LOOKUP_FLAGS_NONE, &resourceError);
        std::printf("recurso folder.png: %s (%s)\n", bytes ? "ok" : "FALHOU",
                    resourceError ? resourceError->message : "sem erro");
        if (bytes)
            g_bytes_unref(bytes);
        if (resourceError)
            g_error_free(resourceError);

        GError* pixbufError = nullptr;
        GdkPixbuf* pixbuf = gdk_pixbuf_new_from_resource_at_scale(
            "/org/anymous/files/icons/folder.png", 20, 20, TRUE, &pixbufError);
        std::printf("pixbuf folder: %s (%s)\n", pixbuf ? "ok" : "FALHOU",
                    pixbufError ? pixbufError->message : "sem erro");
        if (pixbuf)
            g_object_unref(pixbuf);
        if (pixbufError)
            g_error_free(pixbufError);
    }

    anymous::App* app = anymous::appCreate();
    anymous::appNavigate(app, g_get_home_dir(), true);
    anymous::appShow(app);

    if (smoke) {
        g_timeout_add(
            1000,
            [](gpointer data) -> gboolean {
                auto* app = static_cast<anymous::App*>(data);
                GdkWindow* window = gtk_widget_get_window(app->window);
                if (window) {
                    const int width = gdk_window_get_width(window);
                    const int height = gdk_window_get_height(window);
                    GdkPixbuf* pixbuf = gdk_pixbuf_get_from_window(window, 0, 0, width, height);
                    if (pixbuf) {
                        gdk_pixbuf_save(pixbuf, "/tmp/anymous-files-gtk.png", "png", nullptr, nullptr);
                        std::printf("janela %dx%d\n", width, height);
                        struct Sample
                        {
                            const char* name;
                            int x;
                            int y;
                        };
                        const Sample samples[] = {
                            {"header", 500, 20}, {"sidebar", 100, 300}, {"tree", 600, 300},
                            {"status", 500, height - 10}, {"row", 300, 120},
                        };
                        std::printf("itens na lista: %d\n",
                                    gtk_tree_model_iter_n_children(GTK_TREE_MODEL(app->store), nullptr));
                        int rowsWithIcon = 0;
                        GtkTreeIter iter;
                        gboolean valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(app->store), &iter);
                        while (valid) {
                            GdkPixbuf* icon = nullptr;
                            gtk_tree_model_get(GTK_TREE_MODEL(app->store), &iter, anymous::ColumnIcon, &icon, -1);
                            if (icon) {
                                ++rowsWithIcon;
                                g_object_unref(icon);
                            }
                            valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(app->store), &iter);
                        }
                        std::printf("linhas com icone: %d\n", rowsWithIcon);
                        std::printf("locais na barra: %u\n",
                                    g_list_length(gtk_container_get_children(GTK_CONTAINER(app->places))));
                        const char* dirs[] = {
                            g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS),
                            g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD),
                            "/home/aycher/.config",
                            "/etc",
                            "trash:///",
                        };
                        for (const char* dir : dirs) {
                            if (!dir)
                                continue;
                            anymous::appNavigate(app, dir, true);
                            std::printf("nav %-40s -> %d itens\n", dir,
                                        gtk_tree_model_iter_n_children(GTK_TREE_MODEL(app->store), nullptr));
                        }
                        anymous::appNavigate(app, g_get_home_dir(), true);

                        // diagnostico: linhas e ativacao de pasta
                        {
                            GtkTreeModel* model = GTK_TREE_MODEL(app->store);
                            GtkTreeIter group;
                            int rows = 0, withIcon = 0;
                            if (gtk_tree_model_get_iter_first(model, &group)) do {
                                gchar* groupName = nullptr;
                                gtk_tree_model_get(model, &group, anymous::ColumnName, &groupName, -1);
                                std::printf("grupo: %s\n", groupName ? groupName : "?");
                                g_free(groupName);
                                GtkTreeIter child;
                                int children = 0, childIcons = 0;
                                if (gtk_tree_model_iter_children(model, &child, &group)) do {
                                    gchar* uri = nullptr; gboolean isDir = FALSE; gchar* name = nullptr; GdkPixbuf* icon = nullptr;
                                    gtk_tree_model_get(model, &child, anymous::ColumnUri, &uri, anymous::ColumnIsDir, &isDir, anymous::ColumnName, &name, anymous::ColumnIcon, &icon, -1);
                                    ++children; ++rows;
                                    if (icon) { ++childIcons; ++withIcon; g_object_unref(icon); }
                                    if (isDir && uri && *uri && children == 1) {
                                        GtkTreePath* path = gtk_tree_model_get_path(model, &child);
                                        const std::string before = app->currentUri;
                                        g_signal_emit_by_name(app->tree, "row-activated", path, nullptr);
                                        std::printf("ativacao: %s -> %s\n", before.c_str(), app->currentUri.c_str());
                                        gtk_tree_path_free(path);
                                    }
                                    g_free(uri); g_free(name);
                                } while (gtk_tree_model_iter_next(model, &child));
                                std::printf("  filhos: %d (com icone %d)\n", children, childIcons);
                            } while (gtk_tree_model_iter_next(model, &group));
                            std::printf("total linhas: %d, com icone: %d\n", rows, withIcon);
                        }

                        const int channels = gdk_pixbuf_get_n_channels(pixbuf);
                        const int stride = gdk_pixbuf_get_rowstride(pixbuf);
                        const guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
                        for (const auto& sample : samples) {
                            const guchar* pixel = pixels + sample.y * stride + sample.x * channels;
                            std::printf("%-8s (%3d,%3d) = %02x%02x%02x\n", sample.name, sample.x, sample.y,
                                        pixel[0], pixel[1], pixel[2]);
                        }
                        g_object_unref(pixbuf);
                    }
                }
                gtk_main_quit();
                return G_SOURCE_REMOVE;
            },
            app);
    }

    gtk_main();
    anymous::appDestroy(app);
    return 0;
}

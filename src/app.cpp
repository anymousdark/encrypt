#include "app.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <unordered_map>
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <optional>
#include <sys/wait.h>

namespace anymous {
namespace {

struct Row {
    GdkPixbuf* icon = nullptr;
    std::string name;
    std::string size;
    std::string date;
    std::string uri;
    bool isDir = false;
};

std::string formatSize(guint64 bytes)
{
    static const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1024 && unit < 4) {
        value /= 1024;
        ++unit;
    }
    char buffer[64];
    if (unit == 0)
        std::snprintf(buffer, sizeof buffer, "%llu B", static_cast<unsigned long long>(bytes));
    else
        std::snprintf(buffer, sizeof buffer, "%.1f %s", value, units[unit]);
    return buffer;
}

std::string formatTime(GDateTime* time)
{
    if (!time)
        return {};
    char* text = g_date_time_format(time, "%d/%m/%Y %H:%M");
    std::string result = text ? text : "";
    g_free(text);
    return result;
}

const char* iconIdForName(const char* name, bool isDirectory)
{
    if (isDirectory)
        return "folder";

    static const std::unordered_map<std::string, std::string> byExtension = {
        {"c", "c"},          {"h", "c"},
        {"cc", "cpp"},       {"cpp", "cpp"},      {"cxx", "cpp"},      {"hpp", "cpp"},      {"hh", "cpp"},
        {"py", "python"},    {"pyw", "python"},
        {"js", "javascript"},{"mjs", "javascript"},{"cjs", "javascript"},
        {"ts", "typescript"},{"jsx", "react"},    {"tsx", "react"},
        {"json", "json"},   {"jsonc", "json"},
        {"md", "markdown"}, {"markdown", "markdown"},
        {"txt", "text"},    {"log", "text"},      {"nfo", "text"},
        {"html", "html"},   {"htm", "html"},
        {"css", "css"},     {"scss", "css"},      {"sass", "css"},     {"less", "css"},
        {"sh", "shell"},    {"bash", "shell"},    {"zsh", "shell"},    {"fish", "shell"},
        {"yml", "yaml"},    {"yaml", "yaml"},
        {"xml", "xml"},
        {"toml", "toml"},
        {"ini", "config"},  {"conf", "config"},   {"cfg", "config"},
        {"sql", "sql"},
        {"go", "go"},
        {"rs", "rust"},
        {"java", "java"},   {"jar", "jar"},
        {"php", "php"},
        {"rb", "ruby"},
        {"lua", "lua"},
        {"swift", "swift"},
        {"kt", "kotlin"},   {"kts", "kotlin"},
        {"dart", "dart"},
        {"png", "image"},   {"jpg", "image"},     {"jpeg", "image"},   {"webp", "image"},
        {"gif", "image"},   {"bmp", "image"},     {"svg", "image"},    {"ico", "image"},
        {"tif", "image"},   {"tiff", "image"},    {"xcf", "image"},    {"psd", "image"},
        {"heic", "image"},  {"jxl", "image"},
        {"mp3", "audio"},   {"wav", "audio"},     {"flac", "audio"},   {"ogg", "audio"},
        {"m4a", "audio"},   {"opus", "audio"},    {"aac", "audio"},
        {"mp4", "video"},   {"mkv", "video"},     {"mov", "video"},    {"webm", "video"},
        {"avi", "video"},   {"m4v", "video"},     {"wmv", "video"},
        {"zip", "archive"}, {"tar", "archive"},   {"gz", "archive"},   {"tgz", "archive"},
        {"xz", "archive"},  {"txz", "archive"},   {"bz2", "archive"},  {"7z", "archive"},
        {"rar", "archive"}, {"zst", "archive"},   {"lz4", "archive"},
        {"pdf", "pdf"},
        {"deb", "deb"},     {"rpm", "rpm"},
        {"iso", "iso"},     {"img", "iso"},
        {"exe", "exe"},     {"msi", "exe"},       {"appimage", "exe"},
        {"gpg", "key"},     {"asc", "key"},       {"sig", "key"},      {"key", "key"},
        {"desktop", "desktop"},
        {"ttf", "font"},    {"otf", "font"},      {"woff", "font"},    {"woff2", "font"},
        {"odt", "document"},{"doc", "document"},  {"docx", "document"},{"ods", "document"},
        {"xls", "document"},{"xlsx", "document"}, {"odp", "document"}, {"ppt", "document"},
        {"pptx", "document"},
        {"epub", "book"},   {"mobi", "book"},
        {"lock", "lock"},
        {"torrent", "torrent"},
    };

    if (!name || !*name)
        return "file";

    const std::string base = name;
    const size_t dot = base.find_last_of('.');
    if (dot == std::string::npos || dot == 0) {
        if (base == "Makefile" || base == "makefile")
            return "make";
        if (base == "Dockerfile")
            return "docker";
        return "file";
    }

    std::string extension = base.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(g_ascii_tolower(c)); });
    const auto found = byExtension.find(extension);
    return found != byExtension.end() ? found->second.c_str() : "file";
}

GdkPixbuf* loadBundledIcon(const char* id, int size)
{
    const std::string path = std::string("/org/anymous/files/icons/") + id + ".png";
    return gdk_pixbuf_new_from_resource_at_scale(path.c_str(), size, size, TRUE, nullptr);
}

GdkPixbuf* loadIcon(const char* iconString, int size)
{
    if (!iconString || !*iconString)
        return nullptr;

    if (g_str_has_prefix(iconString, "file://")) {
        char* path = g_filename_from_uri(iconString, nullptr, nullptr);
        GdkPixbuf* icon = path ? gdk_pixbuf_new_from_file_at_size(path, size, size, nullptr) : nullptr;
        g_free(path);
        return icon;
    }
    return gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), iconString, size,
                                   GTK_ICON_LOOKUP_USE_BUILTIN, nullptr);
}

void setStatus(App* app, std::string text)
{
    app->status = std::move(text);
    if (app->statusLeft)
        gtk_label_set_text(GTK_LABEL(app->statusLeft), app->status.c_str());
}

std::vector<std::string> selectedUris(App* app)
{
    std::vector<std::string> uris;
    GtkTreeSelection* selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(app->tree));
    GtkTreeModel* model = nullptr;
    GList* rows = gtk_tree_selection_get_selected_rows(selection, &model);
    for (GList* item = rows; item; item = item->next) {
        GtkTreeIter iter;
        if (!gtk_tree_model_get_iter(model, &iter, static_cast<GtkTreePath*>(item->data)))
            continue;
        gchar* uri = nullptr;
        gtk_tree_model_get(model, &iter, ColumnUri, &uri, -1);
        if (uri && *uri)
            uris.push_back(uri);
        g_free(uri);
    }
    g_list_free_full(rows, reinterpret_cast<GDestroyNotify>(gtk_tree_path_free));
    return uris;
}

int countLeafRows(App* app)
{
    if (!app->store)
        return 0;
    int count = 0;
    GtkTreeModel* model = GTK_TREE_MODEL(app->store);
    GtkTreeIter group;
    if (!gtk_tree_model_get_iter_first(model, &group))
        return 0;
    do {
        GtkTreeIter child;
        if (gtk_tree_model_iter_children(model, &child, &group)) do {
            ++count;
        } while (gtk_tree_model_iter_next(model, &child));
    } while (gtk_tree_model_iter_next(model, &group));
    return count;
}

void updateStatus(App* app)
{
    const int items = countLeafRows(app);
    const int selected =
        gtk_tree_selection_count_selected_rows(gtk_tree_view_get_selection(GTK_TREE_VIEW(app->tree)));

    std::string left = app->status;
    if (left.empty()) {
        left = std::to_string(items) + (items == 1 ? " item" : " itens");
        if (selected > 0)
            left += "  ·  " + std::to_string(selected) + (selected == 1 ? " selecionado" : " selecionados");
    }
    gtk_label_set_text(GTK_LABEL(app->statusLeft), left.c_str());

    GFile* file = g_file_new_for_uri(app->currentUri.c_str());
    char* name = g_file_get_parse_name(file);
    gtk_label_set_text(GTK_LABEL(app->statusRight), name ? name : app->currentUri.c_str());
    g_free(name);
    g_object_unref(file);
}

void updateHistoryButtons(App* app)
{
    gtk_widget_set_sensitive(app->back, app->historyIndex > 0);
    gtk_widget_set_sensitive(app->forward, app->historyIndex + 1 < int(app->history.size()));

    GFile* file = g_file_new_for_uri(app->currentUri.c_str());
    GFile* parent = g_file_get_parent(file);
    gtk_widget_set_sensitive(app->up, parent != nullptr);
    if (parent)
        g_object_unref(parent);
    g_object_unref(file);
}

void navigateTo(App* app, const std::string& target, bool addHistory);

void addCrumb(App* app, const std::string& text, const std::string& target, bool last)
{
    GtkWidget* button = gtk_button_new_with_label(text.c_str());
    gtk_style_context_add_class(gtk_widget_get_style_context(button), "flat");
    g_object_set_data_full(G_OBJECT(button), "target", g_strdup(target.c_str()), g_free);
    g_signal_connect(button, "clicked", G_CALLBACK(+[](GtkButton* button, gpointer data) {
                         auto* app = static_cast<App*>(data);
                         auto* target = static_cast<const char*>(g_object_get_data(G_OBJECT(button), "target"));
                         if (target)
                             navigateTo(app, target, true);
                     }),
                     app);
    gtk_box_pack_start(GTK_BOX(app->pathBox), button, FALSE, FALSE, 0);

    if (!last) {
        GtkWidget* separator = gtk_label_new("›");
        gtk_style_context_add_class(gtk_widget_get_style_context(separator), "dim-label");
        gtk_box_pack_start(GTK_BOX(app->pathBox), separator, FALSE, FALSE, 0);
    }
}

void rebuildPathBar(App* app)
{
    GList* children = gtk_container_get_children(GTK_CONTAINER(app->pathBox));
    for (GList* item = children; item; item = item->next)
        gtk_widget_destroy(GTK_WIDGET(item->data));
    g_list_free(children);

    GFile* file = g_file_new_for_uri(app->currentUri.c_str());
    char* path = g_file_get_path(file);

    if (path) {
        std::vector<std::string> segments;
        std::string rest = path;
        size_t position = 1;
        while (position <= rest.size()) {
            const size_t slash = rest.find('/', position);
            const std::string segment =
                rest.substr(position, slash == std::string::npos ? std::string::npos : slash - position);
            if (!segment.empty())
                segments.push_back(segment);
            if (slash == std::string::npos)
                break;
            position = slash + 1;
        }

        addCrumb(app, "Sistema", "/", segments.empty());
        std::string accumulated;
        for (size_t index = 0; index < segments.size(); ++index) {
            accumulated += '/' + segments[index];
            addCrumb(app, segments[index], accumulated, index + 1 == segments.size());
        }
    } else {
        char* name = g_file_get_parse_name(file);
        addCrumb(app, name ? name : app->currentUri, app->currentUri, true);
        g_free(name);
    }

    gtk_widget_show_all(app->pathBox);
    g_free(path);
    g_object_unref(file);
}

std::string groupForName(const std::string& name, bool isDir)
{
    if (isDir)
        return "Pastas";

    const std::string icon = iconIdForName(name.c_str(), false);
    if (icon == "image") return "Imagens";
    if (icon == "audio") return "Áudio";
    if (icon == "video") return "Vídeo";
    if (icon == "archive" || icon == "deb" || icon == "rpm" || icon == "iso") return "Arquivos";
    if (icon == "exe") return "Executáveis";
    if (icon == "pdf" || icon == "document" || icon == "book" || icon == "markdown" || icon == "text")
        return "Documentos";
    if (icon == "font") return "Tipos de letra";
    if (icon == "key") return "Chaves e seguros";

    static const std::set<std::string> code = {
        "c", "cpp", "python", "javascript", "typescript", "react", "json", "html", "css", "shell",
        "yaml", "xml", "toml", "config", "sql", "go", "rust", "java", "jar", "php", "ruby", "lua",
        "swift", "kotlin", "dart", "docker", "make", "cmake"};
    if (code.count(icon))
        return "Código";
    return "Outros";
}

void reload(App* app)
{
    if (app->currentUri.empty())
        return;

    gtk_tree_store_clear(app->store);

    GFile* directory = g_file_new_for_uri(app->currentUri.c_str());
    GError* error = nullptr;
    GFileEnumerator* enumerator = g_file_enumerate_children(
        directory,
        "standard::name,standard::display-name,standard::icon,standard::size,standard::type,"
        "standard::is-hidden,time::modified",
        G_FILE_QUERY_INFO_NONE, nullptr, &error);

    if (!enumerator) {
        setStatus(app, std::string("Erro: ") + (error ? error->message : "não foi possível abrir a pasta"));
        if (error)
            g_error_free(error);
        g_object_unref(directory);
        if (app->emptyLabel)
            gtk_widget_set_visible(app->emptyLabel, TRUE);
        updateStatus(app);
        return;
    }

    std::string search = app->searchText;
    std::transform(search.begin(), search.end(), search.begin(), [](unsigned char c) { return char(g_ascii_tolower(c)); });

    std::vector<Row> rows;
    while (true) {
        GFileInfo* info = g_file_enumerator_next_file(enumerator, nullptr, &error);
        if (!info)
            break;

        const char* name = g_file_info_get_display_name(info);
        const bool hidden = g_file_info_get_is_hidden(info) || (name && name[0] == '.');
        const bool isDir = g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY;

        bool matches = true;
        if (!hidden || app->showHidden) {
            if (!search.empty() && name) {
                std::string lowered = name;
                std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                               [](unsigned char c) { return char(g_ascii_tolower(c)); });
                matches = lowered.find(search) != std::string::npos;
            }
        } else {
            matches = false;
        }

        if (matches) {
            Row row;
            row.name = name ? name : "";
            row.isDir = isDir;
            row.size = isDir ? "Pasta" : formatSize(g_file_info_get_size(info));
            GDateTime* modified = g_file_info_get_modification_date_time(info);
            row.date = formatTime(modified);
            if (modified)
                g_date_time_unref(modified);

            GFile* child = g_file_enumerator_get_child(enumerator, info);
            if (child) {
                char* uri = g_file_get_uri(child);
                row.uri = uri ? uri : "";
                g_free(uri);
                g_object_unref(child);
            }

            row.icon = loadBundledIcon(iconIdForName(row.name.c_str(), isDir), 20);
            if (!row.icon) {
                GIcon* icon = g_file_info_get_icon(info);
                char* iconString = icon ? g_icon_to_string(icon) : nullptr;
                row.icon = loadIcon(iconString, 20);
                g_free(iconString);
            }

            rows.push_back(std::move(row));
        }
        g_object_unref(info);
    }

    if (error) {
        setStatus(app, std::string("Erro: ") + error->message);
        g_error_free(error);
    }

    g_object_unref(enumerator);
    g_object_unref(directory);

    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (a.isDir != b.isDir)
            return a.isDir > b.isDir;
        return g_utf8_collate(a.name.c_str(), b.name.c_str()) < 0;
    });

    std::map<std::string, std::vector<Row*>> grouped;
    for (Row& row : rows)
        grouped[groupForName(row.name, row.isDir)].push_back(&row);

    static const char* order[] = {"Pastas",  "Documentos", "Imagens",     "Áudio",   "Vídeo",
                                  "Código",  "Arquivos",   "Executáveis", "Tipos de letra",
                                  "Chaves e seguros", "Outros"};

    GtkTreeIter iter;
    for (const char* group : order) {
        const auto found = grouped.find(group);
        if (found == grouped.end() || found->second.empty())
            continue;
        gtk_tree_store_append(app->store, &iter, nullptr);
        const std::string title = std::string(group) + "  (" + std::to_string(found->second.size()) + ")";
        gtk_tree_store_set(app->store, &iter, ColumnIcon, nullptr, ColumnName, title.c_str(),
                           ColumnSize, "", ColumnDate, "", ColumnUri, "", ColumnIsDir, TRUE, -1);
        for (Row* row : found->second) {
            GtkTreeIter child;
            gtk_tree_store_append(app->store, &child, &iter);
            gtk_tree_store_set(app->store, &child, ColumnIcon, row->icon, ColumnName, row->name.c_str(),
                               ColumnSize, row->size.c_str(), ColumnDate, row->date.c_str(),
                               ColumnUri, row->uri.c_str(), ColumnIsDir, row->isDir, -1);
            if (row->icon)
                g_object_unref(row->icon);
        }
    }

    gtk_tree_view_expand_all(GTK_TREE_VIEW(app->tree));
    if (app->emptyLabel)
        gtk_widget_set_visible(app->emptyLabel, rows.empty());
    updateStatus(app);
}

void navigateTo(App* app, const std::string& target, bool addHistory)
{
    GFile* file = nullptr;
    if (target.find("://") != std::string::npos || target.rfind("trash:", 0) == 0)
        file = g_file_new_for_uri(target.c_str());
    else
        file = g_file_new_for_path(target.c_str());

    char* uriText = g_file_get_uri(file);
    std::string uri = uriText ? uriText : "";
    g_free(uriText);
    g_object_unref(file);

    if (uri.empty())
        return;

    if (addHistory) {
        if (app->historyIndex < 0 || app->history[size_t(app->historyIndex)] != uri) {
            app->history.resize(size_t(app->historyIndex + 1));
            app->history.push_back(uri);
            app->historyIndex = int(app->history.size()) - 1;
        }
    }

    app->currentUri = uri;
    app->status.clear();
    app->searchText.clear();
    if (app->search) {
        app->updatingSearch = true;
        gtk_entry_set_text(GTK_ENTRY(app->search), "");
        app->updatingSearch = false;
    }

    rebuildPathBar(app);
    reload(app);
    updateHistoryButtons(app);
}

void goBack(App* app)
{
    if (app->historyIndex <= 0)
        return;
    --app->historyIndex;
    navigateTo(app, app->history[size_t(app->historyIndex)], false);
}

void goForward(App* app)
{
    if (app->historyIndex + 1 >= int(app->history.size()))
        return;
    ++app->historyIndex;
    navigateTo(app, app->history[size_t(app->historyIndex)], false);
}

void goUp(App* app)
{
    GFile* file = g_file_new_for_uri(app->currentUri.c_str());
    GFile* parent = g_file_get_parent(file);
    if (parent) {
        char* uri = g_file_get_uri(parent);
        if (uri) {
            navigateTo(app, uri, true);
            g_free(uri);
        }
        g_object_unref(parent);
    }
    g_object_unref(file);
}

void openFile(App* app, const std::string& uri)
{
    const char* uidText = g_getenv("PKEXEC_UID");
    char* path = g_filename_from_uri(uri.c_str(), nullptr, nullptr);

    if (uidText && path) {
        struct passwd* user = getpwuid(uid_t(std::atoi(uidText)));
        if (user) {
            char* argv[] = {const_cast<char*>("runuser"), const_cast<char*>("-u"), user->pw_name,
                            const_cast<char*>("--"),     const_cast<char*>("xdg-open"), path, nullptr};
            g_spawn_async(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr);
            g_free(path);
            return;
        }
    }
    g_free(path);

    GError* error = nullptr;
    if (!g_app_info_launch_default_for_uri(uri.c_str(), nullptr, &error)) {
        setStatus(app, std::string("Erro: ") + (error ? error->message : "sem aplicação para abrir"));
        if (error)
            g_error_free(error);
    }
}

void openSelected(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.size() != 1)
        return;
    GFile* file = g_file_new_for_uri(uris.front().c_str());
    const GFileType type = g_file_query_file_type(file, G_FILE_QUERY_INFO_NONE, nullptr);
    g_object_unref(file);
    if (type == G_FILE_TYPE_DIRECTORY)
        navigateTo(app, uris.front(), true);
    else
        openFile(app, uris.front());
}

void copySelection(App* app, bool cut)
{
    app->clipboard = selectedUris(app);
    app->clipboardCut = cut;
    if (!app->clipboard.empty()) {
        setStatus(app, std::to_string(app->clipboard.size()) + (cut ? " item(ns) cortado(s)" : " item(ns) copiado(s)"));
        updateStatus(app);
    }
}

GFile* uniqueDestination(GFile* directory, const char* base)
{
    GFile* candidate = g_file_get_child(directory, base);
    if (!g_file_query_exists(candidate, nullptr))
        return candidate;

    std::string name = base;
    std::string stem = name;
    std::string extension;
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot != 0) {
        stem = name.substr(0, dot);
        extension = name.substr(dot);
    }

    for (int index = 1; index < 1000; ++index) {
        g_object_unref(candidate);
        std::string suffix = index == 1 ? " (cópia)" : " (cópia " + std::to_string(index) + ")";
        candidate = g_file_get_child(directory, (stem + suffix + extension).c_str());
        if (!g_file_query_exists(candidate, nullptr))
            return candidate;
    }
    return candidate;
}

void pasteClipboard(App* app)
{
    if (app->clipboard.empty())
        return;

    GFile* directory = g_file_new_for_uri(app->currentUri.c_str());
    int done = 0;
    std::string lastError;

    for (const std::string& uri : app->clipboard) {
        GFile* source = g_file_new_for_uri(uri.c_str());
        char* base = g_file_get_basename(source);
        GFile* destination = uniqueDestination(directory, base ? base : "ficheiro");
        g_free(base);

        GError* error = nullptr;
        const gboolean ok = app->clipboardCut
            ? g_file_move(source, destination, G_FILE_COPY_NO_FALLBACK_FOR_MOVE, nullptr, nullptr, nullptr, &error)
            : g_file_copy(source, destination, G_FILE_COPY_NONE, nullptr, nullptr, nullptr, &error);
        if (ok) {
            ++done;
        } else {
            lastError = error ? error->message : "falhou";
            if (error)
                g_error_free(error);
        }
        g_object_unref(destination);
        g_object_unref(source);
    }

    g_object_unref(directory);
    if (app->clipboardCut)
        app->clipboard.clear();

    setStatus(app, lastError.empty() ? std::to_string(done) + " item(ns) colado(s)"
                                     : "Erro: " + lastError);
    reload(app);
}

void trashSelection(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.empty())
        return;
    int done = 0;
    std::string lastError;
    for (const std::string& uri : uris) {
        GFile* file = g_file_new_for_uri(uri.c_str());
        GError* error = nullptr;
        if (g_file_trash(file, nullptr, &error))
            ++done;
        else {
            lastError = error ? error->message : "falhou";
            if (error)
                g_error_free(error);
        }
        g_object_unref(file);
    }
    setStatus(app, lastError.empty() ? std::to_string(done) + " item(ns) no lixo" : "Erro: " + lastError);
    reload(app);
}

void deleteSelectionPermanently(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.empty())
        return;

    const std::string question = uris.size() == 1
        ? "Eliminar este item para sempre?"
        : "Eliminar " + std::to_string(uris.size()) + " itens para sempre?";
    GtkWidget* dialog = gtk_message_dialog_new(
        GTK_WINDOW(app->window), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "%s", question.c_str());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "Esta ação não pode ser desfeita.");
    gtk_dialog_add_buttons(GTK_DIALOG(dialog), "Cancelar", GTK_RESPONSE_CANCEL, "Eliminar", GTK_RESPONSE_ACCEPT,
                           nullptr);
    gtk_widget_show_all(dialog);
    const int response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    if (response != GTK_RESPONSE_ACCEPT)
        return;

    int done = 0;
    std::string lastError;
    for (const std::string& uri : uris) {
        GFile* file = g_file_new_for_uri(uri.c_str());
        GError* error = nullptr;
        if (g_file_delete(file, nullptr, &error))
            ++done;
        else {
            lastError = error ? error->message : "falhou";
            if (error)
                g_error_free(error);
        }
        g_object_unref(file);
    }
    setStatus(app, lastError.empty() ? std::to_string(done) + " item(ns) eliminado(s)" : "Erro: " + lastError);
    reload(app);
}

void renameSelection(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.size() != 1) {
        setStatus(app, "Selecione um item para renomear");
        updateStatus(app);
        return;
    }

    GFile* file = g_file_new_for_uri(uris.front().c_str());
    char* currentName = g_file_get_basename(file);

    GtkWidget* dialog = gtk_dialog_new_with_buttons("Renomear", GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                   "Cancelar", GTK_RESPONSE_CANCEL, "Renomear",
                                                   GTK_RESPONSE_ACCEPT, nullptr);
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), currentName ? currentName : "");
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), entry);
    gtk_widget_show_all(dialog);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        const char* name = gtk_entry_get_text(GTK_ENTRY(entry));
        GError* error = nullptr;
        GFile* renamed = g_file_set_display_name(file, name, nullptr, &error);
        if (renamed) {
            g_object_unref(renamed);
            setStatus(app, "Renomeado");
        } else {
            setStatus(app, std::string("Erro: ") + (error ? error->message : "falhou"));
            if (error)
                g_error_free(error);
        }
    }

    gtk_widget_destroy(dialog);
    g_free(currentName);
    g_object_unref(file);
    reload(app);
}

void newFolder(App* app)
{
    GtkWidget* dialog = gtk_dialog_new_with_buttons("Nova pasta", GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                   "Cancelar", GTK_RESPONSE_CANCEL, "Criar",
                                                   GTK_RESPONSE_ACCEPT, nullptr);
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), "Nova pasta");
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), entry);
    gtk_widget_show_all(dialog);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        GFile* directory = g_file_new_for_uri(app->currentUri.c_str());
        GFile* child = g_file_get_child(directory, gtk_entry_get_text(GTK_ENTRY(entry)));
        GError* error = nullptr;
        if (g_file_make_directory(child, nullptr, &error)) {
            setStatus(app, "Pasta criada");
        } else {
            setStatus(app, std::string("Erro: ") + (error ? error->message : "falhou"));
            if (error)
                g_error_free(error);
        }
        g_object_unref(child);
        g_object_unref(directory);
    }
    gtk_widget_destroy(dialog);
    reload(app);
}

void toggleHidden(App* app)
{
    app->showHidden = !app->showHidden;
    reload(app);
}

void selectAll(App* app)
{
    gtk_tree_selection_select_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(app->tree)));
}

std::string currentDirectoryPath(App* app)
{
    GFile* file = g_file_new_for_uri(app->currentUri.c_str());
    char* path = g_file_get_path(file);
    std::string result = path ? path : "";
    g_free(path);
    g_object_unref(file);
    return result;
}

std::string baseNameOf(const std::string& uri)
{
    GFile* file = g_file_new_for_uri(uri.c_str());
    char* base = g_file_get_basename(file);
    std::string result = base ? base : "";
    g_free(base);
    g_object_unref(file);
    return result;
}

bool isArchiveName(const std::string& name)
{
    static const char* suffixes[] = {".zip",  ".tar",  ".tar.gz", ".tgz",
                                     ".tar.xz", ".txz", ".tar.bz2", ".tbz2"};
    for (const char* suffix : suffixes) {
        if (g_str_has_suffix(name.c_str(), suffix))
            return true;
    }
    return false;
}

int runCommand(const std::vector<std::string>& arguments, const std::string& workingDirectory)
{
    std::vector<char*> argv;
    for (const auto& argument : arguments)
        argv.push_back(const_cast<char*>(argument.c_str()));
    argv.push_back(nullptr);

    gint status = 0;
    GError* error = nullptr;
    char* standardError = nullptr;
    const gboolean started =
        g_spawn_sync(workingDirectory.empty() ? nullptr : workingDirectory.c_str(), argv.data(), nullptr,
                     G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, &standardError, &status, &error);
    if (!started) {
        if (error) {
            std::fprintf(stderr, "encrypt-ui: %s\n", error->message);
            g_error_free(error);
        }
        g_free(standardError);
        return -1;
    }
    if (standardError && *standardError)
        std::fprintf(stderr, "encrypt-ui: %s\n", standardError);
    g_free(standardError);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int runCommandWithInput(const std::string& command, const std::string& input)
{
    FILE* pipe = popen(command.c_str(), "w");
    if (!pipe)
        return -1;
    if (!input.empty())
        std::fwrite(input.data(), 1, input.size(), pipe);
    return pclose(pipe);
}

std::optional<std::string> askPassphrase(App* app, const char* title, bool confirm)
{
    GtkWidget* dialog = gtk_dialog_new_with_buttons(title, GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                   "Cancelar", GTK_RESPONSE_CANCEL, "Continuar",
                                                   GTK_RESPONSE_ACCEPT, nullptr);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    gtk_widget_set_margin_start(grid, 14);
    gtk_widget_set_margin_end(grid, 14);
    gtk_widget_set_margin_top(grid, 10);
    gtk_widget_set_margin_bottom(grid, 10);

    GtkWidget* label = gtk_label_new("Palavra-passe:");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    GtkWidget* first = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(first), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(first), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_widget_set_hexpand(first, TRUE);
    gtk_grid_attach(GTK_GRID(grid), label, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), first, 1, 0, 1, 1);

    GtkWidget* second = nullptr;
    if (confirm) {
        GtkWidget* repeatLabel = gtk_label_new("Repetir:");
        gtk_widget_set_halign(repeatLabel, GTK_ALIGN_START);
        second = gtk_entry_new();
        gtk_entry_set_visibility(GTK_ENTRY(second), FALSE);
        gtk_entry_set_input_purpose(GTK_ENTRY(second), GTK_INPUT_PURPOSE_PASSWORD);
        gtk_grid_attach(GTK_GRID(grid), repeatLabel, 0, 1, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), second, 1, 1, 1, 1);
    }

    gtk_container_add(GTK_CONTAINER(area), grid);
    gtk_widget_show_all(dialog);

    std::optional<std::string> result;
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        const std::string passphrase = gtk_entry_get_text(GTK_ENTRY(first));
        const std::string repeated = second ? gtk_entry_get_text(GTK_ENTRY(second)) : passphrase;
        if (!passphrase.empty() && passphrase == repeated)
            result = passphrase;
        else
            setStatus(app, "As palavras-passe não coincidem ou estão vazias");
    }
    gtk_widget_destroy(dialog);
    return result;
}

void compressSelection(App* app)
{
    const auto uris = selectedUris(app);
    const std::string directory = currentDirectoryPath(app);
    if (uris.empty() || directory.empty()) {
        setStatus(app, "Selecione ficheiros numa pasta local");
        return;
    }

    std::string defaultName = uris.size() == 1 ? baseNameOf(uris.front()) : "arquivo";
    const size_t dot = defaultName.find_last_of('.');
    if (dot != std::string::npos && dot != 0)
        defaultName = defaultName.substr(0, dot);

    GtkWidget* dialog = gtk_dialog_new_with_buttons("Comprimir", GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                   "Cancelar", GTK_RESPONSE_CANCEL, "Comprimir",
                                                   GTK_RESPONSE_ACCEPT, nullptr);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    gtk_widget_set_margin_start(grid, 14);
    gtk_widget_set_margin_end(grid, 14);
    gtk_widget_set_margin_top(grid, 10);
    gtk_widget_set_margin_bottom(grid, 10);

    GtkWidget* nameLabel = gtk_label_new("Nome:");
    gtk_widget_set_halign(nameLabel, GTK_ALIGN_START);
    GtkWidget* nameEntry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(nameEntry), defaultName.c_str());
    gtk_widget_set_hexpand(nameEntry, TRUE);
    GtkWidget* formatLabel = gtk_label_new("Formato:");
    gtk_widget_set_halign(formatLabel, GTK_ALIGN_START);
    GtkWidget* formatCombo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(formatCombo), "ZIP (.zip)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(formatCombo), "TAR.GZ (.tar.gz)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(formatCombo), "TAR.XZ (.tar.xz)");
    gtk_combo_box_set_active(GTK_COMBO_BOX(formatCombo), 0);

    gtk_grid_attach(GTK_GRID(grid), nameLabel, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), nameEntry, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), formatLabel, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), formatCombo, 1, 1, 1, 1);
    gtk_container_add(GTK_CONTAINER(area), grid);
    gtk_widget_show_all(dialog);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        std::string name = gtk_entry_get_text(GTK_ENTRY(nameEntry));
        if (name.empty())
            name = defaultName;
        const int format = gtk_combo_box_get_active(GTK_COMBO_BOX(formatCombo));

        std::vector<std::string> command;
        std::string archive;
        if (format == 1) {
            archive = name + ".tar.gz";
            command = {"tar", "-czf", archive};
        } else if (format == 2) {
            archive = name + ".tar.xz";
            command = {"tar", "-cJf", archive};
        } else {
            archive = name + ".zip";
            command = {"zip", "-r", "-q", archive};
        }
        for (const auto& uri : uris)
            command.push_back(baseNameOf(uri));

        if (runCommand(command, directory) == 0)
            setStatus(app, archive + " criado");
        else
            setStatus(app, "Erro ao criar " + archive);
    }
    gtk_widget_destroy(dialog);
    reload(app);
}

void extractSelection(App* app)
{
    const auto uris = selectedUris(app);
    const std::string directory = currentDirectoryPath(app);
    if (uris.empty() || directory.empty())
        return;

    int done = 0;
    std::string lastError;
    for (const auto& uri : uris) {
        const std::string name = baseNameOf(uri);
        if (!isArchiveName(name))
            continue;
        std::vector<std::string> command;
        if (g_str_has_suffix(name.c_str(), ".zip"))
            command = {"unzip", "-o", "-q", name};
        else
            command = {"tar", "-xf", name};
        if (runCommand(command, directory) == 0)
            ++done;
        else
            lastError = name;
    }
    if (done > 0)
        setStatus(app, std::to_string(done) + " arquivo(s) extraído(s)");
    else if (!lastError.empty())
        setStatus(app, "Erro ao extrair " + lastError);
    else
        setStatus(app, "Nada para extrair");
    reload(app);
}

void encryptSelection(App* app)
{
    const auto uris = selectedUris(app);
    const std::string directory = currentDirectoryPath(app);
    if (uris.empty() || directory.empty()) {
        setStatus(app, "Selecione ficheiros numa pasta local");
        return;
    }

    auto passphrase = askPassphrase(app, "Encriptar", true);
    if (!passphrase)
        return;

    GFile* first = g_file_new_for_uri(uris.front().c_str());
    char* firstPathText = g_file_get_path(first);
    g_object_unref(first);
    if (!firstPathText)
        return;
    std::string sourcePath = firstPathText;
    g_free(firstPathText);

    std::string temporaryArchive;
    if (uris.size() > 1 || g_file_test(sourcePath.c_str(), G_FILE_TEST_IS_DIR)) {
        const std::string base = uris.size() == 1 ? baseNameOf(uris.front()) : "arquivo";
        const std::string tarPath = directory + "/" + base + ".tar.gz";
        std::vector<std::string> tarCommand = {"tar", "-czf", tarPath};
        for (const auto& uri : uris)
            tarCommand.push_back(baseNameOf(uri));
        if (runCommand(tarCommand, directory) != 0) {
            setStatus(app, "Erro ao preparar o arquivo");
            return;
        }
        sourcePath = tarPath;
        temporaryArchive = tarPath;
    }

    const std::string output = sourcePath + ".gpg";
    char* quotedOutput = g_shell_quote(output.c_str());
    char* quotedSource = g_shell_quote(sourcePath.c_str());
    const std::string command = "gpg --batch --yes --symmetric --cipher-algo AES256 --passphrase-fd 0 -o " +
                                std::string(quotedOutput) + " " + quotedSource;
    g_free(quotedOutput);
    g_free(quotedSource);

    const int result = runCommandWithInput(command, *passphrase + "\n");
    if (result == 0) {
        if (!temporaryArchive.empty())
            g_unlink(temporaryArchive.c_str());
        setStatus(app, "Encriptado: " + output.substr(output.find_last_of('/') + 1));
    } else {
        setStatus(app, "Erro ao encriptar");
    }
    reload(app);
}

void decryptSelection(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.empty())
        return;
    auto passphrase = askPassphrase(app, "Desencriptar", false);
    if (!passphrase)
        return;

    int done = 0;
    for (const auto& uri : uris) {
        GFile* file = g_file_new_for_uri(uri.c_str());
        char* pathText = g_file_get_path(file);
        g_object_unref(file);
        if (!pathText)
            continue;
        std::string path = pathText;
        g_free(pathText);
        if (!g_str_has_suffix(path.c_str(), ".gpg"))
            continue;

        std::string output = path.substr(0, path.size() - 4);
        if (g_file_test(output.c_str(), G_FILE_TEST_EXISTS))
            output += ".out";

        char* quotedOutput = g_shell_quote(output.c_str());
        char* quotedSource = g_shell_quote(path.c_str());
        const std::string command = "gpg --batch --yes --passphrase-fd 0 --decrypt -o " +
                                    std::string(quotedOutput) + " " + quotedSource;
        g_free(quotedOutput);
        g_free(quotedSource);
        if (runCommandWithInput(command, *passphrase + "\n") == 0)
            ++done;
    }
    setStatus(app, done > 0 ? std::to_string(done) + " ficheiro(s) desencriptado(s)"
                            : "Nada foi desencriptado");
    reload(app);
}

std::optional<std::string> askText(App* app, const char* title, const char* label, const char* initial = nullptr)
{
    GtkWidget* dialog = gtk_dialog_new_with_buttons(title, GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                   "Cancelar", GTK_RESPONSE_CANCEL, "Continuar",
                                                   GTK_RESPONSE_ACCEPT, nullptr);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);
    GtkWidget* textLabel = gtk_label_new(label);
    gtk_widget_set_halign(textLabel, GTK_ALIGN_START);
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), initial ? initial : "");
    gtk_box_pack_start(GTK_BOX(box), textLabel, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(area), box);
    gtk_widget_show_all(dialog);

    std::optional<std::string> result;
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        const char* text = gtk_entry_get_text(GTK_ENTRY(entry));
        if (text && *text)
            result = text;
    }
    gtk_widget_destroy(dialog);
    return result;
}

void encryptToRecipient(App* app)
{
    const auto uris = selectedUris(app);
    const std::string directory = currentDirectoryPath(app);
    if (uris.empty() || directory.empty()) {
        setStatus(app, "Selecione ficheiros numa pasta local");
        return;
    }

    auto recipient = askText(app, "Encriptar para chave", "Destinatário (email ou ID da chave GPG):");
    if (!recipient)
        return;

    int done = 0;
    for (const auto& uri : uris) {
        GFile* file = g_file_new_for_uri(uri.c_str());
        char* pathText = g_file_get_path(file);
        g_object_unref(file);
        if (!pathText)
            continue;
        const std::string path = pathText;
        g_free(pathText);
        const std::string output = path + ".gpg";
        const std::vector<std::string> command = {"gpg", "--batch", "--yes", "--encrypt", "--recipient",
                                                 *recipient, "-o", output, path};
        if (runCommand(command, directory) == 0)
            ++done;
    }
    setStatus(app, done ? std::to_string(done) + " ficheiro(s) encriptado(s)" : "Nada foi encriptado");
    reload(app);
}

void signSelection(App* app)
{
    const auto uris = selectedUris(app);
    const std::string directory = currentDirectoryPath(app);
    if (uris.empty() || directory.empty())
        return;

    auto passphrase = askPassphrase(app, "Assinar", false);
    if (!passphrase)
        return;

    int done = 0;
    for (const auto& uri : uris) {
        GFile* file = g_file_new_for_uri(uri.c_str());
        char* pathText = g_file_get_path(file);
        g_object_unref(file);
        if (!pathText)
            continue;
        const std::string path = pathText;
        g_free(pathText);

        const std::string output = path + ".asc";
        char* quotedOutput = g_shell_quote(output.c_str());
        char* quotedSource = g_shell_quote(path.c_str());
        const std::string command = "gpg --batch --yes --armor --detach-sign --passphrase-fd 0 -o " +
                                    std::string(quotedOutput) + " " + quotedSource;
        g_free(quotedOutput);
        g_free(quotedSource);
        if (runCommandWithInput(command, *passphrase + "\n") == 0)
            ++done;
    }
    setStatus(app, done ? std::to_string(done) + " assinatura(s) criada(s)" : "Nada foi assinado");
    reload(app);
}

void verifySignatures(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.empty())
        return;

    std::string report;
    for (const auto& uri : uris) {
        GFile* file = g_file_new_for_uri(uri.c_str());
        char* pathText = g_file_get_path(file);
        g_object_unref(file);
        if (!pathText)
            continue;
        const std::string path = pathText;
        g_free(pathText);

        gchar* argv[] = {const_cast<char*>("gpg"), const_cast<char*>("--verify"),
                         const_cast<char*>(path.c_str()), nullptr};
        gint status = 0;
        gchar* output = nullptr;
        gchar* errors = nullptr;
        GError* error = nullptr;
        g_spawn_sync(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, &output, &errors,
                     &status, &error);
        const bool ok = !error && WIFEXITED(status) && WEXITSTATUS(status) == 0;
        report += std::string(ok ? "✓ " : "✗ ") + path + "\n" +
                  (errors && *errors ? errors : (output && *output ? output : "")) + "\n";
        g_free(output);
        g_free(errors);
        if (error)
            g_error_free(error);
    }

    GtkWidget* dialog = gtk_message_dialog_new(GTK_WINDOW(app->window), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO,
                                              GTK_BUTTONS_CLOSE, "Verificação de assinaturas");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", report.c_str());
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

void manageKeys(App* app)
{
    if (g_find_program_in_path("seahorse")) {
        g_spawn_command_line_async("seahorse", nullptr);
    } else if (g_find_program_in_path("kgpg")) {
        g_spawn_command_line_async("kgpg", nullptr);
    } else {
        GtkWidget* dialog = gtk_message_dialog_new(GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                  GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE, "Gerir chaves");
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog),
                                                "Instala o Seahorse (ou KGpg) para gerir as chaves GPG.");
        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
    }
}

std::string permissionString(guint32 mode)
{
    static const char bits[] = "rwxrwxrwx";
    std::string result;
    for (int index = 0; index < 9; ++index)
        result += (mode & (1u << (8 - index))) ? bits[index] : '-';
    return result;
}

void showProperties(App* app)
{
    const auto uris = selectedUris(app);
    if (uris.size() != 1) {
        setStatus(app, "Selecione um item para ver as propriedades");
        return;
    }

    GFile* file = g_file_new_for_uri(uris.front().c_str());
    GError* error = nullptr;
    GFileInfo* info = g_file_query_info(file, "standard::*,time::*,unix::*,filesystem::*",
                                       G_FILE_QUERY_INFO_NONE, nullptr, &error);
    if (!info) {
        setStatus(app, std::string("Erro: ") + (error ? error->message : "falhou"));
        if (error)
            g_error_free(error);
        g_object_unref(file);
        return;
    }

    GtkWidget* dialog = gtk_dialog_new_with_buttons("Propriedades", GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
                                                   "Fechar", GTK_RESPONSE_CLOSE, nullptr);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 14);
    gtk_widget_set_margin_start(grid, 16);
    gtk_widget_set_margin_end(grid, 16);
    gtk_widget_set_margin_top(grid, 12);
    gtk_widget_set_margin_bottom(grid, 12);

    int row = 0;
    auto addRow = [&](const char* name, const std::string& value) {
        GtkWidget* nameLabel = gtk_label_new(name);
        gtk_widget_set_halign(nameLabel, GTK_ALIGN_START);
        gtk_widget_set_valign(nameLabel, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(nameLabel), "dim-label");
        GtkWidget* valueLabel = gtk_label_new(value.c_str());
        gtk_label_set_selectable(GTK_LABEL(valueLabel), TRUE);
        gtk_label_set_xalign(GTK_LABEL(valueLabel), 0.0f);
        gtk_label_set_line_wrap(GTK_LABEL(valueLabel), TRUE);
        gtk_grid_attach(GTK_GRID(grid), nameLabel, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), valueLabel, 1, row, 1, 1);
        ++row;
    };

    addRow("Nome:", g_file_info_get_display_name(info));
    const GFileType type = g_file_info_get_file_type(info);
    std::string typeText = type == G_FILE_TYPE_DIRECTORY ? "Pasta" : "Ficheiro";
    if (const char* contentType = g_file_info_get_content_type(info)) {
        char* description = g_content_type_get_description(contentType);
        if (description) {
            typeText = description;
            g_free(description);
        }
    }
    addRow("Tipo:", typeText);
    if (type != G_FILE_TYPE_DIRECTORY)
        addRow("Tamanho:", formatSize(g_file_info_get_size(info)));

    GDateTime* modified = g_file_info_get_modification_date_time(info);
    if (modified) { addRow("Modificado:", formatTime(modified)); g_date_time_unref(modified); }
    GDateTime* accessed = g_file_info_get_access_date_time(info);
    if (accessed) { addRow("Acedido:", formatTime(accessed)); g_date_time_unref(accessed); }

    if (g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_UNIX_MODE)) {
        const guint32 mode = g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_UNIX_MODE);
        addRow("Permissões:", permissionString(mode) + "  (" + std::to_string(mode & 07777) + ")");
    }
    if (g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_UNIX_UID)) {
        const guint32 uid = g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_UNIX_UID);
        struct passwd* user = getpwuid(uid_t(uid));
        addRow("Dono:", user ? std::string(user->pw_name) + " (" + std::to_string(uid) + ")" : std::to_string(uid));
    }
    addRow("Caminho:", g_file_info_get_attribute_string(info, G_FILE_ATTRIBUTE_STANDARD_TARGET_URI)
                          ? g_file_info_get_attribute_string(info, G_FILE_ATTRIBUTE_STANDARD_TARGET_URI)
                          : uris.front());

    gtk_container_add(GTK_CONTAINER(area), grid);
    gtk_widget_show_all(dialog);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    g_object_unref(info);
    g_object_unref(file);
}

void showPathEntry(App* app)
{
    GFile* file = g_file_new_for_uri(app->currentUri.c_str());
    char* path = g_file_get_path(file);
    gtk_entry_set_text(GTK_ENTRY(app->pathEntry), path ? path : app->currentUri.c_str());
    g_free(path);
    g_object_unref(file);

    gtk_stack_set_visible_child_name(GTK_STACK(app->pathStack), "edit");
    gtk_widget_grab_focus(app->pathEntry);
    gtk_editable_select_region(GTK_EDITABLE(app->pathEntry), 0, -1);
}

void showCrumbs(App* app)
{
    gtk_stack_set_visible_child_name(GTK_STACK(app->pathStack), "crumbs");
    gtk_widget_grab_focus(app->tree);
}

void onRowActivated(GtkTreeView* view, GtkTreePath* path, GtkTreeViewColumn*, gpointer data)
{
    auto* app = static_cast<App*>(data);
    GtkTreeIter iter;
    if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(app->store), &iter, path))
        return;
    gchar* uri = nullptr;
    gboolean isDir = FALSE;
    gtk_tree_model_get(GTK_TREE_MODEL(app->store), &iter, ColumnUri, &uri, ColumnIsDir, &isDir, -1);
    if (!uri || !*uri) {
        if (gtk_tree_view_row_expanded(view, path))
            gtk_tree_view_collapse_row(view, path);
        else
            gtk_tree_view_expand_row(view, path, FALSE);
        g_free(uri);
        return;
    }
    if (isDir)
        navigateTo(app, uri, true);
    else
        openFile(app, uri);
    g_free(uri);
}

void nameColumnData(GtkTreeViewColumn*, GtkCellRenderer* renderer, GtkTreeModel* model, GtkTreeIter* iter,
                    gpointer)
{
    gchar* uri = nullptr;
    gtk_tree_model_get(model, iter, ColumnUri, &uri, -1);
    g_object_set(renderer, "weight", (uri && *uri) ? PANGO_WEIGHT_NORMAL : PANGO_WEIGHT_BOLD, nullptr);
    g_free(uri);
}

gboolean onTreeButtonPress(GtkWidget*, GdkEventButton* event, gpointer data)
{
    auto* app = static_cast<App*>(data);
    if (event->type != GDK_BUTTON_PRESS || event->button != 3)
        return FALSE;

    GtkTreePath* path = nullptr;
    if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(app->tree), int(event->x), int(event->y), &path, nullptr,
                                     nullptr, nullptr)) {
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(app->tree), path, nullptr, FALSE);
        gtk_tree_path_free(path);
    }

    GtkWidget* menu = gtk_menu_new();
    auto addItem = [&](const char* text, GCallback callback) {
        GtkWidget* item = gtk_menu_item_new_with_label(text);
        g_signal_connect(item, "activate", callback, app);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    };
    auto addSeparator = [&] { gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new()); };

    addItem("Abrir", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { openSelected(static_cast<App*>(data)); }));
    addSeparator();
    addItem("Copiar", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { copySelection(static_cast<App*>(data), false); }));
    addItem("Cortar", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { copySelection(static_cast<App*>(data), true); }));
    addItem("Colar", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { pasteClipboard(static_cast<App*>(data)); }));
    addSeparator();
    addItem("Renomear", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { renameSelection(static_cast<App*>(data)); }));
    addItem("Mover para o lixo", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { trashSelection(static_cast<App*>(data)); }));
    addItem("Eliminar para sempre",
            G_CALLBACK(+[](GtkMenuItem*, gpointer data) { deleteSelectionPermanently(static_cast<App*>(data)); }));
    addSeparator();
    addItem("Comprimir…", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { compressSelection(static_cast<App*>(data)); }));
    addItem("Extrair aqui", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { extractSelection(static_cast<App*>(data)); }));
    addItem("Encriptar…", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { encryptSelection(static_cast<App*>(data)); }));
    addItem("Desencriptar", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { decryptSelection(static_cast<App*>(data)); }));
    addItem("Encriptar para chave…",
            G_CALLBACK(+[](GtkMenuItem*, gpointer data) { encryptToRecipient(static_cast<App*>(data)); }));
    addItem("Assinar…", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { signSelection(static_cast<App*>(data)); }));
    addItem("Verificar assinatura",
            G_CALLBACK(+[](GtkMenuItem*, gpointer data) { verifySignatures(static_cast<App*>(data)); }));
    addItem("Gerir chaves", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { manageKeys(static_cast<App*>(data)); }));
    addSeparator();
    addItem("Propriedades", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { showProperties(static_cast<App*>(data)); }));
    addItem("Nova pasta", G_CALLBACK(+[](GtkMenuItem*, gpointer data) { newFolder(static_cast<App*>(data)); }));
    addItem("Mostrar ocultos",
            G_CALLBACK(+[](GtkMenuItem*, gpointer data) { toggleHidden(static_cast<App*>(data)); }));

    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), reinterpret_cast<GdkEvent*>(event));
    g_signal_connect_swapped(menu, "deactivate", G_CALLBACK(gtk_widget_destroy), menu);
    return TRUE;
}

void addPlace(App* app, const char* icon, const char* text, const char* target)
{
    GtkWidget* row = gtk_list_box_row_new();
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(box, 8);
    gtk_widget_set_margin_end(box, 8);
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);

    GtkWidget* image = gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_MENU);
    GtkWidget* label = gtk_label_new(text);
    gtk_widget_set_halign(label, GTK_ALIGN_START);

    gtk_box_pack_start(GTK_BOX(box), image, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), label, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(row), box);
    g_object_set_data_full(G_OBJECT(row), "target", g_strdup(target), g_free);
    gtk_list_box_insert(GTK_LIST_BOX(app->places), row, -1);
}

void addPlaces(App* app)
{
    addPlace(app, "user-home", "Início", g_get_home_dir());
    addPlace(app, "folder-download", "Transferências", g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD));
    addPlace(app, "folder-documents", "Documentos", g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS));
    addPlace(app, "folder-pictures", "Imagens", g_get_user_special_dir(G_USER_DIRECTORY_PICTURES));
    addPlace(app, "folder-music", "Música", g_get_user_special_dir(G_USER_DIRECTORY_MUSIC));
    addPlace(app, "folder-videos", "Vídeos", g_get_user_special_dir(G_USER_DIRECTORY_VIDEOS));
    addPlace(app, "user-desktop", "Ambiente de trabalho", g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP));
    addPlace(app, "drive-harddisk", "Sistema", "/");
    addPlace(app, "user-trash", "Lixeira", "trash:///");
}

void onPlaceActivated(GtkListBox*, GtkListBoxRow* row, gpointer data)
{
    auto* app = static_cast<App*>(data);
    const char* target = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "target"));
    if (target)
        navigateTo(app, target, true);
}

void onBackClicked(GtkButton*, gpointer data)
{
    goBack(static_cast<App*>(data));
}

void onForwardClicked(GtkButton*, gpointer data)
{
    goForward(static_cast<App*>(data));
}

void onUpClicked(GtkButton*, gpointer data)
{
    goUp(static_cast<App*>(data));
}

void onPathEntryActivated(GtkEntry* entry, gpointer data)
{
    auto* app = static_cast<App*>(data);
    const char* text = gtk_entry_get_text(entry);
    showCrumbs(app);
    if (text && *text)
        navigateTo(app, text, true);
}

gboolean onPathEntryKeyPress(GtkWidget*, GdkEventKey* event, gpointer data)
{
    if (event->keyval == GDK_KEY_Escape) {
        showCrumbs(static_cast<App*>(data));
        return TRUE;
    }
    return FALSE;
}

gboolean onWindowKeyPress(GtkWidget*, GdkEventKey* event, gpointer data)
{
    auto* app = static_cast<App*>(data);
    GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(app->window));
    const bool editing = focus && (focus == app->search || focus == app->pathEntry);
    const guint key = event->keyval;
    const guint modifiers = event->state & gtk_accelerator_get_default_mod_mask();

    if (modifiers == GDK_CONTROL_MASK) {
        switch (key) {
        case GDK_KEY_l: showPathEntry(app); return TRUE;
        case GDK_KEY_h: toggleHidden(app); return TRUE;
        case GDK_KEY_r: reload(app); return TRUE;
        default: break;
        }
    }

    if (editing)
        return FALSE;

    if (modifiers == GDK_CONTROL_MASK) {
        switch (key) {
        case GDK_KEY_c: copySelection(app, false); return TRUE;
        case GDK_KEY_x: copySelection(app, true); return TRUE;
        case GDK_KEY_v: pasteClipboard(app); return TRUE;
        case GDK_KEY_a: selectAll(app); return TRUE;
        default: break;
        }
    }
    if (modifiers == (GDK_CONTROL_MASK | GDK_SHIFT_MASK) && key == GDK_KEY_n) {
        newFolder(app);
        return TRUE;
    }
    if (modifiers == GDK_MOD1_MASK) {
        switch (key) {
        case GDK_KEY_Left: goBack(app); return TRUE;
        case GDK_KEY_Right: goForward(app); return TRUE;
        case GDK_KEY_Up: goUp(app); return TRUE;
        default: break;
        }
    }
    switch (key) {
    case GDK_KEY_F2: renameSelection(app); return TRUE;
    case GDK_KEY_F5: reload(app); return TRUE;
    case GDK_KEY_Delete:
        if (event->state & GDK_SHIFT_MASK)
            deleteSelectionPermanently(app);
        else
            trashSelection(app);
        return TRUE;
    case GDK_KEY_BackSpace: goUp(app); return TRUE;
    case GDK_KEY_Return: openSelected(app); return TRUE;
    default: break;
    }
    return FALSE;
}

void onSearchChanged(GtkSearchEntry* entry, gpointer data)
{
    auto* app = static_cast<App*>(data);
    if (app->updatingSearch)
        return;
    app->searchText = gtk_entry_get_text(GTK_ENTRY(entry));
    reload(app);
}

void onSelectionChanged(GtkTreeSelection*, gpointer data)
{
    updateStatus(static_cast<App*>(data));
}

} // namespace

App* appCreate()
{
    App* app = new App();

    app->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(app->window), "Encrypt");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1000, 680);
    gtk_window_set_icon_name(GTK_WINDOW(app->window), "encrypt-ui");
    gtk_window_set_position(GTK_WINDOW(app->window), GTK_WIN_POS_CENTER);
    GdkGeometry hints = {};
    hints.min_width = 640;
    hints.min_height = 420;
    gtk_window_set_geometry_hints(GTK_WINDOW(app->window), nullptr, &hints, GDK_HINT_MIN_SIZE);
    g_signal_connect(app->window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);
    g_signal_connect(app->window, "key-press-event", G_CALLBACK(onWindowKeyPress), app);

    app->header = gtk_header_bar_new();
    gtk_header_bar_set_title(GTK_HEADER_BAR(app->header), "Encrypt");
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(app->header), TRUE);
    gtk_window_set_titlebar(GTK_WINDOW(app->window), app->header);

    GtkWidget* navigation = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    app->back = gtk_button_new_from_icon_name("go-previous-symbolic", GTK_ICON_SIZE_BUTTON);
    app->forward = gtk_button_new_from_icon_name("go-next-symbolic", GTK_ICON_SIZE_BUTTON);
    app->up = gtk_button_new_from_icon_name("go-up-symbolic", GTK_ICON_SIZE_BUTTON);
    for (GtkWidget* button : {app->back, app->forward, app->up}) {
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "flat");
        gtk_box_pack_start(GTK_BOX(navigation), button, FALSE, FALSE, 0);
    }
    gtk_header_bar_pack_start(GTK_HEADER_BAR(app->header), navigation);

    app->pathStack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(app->pathStack), GTK_STACK_TRANSITION_TYPE_NONE);
    app->pathBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->pathBox), "pathbar");
    app->pathEntry = gtk_entry_new();
    gtk_stack_add_named(GTK_STACK(app->pathStack), app->pathBox, "crumbs");
    gtk_stack_add_named(GTK_STACK(app->pathStack), app->pathEntry, "edit");
    gtk_stack_set_visible_child_name(GTK_STACK(app->pathStack), "crumbs");
    gtk_widget_set_hexpand(app->pathStack, TRUE);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(app->header), app->pathStack);

    app->search = gtk_search_entry_new();
    gtk_widget_set_size_request(app->search, 200, -1);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(app->header), app->search);

    GtkWidget* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(app->window), body);

    GtkWidget* actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(actions), "toolbar");
    auto addAction = [&](const char* icon, const char* tooltip, GCallback callback) {
        GtkWidget* button = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "flat");
        gtk_widget_set_tooltip_text(button, tooltip);
        g_signal_connect(button, "clicked", callback, app);
        gtk_box_pack_start(GTK_BOX(actions), button, FALSE, FALSE, 0);
    };
    addAction("folder-new", "Nova pasta (Ctrl+Shift+N)",
              G_CALLBACK(+[](GtkButton*, gpointer data) { newFolder(static_cast<App*>(data)); }));
    addAction("package-x-generic", "Comprimir…",
              G_CALLBACK(+[](GtkButton*, gpointer data) { compressSelection(static_cast<App*>(data)); }));
    addAction("archive-extract", "Extrair aqui",
              G_CALLBACK(+[](GtkButton*, gpointer data) { extractSelection(static_cast<App*>(data)); }));
    addAction("dialog-password", "Encriptar…",
              G_CALLBACK(+[](GtkButton*, gpointer data) { encryptSelection(static_cast<App*>(data)); }));
    addAction("document-properties", "Propriedades",
              G_CALLBACK(+[](GtkButton*, gpointer data) { showProperties(static_cast<App*>(data)); }));
    GtkWidget* actionSpacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(actions), actionSpacer, TRUE, TRUE, 0);
    addAction("view-refresh", "Atualizar (F5)",
              G_CALLBACK(+[](GtkButton*, gpointer data) { reload(static_cast<App*>(data)); }));
    gtk_box_pack_start(GTK_BOX(body), actions, FALSE, FALSE, 0);

    GtkWidget* paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_pack_start(GTK_BOX(body), paned, TRUE, TRUE, 0);

    app->places = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(app->places), GTK_SELECTION_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->places), "sidebar");
    addPlaces(app);
    g_signal_connect(app->places, "row-activated", G_CALLBACK(onPlaceActivated), app);
    GtkWidget* placesScroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(placesScroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    GtkWidget* sidebarBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* placesTitle = gtk_label_new("Locais");
    gtk_widget_set_halign(placesTitle, GTK_ALIGN_START);
    gtk_widget_set_margin_start(placesTitle, 14);
    gtk_widget_set_margin_top(placesTitle, 10);
    gtk_widget_set_margin_bottom(placesTitle, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(placesTitle), "dim-label");
    gtk_box_pack_start(GTK_BOX(sidebarBox), placesTitle, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(sidebarBox), app->places, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(placesScroll), sidebarBox);
    gtk_widget_set_size_request(placesScroll, 190, -1);
    gtk_paned_pack1(GTK_PANED(paned), placesScroll, FALSE, FALSE);

    app->store = gtk_tree_store_new(ColumnCount, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                   G_TYPE_STRING, G_TYPE_BOOLEAN);
    app->tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(app->store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(app->tree), TRUE);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(app->tree), FALSE);

    GtkCellRenderer* iconRenderer = gtk_cell_renderer_pixbuf_new();
    GtkCellRenderer* nameRenderer = gtk_cell_renderer_text_new();
    GtkTreeViewColumn* nameColumn = gtk_tree_view_column_new();
    gtk_tree_view_column_pack_start(nameColumn, iconRenderer, FALSE);
    gtk_tree_view_column_set_attributes(nameColumn, iconRenderer, "pixbuf", ColumnIcon, nullptr);
    gtk_tree_view_column_pack_start(nameColumn, nameRenderer, TRUE);
    gtk_tree_view_column_set_attributes(nameColumn, nameRenderer, "text", ColumnName, nullptr);
    gtk_tree_view_column_set_expand(nameColumn, TRUE);
    gtk_tree_view_column_set_cell_data_func(nameColumn, nameRenderer, nameColumnData, nullptr, nullptr);
    gtk_tree_view_column_set_min_width(nameColumn, 220);
    gtk_tree_view_column_set_title(nameColumn, "Nome");
    gtk_tree_view_column_set_sort_column_id(nameColumn, ColumnName);
    gtk_tree_view_append_column(GTK_TREE_VIEW(app->tree), nameColumn);

    GtkCellRenderer* sizeRenderer = gtk_cell_renderer_text_new();
    g_object_set(sizeRenderer, "xalign", 1.0, nullptr);
    GtkTreeViewColumn* sizeColumn =
        gtk_tree_view_column_new_with_attributes(nullptr, sizeRenderer, "text", ColumnSize, nullptr);
    gtk_tree_view_column_set_title(sizeColumn, "Tamanho");
    gtk_tree_view_column_set_sort_column_id(sizeColumn, ColumnSize);
    gtk_tree_view_column_set_min_width(sizeColumn, 110);
    gtk_tree_view_append_column(GTK_TREE_VIEW(app->tree), sizeColumn);

    GtkCellRenderer* dateRenderer = gtk_cell_renderer_text_new();
    GtkTreeViewColumn* dateColumn =
        gtk_tree_view_column_new_with_attributes(nullptr, dateRenderer, "text", ColumnDate, nullptr);
    gtk_tree_view_column_set_title(dateColumn, "Data");
    gtk_tree_view_column_set_sort_column_id(dateColumn, ColumnDate);
    gtk_tree_view_column_set_min_width(dateColumn, 150);
    gtk_tree_view_append_column(GTK_TREE_VIEW(app->tree), dateColumn);

    gtk_tree_view_set_activate_on_single_click(GTK_TREE_VIEW(app->tree), FALSE);
    g_signal_connect(app->tree, "row-activated", G_CALLBACK(onRowActivated), app);
    g_signal_connect(app->tree, "button-press-event", G_CALLBACK(onTreeButtonPress), app);
    GtkTreeSelection* selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(app->tree));
    gtk_tree_selection_set_mode(selection, GTK_SELECTION_MULTIPLE);
    g_signal_connect(selection, "changed", G_CALLBACK(onSelectionChanged), app);

    GtkWidget* treeScroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_style_context_add_class(gtk_widget_get_style_context(treeScroll), "filelist");
    gtk_container_add(GTK_CONTAINER(treeScroll), app->tree);

    GtkWidget* overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(overlay), treeScroll);
    app->emptyLabel = gtk_label_new("Esta pasta está vazia");
    gtk_widget_set_halign(app->emptyLabel, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->emptyLabel, GTK_ALIGN_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(app->emptyLabel), "dim-label");
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), app->emptyLabel);
    gtk_paned_pack2(GTK_PANED(paned), overlay, TRUE, FALSE);
    gtk_paned_set_position(GTK_PANED(paned), 190);

    GtkWidget* statusBar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(statusBar), "statusbar");
    gtk_widget_set_margin_start(statusBar, 8);
    gtk_widget_set_margin_end(statusBar, 8);
    gtk_widget_set_margin_top(statusBar, 4);
    gtk_widget_set_margin_bottom(statusBar, 4);
    app->statusLeft = gtk_label_new("");
    gtk_widget_set_halign(app->statusLeft, GTK_ALIGN_START);
    app->statusRight = gtk_label_new("");
    gtk_widget_set_halign(app->statusRight, GTK_ALIGN_END);
    gtk_label_set_ellipsize(GTK_LABEL(app->statusRight), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_pack_start(GTK_BOX(statusBar), app->statusLeft, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(statusBar), app->statusRight, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(body), statusBar, FALSE, FALSE, 0);

    g_signal_connect(app->back, "clicked", G_CALLBACK(onBackClicked), app);
    g_signal_connect(app->forward, "clicked", G_CALLBACK(onForwardClicked), app);
    g_signal_connect(app->up, "clicked", G_CALLBACK(onUpClicked), app);
    g_signal_connect(app->pathEntry, "activate", G_CALLBACK(onPathEntryActivated), app);
    g_signal_connect(app->pathEntry, "key-press-event", G_CALLBACK(onPathEntryKeyPress), app);
    g_signal_connect(app->search, "search-changed", G_CALLBACK(onSearchChanged), app);

    return app;
}

void appDestroy(App* app)
{
    if (app->store)
        g_object_unref(app->store);
    delete app;
}

void appShow(App* app)
{
    gtk_widget_show_all(app->window);
}

void appNavigate(App* app, const std::string& target, bool addHistory)
{
    ::anymous::navigateTo(app, target, addHistory);
}

void appReload(App* app)
{
    ::anymous::reload(app);
}

} // namespace anymous

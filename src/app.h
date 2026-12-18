#pragma once

#include <gtk/gtk.h>

#include <string>
#include <vector>

namespace anymous {

// The columns of the file list.
enum Column {
    ColumnIcon,
    ColumnName,
    ColumnSize,
    ColumnDate,
    ColumnUri,
    ColumnIsDir,
    ColumnCount,
};

// Everything the window holds and remembers.
struct App {
    GtkWidget* window = nullptr;
    GtkWidget* header = nullptr;
    GtkWidget* pathStack = nullptr;
    GtkWidget* pathBox = nullptr;
    GtkWidget* pathEntry = nullptr;
    GtkWidget* search = nullptr;
    GtkWidget* back = nullptr;
    GtkWidget* forward = nullptr;
    GtkWidget* up = nullptr;
    GtkWidget* places = nullptr;
    GtkWidget* tree = nullptr;
    GtkTreeStore* store = nullptr;
    GtkWidget* statusLeft = nullptr;
    GtkWidget* statusRight = nullptr;
    GtkWidget* emptyLabel = nullptr;

    std::vector<std::string> history;
    int historyIndex = -1;
    std::string currentUri;

    std::vector<std::string> clipboard;
    bool clipboardCut = false;
    bool showHidden = false;
    bool updatingSearch = false;
    std::string searchText;
    std::string status;
};

App* appCreate();
void appDestroy(App* app);
void appShow(App* app);
void appNavigate(App* app, const std::string& target, bool addHistory = true);
void appReload(App* app);

} // namespace anymous

/*
 * Ambitus
 *
 * The title bar of the window (client side decorations): the tabs (the library, then one per open document) and, in the
 * editor, the page on screen (it opens the column of the pages), the search, "Only the page", the "⋯" menu and
 * "Check", which sends the page to Summa in the colour of the subject. The menu has what is done with the notebook, and
 * in the library what makes or opens one, in the style of the Summa menus (PopupMenu). The rest of the menu bar is
 * found with the command box (Ctrl+K), which reads the same menu model.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <string>
#include <vector>

#include <gtk/gtk.h>

#include "gui/PopupMenu.h"

namespace ambitus {

/// A tab of the strip, as shown
struct TabItem {
    std::string title;
    std::string color;  ///< "#rrggbb" of the course; empty for none
    bool active = false;
    bool modified = false;
    bool closable = true;
    /// A notebook that has a name to change: not a draft (it is named when kept) and not an untitled one
    bool renamable = false;
    /// the notebook shown beside the one in the window (read only): its tab has the columns mark
    bool beside = false;

    bool operator==(const TabItem& o) const {
        return title == o.title && color == o.color && active == o.active && modified == o.modified &&
               closable == o.closable && renamable == o.renamable && beside == o.beside;
    }
};

class TitleBar {
public:
    /// menu: the model of the menu bar; the "⋯" takes the shortcuts that only it knows
    TitleBar(GtkWindow* window, GMenuModel* menu);

    /// What the bar needs from the editor
    struct Editor {
        std::function<void()> togglePages;
        std::function<void()> onlyPage;
        std::function<void(GtkWidget* anchor)> newPage;  ///< opens the menu of the papers of a new page
        std::function<void(PopupMenu&, GtkWidget* box)> fillPaper;
        std::function<void(PopupMenu&, GtkWidget* box)> fillLayers;
        std::function<int()> zoomPercent;
    };

    ~TitleBar();
    TitleBar(const TitleBar&) = delete;
    TitleBar& operator=(const TitleBar&) = delete;

    /// px, as in ambitus.css
    static constexpr int HEIGHT = 46;

    /// What goes in the title bar of the window
    GtkWidget* getWidget() const { return holder; }

#ifdef __APPLE__
    /// An empty box at the top of the window, where the bar goes while the window has the whole screen
    void setContentTop(GtkWidget* box) { contentTop = box; }
    /// The window entered or left the full screen of the system
    void setSystemFullscreen(bool on);
#endif

    /// The library hides what only makes sense in the editor
    void setEditorShown(bool editor);
    void setEditor(Editor e) { editor = std::move(e); }
    /// The page on screen (from 0) and how many there are
    void setPage(size_t page, size_t count);
    /// The column of the pages is open
    void setPagesShown(bool shown);
    /// A board has no pages
    void setBoard(bool board);
    /// "Check" is there while the notebooks are shared with Summa
    void setCheckShown(bool shown);
    /// What sends to Summa: where the part that was sent goes
    GtkWidget* checkButton() const { return check; }
    /// Only the page is on screen: the bar goes, with the buttons of the window
    void setHidden(bool hide);

    /// The tabs of the documents; the library tab is active when none of them is
    void setTabs(std::vector<TabItem> items);
    /// index in the list given to setTabs
    void setTabCallbacks(std::function<void(size_t)> activate, std::function<void(size_t)> close);
    /// Renames the notebook of a tab: a double click on the name of the tab, or "Renomear…" of the "⋯" menu for the
    /// active one. Only for the tabs that are renamable.
    void setRenameCallback(std::function<void(size_t)> rename);
    /// "Open beside" of the menu of a tab: the notebook of the tab is shown beside the one in the window
    void setBesideCallback(std::function<void(size_t)> beside);

private:
    static constexpr int MIN_TABS_WIDTH = 120;  ///< px of the strip when the window is at its narrowest
    static constexpr double SCROLL_STEP = 40;   ///< px per notch of the wheel over the tabs
    static constexpr int MENU_WIDTH = 292;  ///< px of the column of the "⋯" menu (300 with the padding, as in the r6)

    void openMenu();
    void refreshEditorButtons();
    /// "Check" takes the colour of the subject of the notebook
    void colorCheck();
    /// The menu of a document tab (right button): close it
    void openTabMenu(GtkWidget* tab, size_t index);
    void rebuildTabs();
    /// Scrolls the strip until the active tab is all in sight
    void revealActiveTab();
    void closeLater(size_t index);

    GtkWidget* holder = nullptr;  ///< around the bar, so the bar can leave the title of the window (macOS)
    [[maybe_unused]] GtkWidget* contentTop = nullptr;
    GtkWidget* bar = nullptr;
    GtkWidget* scroller = nullptr;
    GtkWidget* strip = nullptr;
    GtkWidget* activeTab = nullptr;
    guint revealId = 0;
    GtkWidget* libraryTab = nullptr;
    GtkWidget* home = nullptr;  ///< holds the tab of the library, which stays in sight when the others scroll
    std::vector<TabItem> items;
    std::function<void(size_t)> onActivate;
    std::function<void(size_t)> onBeside;
    std::function<void(size_t)> onClose;
    std::function<void(size_t)> onRename;
    GtkWidget* pageButton = nullptr;
    GtkWidget* pageLabel = nullptr;
    GtkWidget* search = nullptr;
    GtkWidget* onlyPage = nullptr;
    GtkWidget* check = nullptr;
    GtkCssProvider* checkColor = nullptr;
    GtkWidget* more = nullptr;
    PopupMenu moreMenu;
    Editor editor;
    GtkWindow* window = nullptr;
    bool editorShown = true;
    bool board = false;
    bool checkShown = true;
    bool hidden = false;  ///< Only the page is on screen
};

}  // namespace ambitus

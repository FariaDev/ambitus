/*
 * Xournal++
 *
 * The Main window
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>    // for array
#include <atomic>   // for atomic_bool
#include <cstddef>  // for size_t
#include <functional>
#include <memory>   // for unique_ptr
#include <optional>  // for optional
#include <string>   // for string
#include <vector>   // for vector

#include <gdk/gdk.h>      // for GdkDragContext, GdkEvent
#include <glib-object.h>  // for GClosure
#include <glib.h>         // for gpointer, gboolean, gint
#include <gtk/gtk.h>      // for GtkWidget, GtkCheckMenu...

#include "model/PageRef.h"         // for UndoRedoListener
#include "undo/UndoRedoHandler.h"  // for UndoRedoListener
#include "util/Point.h"
#include "util/raii/GObjectSPtr.h"

#include "GladeGui.h"            // for GladeGui
#include "ToolbarDefinitions.h"  // for TOOLBAR_DEFINITIONS_LEN
#include "filesystem.h"          // for path

class Control;
class Layout;
class SpinPageAdapter;
class ScrollHandling;
class ToolMenuHandler;
class ToolbarData;
class ToolbarModel;
class XournalView;
class PdfFloatingToolbox;
class FloatingToolbox;
class GladeSearchpath;

class Menubar;
namespace ambitus::summacrop {
struct Rect;
}
namespace ambitus {
class PageGrowHandle;
class PopupMenu;
class TitleBar;
class WritingBar;
class PageMenu;
class RadialMenu;
class SelectionBar;
class BoardNavigator;
class Toast;
class Flight;
struct FlightRect;
class CommandPalette;
class NewNotebookDialog;
class KeepDraftCard;
class RenameCard;
class VersionsPanel;
class SidePane;
namespace newnotebook {
enum class Paper;
enum class PageSize;
}  // namespace newnotebook
}
namespace ambitus::library {
class LibraryView;
}

typedef std::array<xoj::util::WidgetSPtr, TOOLBAR_DEFINITIONS_LEN> ToolbarWidgetArray;

class MainWindow: public GladeGui, public UndoRedoListener {
public:
    MainWindow(GladeSearchpath* gladeSearchPath, Control* control, GtkApplication* parent);
    ~MainWindow() override;

    void populate(GladeSearchpath* gladeSearchPath);

public:
    GMenuModel* getMenuModel() const;

    void show(GtkWindow* parent) override;

    void toolbarSelected(const std::string& id);
    void toolbarSelected(ToolbarData* d);
    ToolbarData* getSelectedToolbar() const;

private:
    const ToolbarData* clearToolbar();
    void loadToolbar(ToolbarData* d);
    /// Ambitus: opens or closes the column of the pages at the left; the sidebar takes it or gives it back
    void setPagesColumn(bool shown);
    /// Ambitus: the sidebar is at the right only when the setting says so and the column of the pages is not shown
    bool sidebarOnRight() const;
    /// Ambitus: the width of the sidebar: the column of the pages, else the one of the sidebar
    int sidebarWidthNow() const;

public:
    /**
     * reloadToolbars reloads the currently selected toolbar
     *
     * This is especially useful when a change in the settings should be reflected right away
     */
    void reloadToolbars();

    void updatePageNumbers(size_t page, size_t pagecount, size_t pdfpage);

    void setMaximized(bool maximized);
    bool isMaximized() const;

    void setFullscreen(bool enabled) const;

    bool isDarkTheme() const;

    XournalView* getXournal() const;

    void setMenubarVisible(bool visible);
    void setSidebarVisible(bool visible);

    Control* getControl() const;

    PdfFloatingToolbox* getPdfToolbox() const;
    FloatingToolbox* getFloatingToolbox() const;

    void updateScrollbarSidebarPosition();

    void setUndoDescription(const std::string& description);
    void setRedoDescription(const std::string& description);

    ToolbarModel* getToolbarModel() const;
    ToolMenuHandler* getToolMenuHandler() const;

    void setDynamicallyGeneratedSubmenuDisabled(bool disabled);

    void updateToolbarMenu();
    void updateColorscheme();

    /// Ambitus: the notebook library and the editor share the window
    void showLibrary();
    /// Ambitus: the piece that went to Summa comes off the page and goes to the button "Check" (see ambitus::Flight).
    /// `part` is in points of the page (nothing: the whole page), `png` is the picture that was sent
    void flyToSumma(size_t page, const std::optional<ambitus::summacrop::Rect>& part, const std::string& png);
    /// Ambitus: brings the page on screen (the part, when there is one) and, with `highlight`, points at it for a moment
    void pointAt(size_t page, const std::optional<ambitus::summacrop::Rect>& part, bool highlight);

    /// Ambitus: a short notice over the page that goes away by itself (see ambitus::Toast)
    void showToast(const std::string& text, bool busy = false);
    /// Ambitus: a card with an action ("Undo") and the seconds left to use it; with `ofNotebook` it goes away when
    /// another notebook comes to the screen
    void showToastAction(const std::string& text, const std::string& actionLabel, std::function<void()> callback,
                         bool ofNotebook = true);
    /// Ambitus: another notebook takes the place of the one on screen
    void notebookLeft();
    /// Ambitus: an error card that stays until closed; the technical detail goes to its "Copy the detail" button
    /// Ambitus: files came or went without the library knowing
    void refreshLibrary();
    void showToastError(const std::string& text, const std::string& detail);
    /// Ambitus: the command palette (see ambitus::CommandPalette)
    /// beside: the palette opens to put a notebook beside the one in the window
    void openCommandPalette(bool beside = false);
    /// Ambitus: the "New notebook" card (see ambitus::NewNotebookDialog). `folder` is where it starts, when the caller
    /// knows (the folder the library shows); else the folder the library shows, else the one of the open notebook.
    void showNewNotebook(const fs::path& folder = {});
    /// Ambitus: the settings card (see ambitus::SettingsCard), in place of the Preferences of Xournal++
    void showSettingsCard();
    /// Ambitus: opens the panel "All tools" of the bar (the "Customize…" of the settings card); everything comes back if
    /// only the page was on screen, and the library goes away if it was shown
    void openPalettePanel();
    /// Ambitus: puts a folder in the library, as "Add folder" does; `replacing` (a folder added before) goes out
    bool setLibraryFolder(const fs::path& folder, const fs::path& replacing = {});
    /// Ambitus: the overlay over the whole window, for the cards that go over the library and the page alike
    GtkWidget* getWindowOverlay() const { return windowOverlay; }
    /// Ambitus: File → Earlier versions opens the panel of versions at the right of the page, or closes it
    void toggleVersions();
    /// Ambitus: the notebook was put back to a version (out of the preview, the list follows)
    void versionsRestored();
    void showEditor();
    bool isLibraryShown() const;
    /// Ambitus: only the page on screen (the Focus): the title bar and the bar of the tools go away, and the latter comes
    /// back at its edge. It is for now, not a setting
    void setOnlyPage(bool on);
    bool isOnlyPage() const { return onlyPage; }
    /// Ambitus: out of the Focus, of the full screen and of the presentation
    void showEverything();
    /// Ambitus: what is on screen follows the state of the window: the library, a board, only the page...
    void applyLayout();
    /// Ambitus: the column of the page thumbnails opens or closes
    void togglePagesColumn();
    /// Ambitus: the bar of the tools, for the settings card
    ambitus::WritingBar* getWritingBar() const { return writingBar.get(); }
    /// Ambitus: the menu that picks the paper of the one page it adds
    void openNewPageMenu(GtkWidget* anchor);
    /// Ambitus: adds one page in a chosen paper right after the current page
    void insertNewPageWithPaper(ambitus::newnotebook::Paper paper);
    /// Ambitus: adds one blank page repeating the PDF background of the current page (the old + Page behaviour)
    void repeatCurrentPdfPage();
    /// Ambitus: a page after the last one, with the notebook's default paper; it scrolls to it (the tile and pill use
    /// it)
    void appendPageAtEnd();
    /// Ambitus: the paper of a plain new page coming after `source` (see notebookpaper::paperForNewPage); nothing means
    /// the same background as `source`
    std::optional<ambitus::newnotebook::Paper> paperForNewPage(const PageRef& source) const;
    /// Ambitus: gives `page` the background a plain new page coming after `source` has
    void giveNewPagePaper(const PageRef& page, const PageRef& source) const;
    /// Ambitus: remembers the paper picked in the + Page menu as the default of this notebook
    void setNotebookDefaultPaper(ambitus::newnotebook::Paper paper);
    /// Ambitus: the selection appeared, changed or went away (the bar over it follows)
    void selectionChanged();
    /// Ambitus: the board was edited (the minimap follows)
    void boardContentChanged();
    /// Ambitus: the open documents changed (opened, closed, saved, edited)
    void tabsChanged();
    /// Ambitus: with a notebook beside, the bar of the tools is centred over the pages on the left (see SidePane)
    void placeWritingBar();
    /// Ambitus: "New draft" opens the card of the new notebook without its name and subject (see ambitus::drafts)
    void newDraft();
    /// Ambitus: makes the draft with the paper and the size chosen in that card; it saves on its own
    void makeDraft(ambitus::newnotebook::Paper paper, ambitus::newnotebook::PageSize size);

    void undoRedoChanged() override;
    void undoRedoPageChanged(PageRef page) override;

    const ToolbarWidgetArray& getToolbarWidgets() const;
    const char* getToolbarName(GtkToolbar* toolbar) const;

    Layout* getLayout() const;

    [[maybe_unused]] Menubar* getMenubar() const;

    /**
     * Disable kinetic scrolling if there is a touchscreen device that was manually mapped to another enabled input
     * device class. This is required so the GtkScrolledWindow does not swallow all the events.
     */
    void setGtkTouchscreenScrollingForDeviceMapping();
    void setGtkTouchscreenScrollingEnabled(bool enabled);

    /// Infer the window's DPI from available monitor info and use it to set the default zoom value.
    void setDPI() const;

private:
    void initXournalWidget();
    void initDraftPill();
    void updateDraftPill();
    void updateDraftStatus();
    /// Ambitus: the page keeps clear of the bar of the tools at the ends of the notebook
    void updateBarRoom();
    void initTitleBarMenus();
    static gboolean draftPillPosition(GtkOverlay* overlay, GtkWidget* w, GdkRectangle* alloc, MainWindow* self);
    void scheduleDraftSave();
    void saveDraft();
    void cancelDraftSave();
    bool draftHasContent() const;
    fs::path activeFilePath() const;
    size_t activeTabIndex() const;
    /// Asks what to do with the draft being closed, then calls done with whether it may close
    void handleDraftClose(std::function<void(bool)> done);
    void discardActiveDraft();
    void openKeepDraftCard(std::function<void(bool)> after = {});
    void keepDraft(const fs::path& draft, const fs::path& folder, const std::string& name,
                   std::function<void(bool)> after);
    /// Ambitus: the "Rename" card of a notebook or board (the library, a tab, the "⋯" menu)
    void openRenameCard(const fs::path& file);
    /// Ambitus: moves the file of an open or closed notebook to the new name (see ambitus::rename)
    void trashNotebook(const fs::path& file);
    void renameNotebook(const fs::path& file, const std::string& name);
    /// Ambitus: saves the notebook when it is open with changes (its tab comes to the front); done(true) otherwise
    void saveOpenNotebook(const fs::path& file, std::function<void(bool)> done);

    void createToolbar();

    /**
     * Update the position of the separator in the paned container, adjusting it to the saved sidebar width.
     * @param contentWidth should be the width of the paned container. The caller should retrieve the width
     * of the container before any modifications to it, as that will reset its allocation.
     */
    void updatePanedPosition(int contentWidth);

    /**
     * Window close Button is pressed
     */
    static bool deleteEventCallback(GtkWidget* widget, GdkEvent* event, Control* control);

    /**
     * Window is maximized/minimized
     */
    static void windowMaximizedCallback(GObject* window, GParamSpec*, MainWindow* win);

    /**
     * Callback for drag & drop files
     */
    static void dragDataRecived(GtkWidget* widget, GdkDragContext* dragContext, gint x, gint y, GtkSelectionData* data,
                                guint info, guint time, MainWindow* win);

    /**
     * Load Overall CSS file with custom icons, other styling and potentially, user changes
     */
    static void loadMainCSS(GladeSearchpath* gladeSearchPath, const gchar* cssFilename);

private:
    Control* control;

    std::unique_ptr<XournalView> xournal;
    GtkWidget* winXournal = nullptr;
    std::unique_ptr<ScrollHandling> scrollHandling;

    std::atomic_bool gtkTouchscreenScrollingEnabled{true};

    std::unique_ptr<PdfFloatingToolbox> pdfFloatingToolBox;
    std::unique_ptr<FloatingToolbox> floatingToolbox;

    // Toolbars
    std::unique_ptr<ToolMenuHandler> toolbar;
    ToolbarData* selectedToolbar = nullptr;
    /// Ambitus: the menu of openNewPageMenu
    std::unique_ptr<ambitus::PopupMenu> newPageMenu;
    /// Ambitus: whether that menu's "Use the choice as this notebook's default" is checked
    bool newPageUseAsDefault = false;
    /// Ambitus: the column of the page thumbnails is shown (the Sidebar holds it)
    bool pagesColumnShown = false;
    bool onlyPage = false;
    /// Ambitus: "Show everything", at the corner while only the page is on screen
    GtkWidget* showAllButton = nullptr;

    std::unique_ptr<Menubar> menubar;

    bool maximized = false;
    bool darkMode = false;
    bool modifiedGtkSettingsTheme = false;

    ToolbarWidgetArray toolbarWidgets;

    bool sidebarVisible = true;

    /// The last monitor the window has been moved to -- used for setting dpi
    GdkMonitor* lastMonitor = nullptr;

    xoj::util::WidgetSPtr boxContainerWidget;
    xoj::util::WidgetSPtr panedContainerWidget;
    xoj::util::WidgetSPtr mainContentWidget;
    xoj::util::WidgetSPtr sidebarWidget;

    GtkWidget* viewStack = nullptr;
    /// Ambitus: over the library and the editor alike, for what is shown over the whole window
    GtkWidget* windowOverlay = nullptr;
    [[maybe_unused]] GtkWidget* contentTop = nullptr;  ///< above it, for the title bar in full screen (macOS)
    std::unique_ptr<ambitus::library::LibraryView> library;
    /// Ambitus: "+5 cm" on the page edges
    std::unique_ptr<ambitus::PageGrowHandle> growHandle;
    /// Ambitus: the bar of the tools
    std::unique_ptr<ambitus::WritingBar> writingBar;
    /// Ambitus: the menu of the right mouse button (declared before the ring, which points at it)
    std::unique_ptr<ambitus::PageMenu> pageMenu;
    /// Ambitus: ring of tools on the stylus button
    std::unique_ptr<ambitus::RadialMenu> radialMenu;
    /// Ambitus: the bar over the selection
    std::unique_ptr<ambitus::SelectionBar> selectionBar;
    std::unique_ptr<ambitus::Toast> toast;
    std::unique_ptr<ambitus::Flight> flight;
    GtkWidget* openedCover = nullptr;  ///< clicked in the library: it grows into the page (only while the click runs)
    /// Opens the notebook, with the cover that was clicked growing into its page
    void openFromLibrary(const fs::path& path, int page);
    /// Where a part of a page (nothing: all of it) is on the window now
    std::optional<ambitus::FlightRect> placeOnPage(size_t page,
                                                   const std::optional<ambitus::summacrop::Rect>& part) const;
    std::unique_ptr<ambitus::CommandPalette> commandPalette;
    std::unique_ptr<ambitus::NewNotebookDialog> newNotebookDialog;
    /// Ambitus: the "Keep draft" card (see ambitus::KeepDraftCard)
    std::unique_ptr<ambitus::KeepDraftCard> keepDraftCard;
    /// Ambitus: the "Rename" card (see ambitus::RenameCard)
    std::unique_ptr<ambitus::RenameCard> renameCard;
    /// Ambitus: the pill over the page while a draft is open
    GtkWidget* draftPillRevealer = nullptr;
    GtkWidget* draftPill = nullptr;
    GtkWidget* draftInfo = nullptr;
    GtkWidget* draftDot = nullptr;
    gulong draftPillPositionId = 0;
    bool draftPillShown = false;
    bool draftDirty = false;
    fs::path draftPendingPath;  ///< the draft with a save on the way; another one shows as saved
    guint draftSaveTimer = 0;
    /// Ambitus: the pill asked to discard the draft; the closing does not ask again
    bool draftDiscardOnClose = false;
    /// Ambitus: the versions of the notebook, at the right of the page, and the preview of one over it
    std::unique_ptr<ambitus::VersionsPanel> versionsPanel;
    /// Ambitus: the pages and, beside them, the notebook shown read only (the split of the editor)
    GtkWidget* sideSplit = nullptr;
    std::unique_ptr<ambitus::SidePane> sidePane;
    /// Ambitus: minimap and zoom of a board
    std::unique_ptr<ambitus::BoardNavigator> boardNavigator;
    /// Ambitus: client side title bar
    std::unique_ptr<ambitus::TitleBar> titleBar;
};

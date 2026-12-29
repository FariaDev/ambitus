#include "SidebarPreviewBase.h"

#include <cstdlib>  // for abs, size_t
#include <map>
#include <string>

#include <glib-object.h>  // for g_object_ref, G_CALLBACK, g_sig...
#include <glib.h>         // for g_idle_add

#include "control/Control.h"   // for Control
#include "control/PdfCache.h"  // for PdfCache
#include "gui/Builder.h"       // for Builder
#include "gui/MainWindow.h"    // for MainWindow
#include "gui/PopupMenu.h"     // for PopupMenu
#include "model/Document.h"    // for Document
#include "util/Util.h"         // for npos
#include "util/glib_casts.h"   // for wrap_for_once_v
#include "util/gtk4_helper.h"
#include "util/raii/GObjectSPtr.h"  // for GObjectSPtr

#include "SidebarLayout.h"            // for SidebarLayout
#include "SidebarPreviewBaseEntry.h"  // for SidebarPreviewBaseEntry

constexpr auto XML_FILE = "sidebar.ui";

SidebarPreviewBase::SidebarPreviewBase(Control* control, const char* menuId, const char* toolbarId):
        AbstractSidebarPage(control),
        scrollableBox(gtk_scrolled_window_new(), xoj::util::adopt),
        mainBox(gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), xoj::util::adopt),
        miniaturesContainer(GTK_FIXED(gtk_fixed_new()), xoj::util::adopt) {
    gtk_box_append(GTK_BOX(mainBox.get()), scrollableBox.get());
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrollableBox.get()), GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrollableBox.get()), GTK_WIDGET(miniaturesContainer.get()));
    gtk_widget_set_vexpand(scrollableBox.get(), true);

    Document* doc = this->control->getDocument();
    doc->lock_shared();
    if (doc->getPdfPageCount() != 0) {
        this->cache = std::make_unique<PdfCache>(doc->getPdfDocument(), control->getSettings());
    }
    doc->unlock_shared();


    registerListener(this->control);
    this->control->addChangedDocumentListener(this);

    auto* adj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scrollableBox.get()));
    g_signal_connect(
            adj, "notify::page-size", G_CALLBACK(+[](GObject* adj, GParamSpec*, gpointer d) {
                static_cast<SidebarPreviewBase*>(d)->newWidth(gtk_adjustment_get_page_size(GTK_ADJUSTMENT(adj)));
            }),
            this);

    setContextMenu(menuId);

    Builder builder(control->getGladeSearchPath(), XML_FILE);
    toolbarWidget = builder.get(toolbarId);
    gtk_box_append(GTK_BOX(mainBox.get()), toolbarWidget);

    gtk_widget_show_all(mainBox.get());
}

void SidebarPreviewBase::setContextMenu(const char* menuId, const char* dangerAction) {
    Builder builder(control->getGladeSearchPath(), XML_FILE);
    contextMenuModel.reset(G_MENU_MODEL(builder.getObject(menuId)), xoj::util::ref);
    contextDanger = dangerAction ? dangerAction : "";
}

/// Ambitus: the icon of an action of the menu; null when it has none
static const char* iconOf(const std::string& action) {
    static const std::map<std::string, const char*> icons = {
            {"win.new-page-after", "xopp-file-plus"},  {"win.new-page-before", "xopp-file-plus"},
            {"win.duplicate-page", "xopp-edit-copy"},  {"win.new-page-from-template", "xopp-page-template"},
            {"win.mark-page", "xopp-bookmark"},        {"win.delete-page", "xopp-trash-danger"},
            {"win.layer-delete", "xopp-trash-danger"}, {"win.layer-copy", "xopp-edit-copy"},
    };
    auto it = icons.find(action);
    return it == icons.end() ? nullptr : it->second;
}

/// Ambitus: the items of the model in the menu; its sections are parted by a line
static void fillMenu(ambitus::PopupMenu& menu, GtkWidget* box, GMenuModel* model, const std::string& danger) {
    const int n = g_menu_model_get_n_items(model);
    for (int i = 0; i < n; ++i) {
        xoj::util::GObjectSPtr<GMenuModel> section(g_menu_model_get_item_link(model, i, G_MENU_LINK_SECTION),
                                                   xoj::util::adopt);
        if (section) {
            if (i > 0) {
                menu.addSeparator(box);
            }
            fillMenu(menu, box, section.get(), danger);
            continue;
        }
        gchar* label = nullptr;
        gchar* action = nullptr;
        g_menu_model_get_item_attribute(model, i, "label", "s", &label);
        g_menu_model_get_item_attribute(model, i, "action", "s", &action);
        if (label && action) {
            const std::string name = action;
            GVariant* target = g_menu_model_get_item_attribute_value(model, i, "target", nullptr);
            // the menu takes the names of the actions of the window without "win."
            menu.addItem(box, iconOf(name), label, name.rfind("win.", 0) == 0 ? action + 4 : action, target,
                         name == danger);
            if (target) {
                g_variant_unref(target);
            }
        }
        g_free(label);
        g_free(action);
    }
}

SidebarPreviewBase::~SidebarPreviewBase() { this->control->removeChangedDocumentListener(this); }

void SidebarPreviewBase::enableSidebar() {
    if (!this->enabled) {
        enabled = true;
        layout();
    }
}

void SidebarPreviewBase::disableSidebar() { enabled = false; }

void SidebarPreviewBase::newWidth(double width) {
    static constexpr double TRIGGER = 20.;

    if (std::abs(lastWidth - width) > TRIGGER) {
        this->layout();
        lastWidth = width;
    }
}

auto SidebarPreviewBase::getZoom() const -> double { return this->zoom; }

auto SidebarPreviewBase::getCache() -> PdfCache* { return this->cache.get(); }

void SidebarPreviewBase::layout() {
    if (enabled) {
        SidebarLayout::layout(this);
    }
}

auto SidebarPreviewBase::hasData() -> bool { return true; }

auto SidebarPreviewBase::getWidget() -> GtkWidget* { return this->mainBox.get(); }

void SidebarPreviewBase::documentChanged(DocumentChangeType type) {
    if (type == DOCUMENT_CHANGE_COMPLETE || type == DOCUMENT_CHANGE_CLEARED) {
        this->cache.reset();

        Document* doc = control->getDocument();
        doc->lock_shared();
        if (doc->getPdfPageCount() != 0) {
            this->cache = std::make_unique<PdfCache>(doc->getPdfDocument(), control->getSettings());
        }
        doc->unlock_shared();
        updatePreviews();
    }
}

auto SidebarPreviewBase::scrollToPreview(SidebarPreviewBase* sidebar) -> bool {
    if (!sidebar->enabled) {
        return false;
    }

    MainWindow* win = sidebar->control->getWindow();
    if (win == nullptr) {
        return false;
    }

    GtkWidget* w = win->get("sidebar");
    if (!gtk_widget_get_visible(w)) {
        return false;
    }

    if (sidebar->selectedEntry != npos && sidebar->selectedEntry < sidebar->previews.size()) {
        auto& p = sidebar->previews[sidebar->selectedEntry];

        // scroll to preview
        GtkAdjustment* vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sidebar->scrollableBox.get()));
        GtkWidget* widget = p->getWidget();

        GtkAllocation allocation;
        gtk_widget_get_allocation(widget, &allocation);
        int x = allocation.x;
        int y = allocation.y;

        if (x == -1) {
            g_idle_add(xoj::util::wrap_for_once_v<scrollToPreview>, sidebar);
            return false;
        }

        gtk_adjustment_clamp_page(vadj, y, y + allocation.height);
    }
    return false;
}

void SidebarPreviewBase::pageDeleted(size_t page) {}

void SidebarPreviewBase::pageInserted(size_t page) {}

void SidebarPreviewBase::openPreviewContextMenu(GdkEvent* currentEvent) {
    // where the pointer is, in the coordinates of the column
    GtkWidget* from = gtk_get_event_widget(currentEvent);
    double x = 0;
    double y = 0;
    int left = 0;
    int top = 0;
    if (!contextMenuModel || !from || !gdk_event_get_coords(currentEvent, &x, &y) ||
        !gtk_widget_translate_coordinates(from, mainBox.get(), static_cast<int>(x), static_cast<int>(y), &left, &top)) {
        return;
    }
    if (!contextMenu) {
        contextMenu = std::make_unique<ambitus::PopupMenu>([this] { return control->getGtkWindow(); });
    }
    constexpr int WIDTH = 250;
    GtkWidget* box = contextMenu->begin(mainBox.get(), GTK_POS_RIGHT, WIDTH);
    const GdkRectangle at = {left, top, 1, 1};
    gtk_popover_set_pointing_to(contextMenu->popover(), &at);
    fillMenu(*contextMenu, box, contextMenuModel.get(), contextDanger);
    contextMenu->popup();
}

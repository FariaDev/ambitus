#include "SidebarPreviewPages.h"

#include <algorithm>  // for max
#include <map>        // for map
#include <memory>     // for uniqu...
#include <utility>    // for pair

#include <glib-object.h>  // for g_obj...

#include "ambitus/PageMarks.h"
#include "ambitus/ScreenReader.h"
#include "control/Control.h"                                    // for Control
#include "control/settings/Settings.h"                          // for Settings
#include "gui/MainWindow.h"                                     // for MainWindow
#include "gui/sidebar/previews/base/SidebarPreviewBaseEntry.h"  // for Sideb...
#include "model/Document.h"                                     // for Document
#include "model/PageRef.h"                                      // for PageRef
#include "util/Assert.h"                                        // for xoj_assert
#include "util/Util.h"                                          // for npos
#include "util/gtk4_helper.h"
#include "util/i18n.h"        // for _
#include "util/safe_casts.h"  // for as_signed

#include "SidebarPreviewPageEntry.h"  // for Sideb...

constexpr auto MENU_ID = "PreviewPagesContextMenu";
constexpr auto COLUMN_MENU_ID = "PreviewPagesColumnContextMenu";
constexpr auto TOOLBAR_ID = "PreviewPagesToolbar";

SidebarPreviewPages::SidebarPreviewPages(Control* control):
        SidebarPreviewBase(control, MENU_ID, TOOLBAR_ID), iconNameHelper(control->getSettings()) {
    // Ambitus: the tile of the column of the pages after the last miniature; it appends a page like the "+ Page" of the
    // bar
    GtkWidget* tile = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(tile), "amb-add-page");
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* plus = gtk_label_new("+");
    gtk_style_context_add_class(gtk_widget_get_style_context(plus), "amb-add-page-plus");
    GtkWidget* text = gtk_label_new(_("Page"));
    gtk_style_context_add_class(gtk_widget_get_style_context(text), "amb-add-page-text");
    gtk_box_pack_start(GTK_BOX(box), plus, false, false, 0);
    gtk_box_pack_start(GTK_BOX(box), text, false, false, 0);
    gtk_container_add(GTK_CONTAINER(tile), box);
    gtk_widget_show_all(box);
    gtk_widget_set_tooltip_text(tile, _("Add a page after the last one"));
    gtk_widget_set_can_focus(tile, false);
    g_signal_connect(tile, "clicked", G_CALLBACK(+[](GtkButton*, gpointer self) {
                         static_cast<SidebarPreviewPages*>(self)->control->getWindow()->appendPageAtEnd();
                     }),
                     this);
    gtk_widget_set_no_show_all(tile, true);
    gtk_widget_set_visible(tile, false);
    gtk_fixed_put(this->miniaturesContainer.get(), tile, 0, 0);
    makeMarksFilter();
    this->endWidget = tile;  // the miniatures container owns it from now on
}

SidebarPreviewPages::~SidebarPreviewPages() = default;

void SidebarPreviewPages::makeMarksFilter() {
    marksFilter = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(marksFilter), "amb-marks-filter");
    for (auto mark: ambitus::marks::ALL) {
        GtkWidget* b = gtk_toggle_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "amb-mark");
        gtk_widget_set_can_focus(b, false);
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget* ribbon = gtk_drawing_area_new();
        gtk_widget_set_size_request(ribbon, static_cast<int>(ambitus::marks::RIBBON_WIDTH),
                                    static_cast<int>(ambitus::marks::RIBBON_HEIGHT));
        g_signal_connect(ribbon, "draw", G_CALLBACK(+[](GtkWidget*, cairo_t* cr, gpointer mark) -> gboolean {
                             ambitus::marks::draw(cr, GPOINTER_TO_UINT(mark), ambitus::marks::RIBBON_WIDTH, 0);
                             return true;
                         }),
                         GUINT_TO_POINTER(mark));
        gtk_box_pack_start(GTK_BOX(row), ribbon, false, false, 0);
        gtk_box_pack_start(GTK_BOX(row), gtk_label_new(""), false, false, 0);
        gtk_widget_set_halign(row, GTK_ALIGN_CENTER);
        gtk_container_add(GTK_CONTAINER(b), row);
        gtk_widget_show_all(b);
        g_object_set_data(G_OBJECT(b), "amb-count", g_list_nth_data(gtk_container_get_children(GTK_CONTAINER(row)), 1));
        g_signal_connect(b, "toggled", G_CALLBACK(+[](GtkToggleButton* b, gpointer d) {
                             auto* self = static_cast<SidebarPreviewPages*>(d);
                             if (self->syncingMarks) {
                                 return;
                             }
                             for (auto const& [mark, button]: self->marksButtons) {
                                 if (button == GTK_WIDGET(b)) {
                                     self->marksShown = gtk_toggle_button_get_active(b) ? mark : 0;
                                 }
                             }
                             self->applyMarksFilter();
                             self->layout();
                         }),
                         this);
        gtk_box_pack_start(GTK_BOX(marksFilter), b, true, true, 0);
        marksButtons.emplace_back(mark, b);
    }
    gtk_widget_set_no_show_all(marksFilter, true);
    gtk_box_pack_start(GTK_BOX(this->mainBox.get()), marksFilter, false, false, 0);
    gtk_box_reorder_child(GTK_BOX(this->mainBox.get()), marksFilter, 0);
}

bool SidebarPreviewPages::applyMarksFilter() {
    unsigned any = 0;
    for (auto& p: this->previews) {
        any |= static_cast<SidebarPreviewPageEntry*>(p.get())->getMarks();
    }
    marksShown &= any;  // the last page with the mark lost it: every page comes back

    syncingMarks = true;
    for (auto const& [mark, button]: marksButtons) {
        size_t count = 0;
        for (auto& p: this->previews) {
            count += (static_cast<SidebarPreviewPageEntry*>(p.get())->getMarks() & mark) != 0;
        }
        gtk_label_set_text(GTK_LABEL(g_object_get_data(G_OBJECT(button), "amb-count")), std::to_string(count).c_str());
        const std::string tip =
                FS(_F("Only the pages marked “{1}”") % ambitus::marks::name(static_cast<ambitus::marks::Mark>(mark)));
        gtk_widget_set_tooltip_text(button, tip.c_str());
        ambitus::screenreader::name(button, tip.c_str());
        gtk_widget_set_visible(button, count > 0);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), marksShown & mark);
    }
    syncingMarks = false;
    gtk_widget_set_visible(marksFilter, any != 0);

    bool changed = false;
    for (auto& p: this->previews) {
        const bool shown = !marksShown || (static_cast<SidebarPreviewPageEntry*>(p.get())->getMarks() & marksShown);
        if (shown != p->isShown()) {
            p->setShown(shown);
            changed = true;
        }
    }
    if (endWidget) {
        gtk_widget_set_visible(endWidget, pagesColumn && !marksShown);
    }
    return changed;
}

void SidebarPreviewPages::enableSidebar() {
    SidebarPreviewBase::enableSidebar();

    pageSelected(this->selectedEntry);
}

void SidebarPreviewPages::setPagesColumn(bool column) {
    if (column == pagesColumn) {
        return;
    }
    pagesColumn = column;

    if (toolbarWidget) {
        gtk_widget_set_visible(toolbarWidget, !column);
    }
    setContextMenu(column ? COLUMN_MENU_ID : MENU_ID, column ? "win.delete-page" : nullptr);
    gtk_widget_set_visible(endWidget, column);
    marksShown = 0;

    // the size of the miniatures depends on the numbers below them: they are made again
    selectedEntry = npos;
    updatePreviews();
    pageSelected(getControl()->getCurrentPageNo());
}

bool SidebarPreviewPages::isPagesColumn() const { return pagesColumn; }

bool SidebarPreviewPages::numbersBelow() {
    return pagesColumn ||
           getControl()->getSettings()->getSidebarNumberingStyle() == SidebarNumberingStyle::NUMBER_BELOW_PREVIEW;
}

auto SidebarPreviewPages::getName() -> std::string { return _("Page Preview"); }

auto SidebarPreviewPages::getIconName() -> std::string { return this->iconNameHelper.iconName("sidebar-page-preview"); }

void SidebarPreviewPages::updatePreviews() {
    this->previews.clear();

    Document* doc = this->getControl()->getDocument();
    doc->lock_shared();
    size_t len = doc->getPageCount();
    for (size_t i = 0; i < len; i++) {
        auto p = std::make_unique<SidebarPreviewPageEntry>(this, doc->getPage(i), i);
        gtk_fixed_put(this->miniaturesContainer.get(), p->getWidget(), 0, 0);
        this->previews.emplace_back(std::move(p));
    }
    doc->unlock_shared();

    applyMarksFilter();
    layout();
}

void SidebarPreviewPages::pageSizeChanged(size_t page) {
    if (page == npos || page >= this->previews.size()) {
        return;
    }
    auto& p = this->previews[page];
    p->updateSize();
    p->repaint();

    layout();
}

void SidebarPreviewPages::pageChanged(size_t page) {
    if (page == npos || page >= this->previews.size()) {
        return;
    }

    auto& p = this->previews[page];
    p->repaint();
    if (applyMarksFilter()) {
        layout();
    }
}

void SidebarPreviewPages::pageDeleted(size_t page) {
    if (page >= previews.size()) {
        return;
    }

    previews.erase(previews.begin() + as_signed(page));

    // Unselect page, to prevent double selection displaying
    unselectPage();

    updateIndices();

    applyMarksFilter();
    layout();
}

void SidebarPreviewPages::pageInserted(size_t page) {
    Document* doc = control->getDocument();
    doc->lock_shared();
    auto p = std::make_unique<SidebarPreviewPageEntry>(this, doc->getPage(page), page);
    doc->unlock_shared();

    gtk_fixed_put(this->miniaturesContainer.get(), p->getWidget(), 0, 0);
    this->previews.insert(this->previews.begin() + as_signed(page), std::move(p));

    // Unselect page, to prevent double selection displaying
    unselectPage();

    updateIndices();

    applyMarksFilter();
    layout();
}

/**
 * Unselect the last selected page, if any
 */
void SidebarPreviewPages::unselectPage() {
    for (auto& p: this->previews) {
        p->setSelected(false);
    }
}

void SidebarPreviewPages::pageSelected(size_t page) {
    if (this->selectedEntry != npos && this->selectedEntry < this->previews.size()) {
        this->previews[this->selectedEntry]->setSelected(false);
    }
    this->selectedEntry = page;

    if (!this->enabled) {
        return;
    }

    if (this->selectedEntry != npos && this->selectedEntry < this->previews.size()) {
        auto& p = this->previews[this->selectedEntry];
        p->setSelected(true);
        scrollToPreview(this);
    }
}

void SidebarPreviewPages::updateIndices() {
    size_t index = 0;
    for (auto& preview: this->previews) {
        dynamic_cast<SidebarPreviewPageEntry*>(preview.get())->setIndex(index++);
    }
}
